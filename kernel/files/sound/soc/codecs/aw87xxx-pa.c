// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal ASoC driver for Awinic AW87xxx analog smart PA (tested on AW87565)
 * loading register profiles from aw87xxx_acf.bin via request_firmware().
 */

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/unaligned.h>
#include <sound/control.h>
#include <sound/soc.h>

#define AW87XXX_ACF_NAME	"aw87xxx_acf.bin"
#define AW87XXX_REG_CHIPID	0x00
#define AW87XXX_REG_SYSCTRL	0x01
#define AW87XXX_SOFT_OFF	0x80

#define AW87XXX_ACF_DDT_NUM_OFF	0x38
#define AW87XXX_ACF_DDT_OFF_OFF	0x3c
#define AW87XXX_DDE_SIZE	0x40
#define AW87XXX_DDE_PROF_OFF	0x1a
#define AW87XXX_DDE_SIZE_OFF	0x20
#define AW87XXX_DDE_DATA_OFF	0x24
#define AW87XXX_BIN_HDR_VER	0x01000000
#define AW87XXX_BIN_HDR_LEN	0x3c
#define AW87XXX_BIN_TYPE_REG	0x0000
#define AW87XXX_BIN_TYPE_MULTI	0x2000

#define AW87XXX_PROF_MUSIC_ID	0
#define AW87XXX_PROF_VOICE_ID	10
#define AW87XXX_PROF_OFF_ID	11

enum aw87xxx_profile {
	AW87XXX_PROF_OFF = 0,
	AW87XXX_PROF_MUSIC,
	AW87XXX_PROF_VOICE,
	AW87XXX_PROF_MAX,
};

static const char * const aw87xxx_prof_names[] = {
	[AW87XXX_PROF_OFF] = "Off",
	[AW87XXX_PROF_MUSIC] = "Music",
	[AW87XXX_PROF_VOICE] = "Voice",
};

struct aw87xxx_reg_seq {
	u8 *pairs;
	unsigned int count;
};

struct aw87xxx_pa {
	struct i2c_client *i2c;
	struct device *dev;
	struct gpio_desc *reset_gpio;
	struct mutex lock;
	struct aw87xxx_reg_seq seq[AW87XXX_PROF_MAX];
	bool fw_loaded;
	bool powered;
	int profile;
	u8 chip_id;
	const char *fw_name;
};

static int aw87xxx_extract_reg_seq(struct device *dev, const u8 *blob,
				   size_t len, struct aw87xxx_reg_seq *out)
{
	const u8 *reg_bin = blob;
	size_t reg_len = len;
	u32 hdr_ver, btype, vlen, cnt;

	if (len < AW87XXX_BIN_HDR_LEN + 4)
		return -EINVAL;

	hdr_ver = get_unaligned_le32(blob + 0x04);
	btype = get_unaligned_le32(blob + 0x08);
	vlen = get_unaligned_le32(blob + 0x10);
	if (hdr_ver != AW87XXX_BIN_HDR_VER)
		return -EINVAL;

	if (btype == AW87XXX_BIN_TYPE_MULTI) {
		u32 num, tbl_len, chunk0_sz;
		size_t chunk0_off;

		if (len < AW87XXX_BIN_HDR_LEN + 12)
			return -EINVAL;
		num = get_unaligned_le32(blob + AW87XXX_BIN_HDR_LEN);
		if (num == 0 || num > 16)
			return -EINVAL;
		tbl_len = get_unaligned_le32(blob + AW87XXX_BIN_HDR_LEN + 4);
		chunk0_sz = get_unaligned_le32(blob + AW87XXX_BIN_HDR_LEN + 8);
		chunk0_off = AW87XXX_BIN_HDR_LEN + tbl_len;
		if (chunk0_off > len || chunk0_sz > len - chunk0_off)
			return -EINVAL;
		reg_bin = blob + chunk0_off;
		reg_len = chunk0_sz;
		if (reg_len < AW87XXX_BIN_HDR_LEN + 4)
			return -EINVAL;
		hdr_ver = get_unaligned_le32(reg_bin + 0x04);
		btype = get_unaligned_le32(reg_bin + 0x08);
		vlen = get_unaligned_le32(reg_bin + 0x10);
		if (hdr_ver != AW87XXX_BIN_HDR_VER)
			return -EINVAL;
	}

	if (btype != AW87XXX_BIN_TYPE_REG)
		return -EINVAL;
	if (vlen < 4 || AW87XXX_BIN_HDR_LEN + vlen > reg_len)
		return -EINVAL;

	cnt = get_unaligned_le32(reg_bin + AW87XXX_BIN_HDR_LEN);
	if (cnt == 0 || cnt > 256 ||
	    AW87XXX_BIN_HDR_LEN + 4 + (size_t)cnt * 2 > reg_len)
		return -EINVAL;

	out->pairs = devm_kmemdup(dev, reg_bin + AW87XXX_BIN_HDR_LEN + 4,
				  cnt * 2, GFP_KERNEL);
	if (!out->pairs)
		return -ENOMEM;
	out->count = cnt;
	return 0;
}

