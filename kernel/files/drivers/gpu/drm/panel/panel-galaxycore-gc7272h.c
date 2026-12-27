// SPDX-License-Identifier: GPL-2.0-only
/*
 * DRM driver for GalaxyCore GC7272H 720x1640 video mode MIPI-DSI panel
 * Extracted from CUBOT KINGKONG Dura (UMS9230S) vendor device tree.
 */

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <drm/drm_probe_helper.h>

struct gc7272h_panel {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *vddio_gpio;
	struct regulator *avdd;
	struct regulator *avee;
};

static inline struct gc7272h_panel *to_gc7272h_panel(struct drm_panel *panel)
{
	return container_of(panel, struct gc7272h_panel, panel);
}

static void gc7272h_reset(struct gc7272h_panel *ctx)
{
	/* Matches vendor sprd,reset-on-sequence: 4 pulses (5ms high/low), then 30ms */
	for (int i = 0; i < 4; i++) {
		gpiod_set_value_cansleep(ctx->reset_gpio, 0);
		usleep_range(5000, 6000);
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		usleep_range(5000, 6000);
	}
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(30);
}

static int gc7272h_on(struct gc7272h_panel *ctx)
{
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0x55, 0xaa, 0x66);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x10);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x21);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x23);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x24);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x27);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x26);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xa3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2d, 0x55);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xab, 0x16);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xaf, 0x16);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x4e, 0x44);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x3f, 0x37);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x50, 0x10);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x29, 0xe0);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x20, 0x84);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x21, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x22, 0x80);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2e, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xa3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x58, 0xaa);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x26);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x43, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0e, 0x33);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0c, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0b, 0x6a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x7d, 0x1f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x7b, 0x40);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x47, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0d, 0x02);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x42, 0x05);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x44, 0x52);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x10, 0x10);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x24, 0x89);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xe4, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xc7, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xc8, 0x7d);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb7, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb8, 0x34);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb9, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xba, 0xbe);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd4, 0x03);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x01, 0x06);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x02, 0x68);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x83, 0x06);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8b, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x93, 0x08);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x9b, 0xd3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x9c, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x01, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x02, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x03, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x04, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x05, 0x1a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x06, 0x1a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x07, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x08, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x09, 0x09);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0a, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0b, 0x0d);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0c, 0x0f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0d, 0x11);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0e, 0x13);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x0f, 0x15);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x10, 0x17);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x11, 0x03);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x12, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x13, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x14, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x15, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x16, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x17, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x18, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x19, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1a, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1b, 0x1a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1c, 0x1a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1d, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1e, 0x1e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1f, 0x08);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x20, 0x0a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x21, 0x0c);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x22, 0x0e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x23, 0x10);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x24, 0x12);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x25, 0x14);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x26, 0x16);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x27, 0x02);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x28, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x29, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2a, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2b, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2d, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x30, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x31, 0xaa);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x34, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x35, 0x55);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x36, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x37, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x38, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x39, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2f, 0x11);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x21);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x7e, 0x0f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x7f, 0x26);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8b, 0x26);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x97, 0x26);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa3, 0x26);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x80, 0x0e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8c, 0x0a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x98, 0x06);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa4, 0x02);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xaf, 0x42);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb0, 0x42);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb1, 0x42);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb2, 0x42);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x83, 0x07);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8f, 0x07);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x9b, 0x07);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa7, 0x07);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd2, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd3, 0x70);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd4, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd5, 0x70);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd6, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd7, 0x70);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd8, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xd9, 0x70);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x87, 0x06);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x93, 0x0a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x9f, 0x21);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xab, 0x03);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x82, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8e, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x9a, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa6, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2b, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2e, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x88, 0xd0);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x89, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8a, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x94, 0xd0);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x95, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x96, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa0, 0xd0);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa1, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa2, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xac, 0xd0);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xad, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xae, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x45, 0x0f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x46, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x4c, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x52, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x58, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x47, 0x10);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x4d, 0x0f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x53, 0x0e);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x59, 0x0d);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x76, 0x48);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x77, 0x48);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x78, 0x48);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x79, 0x48);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xe7, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xe8, 0x43);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xe9, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xea, 0x43);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xeb, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xec, 0x43);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xed, 0x0b);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xee, 0x43);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb3, 0xe4);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb4, 0x13);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xbc, 0x46);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xbb, 0x03);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xc2, 0x80);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xc6, 0x4a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x29, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x18, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x05, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x08, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x3d, 0x69);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x3e, 0x69);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x3f, 0x37);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x40, 0x37);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x45, 0x69);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x46, 0x69);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x47, 0x37);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x48, 0x37);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x4d, 0xa2);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x50, 0x2a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x52, 0x73);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x53, 0x22);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x56, 0x12);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x57, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x5a, 0x89);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x5b, 0xa4);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xc5, 0xa5);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x7e, 0x33);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x70, 0x36);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x71, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x72, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x73, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x74, 0x64);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x75, 0x64);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x77, 0x30);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x78, 0xdc);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x7c, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x25);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xfb, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x75, 0x33);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x85, 0x32);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x86, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x87, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8a, 0x64);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8c, 0x17);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x8d, 0xc8);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x91, 0x18);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x28);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x77, 0x55);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x79, 0x05);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x3f, 0x77);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2d, 0x11);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa3, 0x1f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xa7, 0x1f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0xb3);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x4e, 0x47);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x29, 0x80);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x23);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x29, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x01, 0x00, 0x29, 0x00, 0x2e, 0x00, 0x52, 0x00, 0x70, 0x00, 0x8a, 0x00, 0x9b, 0x00, 0xad, 0x00, 0xb6);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x02, 0x00, 0xc1, 0x00, 0xe9, 0x01, 0x11, 0x01, 0x4b, 0x01, 0x6c, 0x01, 0xc8, 0x02, 0x0a, 0x02, 0x0c);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x03, 0x02, 0x4f, 0x02, 0x9d, 0x02, 0xce, 0x03, 0x0e, 0x03, 0x35, 0x03, 0x67, 0x03, 0x75, 0x03, 0x85);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x04, 0x03, 0x96, 0x03, 0xaa, 0x03, 0xbf, 0x03, 0xd6, 0x03, 0xf1, 0x03, 0xff);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x0d, 0x00, 0x21, 0x00, 0x26, 0x00, 0x4a, 0x00, 0x68, 0x00, 0x82, 0x00, 0x93, 0x00, 0xa5, 0x00, 0xae);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x0e, 0x00, 0xb9, 0x00, 0xe1, 0x00, 0xf9, 0x01, 0x33, 0x01, 0x6e, 0x01, 0xbf, 0x02, 0x02, 0x02, 0x04);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x0f, 0x02, 0x47, 0x02, 0x95, 0x02, 0xc6, 0x03, 0x06, 0x03, 0x2d, 0x03, 0x5f, 0x03, 0x6d, 0x03, 0x7d);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x10, 0x03, 0x8e, 0x03, 0xa2, 0x03, 0xb7, 0x03, 0xce, 0x03, 0xe9, 0x03, 0xf7);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xf0, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2d, 0x65);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x2e, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x32, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x33, 0x08);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x20);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x15, 0x0f);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x16, 0xa0);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x17, 0x0d);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x18, 0x1c);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x19, 0x0a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1a, 0x30);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1b, 0x08);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x1c, 0x91);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x10);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x51, 0x00, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x53, 0x2c);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x55, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x36, 0x08);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x69, 0x01);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x35, 0x00);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xba, 0x03);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x10);
	mipi_dsi_dcs_exit_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 120);
	mipi_dsi_dcs_set_display_on_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 20);

	return dsi_ctx.accum_err;
}

