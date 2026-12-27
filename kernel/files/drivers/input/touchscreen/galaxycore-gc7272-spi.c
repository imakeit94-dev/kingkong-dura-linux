// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore GC7272 SPI touchscreen driver (host-download PRAM firmware)
 *
 * Protocol derived from hardware behavior of the GC7272 SPI controller on
 * CUBOT KINGKONG Dura (UMS9230S).
 */

#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/sysfs.h>
#include <linux/workqueue.h>

#define GC7272_MAX_TOUCHES		10
#define GC7272_PACKET_LEN		65
#define GC7272_FW_SIZE			65536
#define GC7272_FW_CHUNK_SIZE		1024
#define GC7272_FW_RETRY_MAX		30
#define GC7272_FW_RETRY_DELAY_MS	2000
#define GC7272_DEFAULT_MAX_SPEED_HZ	6000000
#define GC7272_DEFAULT_FW_NAME		"gcore_tp_fw.bin"
#define GC7272_DEFAULT_MAX_X		720
#define GC7272_DEFAULT_MAX_Y		1640

enum gc7272_hd_state {
	GC7272_HD_IDLE = 0,
	GC7272_HD_WAIT_REQ,
	GC7272_HD_WAIT_ACK,
	GC7272_HD_DONE,
};

static const u8 gc7272_idm_key[65] = {
	0x4c, 0x70, 0xb8, 0x5c, 0x2e, 0x17, 0x0b, 0x05,
	0x02, 0x81, 0xc0, 0x60, 0x30, 0x98, 0x4c, 0x26,
	0x13, 0x09, 0x84, 0x42, 0xa1, 0xd0, 0xe8, 0x74,
	0x3a, 0x9d, 0x4e, 0xa7, 0x53, 0x29, 0x14, 0x0a,
	0x05, 0x02, 0x81, 0x40, 0xa0, 0xd0, 0xe8, 0xf4,
	0xfa, 0x7d, 0x3e, 0x9f, 0x4f, 0xa7, 0x53, 0x29,
	0x14, 0x0a, 0x05, 0x82, 0xc1, 0xe0, 0xf0, 0xf8,
	0xfc, 0xfe, 0xff, 0x7f, 0x3f, 0x9f, 0xcf, 0xe7,
	0x73,
};

static const u8 gc7272_idm_enter_cmd[3] = { 0x4c, 0x0f, 0xf0 };
static const u8 gc7272_idm_exit_cmd[3]  = { 0x4c, 0x0a, 0xf5 };
static const u8 gc7272_run_pram_cmd[9]  = {
	0x95, 0x27, 0x05, 0xfa, 0x40, 0x00, 0x00, 0x50, 0x81,
};
static const u8 gc7272_run_pram2_cmd[8] = {
	0x4c, 0x05, 0xfa, 0x40, 0x00, 0x00, 0x50, 0x81,
};

struct gc7272_data {
	struct spi_device *spi;
	struct input_dev *input;
	struct touchscreen_properties prop;
	struct gpio_desc *reset_gpio;
	struct mutex spi_lock;
	struct delayed_work fw_work;
	struct work_struct reload_work;
	struct completion hd_done;

	const char *fw_name;
	u8 *fw_buf;
	size_t fw_size;
	bool fw_loaded;
	int fw_retries;
	enum gc7272_hd_state hd_state;
	int irq_log_count;

	u8 *tx_buf;
	u8 *rx_buf;
	size_t xfer_buf_size;

	unsigned long prev_touch;
};

static int gc7272_ensure_buf(struct gc7272_data *ts, size_t len)
{
	return len <= ts->xfer_buf_size ? 0 : -EMSGSIZE;
}

static int gc7272_spi_write(struct gc7272_data *ts, const u8 *buf, size_t len)
{
	struct spi_transfer xfer = {};
	struct spi_message msg;
	int ret;

	ret = gc7272_ensure_buf(ts, len);
	if (ret)
		return ret;

	memcpy(ts->tx_buf, buf, len);
	xfer.tx_buf = ts->tx_buf;
	xfer.rx_buf = ts->rx_buf;
	xfer.len = len;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);

	return spi_sync(ts->spi, &msg);
}