static int aw87xxx_load_acf(struct aw87xxx_pa *pa)
{
	const struct firmware *fw;
	u32 ddt_num, ddt_off, i;
	int ret;

	if (pa->fw_loaded)
		return 0;

	ret = request_firmware(&fw, pa->fw_name, pa->dev);
	if (ret) {
		dev_warn(pa->dev, "failed to load %s: %d\n", pa->fw_name, ret);
		return ret;
	}

	if (fw->size < AW87XXX_ACF_DDT_OFF_OFF + 4) {
		ret = -EINVAL;
		goto out_release;
	}

	ddt_num = get_unaligned_le32(fw->data + AW87XXX_ACF_DDT_NUM_OFF);
	ddt_off = get_unaligned_le32(fw->data + AW87XXX_ACF_DDT_OFF_OFF);
	if (ddt_num > 32 || ddt_off > fw->size ||
	    (size_t)ddt_num * AW87XXX_DDE_SIZE > fw->size - ddt_off) {
		ret = -EINVAL;
		goto out_release;
	}

	for (i = 0; i < ddt_num; i++) {
		const u8 *dde = fw->data + ddt_off + i * AW87XXX_DDE_SIZE;
		u16 prof_id = get_unaligned_le16(dde + AW87XXX_DDE_PROF_OFF);
		u32 dsz = get_unaligned_le32(dde + AW87XXX_DDE_SIZE_OFF);
		u32 doff = get_unaligned_le32(dde + AW87XXX_DDE_DATA_OFF);
		int slot = -1;

		if (doff > fw->size || dsz > fw->size - doff)
			continue;

		if (prof_id == AW87XXX_PROF_MUSIC_ID)
			slot = AW87XXX_PROF_MUSIC;
		else if (prof_id == AW87XXX_PROF_VOICE_ID)
			slot = AW87XXX_PROF_VOICE;
		else if (prof_id == AW87XXX_PROF_OFF_ID)
			slot = AW87XXX_PROF_OFF;

		if (slot < 0 || pa->seq[slot].pairs)
			continue;

		/* DDE[0] (monitor) shares prof_id 0 with Music; header check skips it. */
		if (aw87xxx_extract_reg_seq(pa->dev, fw->data + doff, dsz,
					    &pa->seq[slot]) == 0)
			dev_info(pa->dev, "loaded profile %s (%u reg writes)\n",
				 aw87xxx_prof_names[slot], pa->seq[slot].count);
	}

	if (!pa->seq[AW87XXX_PROF_MUSIC].pairs) {
		dev_err(pa->dev, "no Music profile found in %s\n", pa->fw_name);
		ret = -ENOENT;
		goto out_release;
	}

	pa->fw_loaded = true;
	ret = 0;

out_release:
	release_firmware(fw);
	return ret;
}

