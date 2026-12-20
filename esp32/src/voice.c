/*
 * voice.c — the watch's voice (docs/watch1/AI.md, docs/watch1/AGENT.md):
 *
 *  * offline commands: the int8 network of common/w1kws (w1_kws.c) with the
 *    22-class model built in (tools/kws_c_model.py at build time);
 *  * the two brothers on the PC: speech or text sent as a Gadgetbridge web
 *    request (w1_voice.c) through the phone to the PC's gateway; the answer
 *    comes back the same way and shows on the face. A job handed to the big
 *    brother is followed every 10 s until it ends, then summarised.
 *
 * Shell (until the button and the microphone path are tried on the board):
 *   kws                 run and time the model's test clips
 *   agent url URL       the gateway, e.g. http://100.84.21.105:8090
 *   agent token TOKEN   its token (~/.config/brother/token on the PC)
 *   agent ask WORDS     send text
 *   agent say [SECS]    record (at most 5 s) and send the speech
 * The URL and token are kept in RAM only, for now.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/multi_heap/shared_multi_heap.h>
#include "w1_kws.h"
#include "w1_voice.h"
#include "w1_gb.h"
#include "lite.h"
#include "mic.h"
#include "phone.h"
#include "voice.h"

LOG_MODULE_REGISTER(w1_voice, LOG_LEVEL_INF);

extern const struct w1_kws_model w1_kws_model;
extern const int8_t *const w1_kws_model_clip_x;
extern const uint8_t *const w1_kws_model_clip_y;
extern const int w1_kws_model_n_clips;

/* ---- offline commands ---- */

static int cmd_kws(const struct shell *sh, size_t argc, char **argv)
{
	const struct w1_kws_model *m = &w1_kws_model;
	uint32_t hz = sys_clock_hw_cycles_per_sec(), best = UINT32_MAX, total = 0;
	int right = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	for (int i = 0; i < w1_kws_model_n_clips; i++) {
		uint32_t t0 = k_cycle_get_32();
		struct w1_kws_result r = w1_kws_classify(m, w1_kws_model_clip_x + i * W1_KWS_N_IN, NULL);
		uint32_t dt = k_cycle_get_32() - t0;
		int want = w1_kws_model_clip_y[i];

		total += dt;
		best = dt < best ? dt : best;
		right += r.cls == want;
		shell_print(sh, "clip %2d: %-10s %s (want %s), %u us", i, m->names[r.cls],
			    r.cls == want ? "right" : "WRONG", m->names[want],
			    (unsigned)((uint64_t)dt * 1000000u / hz));
	}
	shell_print(sh, "kws: %d of %d right; %u us an inference on average, %u at best (%u cycles/s)",
		    right, w1_kws_model_n_clips,
		    (unsigned)((uint64_t)total * 1000000u / hz / (uint32_t)w1_kws_model_n_clips),
		    (unsigned)((uint64_t)best * 1000000u / hz), hz);
	return 0;
}

SHELL_CMD_REGISTER(kws, NULL, "voice commands: run and time the model's test clips", cmd_kws);

/* ---- the two brothers ---- */

#define SAY_MAX_S 5
static char url[96], token[64];
static char *line;                  /* a request line (in PSRAM: speech is ~110 KB) */
static size_t line_cap;
static uint32_t seq;
static char pending[16];            /* the request waiting for its answer */
static int32_t job;                 /* a job being followed */
static struct k_work_delayable poll_work;

static bool ready(const struct shell *sh)
{
	if (!url[0] || !token[0]) {
		shell_error(sh, "set the gateway first: agent url URL, agent token TOKEN");
		return false;
	}
	if (!line) {
		line_cap = w1_voice_req_size(SAY_MAX_S * W1_VOICE_RATE);
		line = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, line_cap);
		if (!line) {
			shell_error(sh, "no PSRAM for the request");
			return false;
		}
	}
	return true;
}

static bool send(size_t n)
{
	if (n == 0) {
		LOG_ERR("request did not fit");
		return false;
	}
	LOG_INF("request %s to the phone, %u bytes", pending, (unsigned)n);
	return phone_send(line, n);
}

static void next_id(void)
{
	snprintf(pending, sizeof(pending), "w1v%u", (unsigned)++seq);
}