static int gc7272_spi_read(struct gc7272_data *ts, u8 *buf, size_t len)
{
	struct spi_transfer xfer = {};
	struct spi_message msg;
	int ret;

	ret = gc7272_ensure_buf(ts, len);
	if (ret)
		return ret;

	memset(ts->tx_buf, 0xff, len);
	xfer.tx_buf = ts->tx_buf;
	xfer.rx_buf = ts->rx_buf;
	xfer.len = len;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);

	ret = spi_sync(ts->spi, &msg);
	if (ret)
		return ret;

	memcpy(buf, ts->rx_buf, len);
	return 0;
}

static int gc7272_spi_write_then_read(struct gc7272_data *ts,
				      const u8 *tx, size_t tx_len,
				      u8 *rx, size_t rx_len)
{
	struct spi_transfer xfer = {};
	struct spi_message msg;
	size_t total = tx_len + rx_len + 2;
	int ret;

	ret = gc7272_ensure_buf(ts, total);
	if (ret)
		return ret;

	memset(ts->tx_buf, 0x00, total);
	memcpy(ts->tx_buf, tx, tx_len);
	xfer.tx_buf = ts->tx_buf;
	xfer.rx_buf = ts->rx_buf;
	xfer.len = total;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);

	ret = spi_sync(ts->spi, &msg);
	if (ret)
		return ret;

	memcpy(rx, ts->rx_buf + tx_len + 2, rx_len);
	return 0;
}

static void gc7272_hw_reset(struct gc7272_data *ts)
{
	if (!ts->reset_gpio)
		return;

	/* DT reset-gpios is GPIO_ACTIVE_LOW: 1 drives pin LOW (reset asserted). */
	gpiod_set_value_cansleep(ts->reset_gpio, 1);
	usleep_range(1000, 1100);
	gpiod_set_value_cansleep(ts->reset_gpio, 0);
	usleep_range(1000, 1100);
}

static int gc7272_enter_idm(struct gc7272_data *ts)
{
	int ret;

	ret = gc7272_spi_write(ts, gc7272_idm_key, sizeof(gc7272_idm_key));
	if (ret)
		return ret;

	usleep_range(1000, 1100);

	return gc7272_spi_write(ts, gc7272_idm_enter_cmd,
				sizeof(gc7272_idm_enter_cmd));
}

static int gc7272_exit_idm(struct gc7272_data *ts)
{
	return gc7272_spi_write(ts, gc7272_idm_exit_cmd,
				sizeof(gc7272_idm_exit_cmd));
}

static int gc7272_idm_read_id(struct gc7272_data *ts, u16 *chip_id)
{
	static const u8 read_osc_cmd[7] = {
		0x4c, 0x04, 0xfb, 0xc0, 0x00, 0x00, 0x94
	};
	static const u8 unlock_cmd[10] = {
		0x4c, 0x05, 0xfa, 0xd0, 0x00, 0xff, 0x00, 0x55, 0xaa, 0x66
	};
	static const u8 lock_cmd[8] = {
		0x4c, 0x05, 0xfa, 0xd0, 0x00, 0xff, 0x00, 0x10
	};
	static const u8 read_id_cmd[7] = {
		0x4c, 0x04, 0xfb, 0xd0, 0x00, 0x04, 0x00
	};
	u8 write_osc_cmd[8] = {
		0x4c, 0x05, 0xfa, 0xc0, 0x00, 0x00, 0x96, 0x00
	};
	u8 osc[4] = {};
	u8 id[2] = {};
	int ret;

	ret = gc7272_enter_idm(ts);
	if (ret)
		return ret;
	usleep_range(1000, 1100);

	ret = gc7272_spi_write_then_read(ts, read_osc_cmd, sizeof(read_osc_cmd),
					 osc, sizeof(osc));
	if (ret)
		goto out_exit;
	usleep_range(1000, 1100);

	write_osc_cmd[7] = osc[2] & 0x7f;
	ret = gc7272_spi_write(ts, write_osc_cmd, sizeof(write_osc_cmd));
	if (ret)
		goto out_exit;
	usleep_range(1000, 1100);

	ret = gc7272_spi_write(ts, unlock_cmd, sizeof(unlock_cmd));
	if (ret)
		goto out_exit;
	usleep_range(1000, 1100);

	ret = gc7272_spi_write(ts, lock_cmd, sizeof(lock_cmd));
	if (ret)
		goto out_exit;
	usleep_range(1000, 1100);

	ret = gc7272_spi_write_then_read(ts, read_id_cmd, sizeof(read_id_cmd),
					 id, sizeof(id));
	if (ret)
		goto out_exit;
	usleep_range(1000, 1100);

	*chip_id = ((u16)id[0] << 8) | id[1];

	gc7272_spi_write(ts, lock_cmd, sizeof(lock_cmd));
	usleep_range(1000, 1100);

out_exit:
	gc7272_exit_idm(ts);
	return ret;
}

