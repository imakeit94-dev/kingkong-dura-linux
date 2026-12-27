// SPDX-License-Identifier: GPL-2.0-only
/*
 * SouthChip SCV89602D I2C switching battery charger driver
 *
 * Register map verified live and against vendor scv89602d_charger.ko on
 * CUBOT KINGKONG Dura (UMS9230S / SC2730, i2c5 @ 0x6b):
 *   0x09 STATUS    BIT(1) = VBUS good / online
 *   0x12 IBUS_ADC  input current reading (non-zero when drawing power)
 *   0x14 VBUS_ADC  input voltage reading
 *   0x1c ICHG_ADC  charge current reading (0 when idle/unplugged)
 *   0x31 VREG      bits[6:0] termination voltage = 3530 mV + val * 10 mV
 *   0x32 ICHG      bits[5:0] charge current = val * 60 mA (max 3780 mA)
 *   0x33 VINDPM    bits[6:0] input voltage limit (0x28 = 4.8V, 0x05 = 4.34V)
 *   0x34 IINLIM    bits[4:0] input current limit = (val + 1) * 100 mA
 *   0x3c CHG_CTRL  BIT(0) = CHG_EN, BIT(7) = HIZ_EN
 *   0x3f CHIP_ID   0xa4
 */

#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/i2c.h>
#include <linux/mfd/sc27xx-pmic.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/spi/spi.h>
#include <linux/workqueue.h>
#include <uapi/linux/usb/charger.h>

#define SCV89602D_REG_STATUS		0x09
#define SCV89602D_REG_ICHG_ADC		0x1c
#define SCV89602D_REG_VREG		0x31
#define SCV89602D_REG_ICHG		0x32
#define SCV89602D_REG_VINDPM		0x33
#define SCV89602D_REG_IINLIM		0x34
#define SCV89602D_REG_CHG_CTRL		0x3c
#define SCV89602D_REG_CHIP_ID		0x3f

#define SCV89602D_STATUS_VBUS_GD	BIT(1)
#define SCV89602D_VREG_MASK		GENMASK(6, 0)
#define SCV89602D_ICHG_MASK		GENMASK(5, 0)
#define SCV89602D_VINDPM_MASK		GENMASK(6, 0)
#define SCV89602D_IINLIM_MASK		GENMASK(4, 0)
#define SCV89602D_CHG_EN_BIT		BIT(0)
#define SCV89602D_HIZ_EN_BIT		BIT(7)

#define SCV89602D_IINLIM_MIN_UA		100000
#define SCV89602D_IINLIM_MAX_UA		2000000
#define SCV89602D_IINLIM_STEP_UA	100000

#define SCV89602D_ICHG_MAX_UA		2000000
#define SCV89602D_ICHG_STEP_UA		60000

#define SCV89602D_SDP_IINLIM_UA		500000
#define SCV89602D_SDP_ICHG_UA		600000
#define SCV89602D_DCP_IINLIM_UA		1500000
#define SCV89602D_DCP_ICHG_UA		1500000

#define SCV89602D_VINDPM_LOW_REG	0x28	/* ~4800 mV */
#define SCV89602D_VINDPM_HIGH_REG	0x05	/* ~4340 mV */

#define SCV89602D_POLL_MS		3000

struct scv89602d_charger {
	struct i2c_client *client;
	struct device *dev;
	struct device *pmic_dev;
	struct power_supply *psy;
	struct delayed_work poll_work;
	struct mutex lock;

	bool online;
	int last_status;
	enum power_supply_usb_type usb_type;
};

static const char * const scv89602d_supplied_to[] = {
	"sc27xx-fgu",
};

static int scv89602d_read_reg(struct scv89602d_charger *chg, u8 reg, u8 *val)
{
	int ret;

	ret = i2c_smbus_read_byte_data(chg->client, reg);
	if (ret < 0)
		return ret;
	*val = ret;
	return 0;
}

static int scv89602d_update_bits(struct scv89602d_charger *chg, u8 reg,
				 u8 mask, u8 val)
{
	u8 cur, nxt;
	int ret;

	ret = scv89602d_read_reg(chg, reg, &cur);
	if (ret)
		return ret;
	nxt = (cur & ~mask) | (val & mask);
	if (nxt == cur)
		return 0;
	return i2c_smbus_write_byte_data(chg->client, reg, nxt);
}

