// SPDX-License-Identifier: GPL-2.0-only
/*
 * Qualcomm QPNP LCDB regulator driver (minimal, mainline style)
 *
 * Exposes the two LCD bias outputs of the QPNP LCDB module (PM6150L /
 * PM660L / PMI632 family) as child regulators:
 *   ldo : positive bias (VSP),  4.0 - 6.0 V
 *   ncp : negative charge pump bias (VSN), 4.0 - 6.0 V (magnitude)
 *
 * Register layout and voltage encoding follow the downstream
 * "qpnp-lcdb-regulator.c".
 *
 * The driver is passive on this platform: the bootloader already brings
 * the LCDB module up (MODULE_RDY set, LDO/NCP configured and running) and
 * Linux never owns its enable sequence (HWEN handling / soft-start ramp
 * are not fully documented for PM6150L).  Probe therefore only reads back
 * the hardware state and registers the child regulators; enable/disable
 * are no-ops and voltage registers are only written on an explicit
 * set_voltage() request.  This lets the panel driver consume the real
 * regulators instead of dummy fixed ones without disturbing the rails.
 */
#include <linux/bitops.h>
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>

#define LCDB_STS1_REG		0x08
#define LCDB_STS3_REG		0x0a
#define LCDB_LDO_VREG_OK_BIT	BIT(7)
#define LCDB_STS4_REG		0x0b
#define LCDB_NCP_VREG_OK_BIT	BIT(7)
#define LCDB_INT_RT_STATUS	0x10
#define LCDB_VREG_OK_BIT	BIT(0)

#define LCDB_BST_OUT_VOLT	0x41
#define LCDB_BST_OUT_MASK	GENMASK(5, 0)

#define LCDB_MODULE_RDY_REG	0x45
#define LCDB_MODULE_RDY_BIT	BIT(7)

#define LCDB_ENABLE_CTL1	0x46
#define LCDB_MODULE_EN_BIT	BIT(7)
#define LCDB_HWEN_RDY_BIT	BIT(6)

#define LCDB_LDO_OUT_VOLT	0x71
#define LCDB_NCP_OUT_VOLT	0x81
#define LCDB_OUT_VOLT_MASK	GENMASK(4, 0)

#define LCDB_BST_MIN_MV		4700
#define LCDB_BST_STEP_MV	25
#define LCDB_BST_MAX_MV		6275
#define LCDB_BST_HEADROOM_MV	150

/*
 * Output voltage encoding (LDO & NCP): raw 0..9 -> 4000 + n * 100 mV,
 * raw 10..31 -> 4950 + (n - 10) * 50 mV.  The table index equals the raw
 * register value, so a selector can be written as-is.
 */
static const unsigned int lcdb_volt_table[] = {
	4000000, 4100000, 4200000, 4300000, 4400000,
	4500000, 4600000, 4700000, 4800000, 4900000,
	4950000, 5000000, 5050000, 5100000, 5150000,
	5200000, 5250000, 5300000, 5350000, 5400000,
	5450000, 5500000, 5550000, 5600000, 5650000,
	5700000, 5750000, 5800000, 5850000, 5900000,
	5950000, 6000000,
};

struct lcdb_reg {
	struct regulator_desc desc;
	struct regulator_dev *rdev;
	struct device_node *node;
	u32 vreg;	/* output voltage register */
	int mv;		/* last known output voltage, mV */
};

struct lcdb {
	struct device *dev;
	struct regmap *regmap;
	u32 base;
	struct mutex lock;	/* protects voltage tracking */
	struct lcdb_reg ldo;
	struct lcdb_reg ncp;
};

static int lcdb_read(struct lcdb *lcdb, u32 reg, u32 *val)
{
	return regmap_read(lcdb->regmap, lcdb->base + reg, val);
}

static int lcdb_write(struct lcdb *lcdb, u32 reg, u32 val)
{
	return regmap_write(lcdb->regmap, lcdb->base + reg, val);
}

static int lcdb_update_bits(struct lcdb *lcdb, u32 reg, u32 mask, u32 val)
{
	return regmap_update_bits(lcdb->regmap, lcdb->base + reg, mask, val);
}