static int gc7272_burn_fw_idm1(struct gc7272_data *ts, const u8 *fw, size_t size)
{
	u8 *chunk;
	size_t off;
	int ret;

	chunk = kmalloc(8 + GC7272_FW_CHUNK_SIZE, GFP_KERNEL);
	if (!chunk)
		return -ENOMEM;

	ret = gc7272_enter_idm(ts);
	if (ret)
		goto out_free;
	usleep_range(1000, 1100);

	for (off = 0; off < size; off += GC7272_FW_CHUNK_SIZE) {
		chunk[0] = 0x95;
		chunk[1] = 0x27;
		chunk[2] = 0x05;
		chunk[3] = 0xfa;
		chunk[4] = 0x80;
		chunk[5] = 0x01;
		chunk[6] = (off >> 8) & 0xff;
		chunk[7] = off & 0xff;
		memcpy(chunk + 8, fw + off, GC7272_FW_CHUNK_SIZE);

		ret = gc7272_spi_write(ts, chunk, 8 + GC7272_FW_CHUNK_SIZE);
		if (ret)
			goto out_exit;
	}

	ret = gc7272_spi_write(ts, gc7272_run_pram_cmd,
			       sizeof(gc7272_run_pram_cmd));
out_exit:
	gc7272_exit_idm(ts);
	msleep(50);
out_free:
	kfree(chunk);
	return ret;
}

static int gc7272_burn_fw_idm2(struct gc7272_data *ts, const u8 *fw, size_t size)
{
	u8 *chunk;
	size_t off;
	int ret;

	chunk = kmalloc(7 + GC7272_FW_CHUNK_SIZE, GFP_KERNEL);
	if (!chunk)
		return -ENOMEM;

	ret = gc7272_enter_idm(ts);
	if (ret)
		goto out_free;
	usleep_range(1000, 1100);

	for (off = 0; off < size; off += GC7272_FW_CHUNK_SIZE) {
		u32 addr = 0x80020000U + off;

		chunk[0] = 0x4c;
		chunk[1] = 0x05;
		chunk[2] = 0xfa;
		chunk[3] = (addr >> 24) & 0xff;
		chunk[4] = (addr >> 16) & 0xff;
		chunk[5] = (addr >> 8) & 0xff;
		chunk[6] = addr & 0xff;
		memcpy(chunk + 7, fw + off, GC7272_FW_CHUNK_SIZE);

		ret = gc7272_spi_write(ts, chunk, 7 + GC7272_FW_CHUNK_SIZE);
		if (ret)
			goto out_exit;
	}

	ret = gc7272_spi_write(ts, gc7272_run_pram2_cmd,
			       sizeof(gc7272_run_pram2_cmd));
	usleep_range(1000, 1100);
out_exit:
	gc7272_exit_idm(ts);
	msleep(50);
out_free:
	kfree(chunk);
	return ret;
}

