// SPDX-License-Identifier: GPL-2.0-only
/*
 * Spreadtrum SC2730 PMIC Watchdog Timer driver
 *
 * Register layout matches vendor sprd_pmic_wdt.ko for sprd,sc2730-wdt:
 *   module enable: 0x1808 BIT(2)
 *   rtc clk enable: 0x1810 BIT(2)
 *   base (DT reg): 0x40
 *     +0x00 LOAD_LOW
 *     +0x04 LOAD_HIGH
 *     +0x08 CTRL (BIT(0)=INT_EN, BIT(1)=CNT_EN, BIT(2)=NEW_VER_EN, BIT(3)=RST_EN)
 *     +0x0c INT_CLR (BIT(0)=INT_CLR, BIT(3)=RST_CLR)
 *     +0x10 INT_RAW (BIT(4)=LD_BUSY)
 *     +0x18 CNT_LOW
 *     +0x1c CNT_HIGH
 *     +0x20 LOCK (0xe551 to unlock, 0x0 to lock)
 *
 * On probe, any bootloader-armed watchdog is logged and cleanly disarmed so
 * Linux owns the watchdog lifecycle via /dev/watchdog.
 */

#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/regmap.h>
#include <linux/watchdog.h>

#define SC27XX_WDT_LOAD_LOW		0x00
#define SC27XX_WDT_LOAD_HIGH		0x04
#define SC27XX_WDT_CTRL			0x08
#define SC27XX_WDT_INT_CLR		0x0c
#define SC27XX_WDT_INT_RAW		0x10
#define SC27XX_WDT_CNT_LOW		0x18
#define SC27XX_WDT_CNT_HIGH		0x1c
#define SC27XX_WDT_LOCK			0x20

#define SC27XX_WDT_INT_EN_BIT		BIT(0)
#define SC27XX_WDT_CNT_EN_BIT		BIT(1)
#define SC27XX_WDT_NEW_VER_EN		BIT(2)
#define SC27XX_WDT_RST_EN_BIT		BIT(3)

#define SC27XX_WDT_INT_CLEAR_BIT	BIT(0)
#define SC27XX_WDT_RST_CLEAR_BIT	BIT(3)

#define SC27XX_WDT_LD_BUSY_BIT		BIT(4)

#define SC27XX_WDT_CNT_STEP		32768U
#define SC27XX_WDT_UNLOCK_KEY		0xe551U
#define SC27XX_WDT_MIN_TIMEOUT		3U
#define SC27XX_WDT_MAX_TIMEOUT		300U
#define SC27XX_WDT_LOAD_RETRIES		1000
#define SC27XX_WDT_LOW_MASK		GENMASK(15, 0)

#define SC2730_MODULE_EN		0x1808
#define SC2730_RTC_CLK_EN		0x1810
#define SC2730_WDG_EN_BIT		BIT(2)

struct sc27xx_wdt_data {
	u32 module_en;
	u32 rtc_clk_en;
	u32 module_en_mask;
	u32 rtc_clk_en_mask;
};

struct sc27xx_wdt {
	struct regmap *regmap;
	u32 base;
	const struct sc27xx_wdt_data *pdata;
	struct watchdog_device wdd;
};

static inline struct sc27xx_wdt *to_sc27xx_wdt(struct watchdog_device *wdd)
{
	return container_of(wdd, struct sc27xx_wdt, wdd);
}

static int sc27xx_wdt_unlock(struct sc27xx_wdt *wdt)
{
	return regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_LOCK,
			    SC27XX_WDT_UNLOCK_KEY);
}

static int sc27xx_wdt_lock(struct sc27xx_wdt *wdt)
{
	return regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_LOCK, 0);
}

static int sc27xx_wdt_wait_idle(struct sc27xx_wdt *wdt)
{
	u32 val = 0;
	int i, ret;

	for (i = 0; i < SC27XX_WDT_LOAD_RETRIES; i++) {
		ret = regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_INT_RAW,
				  &val);
		if (ret)
			return ret;
		if (!(val & SC27XX_WDT_LD_BUSY_BIT))
			return 0;
		usleep_range(10, 50);
	}
	return -EBUSY;
}