static int aw87xxx_write_seq(struct aw87xxx_pa *pa, const struct aw87xxx_reg_seq *seq)
{
	unsigned int i;
	int ret;

	for (i = 0; i < seq->count; i++) {
		u8 reg = seq->pairs[i * 2];
		u8 val = seq->pairs[i * 2 + 1];

		ret = i2c_smbus_write_byte_data(pa->i2c, reg, val);
		if (ret < 0) {
			dev_err(pa->dev, "write reg 0x%02x=0x%02x failed: %d\n",
				reg, val, ret);
			return ret;
		}
		if (i == 0 && reg == AW87XXX_REG_SYSCTRL && val == AW87XXX_SOFT_OFF)
			usleep_range(1000, 1500);
	}
	return 0;
}

static int aw87xxx_hw_power_on(struct aw87xxx_pa *pa)
{
	int target = pa->profile;
	int ret;

	if (target == AW87XXX_PROF_OFF)
		return 0;

	ret = aw87xxx_load_acf(pa);
	if (ret)
		return ret;

	if (!pa->seq[target].pairs)
		target = AW87XXX_PROF_MUSIC;

	if (pa->reset_gpio) {
		gpiod_set_value_cansleep(pa->reset_gpio, 1);
		usleep_range(2000, 3000);
	}

	ret = aw87xxx_write_seq(pa, &pa->seq[target]);
	if (ret) {
		if (pa->reset_gpio)
			gpiod_set_value_cansleep(pa->reset_gpio, 0);
		return ret;
	}

	pa->powered = true;
	return 0;
}

static void aw87xxx_hw_power_off(struct aw87xxx_pa *pa)
{
	if (!pa->powered)
		return;

	if (pa->seq[AW87XXX_PROF_OFF].pairs)
		aw87xxx_write_seq(pa, &pa->seq[AW87XXX_PROF_OFF]);
	else
		i2c_smbus_write_byte_data(pa->i2c, AW87XXX_REG_SYSCTRL,
					  AW87XXX_SOFT_OFF);

	if (pa->reset_gpio)
		gpiod_set_value_cansleep(pa->reset_gpio, 0);

	pa->powered = false;
}

static int aw87xxx_drv_event(struct snd_soc_dapm_widget *w,
			     struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *comp = snd_soc_dapm_to_component(w->dapm);
	struct aw87xxx_pa *pa = snd_soc_component_get_drvdata(comp);
	int ret = 0;

	mutex_lock(&pa->lock);
	switch (event) {
	case SND_SOC_DAPM_POST_PMU:
		ret = aw87xxx_hw_power_on(pa);
		break;
	case SND_SOC_DAPM_PRE_PMD:
		aw87xxx_hw_power_off(pa);
		break;
	default:
		break;
	}
	mutex_unlock(&pa->lock);

	return ret;
}

static SOC_ENUM_SINGLE_EXT_DECL(aw87xxx_prof_enum, aw87xxx_prof_names);

static int aw87xxx_prof_get(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *comp = snd_kcontrol_chip(kcontrol);
	struct aw87xxx_pa *pa = snd_soc_component_get_drvdata(comp);

	ucontrol->value.enumerated.item[0] = pa->profile;
	return 0;
}

static int aw87xxx_prof_put(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *comp = snd_kcontrol_chip(kcontrol);
	struct aw87xxx_pa *pa = snd_soc_component_get_drvdata(comp);
	unsigned int val = ucontrol->value.enumerated.item[0];

	if (val >= AW87XXX_PROF_MAX)
		return -EINVAL;

	mutex_lock(&pa->lock);
	if (pa->profile == (int)val) {
		mutex_unlock(&pa->lock);
		return 0;
	}
	pa->profile = val;
	if (pa->powered) {
		aw87xxx_hw_power_off(pa);
		aw87xxx_hw_power_on(pa);
	}
	mutex_unlock(&pa->lock);
	return 1;
}

static const struct snd_kcontrol_new aw87xxx_controls[] = {
	SOC_ENUM_EXT("PA Profile", aw87xxx_prof_enum,
		     aw87xxx_prof_get, aw87xxx_prof_put),
};

