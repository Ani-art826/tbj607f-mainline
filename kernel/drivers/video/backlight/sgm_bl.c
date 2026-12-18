// SPDX-License-Identifier: GPL-2.0-only
/*
 * SGMICRO SGM37603/SGM37604 I2C WLED backlight driver.
 *
 * Used on Lenovo TB-J607F (backlight IC "sgm-bl" at I2C addr 0x36 on QUPv3
 * SE7 / i2c@984000).  Minimal driver modelled on the vendor leds_sgm.c:
 *   0x11 = 0x40      control (LED mode / dimming mode)
 *   0x19 = code[11:4]
 *   0x1A = code[3:0]
 * 12-bit brightness code, max_brightness 4096.
 */

#include <linux/backlight.h>
#include <linux/i2c.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/regmap.h>

#define SGM_REG_CTRL		0x11
#define SGM_REG_BRT_HIGH	0x19
#define SGM_REG_BRT_LOW		0x1a

#define SGM_MAX_BRIGHTNESS	4096

struct sgm_bl {
	struct regmap *regmap;
	struct backlight_device *bd;
};

static const struct regmap_config sgm_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0x1f,
};

static int sgm_bl_update_status(struct backlight_device *bd)
{
	struct sgm_bl *sgm = bl_get_data(bd);
	int brt = backlight_get_brightness(bd);
	u8 high, low;

	if (brt < 0)
		brt = 0;
	if (brt > SGM_MAX_BRIGHTNESS)
		brt = SGM_MAX_BRIGHTNESS;
	if (brt == SGM_MAX_BRIGHTNESS)
		brt = SGM_MAX_BRIGHTNESS - 1;
	high = (brt >> 4) & 0xff;
	low = brt & 0xf;

	return regmap_write(sgm->regmap, SGM_REG_BRT_HIGH, high) ?:
	       regmap_write(sgm->regmap, SGM_REG_BRT_LOW, low);
}

static int sgm_bl_get_brightness(struct backlight_device *bd)
{
	return bd->props.brightness;
}

static const struct backlight_ops sgm_bl_ops = {
	.update_status	= sgm_bl_update_status,
	.get_brightness	= sgm_bl_get_brightness,
};

static int sgm_bl_probe(struct i2c_client *client)
{
	struct backlight_properties props;
	struct backlight_device *bd;
	struct sgm_bl *sgm;
	int ret;

	sgm = devm_kzalloc(&client->dev, sizeof(*sgm), GFP_KERNEL);
	if (!sgm)
		return -ENOMEM;

	sgm->regmap = devm_regmap_init_i2c(client, &sgm_regmap_config);
	if (IS_ERR(sgm->regmap))
		return dev_err_probe(&client->dev, PTR_ERR(sgm->regmap),
				     "regmap init failed\n");

	i2c_set_clientdata(client, sgm);

	/* vendor init: control register to 0x40, brightness will follow */
	ret = regmap_write(sgm->regmap, SGM_REG_CTRL, 0x40);
	if (ret)
		return dev_err_probe(&client->dev, ret, "init write failed\n");

	memset(&props, 0, sizeof(props));
	props.type = BACKLIGHT_RAW;
	props.max_brightness = SGM_MAX_BRIGHTNESS;
	props.brightness = SGM_MAX_BRIGHTNESS;

	bd = devm_backlight_device_register(&client->dev, "sgm-bl",
					    &client->dev, sgm,
					    &sgm_bl_ops, &props);
	if (IS_ERR(bd))
		return dev_err_probe(&client->dev, PTR_ERR(bd),
				     "failed to register backlight\n");

	sgm->bd = bd;

	/* apply initial (max) brightness once */
	ret = sgm_bl_update_status(bd);
	if (ret)
		dev_warn(&client->dev, "initial brightness write failed: %d\n",
			 ret);

	dev_info(&client->dev, "sgm-bl backlight registered (max %d)\n",
		 SGM_MAX_BRIGHTNESS);
	return 0;
}

static const struct i2c_device_id sgm_bl_id[] = {
	{ "sgm-bl", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, sgm_bl_id);

static const struct of_device_id sgm_bl_of_match[] = {
	{ .compatible = "sgm,sgm-bl" },
	{ }
};
MODULE_DEVICE_TABLE(of, sgm_bl_of_match);

static struct i2c_driver sgm_bl_driver = {
	.driver = {
		.name = "sgm-bl",
		.of_match_table = sgm_bl_of_match,
	},
	.probe = sgm_bl_probe,
	.id_table = sgm_bl_id,
};
module_i2c_driver(sgm_bl_driver);

MODULE_DESCRIPTION("SGMICRO SGM37603/37604 I2C WLED backlight driver");
MODULE_LICENSE("GPL");
