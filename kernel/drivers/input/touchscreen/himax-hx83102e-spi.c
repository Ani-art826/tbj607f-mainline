// SPDX-License-Identifier: GPL-2.0
/*
 * Himax HX83102E SPI touchscreen driver (zero-flash, in-cell TDDI)
 *
 * Ported for Lenovo TB-J607F (SM7225): the controller has no flash and must
 * be loaded with its firmware over SPI on every boot.  Protocol derived from
 * the vendor "hxchipset" driver behaviour as documented in the gta4l port
 * notes (himax-hx83102e-protocol.md): F2/F3 framing, AHB window, safe mode,
 * SRAM upload with hardware CRC, event report at bus register 0x30.
 */

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/unaligned.h>
#include <linux/workqueue.h>

#define HX_SPI_WRITE	0xf2
#define HX_SPI_READ	0xf3

#define HX_REG_AHB_ADDR		0x00
#define HX_REG_AHB_RDATA	0x08
#define HX_REG_AHB_DIR		0x0c
#define HX_REG_INCR4		0x0d
#define HX_REG_CONTI		0x13
#define HX_REG_EVENT		0x30
#define HX_REG_PSW_LB		0x31
#define HX_REG_PSW_UB		0x32

#define HX_AHB_DIR_READ		0x00
#define HX_CONTI_EN		0x31
#define HX_INCR4_EN		0x10
#define HX_INCR4_AUTO		0x01
#define HX_PSW_LB_SAFE		0x27
#define HX_PSW_UB_SAFE		0x95

#define HX_ADDR_SYSTEM_RESET	0x90000018
#define HX_ADDR_ACTIVE_RELOAD	0x90000048
#define HX_ADDR_CTRL_FW		0x9000005c
#define HX_ADDR_CS_STATE	0x900000a8
#define HX_ADDR_ICID		0x900000d0
#define HX_ADDR_RESET_EVENT	0x900000e4
#define HX_ADDR_TCON_RST	0x80020020
#define HX_ADDR_ADC_RST		0x80020094
#define HX_ADDR_RELOAD_STATUS	0x80050000
#define HX_ADDR_RELOAD_CRC	0x80050018
#define HX_ADDR_RELOAD_FROM	0x80050020
#define HX_ADDR_RELOAD_CMD	0x80050028
#define HX_ADDR_FLASH_RELOAD	0x10007f00
#define HX_ADDR_RELOAD_DONE	0x100072c0
#define HX_ADDR_SET_FRAME	0x10007294

#define HX_DATA_SYSTEM_RESET	0x55
#define HX_DATA_FW_STOP		0xa5
#define HX_DATA_ACTIVE_RELOAD	0xec
#define HX_ACTIVE_RELOAD_ACK	0x01ec
#define HX_DATA_DIS_FLASH	0x9aa9
#define HX_RELOAD_DONE		0x72c0
#define HX_RELOAD_CMD_CRC	0x00990000
#define HX_STATE_FW_RUNNING	0x05
#define HX_STATE_SAFE_MODE	0x0c
#define HX_RESET_EVENT_DONE	0x0200

#define HX_MAX_READ		128
#define HX_MAX_FW_SIZE		0x40000
#define HX_IOBUF_SIZE		(6 + 0x10000)
#define HX_DSRAM_SIZE		0x8000
#define HX_REPORT_LEN		68
#define HX_X_RES		1200
#define HX_Y_RES		2000
#define HX_MAX_FINGERS		10

struct hx_ts {
	struct spi_device *spi;
	struct input_dev *input;
	struct gpio_desc *reset;
	const struct firmware *fw;
	struct mutex lock;
	struct delayed_work init_work;
	struct delayed_work poll_work;
	u8 *iobuf;
	u8 *cfg;
	u32 cfg_base;
	u32 cfg_len;
	u32 cfg_crc;
	u32 main_sram;
	u32 main_off;
	u32 main_len;
	u32 pnum;
	u32 table_off;
	u32 cid_off;
	u32 fw_off;
	int fw_tries;
	bool running;
	int irq;
	u32 poll_cnt;
};

static u32 hx_crc32c(const u8 *data, u32 len)
{
	u32 crc = 0xffffffff;
	u32 i;
	int b;

	for (i = 0; i < len; i++) {
		crc ^= data[i];
		for (b = 0; b < 8; b++)
			crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78 : 0);
	}
	return crc;
}

