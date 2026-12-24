/*
 * w1_esp.h — the ESP32-S3's job towards the FPGA, as plain C with no ESP-IDF
 * in it, so it runs the same on the watch (esp32/src, the Zephyr app), in the
 * PC tests (tests/esp32) and against the simulated SoC (tb/esp_fw_dpi.sv):
 *
 *  - the FPGA configuration sequence (SYSTEM_CONTRACT.md §8): power, reset,
 *    the bitstream from NAND over SSPI with its CRC, DONE, the bus handover;
 *  - slot selection and failed-boot counting (§9.3);
 *  - the power state machine (§11): CONFIG -> BOOTING -> RUN -> SHUTDOWN ->
 *    OFF, with the boot deadlines and the heartbeat watchdog;
 *  - the link (§10, common/w1link): HELLO_RSP, TIME_SYNC, and passing other
 *    messages to and from the rest of the firmware;
 *  - console sessions (§13.2): a game from the assets index (common/w1assets)
 *    played on its console image, its save from `csave` sent in and the new
 *    one written back (common/w1save), then home again.
 *
 * Everything that touches hardware goes through struct w1_esp_hal.
 * One caller at a time.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_ESP_H
#define W1_ESP_H

#include <stdbool.h>
#include <stdint.h>
#include "w1link.h"
#include "w1proto.h"
#include "w1_assets.h"
#include "w1save.h"

/* contract §9.2 partitions (byte offsets) */
#define W1_NAND_PAGE      4096u
#define W1_NAND_BLOCK     (64u * W1_NAND_PAGE)
#define W1_PART_BIT_GOLDEN 0x00100000u
#define W1_PART_BIT_A     0x00500000u
#define W1_PART_BIT_B     0x00900000u
#define W1_PART_FW_A      0x00D00000u
#define W1_PART_FW_B      0x01100000u
#define W1_PART_BIT_APPS  0x04000000u
#define W1_PART_SIZE      0x00400000u

/* contract §9.4 */
#define W1_IMAGE_MAGIC    0x4D493157u
enum { W1_IMG_HOME = 1, W1_IMG_FIRMWARE = 2, W1_IMG_ASSETS = 3, W1_IMG_CONSOLE = 4 };

struct w1_image_hdr {
	uint32_t magic;
	uint16_t header_version, image_type;
	uint32_t length, crc32, generation, version, flags, load_addr, entry, image_id;
};

/* 0, or why the 64 bytes are not a valid header */
const char *w1_image_parse(const uint8_t raw[64], struct w1_image_hdr *h);
uint32_t w1_crc32(uint32_t crc, const void *b, uint32_t n);   /* start with 0 */

/* §9.3, kept by the ESP32 in its NVS */
struct w1_slot_state {
	uint8_t active;
	uint8_t attempts[2];
	uint8_t bad[2];
};
#define W1_MAX_ATTEMPTS 3
/* W1_SLOT_A, W1_SLOT_B or W1_SLOT_GOLDEN */
int w1_slot_pick(const struct w1_slot_state *s, const bool valid[2], const uint32_t gen[2]);
void w1_slot_failed(struct w1_slot_state *s, int slot);
void w1_slot_ok(struct w1_slot_state *s, int slot);

enum w1_state { W1_OFF, W1_CONFIG, W1_BOOTING, W1_RUN, W1_SHUTDOWN };

/* deadlines, ms (§8, §11); the simulation can stretch them */
struct w1_esp_timing {
	uint32_t rails_ms;        /* 5: after FPGA_PWR_EN */
	uint32_t init_ms;         /* 60: after RECONFIG_N, UG704: READY up to 23 ms, then
	                           * the package's MSPI attempt (32 ms) before SSPI */
	uint32_t done_ms;         /* 200: DONE after the bitstream */
	uint32_t hello0_ms;       /* 500: HELLO(stage 0) after DONE */
	uint32_t hello2_ms;       /* 2000: HELLO(stage 2) after HELLO(stage 0) */
	uint32_t heartbeat_ms;    /* 5000: five missed 1 s heartbeats */
	uint32_t grace_ms;        /* 2000: PWR_DOWN_REQ's grace_ms */
};
extern const struct w1_esp_timing w1_esp_timing_default;

struct w1_esp_hal {
	void *ctx;
	uint32_t (*now_ms)(void *ctx);
	void (*sleep_ms)(void *ctx, uint32_t ms);
	/* wall clock: unix ms (0 if not known yet) and the zone offset */
	uint64_t (*unix_ms)(void *ctx);
	int16_t (*tz_offset_min)(void *ctx);
	/* §7.3: on = pins safe, then FPGA_PWR_EN = 1 with the ESP as the NAND /
	 * SSPI master; off = every switched-domain pin low or high-Z, then
	 * FPGA_PWR_EN = 0 */
	void (*fpga_power)(void *ctx, bool on);
	void (*fpga_reconfig)(void *ctx);           /* RECONFIG_N low >= 1 ms, release */
	bool (*fpga_done)(void *ctx);
	/* raw NAND: one page (4096 bytes) of data, and the factory bad mark */
	int (*nand_read_page)(void *ctx, uint32_t page, uint8_t *buf);
	bool (*nand_block_bad)(void *ctx, uint32_t block);
	/* writing (console saves, only while the FPGA is off): 0 or <0; NULL
	 * means saves are not kept */
	int (*nand_program_page)(void *ctx, uint32_t page, const uint8_t *buf);
	int (*nand_erase_block)(void *ctx, uint32_t block);
	void (*nand_mark_bad)(void *ctx, uint32_t block);
	/* the Gowin SSPI configuration: begin, the bitstream in pieces, end.
	 * ok = false: the CRC did not match, configure nothing. A HAL may keep
	 * the pieces and send them all at sspi_end (the ESP32 must: the NAND
	 * shares the bus, and write-SRAM holds SSPI's CS low throughout) */
	int (*sspi_begin)(void *ctx);
	int (*sspi_write)(void *ctx, const uint8_t *b, uint32_t n);
	int (*sspi_end)(void *ctx, bool ok);
	/* §7.2 step 6: every ESP NAND / SSPI pin to high-Z, UART1 up */
	void (*bus_release)(void *ctx);
	void (*uart_write)(void *ctx, const uint8_t *b, size_t n);
	/* NVS */
	void (*save_slots)(void *ctx, const struct w1_slot_state *s);
	/* a message for the rest of the firmware (BACKLIGHT, HAPTIC, LOG, ...);
	 * returns the ACK status. NULL: everything is W1_ACK_UNKNOWN */
	uint8_t (*message)(void *ctx, uint8_t type, const uint8_t *p, uint16_t len);
	/* the state changed (and the FPGA's power is off after W1_OFF) */
	void (*state)(void *ctx, enum w1_state s, const char *why);
	void (*log)(void *ctx, const char *msg);
};

