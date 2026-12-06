/*
 * The HOME display through Zephyr's display API (the w1_fbq driver): the
 * whole screen from a 466 x 466 buffer, then a 200 x 200 window from a
 * buffer of its own (pitch 200), with the patterns of bench/soc/fbq_test.c,
 * so tools/fbq_check.py checks the panel's picture. An odd window must be
 * refused. Prints "W1 FBQ PASS" or "W1 FBQ FAIL <what> <value>".
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/sys/printk.h>
#include <errno.h>

#define W   466
#define WX0 100
#define WY0 50
#define WN  200

static uint16_t screen[W * W] __aligned(4);
static uint16_t win[WN * WN] __aligned(4);

static uint16_t p1(int x, int y) { return (uint16_t)((x * 7) ^ (y * 13) ^ ((x * y) >> 4)); }
static uint16_t p2(int x, int y) { return (uint16_t)(0xF800 | ((x + y * 3) & 0x7FF)); }

static int fail(const char *what, int v)
{
	printk("W1 FBQ FAIL %s %d\n", what, v);
	return 0;
}

int main(void)
{
	const struct device *disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	struct display_capabilities cap;
	struct display_buffer_descriptor d;
	int ret;

	if (!device_is_ready(disp)) {
		return fail("not ready", 0);
	}
	display_get_capabilities(disp, &cap);
	if (cap.x_resolution != W || cap.y_resolution != W ||
	    cap.current_pixel_format != PIXEL_FORMAT_BGR_565) {
		return fail("capabilities", cap.x_resolution);
	}
	for (int y = 0; y < W; y++) {
		for (int x = 0; x < W; x++) {
			screen[y * W + x] = p1(x, y);
		}
	}
	for (int y = 0; y < WN; y++) {
		for (int x = 0; x < WN; x++) {
			win[y * WN + x] = p2(WX0 + x, WY0 + y);
		}
	}
	ret = display_blanking_off(disp);
	if (ret) {
		return fail("blanking off", ret);
	}

	d = (struct display_buffer_descriptor){
		.buf_size = sizeof(screen), .width = W, .height = W, .pitch = W,
	};
	uint32_t t0 = k_cycle_get_32();

	ret = display_write(disp, 0, 0, &d, screen);
	if (ret) {
		return fail("full screen", ret);
	}
	uint32_t t1 = k_cycle_get_32();

	d = (struct display_buffer_descriptor){
		.buf_size = sizeof(win), .width = WN, .height = WN, .pitch = WN,
	};
	ret = display_write(disp, WX0, WY0, &d, win);
	if (ret) {
		return fail("window", ret);
	}
	/* an odd start: the CO5300 cannot take it, the driver refuses it */
	d.width = 10;
	d.height = 10;
	ret = display_write(disp, 101, 50, &d, win);
	if (ret != -EINVAL) {
		return fail("odd window not refused", ret);
	}
	printk("full screen: %u cycles\n", t1 - t0);
	printk("W1 FBQ PASS\n");
	return 0;
}