/* a job's state, every 10 s until it ends */
static void poll_job(struct k_work *w)
{
	ARG_UNUSED(w);
	if (job && line) {
		char path[24];

		next_id();
		snprintf(path, sizeof(path), "/task/%d", (int)job);
		send(w1_voice_call(line, line_cap, url, token, pending, path, NULL));
	}
}

void voice_http(const struct w1_gb_msg *m)
{
	static struct w1_voice_reply r;

	if (strcmp(m->hid, pending) != 0) {
		LOG_WRN("an answer to %s, not to %s", m->hid, pending);
		return;
	}
	pending[0] = 0;
	if (m->err[0] || !w1_voice_parse(m->resp, &r)) {
		LOG_ERR("the gateway did not answer: %s", m->err[0] ? m->err : m->resp);
		lite_notify("PC", "No answer", m->err[0] ? m->err : "The gateway did not answer.");
		return;
	}
	if (r.state[0]) {                        /* a job's state */
		if (strcmp(r.state, "running") == 0) {
			k_work_schedule(&poll_work, K_SECONDS(10));
		} else {
			char body[24];

			LOG_INF("job %d %s", (int)job, r.state);
			next_id();
			snprintf(body, sizeof(body), "{\"job\":%d}", (int)job);
			job = 0;
			send(w1_voice_call(line, line_cap, url, token, pending, "/summary", body));
		}
		return;
	}
	LOG_INF("heard \"%s\": %s", r.heard, r.reply);
	lite_notify("PC", r.heard[0] ? r.heard : "", r.reply);
	if (r.job) {
		job = r.job;
		k_work_schedule(&poll_work, K_SECONDS(10));
	}
}

static int cmd_url(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	snprintf(url, sizeof(url), "%s", argv[1]);
	shell_print(sh, "gateway %s", url);
	return 0;
}

static int cmd_token(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	snprintf(token, sizeof(token), "%s", argv[1]);
	shell_print(sh, "token set");
	return 0;
}

static int cmd_ask(const struct shell *sh, size_t argc, char **argv)
{
	char text[256];
	size_t n = 0;

	if (!ready(sh)) {
		return -1;
	}
	for (size_t i = 1; i < argc && n < sizeof(text) - 1; i++) {
		n += (size_t)snprintf(text + n, sizeof(text) - n, "%s%s", i > 1 ? " " : "", argv[i]);
	}
	next_id();
	if (!send(w1_voice_request(line, line_cap, url, token, pending, NULL, 0, text))) {
		shell_error(sh, "not sent (no phone, or the text has a quote in it)");
		return -1;
	}
	shell_print(sh, "sent; the answer comes on the face");
	return 0;
}

static int cmd_say(const struct shell *sh, size_t argc, char **argv)
{
	static int16_t *pcm;
	size_t n;
	int secs = argc > 1 ? atoi(argv[1]) : 3, r;

	if (!ready(sh)) {
		return -1;
	}
	if (secs < 1 || secs > SAY_MAX_S) {
		secs = 3;
	}
	if (!pcm) {
		pcm = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, SAY_MAX_S * W1_VOICE_RATE * sizeof(int16_t));
		if (!pcm) {
			shell_error(sh, "no PSRAM for the recording");
			return -1;
		}
	}
	shell_print(sh, "listening for %d s", secs);
	r = mic_record(pcm, (size_t)secs * W1_VOICE_RATE, &n);
	if (r != 0 || n == 0) {
		shell_error(sh, "no recording (%d)", r);
		return -1;
	}
	next_id();
	if (!send(w1_voice_request(line, line_cap, url, token, pending, pcm, n, NULL))) {
		shell_error(sh, "not sent (no phone?)");
		return -1;
	}
	shell_print(sh, "sent %u samples; the answer comes on the face", (unsigned)n);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(agent_cmds,
	SHELL_CMD_ARG(url, NULL, "the gateway: agent url http://ADDRESS:8090", cmd_url, 2, 0),
	SHELL_CMD_ARG(token, NULL, "the gateway's token", cmd_token, 2, 0),
	SHELL_CMD_ARG(ask, NULL, "send text: agent ask WORDS", cmd_ask, 2, 30),
	SHELL_CMD_ARG(say, NULL, "record and send speech: agent say [SECS]", cmd_say, 1, 1),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(agent, &agent_cmds, "the two brothers on the PC, through the phone", NULL);

static int voice_init(void)
{
	k_work_init_delayable(&poll_work, poll_job);
	return 0;
}

SYS_INIT(voice_init, APPLICATION, 90);