static int scv89602d_set_iinlim(struct scv89602d_charger *chg, int ua)
{
	u8 reg_val, vindpm;
	int clamped, ret;

	clamped = clamp(ua, SCV89602D_IINLIM_MIN_UA, SCV89602D_IINLIM_MAX_UA);
	reg_val = (clamped - SCV89602D_IINLIM_MIN_UA) / SCV89602D_IINLIM_STEP_UA;

	ret = scv89602d_update_bits(chg, SCV89602D_REG_IINLIM,
				    SCV89602D_IINLIM_MASK, reg_val);
	if (ret)
		return ret;

	vindpm = clamped > 600000 ? SCV89602D_VINDPM_HIGH_REG :
				    SCV89602D_VINDPM_LOW_REG;
	return scv89602d_update_bits(chg, SCV89602D_REG_VINDPM,
				     SCV89602D_VINDPM_MASK, vindpm);
}

static int scv89602d_set_ichg(struct scv89602d_charger *chg, int ua)
{
	u8 reg_val;
	int clamped;

	clamped = clamp(ua, 0, SCV89602D_ICHG_MAX_UA);
	reg_val = clamped / SCV89602D_ICHG_STEP_UA;
	if (reg_val > SCV89602D_ICHG_MASK)
		reg_val = SCV89602D_ICHG_MASK;

	return scv89602d_update_bits(chg, SCV89602D_REG_ICHG,
				     SCV89602D_ICHG_MASK, reg_val);
}

static int scv89602d_get_status_unlocked(struct scv89602d_charger *chg,
					 bool *online_out)
{
	u8 st = 0, ctrl = 0, ichg_adc = 0;
	bool online;

	if (scv89602d_read_reg(chg, SCV89602D_REG_STATUS, &st))
		return POWER_SUPPLY_STATUS_UNKNOWN;

	online = !!(st & SCV89602D_STATUS_VBUS_GD);
	if (online_out)
		*online_out = online;

	if (!online)
		return POWER_SUPPLY_STATUS_DISCHARGING;

	if (scv89602d_read_reg(chg, SCV89602D_REG_CHG_CTRL, &ctrl))
		return POWER_SUPPLY_STATUS_UNKNOWN;

	if ((ctrl & SCV89602D_HIZ_EN_BIT) || !(ctrl & SCV89602D_CHG_EN_BIT))
		return POWER_SUPPLY_STATUS_NOT_CHARGING;

	if (!scv89602d_read_reg(chg, SCV89602D_REG_ICHG_ADC, &ichg_adc) &&
	    ichg_adc == 0)
		return POWER_SUPPLY_STATUS_FULL;

	return POWER_SUPPLY_STATUS_CHARGING;
}

static void scv89602d_apply_usb_type(struct scv89602d_charger *chg)
{
	enum usb_charger_type type = UNKNOWN_TYPE;
	enum power_supply_usb_type psy_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
	int iinlim = SCV89602D_SDP_IINLIM_UA;
	int ichg = SCV89602D_SDP_ICHG_UA;

	if (chg->pmic_dev)
		type = sprd_pmic_detect_charger_type(chg->pmic_dev);

	switch (type) {
	case DCP_TYPE:
		psy_type = POWER_SUPPLY_USB_TYPE_DCP;
		iinlim = SCV89602D_DCP_IINLIM_UA;
		ichg = SCV89602D_DCP_ICHG_UA;
		break;
	case CDP_TYPE:
		psy_type = POWER_SUPPLY_USB_TYPE_CDP;
		iinlim = SCV89602D_DCP_IINLIM_UA;
		ichg = SCV89602D_DCP_ICHG_UA;
		break;
	case SDP_TYPE:
		psy_type = POWER_SUPPLY_USB_TYPE_SDP;
		iinlim = SCV89602D_SDP_IINLIM_UA;
		ichg = SCV89602D_SDP_ICHG_UA;
		break;
	default:
		psy_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		break;
	}

	chg->usb_type = psy_type;
	scv89602d_set_iinlim(chg, iinlim);
	scv89602d_set_ichg(chg, ichg);
	dev_info(chg->dev, "usb type=%d -> iinlim=%duA ichg=%duA\n",
		 type, iinlim, ichg);
}