static int hx_bus_write(struct hx_ts *ts, u8 reg, const u8 *data, size_t len)
{
	u8 *buf = ts->iobuf;

	if (len + 2 > HX_IOBUF_SIZE)
		return -EINVAL;
	buf[0] = HX_SPI_WRITE;
	buf[1] = reg;
	memcpy(buf + 2, data, len);
	return spi_write(ts->spi, buf, len + 2);
}

static int hx_bus_write_u8(struct hx_ts *ts, u8 reg, u8 val)
{
	return hx_bus_write(ts, reg, &val, 1);
}

static int hx_bus_read(struct hx_ts *ts, u8 reg, u8 *out, size_t len)
{
	u8 txb[3] = { HX_SPI_READ, 0, 0 };
	u8 rxb[HX_MAX_READ];
	struct spi_transfer xfers[2];
	int ret;

	if (!len || len > HX_MAX_READ)
		return -EINVAL;
	txb[1] = reg;
	memset(xfers, 0, sizeof(xfers));
	xfers[0].tx_buf = txb;
	xfers[0].len = 3;
	xfers[0].speed_hz = 10000000;
	xfers[0].bits_per_word = 8;
	xfers[1].rx_buf = rxb;
	xfers[1].len = len;
	xfers[1].speed_hz = 10000000;
	xfers[1].bits_per_word = 8;
	ret = spi_sync_transfer(ts->spi, xfers, 2);
	if (ret)
		return ret;
	memcpy(out, rxb, len);
	return 0;
}

static int hx_interface_on(struct hx_ts *ts)
{
	u8 dummy[4], c, i4;
	int retry, ret;

	hx_bus_read(ts, HX_REG_AHB_RDATA, dummy, 4);
	for (retry = 0; retry < 10; retry++) {
		ret = hx_bus_write_u8(ts, HX_REG_CONTI, HX_CONTI_EN);
		if (!ret)
			ret = hx_bus_write_u8(ts, HX_REG_INCR4, HX_INCR4_EN);
		if (!ret)
			ret = hx_bus_read(ts, HX_REG_CONTI, &c, 1);
		if (!ret)
			ret = hx_bus_read(ts, HX_REG_INCR4, &i4, 1);
		if (ret)
			return ret;
		if (c == HX_CONTI_EN && i4 == HX_INCR4_EN)
			return 0;
		usleep_range(1000, 1200);
	}
	/* Not sticky: chip keeps working anyway, as in the vendor flow */
	return 0;
}

static int hx_burst_en(struct hx_ts *ts, bool auto_incr)
{
	int ret;

	ret = hx_bus_write_u8(ts, HX_REG_CONTI, HX_CONTI_EN);
	if (ret)
		return ret;
	return hx_bus_write_u8(ts, HX_REG_INCR4,
			       HX_INCR4_EN | (auto_incr ? HX_INCR4_AUTO : 0));
}

static int hx_ahb_read(struct hx_ts *ts, u32 addr, u8 *out, size_t len)
{
	u8 a[4] = { addr, addr >> 8, addr >> 16, addr >> 24 };
	int ret;

	ret = hx_burst_en(ts, len > 4);
	if (ret)
		return ret;
	ret = hx_bus_write(ts, HX_REG_AHB_ADDR, a, 4);
	if (!ret)
		ret = hx_bus_write_u8(ts, HX_REG_AHB_DIR, HX_AHB_DIR_READ);
	if (!ret)
		ret = hx_bus_read(ts, HX_REG_AHB_RDATA, out, len);
	if (!ret && len > 4)
		ret = hx_burst_en(ts, false);
	return ret;
}

static int hx_rd32(struct hx_ts *ts, u32 addr, u32 *val)
{
	u8 b[4];
	int ret = hx_ahb_read(ts, addr, b, 4);

	if (ret)
		return ret;
	*val = b[0] | (b[1] << 8) | (b[2] << 16) | ((u32)b[3] << 24);
	return 0;
}