static int gc7272_run_trigger_hd(struct gc7272_data *ts)
{
	unsigned long rem;

	mutex_lock(&ts->spi_lock);
	ts->fw_loaded = false;
	ts->irq_log_count = 0;
	reinit_completion(&ts->hd_done);
	ts->hd_state = GC7272_HD_WAIT_REQ;
	gc7272_hw_reset(ts);
	mutex_unlock(&ts->spi_lock);

	rem = wait_for_completion_timeout(&ts->hd_done, msecs_to_jiffies(1000));
	if (!rem) {
		dev_warn(&ts->spi->dev,
			 "trigger hostdownload timed out (state=%d)\n",
			 ts->hd_state);
		return -ETIMEDOUT;
	}

	dev_info(&ts->spi->dev, "trigger hostdownload completed (state=%d)\n",
		 ts->hd_state);
	return 0;
}

static ssize_t fw_mode_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct gc7272_data *ts = dev_get_drvdata(dev);
	u16 id = 0;
	int ret = 0;

	if (!ts->fw_buf && !sysfs_streq(buf, "read_id"))
		return -ENODEV;

	if (sysfs_streq(buf, "trigger")) {
		ret = gc7272_run_trigger_hd(ts);
	} else if (sysfs_streq(buf, "idm1")) {
		mutex_lock(&ts->spi_lock);
		ts->hd_state = GC7272_HD_DONE;
		ts->irq_log_count = 0;
		gc7272_hw_reset(ts);
		ret = gc7272_burn_fw_idm1(ts, ts->fw_buf, ts->fw_size);
		ts->fw_loaded = (ret == 0);
		mutex_unlock(&ts->spi_lock);
		dev_info(dev, "idm1 upload ret=%d\n", ret);
	} else if (sysfs_streq(buf, "idm2")) {
		mutex_lock(&ts->spi_lock);
		ts->hd_state = GC7272_HD_DONE;
		ts->irq_log_count = 0;
		gc7272_hw_reset(ts);
		ret = gc7272_burn_fw_idm2(ts, ts->fw_buf, ts->fw_size);
		ts->fw_loaded = (ret == 0);
		mutex_unlock(&ts->spi_lock);
		dev_info(dev, "idm2 upload ret=%d\n", ret);
	} else if (sysfs_streq(buf, "read_id")) {
		mutex_lock(&ts->spi_lock);
		gc7272_hw_reset(ts);
		ret = gc7272_idm_read_id(ts, &id);
		mutex_unlock(&ts->spi_lock);
		dev_info(dev, "read_id=0x%04x ret=%d\n", id, ret);
	} else if (sysfs_streq(buf, "dump")) {
		u8 pkt[GC7272_PACKET_LEN] = {};

		mutex_lock(&ts->spi_lock);
		ret = gc7272_spi_read(ts, pkt, sizeof(pkt));
		mutex_unlock(&ts->spi_lock);
		dev_info(dev, "manual read ret=%d: %16ph\n", ret, pkt);
	} else {
		return -EINVAL;
	}

	return ret ? ret : count;
}
static DEVICE_ATTR_WO(fw_mode);

static struct attribute *gc7272_attrs[] = {
	&dev_attr_fw_mode.attr,
	NULL,
};
ATTRIBUTE_GROUPS(gc7272);

static void gc7272_reload_work(struct work_struct *work)
{
	struct gc7272_data *ts = container_of(work, struct gc7272_data,
					      reload_work);
	int ret;

	mutex_lock(&ts->spi_lock);
	if (ts->fw_buf && ts->fw_size == GC7272_FW_SIZE) {
		ret = gc7272_spi_write(ts, ts->fw_buf, ts->fw_size);
		if (ret)
			dev_warn(&ts->spi->dev,
				 "hostdownload fw reload failed: %d\n", ret);
		else
			dev_info(&ts->spi->dev, "hostdownload fw reloaded\n");
	}
	mutex_unlock(&ts->spi_lock);
}

