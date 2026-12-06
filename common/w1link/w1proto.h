/*
 * w1proto.h — link protocol v1 message types and payload helpers
 * (SYSTEM_CONTRACT.md §10.4). Payloads are packed little-endian; use the
 * put/get helpers rather than C structs.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1PROTO_H
#define W1PROTO_H

#include <stdint.h>

#define W1_PROTO_VERSION 1

enum w1_msg {
	W1_ACK = 0x00,
	W1_HELLO = 0x01,
	W1_HELLO_RSP = 0x02,
	W1_TIME_SYNC = 0x10,
	W1_BATTERY = 0x11,
	W1_IMU_EVENT = 0x12,
	W1_IMU_SAMPLES = 0x13,
	W1_IMU_STREAM_CTRL = 0x14,
	W1_TOUCH_EVENT = 0x15,
	W1_HAPTIC = 0x16,
	W1_BACKLIGHT = 0x17,
	W1_WEATHER = 0x18,
	W1_BUTTONS = 0x19,
	W1_BIOMETRICS = 0x1A,
	W1_ENVIRONMENT = 0x1B,
	W1_ACTIVITY = 0x1C,
	W1_CROWN = 0x1D,
	W1_BLE_RX = 0x20,
	W1_BLE_TX = 0x21,
	W1_NOTIFICATION = 0x22,
	W1_NOTIFY_ACTION = 0x23,
	W1_MUSIC = 0x24,
	W1_FIND_PHONE = 0x25,
	W1_NOTIFY_DELETE = 0x26,   /* rev 1.18: E->F id u32, the phone took it away */
	W1_PWR_DOWN_REQ = 0x30,
	W1_PWR_DOWN_ACK = 0x31,
	W1_SLEEP_REQ = 0x32,
	W1_HEARTBEAT = 0x33,
	W1_BOOT_SELECT = 0x34,
	W1_CONSOLE_START = 0x35,
	W1_SAVE_CHUNK = 0x36,
	W1_LOG = 0x40,
	W1_ERROR = 0x7F,
};

enum w1_ack_status {
	W1_ACK_OK = 0,
	W1_ACK_UNKNOWN = 1,
	W1_ACK_BUSY = 2,
	W1_ACK_BAD_IMAGE_ID = 3,
	W1_ACK_BAD_IMAGE = 4,
};

/* HELLO.stage */
enum { W1_STAGE_ROM = 0, W1_STAGE_KERNEL = 1, W1_STAGE_APP = 2 };
/* HELLO_RSP.boot_slot */
enum { W1_SLOT_A = 0, W1_SLOT_B = 1, W1_SLOT_GOLDEN = 2, W1_SLOT_CONSOLE = 3 };
/* TOUCH_EVENT.event; x and y are panel pixels / 2 (0..232: a u8 cannot
 * hold 466, and every window starts on an even pixel anyway) */
enum {
	W1_TOUCH_DOWN = 1, W1_TOUCH_UP, W1_TOUCH_MOVE, W1_TOUCH_LONG,
	W1_SWIPE_UP, W1_SWIPE_DOWN, W1_SWIPE_LEFT, W1_SWIPE_RIGHT,
};
/* NOTIFICATION.id of an incoming call (kind 2); NOTIFY_DELETE with it
 * when the call is answered, rejected or ends (rev 1.18) */
#define W1_CALL_ID 0xFFFFFFFEu
/* MUSIC (E->F).state (rev 1.18) */
enum { W1_MUSIC_STOPPED = 0, W1_MUSIC_PLAYING = 1, W1_MUSIC_PAUSED = 2 };

/* HAPTIC.repeat: 255 = until a HAPTIC with repeat 254 (rev 1.18) */
#define W1_HAPTIC_FOREVER_REPEAT 255
#define W1_HAPTIC_STOP_REPEAT    254

/* PWR_DOWN_REQ.reason */
enum {
	W1_PWR_BATTERY = 1, W1_PWR_SLEEP, W1_PWR_USER, W1_PWR_OTA, W1_PWR_SWAP,
	W1_PWR_EXIT_CONSOLE,
};

/* payload lengths of the fixed-size messages */
#define W1_HELLO_LEN       10   /* stage, sysctl_version u32, image_id u32, proto */
#define W1_HELLO_RSP_LEN   15   /* slot, esp_fw u32, unix_ms u64, wake, proto */
#define W1_TIME_SYNC_LEN   10   /* unix_ms u64, tz_offset_min i16 */
#define W1_TOUCH_EVENT_LEN 7    /* event, x, y, t_ms u32 */
#define W1_HEARTBEAT_LEN   5    /* uptime_s u32, load_pct */
#define W1_PWR_DOWN_REQ_LEN 3   /* reason, grace_ms u16 */
#define W1_BATTERY_LEN     4    /* mv u16, soc_pct, flags */

/* four-character image IDs, as the header's image_id: "HOME" -> 'H' first */
#define W1_ID(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | \
			   (uint32_t)(d) << 24)

static inline void w1_put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void w1_put32(uint8_t *p, uint32_t v)
{
	w1_put16(p, (uint16_t)v);
	w1_put16(p + 2, (uint16_t)(v >> 16));
}
static inline void w1_put64(uint8_t *p, uint64_t v)
{
	w1_put32(p, (uint32_t)v);
	w1_put32(p + 4, (uint32_t)(v >> 32));
}
static inline uint16_t w1_get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t w1_get32(const uint8_t *p)
{
	return (uint32_t)w1_get16(p) | (uint32_t)w1_get16(p + 2) << 16;
}
static inline uint64_t w1_get64(const uint8_t *p)
{
	return (uint64_t)w1_get32(p) | (uint64_t)w1_get32(p + 4) << 32;
}

/* civil date from days since 1970-01-01 (H. Hinnant's algorithm), for
 * showing TIME_SYNC's unix_ms without a C library's gmtime */
struct w1_date {
	int year;
	uint8_t month, day, wday;   /* 1..12, 1..31, 0 = Sunday */
};
static inline struct w1_date w1_date_from_days(int32_t z)
{
	struct w1_date d;
	int32_t era, doe, yoe, doy, mp;

	d.wday = (uint8_t)((z % 7 + 11) % 7);        /* 1970-01-01 was a Thursday */
	z += 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = z - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d.day = (uint8_t)(doy - (153 * mp + 2) / 5 + 1);
	d.month = (uint8_t)(mp < 10 ? mp + 3 : mp - 9);
	d.year = (int)(yoe + era * 400 + (d.month <= 2));
	return d;
}

#endif