static int sc27xx_wdt_load_value(struct sc27xx_wdt *wdt, u32 timeout)
{
	u32 steps = timeout * SC27XX_WDT_CNT_STEP;
	int ret;

	ret = sc27xx_wdt_wait_idle(wdt);
	if (ret)
		return ret;

	ret = sc27xx_wdt_unlock(wdt);
	if (ret)
		return ret;

	ret = regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_LOAD_HIGH,
			   (steps >> 16) & SC27XX_WDT_LOW_MASK);
	if (!ret)
		ret = regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_LOAD_LOW,
				   steps & SC27XX_WDT_LOW_MASK);
	sc27xx_wdt_lock(wdt);
	return ret;
}

static int sc27xx_wdt_start(struct watchdog_device *wdd)
{
	struct sc27xx_wdt *wdt = to_sc27xx_wdt(wdd);
	u32 val = 0;
	int ret;

	ret = sc27xx_wdt_load_value(wdt, wdd->timeout);
	if (ret)
		return ret;

	ret = sc27xx_wdt_unlock(wdt);
	if (ret)
		return ret;

	ret = regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CTRL, &val);
	if (!ret) {
		val |= SC27XX_WDT_CNT_EN_BIT | SC27XX_WDT_NEW_VER_EN |
		       SC27XX_WDT_RST_EN_BIT;
		ret = regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_CTRL, val);
	}
	sc27xx_wdt_lock(wdt);
	return ret;
}

static int sc27xx_wdt_stop(struct watchdog_device *wdd)
{
	struct sc27xx_wdt *wdt = to_sc27xx_wdt(wdd);
	u32 val = 0;
	int ret;

	ret = sc27xx_wdt_unlock(wdt);
	if (ret)
		return ret;

	ret = regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CTRL, &val);
	if (!ret) {
		val &= ~(SC27XX_WDT_INT_EN_BIT | SC27XX_WDT_CNT_EN_BIT |
			 SC27XX_WDT_RST_EN_BIT);
		val |= SC27XX_WDT_NEW_VER_EN;
		ret = regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_CTRL, val);
	}
	if (!ret)
		ret = regmap_write(wdt->regmap, wdt->base + SC27XX_WDT_INT_CLR,
				   SC27XX_WDT_INT_CLEAR_BIT |
				   SC27XX_WDT_RST_CLEAR_BIT);
	sc27xx_wdt_lock(wdt);
	return ret;
}

static int sc27xx_wdt_set_timeout(struct watchdog_device *wdd, u32 timeout)
{
	struct sc27xx_wdt *wdt = to_sc27xx_wdt(wdd);

	wdd->timeout = timeout;
	if (watchdog_active(wdd))
		return sc27xx_wdt_load_value(wdt, timeout);
	return 0;
}

static u32 sc27xx_wdt_get_timeleft(struct watchdog_device *wdd)
{
	struct sc27xx_wdt *wdt = to_sc27xx_wdt(wdd);
	u32 lo = 0, hi = 0;

	if (regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CNT_HIGH, &hi))
		return 0;
	if (regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CNT_LOW, &lo))
		return 0;
	return (((hi & SC27XX_WDT_LOW_MASK) << 16) | (lo & SC27XX_WDT_LOW_MASK)) /
	       SC27XX_WDT_CNT_STEP;
}

static const struct watchdog_ops sc27xx_wdt_ops = {
	.owner = THIS_MODULE,
	.start = sc27xx_wdt_start,
	.stop = sc27xx_wdt_stop,
	.set_timeout = sc27xx_wdt_set_timeout,
	.get_timeleft = sc27xx_wdt_get_timeleft,
};