static void gc7272_fw_work(struct work_struct *work)
{
	struct gc7272_data *ts = container_of(to_delayed_work(work),
					      struct gc7272_data, fw_work);
	const struct firmware *fw = NULL;
	int ret;

	ret = request_firmware(&fw, ts->fw_name, &ts->spi->dev);
	if (ret) {
		if (++ts->fw_retries <= GC7272_FW_RETRY_MAX) {
			schedule_delayed_work(&ts->fw_work,
					      msecs_to_jiffies(GC7272_FW_RETRY_DELAY_MS));
		} else {
			dev_err(&ts->spi->dev,
				"failed to load firmware %s after %d retries (%d)\n",
				ts->fw_name, ts->fw_retries - 1, ret);
		}
		return;
	}

	if (fw->size != GC7272_FW_SIZE) {
		dev_err(&ts->spi->dev, "unexpected firmware size %zu (expected %d)\n",
			fw->size, GC7272_FW_SIZE);
		release_firmware(fw);
		return;
	}

	mutex_lock(&ts->spi_lock);
	if (!ts->fw_buf)
		ts->fw_buf = devm_kmemdup(&ts->spi->dev, fw->data, fw->size, GFP_KERNEL);
	if (!ts->fw_buf) {
		mutex_unlock(&ts->spi_lock);
		release_firmware(fw);
		return;
	}
	ts->fw_size = fw->size;
	release_firmware(fw);
	mutex_unlock(&ts->spi_lock);

	/* Primary path matches stock driver default (hostdownload_idm = 0). */
	ret = gc7272_run_trigger_hd(ts);
	if (ret) {
		dev_info(&ts->spi->dev, "falling back to IDM2 (0x80020000)\n");
		mutex_lock(&ts->spi_lock);
		ts->hd_state = GC7272_HD_DONE;
		gc7272_hw_reset(ts);
		ret = gc7272_burn_fw_idm2(ts, ts->fw_buf, ts->fw_size);
		ts->fw_loaded = (ret == 0);
		mutex_unlock(&ts->spi_lock);
		dev_info(&ts->spi->dev, "GC7272 IDM2 fallback ret=%d\n", ret);
	}
}