/* a game being played on a console image (§13.2) */
struct w1_esp_game {
	uint32_t asset;           /* asset_id */
	bool pending;             /* asked for; the next power-on starts it */
	bool active;              /* its console image is booting or running */
	bool back_home;           /* after it: boot HOME (else stay off: Lite mode) */
	bool started;             /* CONSOLE_START sent */
	bool exiting, got_last;   /* PWR_DOWN_REQ sent; the save's last chunk came */
	bool save_bad;            /* a save chunk was missed, out of order, or overflowed */
	uint32_t nand_off, len;   /* where the game is (physical byte offset), its size */
	uint32_t save_len, save_sent, save_got, save_expect;
};

struct w1_esp {
	const struct w1_esp_hal *hal;
	struct w1_esp_timing t;
	struct w1link link;
	struct w1_slot_state slots;
	enum w1_state st;
	int slot;                 /* booting / running slot */
	uint32_t console_part;    /* BOOT_SELECT: console image's partition, 0 = none */
	uint32_t console_ids[16]; /* image_id of each bit_apps slot, 0 = empty */
	uint8_t shutdown_reason;
	uint8_t todo;             /* work left by a received frame */
	uint8_t wake_reason;
	uint8_t stage;            /* last HELLO stage seen; 0xFF = none */
	uint32_t t_mark;          /* when the current deadline started */
	uint32_t hb_ms;           /* last HEARTBEAT */
	uint32_t heartbeats;
	uint32_t esp_fw_version;
	struct w1_asset assets[W1_ASSETS_MAX];   /* the assets index, as last read */
	int n_assets;
	struct w1_esp_game game;
	uint8_t *save_buf;        /* a console save in and out (set by the firmware) */
	uint32_t save_cap;
	struct w1save csave;
	uint8_t page[W1_NAND_PAGE];
};

void w1_esp_init(struct w1_esp *e, const struct w1_esp_hal *hal,
		 const struct w1_slot_state *saved, uint32_t esp_fw_version);
/* OFF -> CONFIG -> BOOTING (blocking while the bitstream streams), with the
 * slot chosen by §9.3; on a configuration failure, the next slot. Returns
 * false if nothing would configure (the FPGA is left off). */
bool w1_esp_power_on(struct w1_esp *e, uint8_t wake_reason);
/* received UART1 bytes */
void w1_esp_rx(struct w1_esp *e, const uint8_t *b, size_t n);
/* retransmissions and deadlines; call every few ms */
void w1_esp_poll(struct w1_esp *e);
/* RUN -> SHUTDOWN: PWR_DOWN_REQ, then off on PWR_DOWN_ACK or after grace */
void w1_esp_shutdown(struct w1_esp *e, uint8_t reason);
/* a message to the FPGA (RUN only); 0, or -1 if not running or queue full */
int w1_esp_send(struct w1_esp *e, uint8_t type, const void *p, uint16_t len);
/* the assets index and the console images, read now if the FPGA is off
 * (its rail up for the read only), else as read at the last power-on: HOME
 * on the ESP32 lists its games from e->assets. Returns e->n_assets */
int w1_esp_scan_games(struct w1_esp *e);
/* play a game from the assets index on its console image. The FPGA's
 * current image is shut down first; the game starts at the next power-on,
 * and when it ends (w1_esp_exit_game, or the FPGA's own BOOT_SELECT) its
 * save is written to csave and HOME boots again if back_home, else the FPGA
 * stays off. 0, or -1 if a game is already being played or asked for */
int w1_esp_play(struct w1_esp *e, uint32_t asset_id, bool back_home);
/* leave the game: PWR_DOWN_REQ (exit console); the save comes back */
void w1_esp_exit_game(struct w1_esp *e);
/* a game is running on the FPGA (touch then means its buttons) */
bool w1_esp_in_game(const struct w1_esp *e);
/* where a console save goes in and out: at least the largest cartridge RAM
 * plus 14 (128 KB + 14); without one, games start without their saves */
void w1_esp_set_save_buffer(struct w1_esp *e, uint8_t *buf, uint32_t cap);
/* the wall clock was set or the zone changed: TIME_SYNC */
void w1_esp_time_changed(struct w1_esp *e);
const char *w1_esp_state_name(enum w1_state s);

#endif