static const struct watchdog_info sc27xx_wdt_info = {
	.options = WDIOF_SETTIMEOUT | WDIOF_MAGICCLOSE | WDIOF_KEEPALIVEPING,
	.identity = "SC27xx PMIC Watchdog",
};

static const struct sc27xx_wdt_data sc2730_wdt_data = {
	.module_en = SC2730_MODULE_EN,
	.rtc_clk_en = SC2730_RTC_CLK_EN,
	.module_en_mask = SC2730_WDG_EN_BIT,
	.rtc_clk_en_mask = SC2730_WDG_EN_BIT,
};

static int sc27xx_wdt_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct sc27xx_wdt *wdt;
	u32 ctrl = 0, ld_hi = 0, ld_lo = 0, raw = 0, cnt_hi = 0, cnt_lo = 0;
	int ret;

	wdt = devm_kzalloc(dev, sizeof(*wdt), GFP_KERNEL);
	if (!wdt)
		return -ENOMEM;

	wdt->pdata = device_get_match_data(dev);
	if (!wdt->pdata)
		return -ENODEV;

	wdt->regmap = dev_get_regmap(dev->parent, NULL);
	if (!wdt->regmap)
		return -ENODEV;

	ret = device_property_read_u32(dev, "reg", &wdt->base);
	if (ret)
		return ret;

	ret = regmap_update_bits(wdt->regmap, wdt->pdata->module_en,
				 wdt->pdata->module_en_mask,
				 wdt->pdata->module_en_mask);
	if (ret)
		return ret;

	ret = regmap_update_bits(wdt->regmap, wdt->pdata->rtc_clk_en,
				 wdt->pdata->rtc_clk_en_mask,
				 wdt->pdata->rtc_clk_en_mask);
	if (ret)
		return ret;

	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CTRL, &ctrl);
	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_LOAD_HIGH, &ld_hi);
	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_LOAD_LOW, &ld_lo);
	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_INT_RAW, &raw);
	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CNT_HIGH, &cnt_hi);
	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CNT_LOW, &cnt_lo);

	dev_info(dev,
		 "boot state: ctrl=0x%x load=0x%04x%04x cnt=0x%04x%04x raw=0x%x\n",
		 ctrl, ld_hi, ld_lo, cnt_hi, cnt_lo, raw);

	wdt->wdd.info = &sc27xx_wdt_info;
	wdt->wdd.ops = &sc27xx_wdt_ops;
	wdt->wdd.parent = dev;
	wdt->wdd.min_timeout = SC27XX_WDT_MIN_TIMEOUT;
	wdt->wdd.max_timeout = SC27XX_WDT_MAX_TIMEOUT;
	wdt->wdd.timeout = SC27XX_WDT_MAX_TIMEOUT;

	ret = sc27xx_wdt_stop(&wdt->wdd);
	if (ret) {
		dev_err(dev, "failed to disarm boot watchdog: %d\n", ret);
		return ret;
	}

	regmap_read(wdt->regmap, wdt->base + SC27XX_WDT_CTRL, &ctrl);
	dev_info(dev, "disarmed PMIC watchdog (ctrl=0x%x)\n", ctrl);

	watchdog_set_nowayout(&wdt->wdd, WATCHDOG_NOWAYOUT);
	watchdog_init_timeout(&wdt->wdd, 0, dev);

	return devm_watchdog_register_device(dev, &wdt->wdd);
}

static const struct of_device_id sc27xx_wdt_of_match[] = {
	{ .compatible = "sprd,sc2730-wdt", .data = &sc2730_wdt_data },
	{}
};
MODULE_DEVICE_TABLE(of, sc27xx_wdt_of_match);

static struct platform_driver sc27xx_wdt_driver = {
	.probe = sc27xx_wdt_probe,
	.driver = {
		.name = "sc27xx-wdt",
		.of_match_table = sc27xx_wdt_of_match,
	},
};
module_platform_driver(sc27xx_wdt_driver);

MODULE_DESCRIPTION("Spreadtrum SC27xx PMIC Watchdog Driver");
MODULE_LICENSE("GPL");