static void scv89602d_poll_work(struct work_struct *work)
{
	struct scv89602d_charger *chg = container_of(to_delayed_work(work),
						     struct scv89602d_charger,
						     poll_work);
	bool online = false, changed = false;
	int status;

	mutex_lock(&chg->lock);
	status = scv89602d_get_status_unlocked(chg, &online);
	if (online != chg->online) {
		chg->online = online;
		changed = true;
		if (online) {
			scv89602d_apply_usb_type(chg);
			status = scv89602d_get_status_unlocked(chg, NULL);
		} else {
			chg->usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
			scv89602d_set_iinlim(chg, SCV89602D_SDP_IINLIM_UA);
			scv89602d_set_ichg(chg, SCV89602D_SDP_ICHG_UA);
			dev_info(chg->dev, "vbus unplugged\n");
		}
	}
	if (status != chg->last_status) {
		chg->last_status = status;
		changed = true;
	}
	mutex_unlock(&chg->lock);

	if (changed && chg->psy)
		power_supply_changed(chg->psy);

	schedule_delayed_work(&chg->poll_work,
			      msecs_to_jiffies(SCV89602D_POLL_MS));
}

static enum power_supply_property scv89602d_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_MODEL_NAME,
};

static int scv89602d_get_property(struct power_supply *psy,
				  enum power_supply_property psp,
				  union power_supply_propval *val)
{
	struct scv89602d_charger *chg = power_supply_get_drvdata(psy);
	u8 reg = 0;
	int ret = 0;

	mutex_lock(&chg->lock);
	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = scv89602d_get_status_unlocked(chg, NULL);
		break;
	case POWER_SUPPLY_PROP_ONLINE:
	case POWER_SUPPLY_PROP_PRESENT:
		ret = scv89602d_read_reg(chg, SCV89602D_REG_STATUS, &reg);
		if (!ret)
			val->intval = !!(reg & SCV89602D_STATUS_VBUS_GD);
		break;
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = chg->usb_type;
		break;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = scv89602d_read_reg(chg, SCV89602D_REG_IINLIM, &reg);
		if (!ret)
			val->intval = ((reg & SCV89602D_IINLIM_MASK) + 1) *
				      SCV89602D_IINLIM_STEP_UA;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		ret = scv89602d_read_reg(chg, SCV89602D_REG_ICHG, &reg);
		if (!ret)
			val->intval = (reg & SCV89602D_ICHG_MASK) *
				      SCV89602D_ICHG_STEP_UA;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
		val->intval = SCV89602D_ICHG_MAX_UA;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE_MAX:
		ret = scv89602d_read_reg(chg, SCV89602D_REG_VREG, &reg);
		if (!ret)
			val->intval = 3530000 +
				      (reg & SCV89602D_VREG_MASK) * 10000;
		break;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = "SouthChip";
		break;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = "SCV89602D";
		break;
	default:
		ret = -EINVAL;
		break;
	}
	mutex_unlock(&chg->lock);
	return ret;
}