/* large AHB write: single SPI transfer F2 00 addr4 payload (tx-only) */
static int hx_ahb_write(struct hx_ts *ts, u32 addr, const u8 *data, size_t len)
{
	u8 *buf = ts->iobuf;
	int ret;

	if (len + 6 > HX_IOBUF_SIZE)
		return -EINVAL;
	ret = hx_burst_en(ts, len > 4);
	if (ret)
		return ret;
	buf[0] = HX_SPI_WRITE;
	buf[1] = HX_REG_AHB_ADDR;
	buf[2] = addr;
	buf[3] = addr >> 8;
	buf[4] = addr >> 16;
	buf[5] = addr >> 24;
	memcpy(buf + 6, data, len);
	return spi_write(ts->spi, buf, len + 6);
}

static int hx_wr32(struct hx_ts *ts, u32 addr, u32 val)
{
	u8 b[4] = { val, val >> 8, val >> 16, val >> 24 };

	return hx_ahb_write(ts, addr, b, 4);
}

static int hx_hw_crc(struct hx_ts *ts, u32 addr, u32 len, u32 *out)
{
	int retry, ret;

	ret = hx_wr32(ts, HX_ADDR_RELOAD_FROM, addr);
	if (ret)
		return ret;
	ret = hx_wr32(ts, HX_ADDR_RELOAD_CMD,
		      HX_RELOAD_CMD_CRC | ((len / 4) & 0xffff));
	if (ret)
		return ret;
	for (retry = 0; retry < 200; retry++) {
		u32 st;

		ret = hx_rd32(ts, HX_ADDR_RELOAD_STATUS, &st);
		if (ret)
			return ret;
		if (!(st & 1))
			return hx_rd32(ts, HX_ADDR_RELOAD_CRC, out);
		usleep_range(500, 1000);
	}
	return -ETIMEDOUT;
}

static int hx_sw_reset(struct hx_ts *ts)
{
	int i, ret;

	ret = hx_wr32(ts, HX_ADDR_CTRL_FW, 0);
	if (ret)
		return ret;
	for (i = 0; i < 6; i++) {
		u32 v;

		hx_bus_write_u8(ts, HX_REG_PSW_LB, HX_PSW_LB_SAFE);
		hx_bus_write_u8(ts, HX_REG_PSW_UB, HX_PSW_UB_SAFE);
		hx_bus_write_u8(ts, HX_REG_PSW_LB, 0x00);
		msleep(10);
		if (hx_rd32(ts, HX_ADDR_RESET_EVENT, &v))
			return -EIO;
		if ((v & 0xffff) == HX_RESET_EVENT_DONE)
			return 0;
	}
	return -ETIMEDOUT;
}

static int hx_sense_off(struct hx_ts *ts, int tries, int delay_ms,
			int stop_wait_ms, bool tcon_rel, bool adc_rst)
{
	int i, ret;
	u32 st;

	ret = hx_wr32(ts, HX_ADDR_CTRL_FW, HX_DATA_FW_STOP);
	if (ret)
		return ret;
	if (stop_wait_ms)
		msleep(stop_wait_ms);
	ret = hx_rd32(ts, HX_ADDR_CS_STATE, &st);
	if (ret)
		return ret;
	if ((st & 0xff) == HX_STATE_FW_RUNNING)
		msleep(10);
	for (i = 0; i < tries; i++) {
		hx_bus_write_u8(ts, HX_REG_PSW_LB, HX_PSW_LB_SAFE);
		hx_bus_write_u8(ts, HX_REG_PSW_UB, HX_PSW_UB_SAFE);
		hx_bus_write_u8(ts, HX_REG_PSW_LB, HX_PSW_LB_SAFE);
		hx_bus_write_u8(ts, HX_REG_PSW_UB, HX_PSW_UB_SAFE);
		ret = hx_rd32(ts, HX_ADDR_CS_STATE, &st);
		if (ret)
			return ret;
		if ((st & 0xff) == HX_STATE_SAFE_MODE) {
			hx_wr32(ts, HX_ADDR_TCON_RST, 0);
			msleep(1);
			if (tcon_rel)
				hx_wr32(ts, HX_ADDR_TCON_RST, 1);
			if (adc_rst) {
				hx_wr32(ts, HX_ADDR_ADC_RST, 0);
				msleep(1);
				hx_wr32(ts, HX_ADDR_ADC_RST, 1);
			}
			return 0;
		}
		msleep(delay_ms);
	}
	dev_err(&ts->spi->dev, "safe mode timeout, state=%08x\n", st);
	return -ETIMEDOUT;
}