static int gc7272h_off(struct gc7272h_panel *ctx)
{
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0x55, 0xaa, 0x66);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xff, 0x10);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xeb, 0x04);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x28, 0x00);
	mipi_dsi_msleep(&dsi_ctx, 50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0x10, 0x00);
	mipi_dsi_msleep(&dsi_ctx, 120);

	return dsi_ctx.accum_err;
}

static int gc7272h_prepare(struct drm_panel *panel)
{
	struct gc7272h_panel *ctx = to_gc7272h_panel(panel);
	struct device *dev = &ctx->dsi->dev;
	int ret;

	if (ctx->vddio_gpio) {
		gpiod_set_value_cansleep(ctx->vddio_gpio, 1);
		usleep_range(5000, 6000);
	}

	ret = regulator_enable(ctx->avdd);
	if (ret < 0) {
		dev_err(dev, "Failed to enable AVDD: %d\n", ret);
		return ret;
	}
	usleep_range(5000, 6000);

	ret = regulator_enable(ctx->avee);
	if (ret < 0) {
		dev_err(dev, "Failed to enable AVEE: %d\n", ret);
		regulator_disable(ctx->avdd);
		return ret;
	}
	usleep_range(5000, 6000);

	gc7272h_reset(ctx);

	ret = gc7272h_on(ctx);
	if (ret < 0) {
		dev_err(dev, "Failed to initialize panel: %d\n", ret);
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		regulator_disable(ctx->avee);
		regulator_disable(ctx->avdd);
		return ret;
	}

	return 0;
}

static int gc7272h_unprepare(struct drm_panel *panel)
{
	struct gc7272h_panel *ctx = to_gc7272h_panel(panel);
	struct device *dev = &ctx->dsi->dev;
	int ret;

	ret = gc7272h_off(ctx);
	if (ret < 0)
		dev_err(dev, "Failed to un-initialize panel: %d\n", ret);

	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	msleep(10);
	regulator_disable(ctx->avee);
	usleep_range(5000, 6000);
	regulator_disable(ctx->avdd);
	if (ctx->vddio_gpio)
		gpiod_set_value_cansleep(ctx->vddio_gpio, 0);

	return 0;
}