static irqreturn_t gc7272_irq_handler(int irq, void *dev_id)
{
	struct gc7272_data *ts = dev_id;
	u8 buf[GC7272_PACKET_LEN];
	unsigned long cur_touch = 0;
	u8 sum = 0;
	int i, ret;

	mutex_lock(&ts->spi_lock);
	if (ts->hd_state == GC7272_HD_WAIT_REQ ||
	    ts->hd_state == GC7272_HD_WAIT_ACK) {
		u8 st = 0;

		ret = gc7272_spi_read(ts, &st, 1);
		dev_info(&ts->spi->dev, "hd irq byte=0x%02x (state=%d ret=%d)\n",
			 st, ts->hd_state, ret);
		if (!ret) {
			if (st == 0xb1) {
				ret = gc7272_spi_write(ts, ts->fw_buf,
						       ts->fw_size);
				dev_info(&ts->spi->dev,
					 "hd 0xb1 fw write ret=%d\n", ret);
				if (!ret)
					ts->hd_state = GC7272_HD_WAIT_ACK;
			} else if (st == 0xb2 || st == 0xb3 ||
				   ts->hd_state == GC7272_HD_WAIT_ACK) {
				ts->hd_state = GC7272_HD_DONE;
				ts->fw_loaded = true;
				complete(&ts->hd_done);
			}
		}
		mutex_unlock(&ts->spi_lock);
		return IRQ_HANDLED;
	}

	if (!ts->fw_loaded) {
		mutex_unlock(&ts->spi_lock);
		return IRQ_HANDLED;
	}
	ret = gc7272_spi_read(ts, buf, sizeof(buf));
	mutex_unlock(&ts->spi_lock);

	if (ret) {
		dev_err_ratelimited(&ts->spi->dev, "spi read failed: %d\n", ret);
		return IRQ_HANDLED;
	}

	if (ts->irq_log_count < 10) {
		ts->irq_log_count++;
		dev_info(&ts->spi->dev, "irq[%d]: %16ph\n",
			 ts->irq_log_count, buf);
	}

	/* 0xb1 followed by 63 zero bytes requests a hostdownload FW reload */
	if (buf[0] == 0xb1) {
		u8 zsum = 0;

		for (i = 1; i < 64; i++)
			zsum |= buf[i];
		if (!zsum) {
			schedule_work(&ts->reload_work);
			return IRQ_HANDLED;
		}
	}

	/* Vendor status / 1 Hz ESD heartbeat frames (no touch payload) */
	if (buf[0] == 0xff && buf[1] == 0xff && buf[6] == 0xff && buf[7] == 0xff) {
		if ((buf[2] == 0x72 && buf[3] == 0x02 && buf[4] == 0x00 && buf[5] == 0x01) ||
		    (buf[2] == 0xcb && buf[3] == 0x00 && buf[4] == 0x00 && buf[5] == 0xcb) ||
		    (buf[2] == 0x00 && buf[3] == 0xcb && buf[4] == 0xcb && buf[5] == 0x00))
			return IRQ_HANDLED;
	}

	for (i = 0; i < 64; i++)
		sum += buf[i];

	if ((u8)(-sum) != buf[64]) {
		dev_info_ratelimited(&ts->spi->dev,
				     "bad checksum: got 0x%02x expected 0x%02x (hdr %8ph)\n",
				     buf[64], (u8)(-sum), buf);
		return IRQ_HANDLED;
	}

	for (i = 0; i < GC7272_MAX_TOUCHES; i++) {
		const u8 *p = buf + i * 6;
		u8 id_raw = p[0];
		int slot, x, y;

		if (!id_raw || id_raw == 0xff || id_raw > 0x57)
			continue;

		slot = (id_raw >> 3) - 1;
		if (slot < 0 || slot >= GC7272_MAX_TOUCHES)
			continue;

		x = ((u16)p[1] << 4) | (p[3] >> 4);
		y = ((u16)p[2] << 4) | (p[3] & 0x0f);

		set_bit(slot, &cur_touch);

		input_mt_slot(ts->input, slot);
		input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, true);
		touchscreen_report_pos(ts->input, &ts->prop, x, y, true);
	}

	for (i = 0; i < GC7272_MAX_TOUCHES; i++) {
		if (test_bit(i, &ts->prev_touch) && !test_bit(i, &cur_touch)) {
			input_mt_slot(ts->input, i);
			input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
		}
	}

	ts->prev_touch = cur_touch;
	input_mt_sync_frame(ts->input);
	input_sync(ts->input);

	return IRQ_HANDLED;
}