static void hx_pin_reset(struct hx_ts *ts, unsigned int low_ms,
			 unsigned int high_ms)
{
	if (!ts->reset)
		return;
	gpiod_set_value_cansleep(ts->reset, 1);	/* assert (phys low) */
	msleep(low_ms);
	gpiod_set_value_cansleep(ts->reset, 0);	/* release */
	msleep(high_ms);
}

static int hx_fw_parse(struct hx_ts *ts)
{
	const struct firmware *fw = ts->fw;
	u32 table = 0, cid_off = 0, fw_off = 0;
	u32 base = 0xffffffff, max = 0, pnum, cfg_len, i;
	u8 *cfg;

	if (fw->size > HX_MAX_FW_SIZE || fw->size < 0x200)
		return -EINVAL;
	for (i = 0; i < 0x400; i += 16) {
		const u8 *e = fw->data + i;
		u32 sum = 0, id, val, j;

		for (j = 0; j < 16; j++)
			sum += e[j];
		if (sum & 0xff)
			continue;
		if (e[14] != 0x87 || !(e[0] | e[1] | e[2] | e[3]))
			continue;
		id = get_unaligned_le32(e);
		val = get_unaligned_le32(e + 4);
		if (id == 0xa00)
			table = val;
		else if (id == 0x10000000)
			cid_off = val;
		else if (id == 0x10000100)
			fw_off = val;
	}
	if (!table || table + 0x200 > fw->size)
		return -EINVAL;
	ts->table_off = table;
	ts->cid_off = cid_off;
	ts->fw_off = fw_off;

	ts->main_sram = get_unaligned_le32(fw->data + table);
	ts->main_len = get_unaligned_le32(fw->data + table + 4);
	ts->main_off = get_unaligned_le32(fw->data + table + 8);
	if (!ts->main_len || ts->main_len > 0x10000 ||
	    ts->main_off + ts->main_len > fw->size)
		return -EINVAL;

	pnum = fw->data[table + 12];
	if (pnum < 2 || pnum > 32 || table + pnum * 16 > fw->size)
		return -EINVAL;
	ts->pnum = pnum;

	for (i = 1; i < pnum; i++) {
		const u8 *e = fw->data + table + i * 16;
		u32 sram = get_unaligned_le32(e) & ~3u;
		u32 len = get_unaligned_le32(e + 4);
		u32 off = get_unaligned_le32(e + 8);

		if (off + len > fw->size)
			return -EINVAL;
		if (sram >= 0x20000000)
			continue;	/* not DSRAM: not part of config */
		if (sram < base)
			base = sram;
		if (sram + len > max)
			max = sram + len;
	}
	if (base == 0xffffffff || max <= base)
		return -EINVAL;
	cfg_len = ALIGN(max - base, 16);
	if (cfg_len > HX_DSRAM_SIZE)
		return -EINVAL;
	cfg = kzalloc(cfg_len, GFP_KERNEL);
	if (!cfg)
		return -ENOMEM;
	for (i = 1; i < pnum; i++) {
		const u8 *e = fw->data + table + i * 16;
		u32 sram = get_unaligned_le32(e) & ~3u;
		u32 len = get_unaligned_le32(e + 4);
		u32 off = get_unaligned_le32(e + 8);

		if (sram >= 0x20000000)
			continue;
		memcpy(cfg + (sram - base), fw->data + off, len);
	}
	ts->cfg = cfg;
	ts->cfg_base = base;
	ts->cfg_len = cfg_len;
	ts->cfg_crc = hx_crc32c(cfg, cfg_len);
	return 0;
}

static int hx_sense_on(struct hx_ts *ts)
{
	int ret;

	ret = hx_interface_on(ts);
	if (ret)
		return ret;
	ret = hx_wr32(ts, HX_ADDR_CTRL_FW, 0);
	if (ret)
		return ret;
	msleep(10);
	if (ts->reset)
		hx_pin_reset(ts, 20, 50);
	else
		hx_sw_reset(ts);
	return 0;
}

static int hx_wait_reload_ok(struct hx_ts *ts, int tries, u32 *out_v0,
			     u32 *out_v1, int *out_ms)
{
	int i;
	u32 v0 = 0, v1 = 0;

	for (i = 0; i < tries; i++) {
		hx_rd32(ts, HX_ADDR_FLASH_RELOAD, &v0);
		hx_rd32(ts, HX_ADDR_RELOAD_DONE, &v1);
		if ((v0 & 0xffff) == 0x3aa3 || (v1 & 0xffff) == 0x72c0) {
			if (out_v0)
				*out_v0 = v0;
			if (out_v1)
				*out_v1 = v1;
			if (out_ms)
				*out_ms = i * 10;
			return 0;
		}
		msleep(10);
	}
	if (out_v0)
		*out_v0 = v0;
	if (out_v1)
		*out_v1 = v1;
	return -ETIMEDOUT;
}