static int lcdb_code_to_mv(u32 code)
{
	code &= LCDB_OUT_VOLT_MASK;
	if (code < 10)
		return 4000 + code * 100;
	return 4950 + (code - 10) * 50;
}

static int lcdb_set_bst(struct lcdb *lcdb)
{
	int bst = max(lcdb->ldo.mv, lcdb->ncp.mv) + LCDB_BST_HEADROOM_MV;
	u32 code;

	bst = clamp(bst, LCDB_BST_MIN_MV, LCDB_BST_MAX_MV);
	code = DIV_ROUND_CLOSEST(bst - LCDB_BST_MIN_MV, LCDB_BST_STEP_MV);

	return lcdb_update_bits(lcdb, LCDB_BST_OUT_VOLT, LCDB_BST_OUT_MASK,
				code);
}

static int lcdb_reg_set_voltage_sel(struct regulator_dev *rdev,
				    unsigned int sel)
{
	struct lcdb *lcdb = rdev_get_drvdata(rdev);
	struct lcdb_reg *lr = (rdev == lcdb->ldo.rdev) ? &lcdb->ldo :
							    &lcdb->ncp;
	int ret;

	if (sel >= ARRAY_SIZE(lcdb_volt_table))
		return -EINVAL;

	mutex_lock(&lcdb->lock);
	ret = lcdb_update_bits(lcdb, lr->vreg, LCDB_OUT_VOLT_MASK, sel);
	if (!ret) {
		lr->mv = lcdb_volt_table[sel] / 1000;
		ret = lcdb_set_bst(lcdb);
	}
	mutex_unlock(&lcdb->lock);

	return ret;
}

static int lcdb_reg_get_voltage_sel(struct regulator_dev *rdev)
{
	struct lcdb *lcdb = rdev_get_drvdata(rdev);
	struct lcdb_reg *lr = (rdev == lcdb->ldo.rdev) ? &lcdb->ldo :
							    &lcdb->ncp;
	u32 val;
	int ret;

	ret = lcdb_read(lcdb, lr->vreg, &val);
	if (ret)
		return ret;

	return val & LCDB_OUT_VOLT_MASK;
}

/*
 * The bootloader owns the module enable state; keep the rails untouched and
 * report them as always on.  is_enabled() reflects the live hardware state.
 */
static int lcdb_reg_is_enabled(struct regulator_dev *rdev)
{
	struct lcdb *lcdb = rdev_get_drvdata(rdev);
	u32 rdy = 0, en = 0, sts3 = 0, sts4 = 0;

	lcdb_read(lcdb, LCDB_MODULE_RDY_REG, &rdy);
	lcdb_read(lcdb, LCDB_ENABLE_CTL1, &en);
	lcdb_read(lcdb, LCDB_STS3_REG, &sts3);
	lcdb_read(lcdb, LCDB_STS4_REG, &sts4);

	return (rdy & LCDB_MODULE_RDY_BIT) ||
	       (en & (LCDB_MODULE_EN_BIT | LCDB_HWEN_RDY_BIT)) ||
	       (sts3 & LCDB_LDO_VREG_OK_BIT) ||
	       (sts4 & LCDB_NCP_VREG_OK_BIT);
}

static int lcdb_reg_enable(struct regulator_dev *rdev)
{
	return 0;
}

static int lcdb_reg_disable(struct regulator_dev *rdev)
{
	return 0;
}

static const struct regulator_ops lcdb_reg_ops = {
	.enable			= lcdb_reg_enable,
	.disable		= lcdb_reg_disable,
	.is_enabled		= lcdb_reg_is_enabled,
	.set_voltage_sel	= lcdb_reg_set_voltage_sel,
	.get_voltage_sel	= lcdb_reg_get_voltage_sel,
	.list_voltage		= regulator_list_voltage_table,
};