static int scv89602d_set_property(struct power_supply *psy,
				  enum power_supply_property psp,
				  const union power_supply_propval *val)
{
	struct scv89602d_charger *chg = power_supply_get_drvdata(psy);
	int ret;

	mutex_lock(&chg->lock);
	switch (psp) {
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = scv89602d_set_iinlim(chg, val->intval);
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		ret = scv89602d_set_ichg(chg, val->intval);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	mutex_unlock(&chg->lock);

	if (!ret)
		power_supply_changed(psy);
	return ret;
}

static int scv89602d_property_is_writeable(struct power_supply *psy,
					   enum power_supply_property psp)
{
	return psp == POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT ||
	       psp == POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT;
}

static const struct power_supply_desc scv89602d_psy_desc = {
	.name = "scv89602d-charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) |
		     BIT(POWER_SUPPLY_USB_TYPE_SDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP) |
		     BIT(POWER_SUPPLY_USB_TYPE_CDP),
	.properties = scv89602d_props,
	.num_properties = ARRAY_SIZE(scv89602d_props),
	.get_property = scv89602d_get_property,
	.set_property = scv89602d_set_property,
	.property_is_writeable = scv89602d_property_is_writeable,
};

static void scv89602d_cleanup(void *data)
{
	struct scv89602d_charger *chg = data;

	cancel_delayed_work_sync(&chg->poll_work);
	if (chg->pmic_dev)
		put_device(chg->pmic_dev);
}

static int scv89602d_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config psy_cfg = {};
	struct scv89602d_charger *chg;
	struct device_node *pmic_np;
	u8 chip_id = 0, st = 0;
	int ret;

	chg = devm_kzalloc(dev, sizeof(*chg), GFP_KERNEL);
	if (!chg)
		return -ENOMEM;

	chg->client = client;
	chg->dev = dev;
	chg->last_status = POWER_SUPPLY_STATUS_UNKNOWN;
	mutex_init(&chg->lock);
	INIT_DELAYED_WORK(&chg->poll_work, scv89602d_poll_work);
	i2c_set_clientdata(client, chg);

	ret = scv89602d_read_reg(chg, SCV89602D_REG_CHIP_ID, &chip_id);
	if (ret) {
		dev_err(dev, "failed to read chip ID: %d\n", ret);
		return ret;
	}
	dev_info(dev, "SCV89602D chip_id=0x%02x\n", chip_id);

	pmic_np = of_parse_phandle(dev->of_node, "sprd,pmic", 0);
	if (pmic_np) {
		chg->pmic_dev = bus_find_device_by_of_node(&spi_bus_type,
							   pmic_np);
		of_node_put(pmic_np);
		if (!chg->pmic_dev)
			return dev_err_probe(dev, -EPROBE_DEFER,
					     "waiting for sc2730 pmic\n");
		if (!dev_get_drvdata(chg->pmic_dev)) {
			put_device(chg->pmic_dev);
			chg->pmic_dev = NULL;
			return dev_err_probe(dev, -EPROBE_DEFER,
					     "waiting for sc2730 pmic driver\n");
		}
	}

	ret = devm_add_action_or_reset(dev, scv89602d_cleanup, chg);
	if (ret)
		return ret;

	if (!scv89602d_read_reg(chg, SCV89602D_REG_STATUS, &st) &&
	    (st & SCV89602D_STATUS_VBUS_GD)) {
		chg->online = true;
		scv89602d_apply_usb_type(chg);
	}
	chg->last_status = scv89602d_get_status_unlocked(chg, NULL);

	psy_cfg.drv_data = chg;
	psy_cfg.fwnode = dev_fwnode(dev);
	psy_cfg.supplied_to = (char **)scv89602d_supplied_to;
	psy_cfg.num_supplicants = ARRAY_SIZE(scv89602d_supplied_to);

	chg->psy = devm_power_supply_register(dev, &scv89602d_psy_desc,
					      &psy_cfg);
	if (IS_ERR(chg->psy))
		return dev_err_probe(dev, PTR_ERR(chg->psy),
				     "failed to register power_supply\n");

	schedule_delayed_work(&chg->poll_work,
			      msecs_to_jiffies(SCV89602D_POLL_MS));
	return 0;
}

static const struct of_device_id scv89602d_of_match[] = {
	{ .compatible = "southchip,scv89602d-charger" },
	{}
};
MODULE_DEVICE_TABLE(of, scv89602d_of_match);

static const struct i2c_device_id scv89602d_i2c_id[] = {
	{ "scv89602d-charger" },
	{}
};
MODULE_DEVICE_TABLE(i2c, scv89602d_i2c_id);

static struct i2c_driver scv89602d_driver = {
	.driver = {
		.name = "scv89602d-charger",
		.of_match_table = scv89602d_of_match,
	},
	.probe = scv89602d_probe,
	.id_table = scv89602d_i2c_id,
};
module_i2c_driver(scv89602d_driver);

MODULE_DESCRIPTION("SouthChip SCV89602D Battery Charger Driver");
MODULE_LICENSE("GPL");