static int hx_reload_to_active(struct hx_ts *ts)
{
	int i;
	u32 v = 0;

	for (i = 0; i < 5; i++) {
		hx_wr32(ts, HX_ADDR_ACTIVE_RELOAD, 0xec);
		usleep_range(1000, 1100);
		hx_rd32(ts, HX_ADDR_ACTIVE_RELOAD, &v);
		if ((v & 0xffff) == 0x01ec)
			return 0;
	}
	return -ETIMEDOUT;
}

static int hx_write_verified(struct hx_ts *ts, u32 addr, u32 val)
{
	int i;
	u32 v = 0;

	for (i = 0; i < 10; i++) {
		hx_wr32(ts, addr, val);
		hx_rd32(ts, addr, &v);
		if (v == val)
			return 0;
		usleep_range(1000, 1200);
	}
	return -EIO;
}

static int hx_download_fw(struct hx_ts *ts)
{
	struct device *dev = &ts->spi->dev;
	int ret, i, tries;
	u32 crc = 1, st = 0, v0 = 0, v1 = 0, reply;
	u32 ovl_sram = 0, ovl_off = 0, ovl_len = 0;
	bool got_req = false;

	hx_pin_reset(ts, 20, 50);
	ret = hx_interface_on(ts);
	if (ret)
		return ret;

	ret = -ENODEV;
	for (i = 0; i < 5; i++) {
		u8 id[4];

		hx_ahb_read(ts, HX_ADDR_ICID, id, 4);
		if (id[3] == 0x83 && id[2] == 0x10 && id[1] == 0x2e) {
			ret = 0;
			break;
		}
		msleep(10);
	}
	if (ret) {
		dev_err(dev, "HX83102E not found\n");
		return ret;
	}

	/* ---- Lenovo/J607 vendor zero-flash flow ---- */
	hx_wr32(ts, HX_ADDR_SYSTEM_RESET, HX_DATA_SYSTEM_RESET);
	ret = hx_sense_off(ts, 6, 5, 10, false, false);
	if (ret)
		return ret;

	/* main code: hardware CRC must be 0 (self-checking image) */
	for (tries = 0; tries < 3; tries++) {
		ret = hx_ahb_write(ts, ts->main_sram, ts->fw->data + ts->main_off,
				   ts->main_len);
		if (ret)
			return ret;
		ret = hx_hw_crc(ts, ts->main_sram, ts->main_len, &crc);
		if (ret)
			return ret;
		if (!crc)
			break;
		dev_warn(dev, "main hw crc=%08x, retry\n", crc);
	}
	if (crc) {
		dev_err(dev, "main image CRC failed\n");
		return -EIO;
	}

	/* config blocks: compare hardware CRC with software CRC */
	for (tries = 0; tries < 4; tries++) {
		ret = hx_ahb_write(ts, ts->cfg_base, ts->cfg, ts->cfg_len);
		if (ret)
			return ret;
		ret = hx_hw_crc(ts, ts->cfg_base, ts->cfg_len, &crc);
		if (ret)
			return ret;
		if (crc == ts->cfg_crc)
			break;
		dev_warn(dev, "cfg hw crc=%08x sw=%08x, retry\n", crc, ts->cfg_crc);
	}
	if (crc != ts->cfg_crc) {
		dev_err(dev, "config CRC failed\n");
		return -EIO;
	}

	/* locate overlay section (tagged 0x77 0x88 in bytes 15/14) */
	for (i = 1; i < ts->pnum; i++) {
		const u8 *e = ts->fw->data + ts->table_off + i * 16;

		if (e[15] == 0x77 && e[14] == 0x88) {
			ovl_sram = get_unaligned_le32(e) & ~3u;
			ovl_len = get_unaligned_le32(e + 4);
			ovl_off = get_unaligned_le32(e + 8);
			break;
		}
	}

	/* clear overlay handshake to 0xA55A5AA5 */
	ret = hx_write_verified(ts, 0x10007ffc, 0xa55a5aa5);
	if (ret) {
		dev_err(dev, "clear handshake failed\n");
		return ret;
	}

	/* pre-start register init (vendor order) */
	hx_wr32(ts, HX_ADDR_FLASH_RELOAD, 0x00000000);	/* reload_disable(0) */
	hx_wr32(ts, 0x100072ec, 0);			/* raw_out_sel */
	hx_wr32(ts, 0x10007f04, 0);			/* sorting mode */
	hx_wr32(ts, HX_ADDR_RELOAD_DONE, 0);

	/* sense_on(0): interface on, CTRL_FW=0, 10ms, pin reset */
	ret = hx_interface_on(ts);
	if (ret)
		return ret;
	hx_wr32(ts, HX_ADDR_CTRL_FW, 0);
	msleep(10);
	if (ts->reset)
		hx_pin_reset(ts, 20, 50);
	else
		hx_sw_reset(ts);
	hx_reload_to_active(ts);

	/* wait for FW overlay request: 0x10007FFC == 0x11111111 */
	for (i = 0; i < 30; i++) {
		usleep_range(1000, 1200);
		hx_rd32(ts, 0x10007ffc, &v0);
		if (v0 == 0x11111111) {
			got_req = true;
			break;
		}
	}

	reply = 0xffffffff;
	if (got_req && ovl_len) {
		for (tries = 0; tries < 3; tries++) {
			ret = hx_ahb_write(ts, ovl_sram, ts->fw->data + ovl_off,
					   ovl_len);
			if (ret)
				return ret;
			ret = hx_hw_crc(ts, ovl_sram, ovl_len, &crc);
			if (ret)
				return ret;
			if (!crc)
				break;
			dev_warn(dev, "overlay hw crc=%08x, retry\n", crc);
		}
		if (!crc)
			reply = 0x22222222;
		else
			dev_err(dev, "overlay CRC failed\n");
	}

	ret = hx_write_verified(ts, 0x10007ffc, reply);
	if (ret) {
		dev_err(dev, "overlay reply write failed\n");
		return ret;
	}

	/* wait for FW reload done: 0x100072C0 == 0x000072C0 */
	for (i = 0; i < 30; i++) {
		hx_rd32(ts, HX_ADDR_RELOAD_DONE, &v0);
		if (v0 == 0x000072c0)
			break;
		usleep_range(10000, 11000);
	}
	if (i == 30) {
		dev_err(dev, "FW reload done timeout (rld=%08x)\n", v0);
		return -ETIMEDOUT;
	}

	hx_rd32(ts, HX_ADDR_CS_STATE, &st);
	hx_rd32(ts, 0x10007000, &v0);
	hx_rd32(ts, 0x10007004, &v1);
	dev_info(dev, "HX83102E fw=0x%04x cid=0x%04x panel=0x%02x state=0x%02x\n",
		 (v1 >> 8) & 0xffff, (v0 >> 16) & 0xffff, v1 & 0xff, st & 0xff);
	if ((st & 0xff) != HX_STATE_FW_RUNNING)
		dev_warn(dev, "state is %02x, not running?\n", st & 0xff);
	return 0;
}

