/*
 * test_voice.c — esp32/w1esp/w1_voice.c and the phone's answer to a web
 * request (w1_gb.c) on the PC (`make esp_host_test`). Writes two request
 * lines (speech and text) to the file named on the command line, for a
 * JSON check of what Gadgetbridge would receive.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "w1_voice.h"
#include "w1_gb.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct w1_gb_msg got;
static int n_got;
static void on_msg(void *ctx, const struct w1_gb_msg *m)
{
	(void)ctx;
	got = *m;
	n_got++;
}

int main(int argc, char **argv)
{
	/* mu-law: the standard's fixed points, every code back to itself,
	 * and every sample within its step */
	CHECK(w1_ulaw_decode(0xFF) == 0 && w1_ulaw_decode(0x80) == 32124 && w1_ulaw_decode(0x00) == -32124);
	CHECK(w1_ulaw(0) == 0xFF && w1_ulaw(32767) == 0x80 && w1_ulaw(-32768) == 0x00);
	for (int u = 0; u < 256; u++) {
		if (u != 0x7F) {                   /* -0 and +0 are one sample */
			CHECK(w1_ulaw(w1_ulaw_decode((uint8_t)u)) == u);
		}
	}
	{
		int worst = 0;

		for (int s = -32768; s < 32768; s += 7) {
			int d = abs(w1_ulaw_decode(w1_ulaw((int16_t)s)) - s);
			int step = abs(s) / 16 + 8;

			if (d > step) {
				worst++;
			}
		}
		CHECK(worst == 0);
	}

	/* two microphones' 32-bit slots to one 16-bit sample */
	{
		int32_t fr[4] = {0x12340000 << 0, 0x12340000, -0x20000000, 0};
		int16_t o[2];

		w1_voice_mono(fr, 2, o);
		CHECK(o[0] == 0x1234 && o[1] == -0x1000);
	}

	/* the request lines */
	{
		static int16_t pcm[16000];
		static char line[40000];
		size_t n;
		FILE *f = argc > 1 ? fopen(argv[1], "w") : NULL;

		for (int i = 0; i < 16000; i++) {
			pcm[i] = (int16_t)((i * 37) % 20000 - 10000);
		}
		n = w1_voice_request(line, sizeof(line), "http://100.84.21.105:8090", "tok", "w1v1", pcm, 16000, NULL);
		CHECK(n > 21000 && n < w1_voice_req_size(16000) && line[n - 1] == '\n' && strlen(line) == n);
		{
			const char *pre = "{\"t\":\"http\",\"id\":\"w1v1\",\"url\":\"http://100.84.21.105:8090/chat\"";

			CHECK(strncmp(line, pre, strlen(pre)) == 0);
		}
		if (f) {
			fputs(line, f);
		}
		CHECK(w1_voice_request(line, 1000, "http://x", "tok", "w1v2", pcm, 16000, NULL) == 0);   /* too small */
		n = w1_voice_request(line, sizeof(line), "http://100.84.21.105:8090", "tok", "w1v3", NULL, 0,
				     "make me a game");
		CHECK(n > 0 && strstr(line, "\\\"text\\\":\\\"make me a game\\\"") != NULL);
		if (f) {
			fputs(line, f);
		}
		CHECK(w1_voice_request(line, sizeof(line), "http://x", "tok", "w1v4", NULL, 0, "say \"hi\"") == 0);
		n = w1_voice_call(line, sizeof(line), "http://x", "tok", "w1v5", "/task/3", NULL);
		CHECK(n > 0 && strstr(line, "\"url\":\"http://x/task/3\"") && !strstr(line, "POST"));
		if (f) {
			fputs(line, f);
		}
		n = w1_voice_call(line, sizeof(line), "http://x", "tok", "w1v6", "/summary", "{\"job\":3}");
		CHECK(n > 0 && strstr(line, "\"body\":\"{\\\"job\\\":3}\""));
		if (f) {
			fputs(line, f);
			fclose(f);
		}
	}

	/* the gateway's answers */
	{
		struct w1_voice_reply r;

		CHECK(w1_voice_parse("{\"reply\": \"Hi! \\u00c7ok iyi.\", \"job\": null, \"heard\": \"merhaba\"}", &r));
		CHECK(strcmp(r.reply, "Hi! \xc3\x87ok iyi.") == 0 && strcmp(r.heard, "merhaba") == 0 && r.job == 0);
		CHECK(w1_voice_parse("{\"reply\": \"I'm waking my big brother.\", \"job\": 3}", &r) && r.job == 3);
		CHECK(w1_voice_parse("{\"id\": 3, \"state\": \"done\", \"rc\": 0, \"log\": [\"x\"], \"secs\": 66}", &r));
		CHECK(strcmp(r.state, "done") == 0 && r.job == 3);
		CHECK(!w1_voice_parse("{\"error\": \"token\"}", &r));
	}

	/* the phone's answer to the request, through the Gadgetbridge parser */
	{
		static struct w1_gb g;
		const char *in = "\x10GB({\"t\":\"http\",\"id\":\"w1v1\",\"resp\":"
				 "\"{\\\"reply\\\": \\\"Hello!\\\", \\\"job\\\": null, \\\"heard\\\": \\\"hi\\\"}\"})\n";
		struct w1_voice_reply r;

		w1_gb_init(&g);
		CHECK(w1_gb_input(&g, (const uint8_t *)in, strlen(in), on_msg, NULL) == 0 && n_got == 1);
		CHECK(got.kind == W1_GB_HTTP && strcmp(got.hid, "w1v1") == 0);
		CHECK(w1_voice_parse(got.resp, &r) && strcmp(r.reply, "Hello!") == 0 && strcmp(r.heard, "hi") == 0);
	}

	printf("voice: %d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("test_voice: TEST PASSED\n");
	}
	return fails != 0;
}