static const struct snd_soc_dapm_widget aw87xxx_dapm_widgets[] = {
	SND_SOC_DAPM_INPUT("INL"),
	SND_SOC_DAPM_INPUT("INR"),
	SND_SOC_DAPM_OUT_DRV_E("DRV", SND_SOC_NOPM, 0, 0, NULL, 0,
			       aw87xxx_drv_event,
			       SND_SOC_DAPM_POST_PMU | SND_SOC_DAPM_PRE_PMD),
	SND_SOC_DAPM_OUTPUT("OUTL"),
	SND_SOC_DAPM_OUTPUT("OUTR"),
};

static const struct snd_soc_dapm_route aw87xxx_dapm_routes[] = {
	{ "DRV", NULL, "INL" },
	{ "DRV", NULL, "INR" },
	{ "OUTL", NULL, "DRV" },
	{ "OUTR", NULL, "DRV" },
};

static const struct snd_soc_component_driver aw87xxx_component_driver = {
	.controls = aw87xxx_controls,
	.num_controls = ARRAY_SIZE(aw87xxx_controls),
	.dapm_widgets = aw87xxx_dapm_widgets,
	.num_dapm_widgets = ARRAY_SIZE(aw87xxx_dapm_widgets),
	.dapm_routes = aw87xxx_dapm_routes,
	.num_dapm_routes = ARRAY_SIZE(aw87xxx_dapm_routes),
};

static int aw87xxx_pa_probe(struct i2c_client *i2c)
{
	struct aw87xxx_pa *pa;
	int id;

	pa = devm_kzalloc(&i2c->dev, sizeof(*pa), GFP_KERNEL);
	if (!pa)
		return -ENOMEM;

	pa->i2c = i2c;
	pa->dev = &i2c->dev;
	pa->profile = AW87XXX_PROF_MUSIC;
	mutex_init(&pa->lock);
	i2c_set_clientdata(i2c, pa);

	if (device_property_read_string(pa->dev, "firmware-name", &pa->fw_name))
		pa->fw_name = AW87XXX_ACF_NAME;

	pa->reset_gpio = devm_gpiod_get_optional(pa->dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(pa->reset_gpio))
		return dev_err_probe(pa->dev, PTR_ERR(pa->reset_gpio),
				     "failed to get reset gpio\n");

	if (pa->reset_gpio) {
		gpiod_set_value_cansleep(pa->reset_gpio, 1);
		usleep_range(2000, 3000);
	}

	id = i2c_smbus_read_byte_data(i2c, AW87XXX_REG_CHIPID);
	if (id < 0) {
		if (pa->reset_gpio)
			gpiod_set_value_cansleep(pa->reset_gpio, 0);
		return dev_err_probe(pa->dev, id,
				     "failed to read AW87xxx chip ID\n");
	}
	pa->chip_id = id;
	dev_info(pa->dev, "AW87xxx PA detected, chip_id=0x%02x, fw=%s\n",
		 pa->chip_id, pa->fw_name);

	if (pa->reset_gpio)
		gpiod_set_value_cansleep(pa->reset_gpio, 0);

	return devm_snd_soc_register_component(pa->dev,
					       &aw87xxx_component_driver,
					       NULL, 0);
}

static void aw87xxx_pa_remove(struct i2c_client *i2c)
{
	struct aw87xxx_pa *pa = i2c_get_clientdata(i2c);

	mutex_lock(&pa->lock);
	aw87xxx_hw_power_off(pa);
	mutex_unlock(&pa->lock);
}

static const struct of_device_id aw87xxx_pa_of_match[] = {
	{ .compatible = "awinic,aw87xxx_pa" },
	{ .compatible = "awinic,aw87565" },
	{ }
};
MODULE_DEVICE_TABLE(of, aw87xxx_pa_of_match);

static struct i2c_driver aw87xxx_pa_driver = {
	.driver = {
		.name = "aw87xxx-pa",
		.of_match_table = aw87xxx_pa_of_match,
	},
	.probe = aw87xxx_pa_probe,
	.remove = aw87xxx_pa_remove,
};
module_i2c_driver(aw87xxx_pa_driver);

MODULE_DESCRIPTION("Minimal ASoC driver for Awinic AW87xxx smart PA");
MODULE_LICENSE("GPL");