static void hx_report(struct hx_ts *ts, const u8 *d)
{
	struct input_dev *input = ts->input;
	u32 sum = 0, i;
	bool any = false;
	u8 cntb, npoints, raw;

	for (i = 0; i < HX_REPORT_LEN; i++) {
		sum += d[i];
		if (d[i])
			any = true;
	}
	if (!any)
		return;
	if (sum & 0xff)		/* bad checksum or exception packet */
		return;

	cntb = d[52];
	if (cntb == 0xff) {
		npoints = 0;
	} else {
		raw = cntb >> 4;
		if (raw != 0x0f && raw != 0x00)
			return;	/* diagnostic data */
		npoints = cntb & 0x0f;
	}
	if (npoints > HX_MAX_FINGERS)
		npoints = HX_MAX_FINGERS;

	for (i = 0; i < npoints; i++) {
		u32 x = (d[i * 4] << 8) | d[i * 4 + 1];
		u32 y = (d[i * 4 + 2] << 8) | d[i * 4 + 3];

		if (x >= HX_X_RES || y >= HX_Y_RES)
			continue;
		input_mt_slot(input, i);
		input_mt_report_slot_state(input, MT_TOOL_FINGER, true);
		input_report_abs(input, ABS_MT_POSITION_X, x);
		input_report_abs(input, ABS_MT_POSITION_Y, y);
		input_report_abs(input, ABS_MT_TOUCH_MAJOR, d[40 + i]);
	}
	input_mt_sync_frame(input);
	input_sync(input);
}