static int lcdb_register_reg(struct lcdb *lcdb, struct lcdb_reg *lr,
			     const char *name, const char *child, u32 vreg)
{
	struct regulator_init_data *init_data;
	struct regulator_config cfg = {};

	lr->node = of_get_child_by_name(lcdb->dev->of_node, child);
	if (!lr->node)
		return -ENODEV;

	lr->vreg = vreg;
	lr->desc.name = name;
	lr->desc.of_match = child;
	lr->desc.owner = THIS_MODULE;
	lr->desc.type = REGULATOR_VOLTAGE;
	lr->desc.ops = &lcdb_reg_ops;
	lr->desc.volt_table = lcdb_volt_table;
	lr->desc.n_voltages = ARRAY_SIZE(lcdb_volt_table);

	init_data = of_get_regulator_init_data(lcdb->dev, lr->node, &lr->desc);
	if (!init_data)
		return -ENOMEM;

	cfg.dev = lcdb->dev;
	cfg.init_data = init_data;
	cfg.of_node = lr->node;
	cfg.driver_data = lcdb;

	lr->rdev = devm_regulator_register(lcdb->dev, &lr->desc, &cfg);
	if (IS_ERR(lr->rdev))
		return PTR_ERR(lr->rdev);

	return 0;
}

static int lcdb_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct lcdb *lcdb;
	u32 val, sts1 = 0, sts3 = 0, sts4 = 0, rt = 0, rdy = 0, en = 0;
	u32 bst = 0;
	int ret;

	lcdb = devm_kzalloc(dev, sizeof(*lcdb), GFP_KERNEL);
	if (!lcdb)
		return -ENOMEM;

	lcdb->dev = dev;
	mutex_init(&lcdb->lock);

	lcdb->regmap = dev_get_regmap(dev->parent, NULL);
	if (!lcdb->regmap)
		return dev_err_probe(dev, -ENODEV, "no parent regmap\n");

	if (of_property_read_u32(dev->of_node, "reg", &lcdb->base))
		return dev_err_probe(dev, -EINVAL, "missing reg\n");

	/* passive state read-back: never write a register at probe */
	lcdb_read(lcdb, LCDB_STS1_REG, &sts1);
	lcdb_read(lcdb, LCDB_STS3_REG, &sts3);
	lcdb_read(lcdb, LCDB_STS4_REG, &sts4);
	lcdb_read(lcdb, LCDB_INT_RT_STATUS, &rt);
	lcdb_read(lcdb, LCDB_MODULE_RDY_REG, &rdy);
	lcdb_read(lcdb, LCDB_ENABLE_CTL1, &en);

	if (lcdb_read(lcdb, LCDB_LDO_OUT_VOLT, &val))
		return -EIO;
	lcdb->ldo.mv = lcdb_code_to_mv(val);

	if (lcdb_read(lcdb, LCDB_NCP_OUT_VOLT, &val))
		return -EIO;
	lcdb->ncp.mv = lcdb_code_to_mv(val);

	if (!lcdb_read(lcdb, LCDB_BST_OUT_VOLT, &bst))
		bst = LCDB_BST_MIN_MV + (bst & LCDB_BST_OUT_MASK) *
			LCDB_BST_STEP_MV;

	ret = lcdb_register_reg(lcdb, &lcdb->ldo, "lcdb-ldo", "ldo",
				LCDB_LDO_OUT_VOLT);
	if (ret)
		return dev_err_probe(dev, ret, "failed to register ldo\n");

	ret = lcdb_register_reg(lcdb, &lcdb->ncp, "lcdb-ncp", "ncp",
				LCDB_NCP_OUT_VOLT);
	if (ret)
		return dev_err_probe(dev, ret, "failed to register ncp\n");

	dev_info(dev, "LCDB registered (ldo %d mV, ncp %d mV, bst %u mV; state sts1=%#04x sts3=%#04x sts4=%#04x int_rt=%#04x rdy=%#04x en=%#04x)\n",
		 lcdb->ldo.mv, lcdb->ncp.mv, bst, sts1, sts3, sts4, rt, rdy,
		 en);
	return 0;
}

static const struct of_device_id lcdb_of_match[] = {
	{ .compatible = "qcom,qpnp-lcdb-regulator" },
	{ }
};
MODULE_DEVICE_TABLE(of, lcdb_of_match);

static struct platform_driver lcdb_driver = {
	.driver = {
		.name = "qpnp-lcdb-regulator",
		.of_match_table = lcdb_of_match,
	},
	.probe = lcdb_probe,
};
module_platform_driver(lcdb_driver);

MODULE_DESCRIPTION("Qualcomm QPNP LCDB regulator driver");
MODULE_LICENSE("GPL");
