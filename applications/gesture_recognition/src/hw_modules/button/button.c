/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "button.h"
#include <inttypes.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(button, CONFIG_LOG_DEFAULT_LEVEL);


#define SW0_NODE DT_ALIAS(sw0)
#if !DT_NODE_HAS_STATUS(SW0_NODE, okay)
#error "Unsupported board: sw0 devicetree alias is not defined"
#endif

#define DEBOUNCE_MS 1000

/**
 * @brief Per-button context – one instance per physical button.
 *
 * The gpio_callback and k_timer members are embedded so that CONTAINER_OF
 * can recover the full context inside the interrupt / timer handlers without
 * needing a separate lookup table.
 */
struct button_ctx {
	struct gpio_dt_spec spec;
	struct gpio_callback cb_data;
	struct k_timer reenable_timer;
	uint8_t id;
};

/* -----------------------------------------------------------------------
 * Button table
 *
 * sw0 is mandatory.  sw1/sw2/sw3 are included only when the DT alias
 * exists and is marked "okay", making it trivial to add new buttons:
 * just add another #if block with the next alias.
 * -----------------------------------------------------------------------
 */
static struct button_ctx buttons[] = {
	/* Button 0 – sw0 (always present) */
	{ .spec = GPIO_DT_SPEC_GET(SW0_NODE, gpios), .id = 0 },
#if DT_NODE_HAS_STATUS(DT_ALIAS(sw1), okay)
	/* Button 1 – sw1 */
	{ .spec = GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios), .id = 1 },
#endif
#if DT_NODE_HAS_STATUS(DT_ALIAS(sw2), okay)
	/* Button 2 – sw2 */
	{ .spec = GPIO_DT_SPEC_GET(DT_ALIAS(sw2), gpios), .id = 2 },
#endif
#if DT_NODE_HAS_STATUS(DT_ALIAS(sw3), okay)
	/* Button 3 – sw3 */
	{ .spec = GPIO_DT_SPEC_GET(DT_ALIAS(sw3), gpios), .id = 3 },
#endif
};

static button_click_handler_t button_click_handler;

static void reenable_timer_expiry(struct k_timer *timer)
{
	struct button_ctx *ctx = CONTAINER_OF(timer, struct button_ctx, reenable_timer);
	int ret = gpio_pin_interrupt_configure_dt(&ctx->spec, GPIO_INT_LEVEL_ACTIVE);

	if (ret != 0) {
		LOG_ERR("Error %d: failed to re-enable interrupt on %s pin %u",
			ret, ctx->spec.port->name, ctx->spec.pin);
	}
}

static void button_interrupt(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(pins);

	struct button_ctx *ctx = CONTAINER_OF(cb, struct button_ctx, cb_data);

	int ret = gpio_pin_interrupt_configure_dt(&ctx->spec, GPIO_INT_DISABLE);

	if (ret != 0) {
		LOG_ERR("Error %d: failed to disable interrupt on %s pin %u",
			ret, ctx->spec.port->name, ctx->spec.pin);
	}

	if (button_click_handler != NULL) {
		button_click_handler(ctx->id);
	} else {
		LOG_WRN("Button %u interrupt fired but no click handler is registered", ctx->id);
	}

	k_timer_start(&ctx->reenable_timer, K_MSEC(DEBOUNCE_MS), K_NO_WAIT);
}

int button_init(void)
{
	int ret;

	for (size_t i = 0; i < ARRAY_SIZE(buttons); i++) {
		struct button_ctx *ctx = &buttons[i];

		if (!device_is_ready(ctx->spec.port)) {
			LOG_ERR("Error: button %u device %s is not ready",
				ctx->id, ctx->spec.port->name);
			return -ENODEV;
		}

		ret = gpio_pin_configure_dt(&ctx->spec, GPIO_INPUT);
		if (ret != 0) {
			LOG_ERR("Error %d: failed to configure button %u (%s pin %u)",
				ret, ctx->id, ctx->spec.port->name, ctx->spec.pin);
			return ret;
		}

		k_timer_init(&ctx->reenable_timer, reenable_timer_expiry, NULL);

		ret = gpio_pin_interrupt_configure_dt(&ctx->spec, GPIO_INT_LEVEL_ACTIVE);
		if (ret != 0) {
			LOG_ERR("Error %d: failed to configure interrupt on button %u (%s pin %u)",
				ret, ctx->id, ctx->spec.port->name, ctx->spec.pin);
			return ret;
		}

		gpio_init_callback(&ctx->cb_data, button_interrupt, BIT(ctx->spec.pin));
		gpio_add_callback(ctx->spec.port, &ctx->cb_data);
		LOG_DBG("Set up button %u at %s pin %u", ctx->id,
			ctx->spec.port->name, ctx->spec.pin);
	}

	return 0;
}

void button_reg_click_handler(button_click_handler_t click_handler)
{
	button_click_handler = click_handler;
}