static irqreturn_t hx_irq_thread(int irq, void *dev_id)
{
	struct hx_ts *ts = dev_id;
	u8 data[HX_REPORT_LEN];

	mutex_lock(&ts->lock);
	if (ts->running) {
		if (!hx_bus_read(ts, HX_REG_EVENT, data, sizeof(data)))
			hx_report(ts, data);
	}
	mutex_unlock(&ts->lock);
	return IRQ_HANDLED;
}

static bool hx_check_alive(struct hx_ts *ts)
{
	u8 st[4];
	int ret;

	ret = hx_ahb_read(ts, HX_ADDR_CS_STATE, st, 4);
	if (ret)
		return false;
	return (st[0] & 0xff) == HX_STATE_FW_RUNNING;
}

static void hx_poll_work(struct work_struct *work)
{
	struct hx_ts *ts = container_of(work, struct hx_ts, poll_work.work);
	u8 data[HX_REPORT_LEN];
	bool dead = false;

	mutex_lock(&ts->lock);
	if (ts->running) {
		if (!hx_bus_read(ts, HX_REG_EVENT, data, sizeof(data)))
			hx_report(ts, data);
		/* ESD / FW stall watchdog: every ~1s check FW state == 0x05 */
		if (++ts->poll_cnt >= 100) {
			ts->poll_cnt = 0;
			if (!hx_check_alive(ts)) {
				dev_warn(&ts->spi->dev,
					 "state check failed, recovering\n");
				ts->running = false;
				dead = true;
			}
		}
	}
	mutex_unlock(&ts->lock);
	if (dead) {
		if (ts->irq > 0)
			disable_irq(ts->irq);
		ts->fw_tries = 0;
		schedule_delayed_work(&ts->init_work,
				      msecs_to_jiffies(20));
	}
	schedule_delayed_work(&ts->poll_work, msecs_to_jiffies(10));
}

static void hx_init_work(struct work_struct *work)
{
	struct hx_ts *ts = container_of(work, struct hx_ts, init_work.work);
	struct device *dev = &ts->spi->dev;
	int ret;

	mutex_lock(&ts->lock);
	if (ts->running) {
		mutex_unlock(&ts->lock);
		return;
	}
	if (!ts->fw) {
		ret = request_firmware(&ts->fw, "Himax_firmware.bin", dev);
		if (ret) {
			ts->fw = NULL;
			if (++ts->fw_tries < 30) {
				mutex_unlock(&ts->lock);
				schedule_delayed_work(&ts->init_work,
						      msecs_to_jiffies(300));
				return;
			}
			dev_err(dev, "firmware request failed: %d\n", ret);
			mutex_unlock(&ts->lock);
			return;
		}
		ret = hx_fw_parse(ts);
		if (ret) {
			dev_err(dev, "firmware parse failed: %d\n", ret);
			release_firmware(ts->fw);
			ts->fw = NULL;
			mutex_unlock(&ts->lock);
			return;
		}
		dev_info(dev, "firmware: main %u@%#x, cfg %u@%#x crc %08x\n",
			 ts->main_len, ts->main_off, ts->cfg_len, ts->cfg_base,
			 ts->cfg_crc);
	}

	ret = hx_download_fw(ts);
	if (ret) {
		if (++ts->fw_tries < 10) {
			mutex_unlock(&ts->lock);
			schedule_delayed_work(&ts->init_work,
					      msecs_to_jiffies(200));
			return;
		}
		dev_err(dev, "firmware download failed: %d\n", ret);
		mutex_unlock(&ts->lock);
		return;
	}
	ts->running = true;
	mutex_unlock(&ts->lock);
	if (ts->irq > 0)
		enable_irq(ts->irq);
	schedule_delayed_work(&ts->poll_work, msecs_to_jiffies(10));
}