/* 60Hz native mode (timing0) */
static const struct drm_display_mode gc7272h_modes[] = {
	{
		.clock = 192000,
		.hdisplay = 720,
		.hsync_start = 720 + 84,
		.hsync_end = 720 + 84 + 8,
		.htotal = 720 + 84 + 8 + 40,
		.vdisplay = 1640,
		.vsync_start = 1640 + 2045,
		.vsync_end = 1640 + 2045 + 2,
		.vtotal = 1640 + 2045 + 2 + 50,
		.width_mm = 70,
		.height_mm = 160,
		.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
	},
	/* 90Hz mode (timing1) */
	{
		.clock = 192000,
		.hdisplay = 720,
		.hsync_start = 720 + 84,
		.hsync_end = 720 + 84 + 8,
		.htotal = 720 + 84 + 8 + 40,
		.vdisplay = 1640,
		.vsync_start = 1640 + 812,
		.vsync_end = 1640 + 812 + 2,
		.vtotal = 1640 + 812 + 2 + 50,
		.width_mm = 70,
		.height_mm = 160,
		.type = DRM_MODE_TYPE_DRIVER,
	},
	/* 120Hz mode (timing2) */
	{
		.clock = 192000,
		.hdisplay = 720,
		.hsync_start = 720 + 84,
		.hsync_end = 720 + 84 + 8,
		.htotal = 720 + 84 + 8 + 40,
		.vdisplay = 1640,
		.vsync_start = 1640 + 190,
		.vsync_end = 1640 + 190 + 2,
		.vtotal = 1640 + 190 + 2 + 50,
		.width_mm = 70,
		.height_mm = 160,
		.type = DRM_MODE_TYPE_DRIVER,
	},
};

static int gc7272h_get_modes(struct drm_panel *panel,
			     struct drm_connector *connector)
{
	struct drm_display_mode *mode;
	int count = 0;

	for (unsigned int i = 0; i < ARRAY_SIZE(gc7272h_modes); i++) {
		mode = drm_mode_duplicate(connector->dev, &gc7272h_modes[i]);
		if (!mode)
			return -ENOMEM;
		drm_mode_set_name(mode);
		drm_mode_probed_add(connector, mode);
		count++;
	}

	connector->display_info.width_mm = gc7272h_modes[0].width_mm;
	connector->display_info.height_mm = gc7272h_modes[0].height_mm;

	return count;
}

static const struct drm_panel_funcs gc7272h_panel_funcs = {
	.prepare = gc7272h_prepare,
	.unprepare = gc7272h_unprepare,
	.get_modes = gc7272h_get_modes,
};

static int gc7272h_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct gc7272h_panel *ctx;
	int ret;

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset-gpios\n");

	ctx->vddio_gpio = devm_gpiod_get_optional(dev, "vddio", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->vddio_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->vddio_gpio),
				     "Failed to get vddio-gpios\n");

	ctx->avdd = devm_regulator_get(dev, "avdd");
	if (IS_ERR(ctx->avdd))
		return dev_err_probe(dev, PTR_ERR(ctx->avdd),
				     "Failed to get avdd regulator\n");

	ctx->avee = devm_regulator_get(dev, "avee");
	if (IS_ERR(ctx->avee))
		return dev_err_probe(dev, PTR_ERR(ctx->avee),
				     "Failed to get avee regulator\n");

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST |
			  MIPI_DSI_MODE_VIDEO_HSE;
	dsi->hs_rate = 1387000000;
	dsi->lp_rate = 20000000;

	drm_panel_init(&ctx->panel, dev, &gc7272h_panel_funcs,
		       DRM_MODE_CONNECTOR_DSI);
	ctx->panel.prepare_prev_first = true;

	ret = drm_panel_of_backlight(&ctx->panel);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to get backlight\n");

	drm_panel_add(&ctx->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "Failed to attach to DSI host\n");
	}

	return 0;
}

static void gc7272h_remove(struct mipi_dsi_device *dsi)
{
	struct gc7272h_panel *ctx = mipi_dsi_get_drvdata(dsi);
	int ret;

	ret = mipi_dsi_detach(dsi);
	if (ret < 0)
		dev_err(&dsi->dev, "Failed to detach from DSI host: %d\n", ret);

	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id gc7272h_of_match[] = {
	{ .compatible = "galaxycore,gc7272h-hdplus1640" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gc7272h_of_match);

static struct mipi_dsi_driver gc7272h_driver = {
	.probe = gc7272h_probe,
	.remove = gc7272h_remove,
	.driver = {
		.name = "panel-galaxycore-gc7272h",
		.of_match_table = gc7272h_of_match,
	},
};
module_mipi_dsi_driver(gc7272h_driver);

MODULE_DESCRIPTION("DRM driver for GalaxyCore GC7272H 720x1640 video mode DSI panel");
MODULE_LICENSE("GPL");
