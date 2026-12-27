// SPDX-License-Identifier: GPL-2.0-only
/*
 * HXY LN2403 PWM camping light LED driver
 *
 * Derived from vendor camping_light_ic_ln2403_drv.ko and dtbo on
 * CUBOT KINGKONG Dura (UMS9230S):
 *   pwms = <&pwm 1 40000>;
 *   enable-gpios = <&ap_gpio 114 GPIO_ACTIVE_HIGH>;
 *   duty-cycle-percent = <100 87 73 61>;  (off=100%, low=87%, med=73%, high=61%)
 *
 * Registers a standard LED class device (named "white:torch" in DT so Phosh
 * exposes the native Quick Settings Torch toggle and brightness slider).
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/leds.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/pwm.h>

#define LN2403_MAX_BRIGHTNESS		100
#define LN2403_DEFAULT_DUTY_OFF		100
#define LN2403_DEFAULT_DUTY_HIGH	61

struct ln2403_led {
	struct led_classdev cdev;
	struct pwm_device *pwm;
	struct gpio_desc *enable_gpio;
	struct mutex lock;
	u64 period_ns;
	u32 duty_off_pct;
	u32 duty_high_pct;
};

static int ln2403_led_set_blocking(struct led_classdev *cdev,
				   enum led_brightness brightness)
{
	struct ln2403_led *led = container_of(cdev, struct ln2403_led, cdev);
	struct pwm_state state;
	int ret = 0;

	mutex_lock(&led->lock);
	pwm_get_state(led->pwm, &state);
	state.period = led->period_ns;
	state.polarity = PWM_POLARITY_NORMAL;

	if (brightness == 0) {
		gpiod_set_value_cansleep(led->enable_gpio, 0);
		state.duty_cycle = 0;
		state.enabled = false;
		ret = pwm_apply_might_sleep(led->pwm, &state);
	} else {
		u32 b = min_t(u32, brightness, LN2403_MAX_BRIGHTNESS);
		u32 span = led->duty_off_pct > led->duty_high_pct ?
			   led->duty_off_pct - led->duty_high_pct : 0;
		u32 duty_pct = led->duty_off_pct -
			       DIV_ROUND_UP(b * span, LN2403_MAX_BRIGHTNESS);

		duty_pct = clamp(duty_pct, led->duty_high_pct, 100U);
		state.duty_cycle = div_u64(led->period_ns * duty_pct, 100);
		state.enabled = true;
		ret = pwm_apply_might_sleep(led->pwm, &state);
		if (!ret)
			gpiod_set_value_cansleep(led->enable_gpio, 1);
	}
	mutex_unlock(&led->lock);
	return ret;
}

static void ln2403_led_shutdown(struct platform_device *pdev)
{
	struct ln2403_led *led = platform_get_drvdata(pdev);

	if (led)
		ln2403_led_set_blocking(&led->cdev, 0);
}

static int ln2403_led_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct ln2403_led *led;
	struct pwm_args pargs;
	struct pwm_state state;
	u32 duties[4];
	const char *label = "white:torch";
	int ret;

	led = devm_kzalloc(dev, sizeof(*led), GFP_KERNEL);
	if (!led)
		return -ENOMEM;

	mutex_init(&led->lock);
	platform_set_drvdata(pdev, led);

	led->pwm = devm_pwm_get(dev, NULL);
	if (IS_ERR(led->pwm))
		return dev_err_probe(dev, PTR_ERR(led->pwm),
				     "failed to get PWM\n");

	pwm_get_args(led->pwm, &pargs);
	led->period_ns = pargs.period ? pargs.period : 40000;

	led->enable_gpio = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(led->enable_gpio))
		return dev_err_probe(dev, PTR_ERR(led->enable_gpio),
				     "failed to get enable GPIO\n");

	led->duty_off_pct = LN2403_DEFAULT_DUTY_OFF;
	led->duty_high_pct = LN2403_DEFAULT_DUTY_HIGH;
	if (!device_property_read_u32_array(dev, "duty-cycle-percent",
					    duties, 4)) {
		if (duties[0] <= 100 && duties[3] <= 100) {
			led->duty_off_pct = duties[0];
			led->duty_high_pct = duties[3];
		}
	}

	device_property_read_string(dev, "label", &label);

	/* Ensure camping light starts safely off */
	pwm_init_state(led->pwm, &state);
	state.period = led->period_ns;
	state.duty_cycle = 0;
	state.enabled = false;
	ret = pwm_apply_might_sleep(led->pwm, &state);
	if (ret)
		dev_warn(dev, "initial PWM disable failed: %d\n", ret);
	gpiod_set_value_cansleep(led->enable_gpio, 0);

	led->cdev.name = label;
	led->cdev.max_brightness = LN2403_MAX_BRIGHTNESS;
	led->cdev.brightness = 0;
	led->cdev.brightness_set_blocking = ln2403_led_set_blocking;

	ret = devm_led_classdev_register(dev, &led->cdev);
	if (ret)
		return dev_err_probe(dev, ret,
				     "failed to register LED %s\n", label);

	dev_info(dev, "registered %s (period=%lluns, duty %u%%..%u%%)\n",
		 label, led->period_ns, led->duty_off_pct, led->duty_high_pct);
	return 0;
}

static const struct of_device_id ln2403_of_match[] = {
	{ .compatible = "hxy,pwm-ln2403" },
	{}
};
MODULE_DEVICE_TABLE(of, ln2403_of_match);

static struct platform_driver ln2403_led_driver = {
	.probe = ln2403_led_probe,
	.shutdown = ln2403_led_shutdown,
	.driver = {
		.name = "leds-ln2403",
		.of_match_table = ln2403_of_match,
	},
};
module_platform_driver(ln2403_led_driver);

MODULE_DESCRIPTION("HXY LN2403 PWM Camping Light LED Driver");
MODULE_LICENSE("GPL");