static int hx_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct hx_ts *ts;
	struct input_dev *input;
	int ret;

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	ts->spi = spi;
	mutex_init(&ts->lock);
	INIT_DELAYED_WORK(&ts->init_work, hx_init_work);
	INIT_DELAYED_WORK(&ts->poll_work, hx_poll_work);
	ts->iobuf = devm_kmalloc(dev, HX_IOBUF_SIZE, GFP_KERNEL);
	if (!ts->iobuf)
		return -ENOMEM;

	ts->reset = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ts->reset))
		return dev_err_probe(dev, PTR_ERR(ts->reset),
				     "failed to get reset gpio\n");

	spi->mode = SPI_MODE_3;
	spi->bits_per_word = 8;
	ret = spi_setup(spi);
	if (ret)
		return dev_err_probe(dev, ret, "spi setup failed\n");

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	ts->input = input;
	input->name = "Himax HX83102E Touchscreen";
	input->id.bustype = BUS_SPI;
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, HX_X_RES - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, HX_Y_RES - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	ret = input_mt_init_slots(input, HX_MAX_FINGERS,
				  INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return dev_err_probe(dev, ret, "mt init failed\n");
	ret = input_register_device(input);
	if (ret)
		return dev_err_probe(dev, ret, "input register failed\n");

	if (spi->irq > 0) {
		ret = devm_request_threaded_irq(dev, spi->irq, NULL,
						hx_irq_thread,
						IRQF_TRIGGER_FALLING | IRQF_ONESHOT |
						IRQF_NO_AUTOEN,
						"himax-hx83102e", ts);
		if (ret) {
			dev_warn(dev, "irq request failed: %d, poll only\n", ret);
		} else {
			ts->irq = spi->irq;
			dev_info(dev, "irq %d registered (falling edge)\n", spi->irq);
		}
	} else {
		dev_info(dev, "no irq, poll only\n");
	}

	spi_set_drvdata(spi, ts);
	schedule_delayed_work(&ts->init_work, msecs_to_jiffies(500));
	return 0;
}

static void hx_remove(struct spi_device *spi)
{
	struct hx_ts *ts = spi_get_drvdata(spi);

	cancel_delayed_work_sync(&ts->init_work);
	cancel_delayed_work_sync(&ts->poll_work);
	if (ts->cfg)
		kfree(ts->cfg);
	if (ts->fw)
		release_firmware(ts->fw);
}

static int hx_suspend(struct device *dev)
{
	struct hx_ts *ts = spi_get_drvdata(to_spi_device(dev));

	cancel_delayed_work_sync(&ts->init_work);
	if (ts->irq > 0)
		disable_irq(ts->irq);
	cancel_delayed_work_sync(&ts->poll_work);
	mutex_lock(&ts->lock);
	ts->running = false;
	ts->poll_cnt = 0;
	mutex_unlock(&ts->lock);
	return 0;
}

static int hx_resume(struct device *dev)
{
	struct hx_ts *ts = spi_get_drvdata(to_spi_device(dev));

	/*
	 * Zero-flash TDDI: replay the full FW download (pin reset + main/cfg/overlay).
	 * Delay it until the DRM/panel resume has run: the panel prepare pulses the
	 * shared enable/reset GPIO and re-inits the TDDI over DSI, so uploading the
	 * touch FW earlier leaves the chip in an abnormal state (IRQ storm, no
	 * events). 1200ms after the SPI resume callback is safely after that.
	 */
	ts->fw_tries = 0;
	schedule_delayed_work(&ts->poll_work, msecs_to_jiffies(10));
	schedule_delayed_work(&ts->init_work, msecs_to_jiffies(1200));
	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(hx_pm_ops, hx_suspend, hx_resume);

static const struct of_device_id hx_of_match[] = {
	{ .compatible = "himax,hx83102e-spi" },
	{ }
};
MODULE_DEVICE_TABLE(of, hx_of_match);

static const struct spi_device_id hx_spi_ids[] = {
	{ "hx83102e-spi" },
	{ }
};
MODULE_DEVICE_TABLE(spi, hx_spi_ids);

static struct spi_driver hx_driver = {
	.driver = {
		.name = "himax-hx83102e",
		.of_match_table = hx_of_match,
		.pm = pm_sleep_ptr(&hx_pm_ops),
	},
	.id_table = hx_spi_ids,
	.probe = hx_probe,
	.remove = hx_remove,
};
module_spi_driver(hx_driver);

MODULE_DESCRIPTION("Himax HX83102E SPI touchscreen (zero-flash)");
MODULE_LICENSE("GPL");