static int gc7272_probe(struct spi_device *spi)
{
	struct gc7272_data *ts;
	u16 chip_id = 0;
	unsigned long irq_flags;
	int i, ret;

	ts = devm_kzalloc(&spi->dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;

	ts->spi = spi;
	ts->xfer_buf_size = GC7272_FW_SIZE;
	ts->tx_buf = devm_kzalloc(&spi->dev, ts->xfer_buf_size, GFP_KERNEL);
	ts->rx_buf = devm_kzalloc(&spi->dev, ts->xfer_buf_size, GFP_KERNEL);
	if (!ts->tx_buf || !ts->rx_buf)
		return -ENOMEM;

	mutex_init(&ts->spi_lock);
	init_completion(&ts->hd_done);
	INIT_DELAYED_WORK(&ts->fw_work, gc7272_fw_work);
	INIT_WORK(&ts->reload_work, gc7272_reload_work);
	spi_set_drvdata(spi, ts);

	spi->mode = SPI_MODE_3;
	spi->bits_per_word = 8;
	if (!spi->max_speed_hz || spi->max_speed_hz > GC7272_DEFAULT_MAX_SPEED_HZ)
		spi->max_speed_hz = GC7272_DEFAULT_MAX_SPEED_HZ;

	ret = spi_setup(spi);
	if (ret)
		return dev_err_probe(&spi->dev, ret, "spi_setup failed\n");

	if (device_property_read_string(&spi->dev, "firmware-name", &ts->fw_name))
		ts->fw_name = GC7272_DEFAULT_FW_NAME;

	ts->reset_gpio = devm_gpiod_get_optional(&spi->dev, "reset",
						 GPIOD_OUT_LOW);
	if (IS_ERR(ts->reset_gpio))
		return dev_err_probe(&spi->dev, PTR_ERR(ts->reset_gpio),
				     "failed to get reset gpio\n");

	gc7272_hw_reset(ts);

	mutex_lock(&ts->spi_lock);
	for (i = 0; i < 3; i++) {
		ret = gc7272_idm_read_id(ts, &chip_id);
		if (!ret && chip_id != 0x0000 && chip_id != 0xffff)
			break;
		usleep_range(1000, 1100);
	}
	mutex_unlock(&ts->spi_lock);

	dev_info(&spi->dev, "GC7272 probe ID=0x%04x (ret=%d)\n", chip_id, ret);

	ts->input = devm_input_allocate_device(&spi->dev);
	if (!ts->input)
		return -ENOMEM;

	ts->input->name = "GalaxyCore GC7272 Touchscreen";
	ts->input->id.bustype = BUS_SPI;
	ts->input->dev.parent = &spi->dev;

	input_set_abs_params(ts->input, ABS_MT_POSITION_X, 0,
			     GC7272_DEFAULT_MAX_X - 1, 0, 0);
	input_set_abs_params(ts->input, ABS_MT_POSITION_Y, 0,
			     GC7272_DEFAULT_MAX_Y - 1, 0, 0);

	touchscreen_parse_properties(ts->input, true, &ts->prop);

	ret = input_mt_init_slots(ts->input, GC7272_MAX_TOUCHES,
				  INPUT_MT_DIRECT);
	if (ret)
		return ret;

	ret = input_register_device(ts->input);
	if (ret)
		return ret;

	irq_flags = irq_get_trigger_type(spi->irq);
	if (!irq_flags)
		irq_flags = IRQF_TRIGGER_RISING;

	ret = devm_request_threaded_irq(&spi->dev, spi->irq, NULL,
					gc7272_irq_handler,
					irq_flags | IRQF_ONESHOT,
					dev_name(&spi->dev), ts);
	if (ret)
		return dev_err_probe(&spi->dev, ret, "failed to request irq\n");

	schedule_delayed_work(&ts->fw_work, msecs_to_jiffies(100));

	return 0;
}

static void gc7272_remove(struct spi_device *spi)
{
	struct gc7272_data *ts = spi_get_drvdata(spi);

	cancel_delayed_work_sync(&ts->fw_work);
	cancel_work_sync(&ts->reload_work);
}

static const struct of_device_id gc7272_of_match[] = {
	{ .compatible = "galaxycore,gc7272-spi" },
	{ }
};
MODULE_DEVICE_TABLE(of, gc7272_of_match);

static const struct spi_device_id gc7272_spi_id[] = {
	{ "gc7272", 0 },
	{ "gc7272-spi", 0 },
	{ }
};
MODULE_DEVICE_TABLE(spi, gc7272_spi_id);

static struct spi_driver gc7272_driver = {
	.driver = {
		.name = "galaxycore-gc7272-spi",
		.of_match_table = gc7272_of_match,
		.dev_groups = gc7272_groups,
	},
	.id_table = gc7272_spi_id,
	.probe = gc7272_probe,
	.remove = gc7272_remove,
};
module_spi_driver(gc7272_driver);

MODULE_AUTHOR("Ivan / KINGKONG Dura mainline bring-up");
MODULE_DESCRIPTION("GalaxyCore GC7272 SPI touchscreen driver");
MODULE_LICENSE("GPL");
