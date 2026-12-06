/*
 * pokeview.c — play the PC port in a window: starts the game with --live,
 * shows its frames at 3x, plays its sound and sends the keys (SDL2).
 * Build: gcc -O2 -o pokeview pokeview.c -lSDL2. Run: pokeview GAME [args].
 * Keys: X or Space = A, Z = B, Return = START, Backspace = SELECT, arrows, A = L,
 * S = R, Escape quits.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), in two
 * rounds (the first used SDL calls that do not exist); in review: the
 * game's argument list (no program name, no NULL), a software renderer
 * when there is no GPU one, an 80 ms sound cushion (it clicked when fed just
 * in time), Space as a second A, the sound converted to 48 kHz 16-bit here
 * with a low-pass (the system's resampler made it buzz).
 * SPDX-License-Identifier: Apache-2.0
 */

#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <SDL2/SDL.h>

#include "port_live.h"

static struct PortLive *pl = NULL;
static int shm_fd = -1;
static char shm_path[256];
static pid_t game_pid = -1;
static int cleanup_done = 0;
static SDL_AudioDeviceID audio_dev = 0;

static void cleanup(void)
{
    if (cleanup_done)
        return;
    cleanup_done = 1;

    if (pl)
        pl->quit = 1;

    if (audio_dev != 0) {
        SDL_PauseAudioDevice(audio_dev, 1);
        SDL_CloseAudioDevice(audio_dev);
        audio_dev = 0;
    }

    if (game_pid > 0) {
        int status = 0;
        int waited = 0;
        int r;

        while (waited < 1000) {
            r = waitpid(game_pid, &status, WNOHANG);
            if (r != 0)
                break;
            SDL_Delay(1);
            ++waited;
        }

        if (r == 0) {
            kill(game_pid, SIGKILL);
            waitpid(game_pid, &status, 0);
        }
    }

    if (pl)
        munmap(pl, (size_t)sizeof(struct PortLive));

    if (shm_fd >= 0)
        close(shm_fd);

    if (shm_path[0])
        unlink(shm_path);
}

static void die(const char *msg)
{
    fprintf(stderr, "pokeview: %s: %s\n", msg, strerror(errno));
    cleanup();
    SDL_Quit();
    exit(1);
}

static void make_shm(void)
{
    pid_t pid = getpid();
    snprintf(shm_path, sizeof(shm_path), "/dev/shm/pokeview-%d", (int)pid);

    shm_fd = open(shm_path, O_CREAT | O_RDWR | O_TRUNC, 0600);
    if (shm_fd < 0)
        die("open shm");

    if (ftruncate(shm_fd, (off_t)sizeof(struct PortLive)) < 0)
        die("ftruncate shm");

    void *m = mmap(NULL, (size_t)sizeof(struct PortLive),
                   PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (m == MAP_FAILED)
        die("mmap shm");

    pl = (struct PortLive *)m;
    memset(pl, 0, (size_t)sizeof(struct PortLive));
    __sync_synchronize();
}

static void spawn_game(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: pokeview GAME [game arguments...]\n");
        cleanup();
        SDL_Quit();
        exit(1);
    }

    game_pid = fork();
    if (game_pid < 0)
        die("fork");

    if (game_pid == 0) {
        /* GAME, its arguments, --live FILE, NULL */
        char **args = (char **)malloc((size_t)(argc + 2) * sizeof(char *));
        int n = 0;
        if (!args)
            _exit(1);

        for (int i = 1; i < argc; ++i)
            args[n++] = argv[i];
        args[n++] = "--live";
        args[n++] = shm_path;
        args[n] = NULL;

        execvp(argv[1], args);
        _exit(127);
    }
}

/* The game's sound is 8-bit at about 13 379 Hz, as the GBA's. Handing that
 * rate to the system leaves its resampler to deal with it, and a cheap one
 * leaves metallic, buzzing images above 6.7 kHz (the GBA's own output goes
 * through an analog filter). So it is converted here to 16-bit at 48 kHz:
 * linear interpolation, then a one-pole low-pass at about 7 kHz. */
#define OUT_RATE 48000u
static uint32_t to_device(const struct PortLive *p, uint32_t read, uint32_t n, uint32_t rate,
                          int16_t *out, uint32_t max_out)
{
    static double pos, prevL, prevR, yL, yR;
    const double a = 0.60;                    /* 1 - exp(-2 pi 7000 / 48000) */
    const double step = (double)rate / OUT_RATE;
    uint32_t k = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = (read + i) & (PORT_LIVE_AUDIO - 1u);
        double curL = p->audio[idx][0] * 256.0, curR = p->audio[idx][1] * 256.0;
        while (pos < 1.0 && k < max_out) {
            yL += a * (prevL + (curL - prevL) * pos - yL);
            yR += a * (prevR + (curR - prevR) * pos - yR);
            out[2 * k] = (int16_t)yL;
            out[2 * k + 1] = (int16_t)yR;
            k++;
            pos += step;
        }
        pos -= 1.0;
        prevL = curL;
        prevR = curR;
    }
    return k;
}

static uint16_t read_keys(void)
{
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    uint16_t k = 0;

    if (ks[SDL_SCANCODE_X] || ks[SDL_SCANCODE_SPACE])
        k |= 1u << 0;
    if (ks[SDL_SCANCODE_Z])
        k |= 1u << 1;
    if (ks[SDL_SCANCODE_BACKSPACE])
        k |= 1u << 2;
    if (ks[SDL_SCANCODE_RETURN])
        k |= 1u << 3;
    if (ks[SDL_SCANCODE_RIGHT])
        k |= 1u << 4;
    if (ks[SDL_SCANCODE_LEFT])
        k |= 1u << 5;
    if (ks[SDL_SCANCODE_UP])
        k |= 1u << 6;
    if (ks[SDL_SCANCODE_DOWN])
        k |= 1u << 7;
    if (ks[SDL_SCANCODE_S])
        k |= 1u << 8;
    if (ks[SDL_SCANCODE_A])
        k |= 1u << 9;

    return k;
}

static void update_texture(SDL_Texture *tex, uint16_t *texbuf)
{
    for (int y = 0; y < 160; ++y) {
        for (int x = 0; x < 240; ++x) {
            uint16_t c = pl->pix[y][x];
            uint16_t r = (uint16_t)(c & 31u);
            uint16_t g = (uint16_t)((c >> 5) & 31u);
            uint16_t b = (uint16_t)((c >> 10) & 31u);

            texbuf[y * 240 + x] = (uint16_t)((r << 11) | (g << 6) | b);
        }
    }

    SDL_UpdateTexture(tex, NULL, texbuf, 240 * 2);
}

static void present(SDL_Renderer *renderer, SDL_Texture *tex)
{
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, tex, NULL, NULL);
    SDL_RenderPresent(renderer);
}

int main(int argc, char **argv)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "pokeview: SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    make_shm();
    spawn_game(argc, argv);

    printf("keys: X or Space = A, Z = B, Return = START, Backspace = SELECT, arrows, A = L, S = R, Esc = quit\n");

    SDL_Window *window = SDL_CreateWindow(
        "Pokémon Emerald  -  X/Space = A, Z = B, Enter = Start, Backspace = Select, arrows, A = L, S = R, Esc = quit",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        720,
        480,
        SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        fprintf(stderr, "pokeview: CreateWindow failed: %s\n", SDL_GetError());
        cleanup();
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(
        window,
        -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if (!renderer)                      /* no GPU renderer: SDL's software one */
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        fprintf(stderr, "pokeview: CreateRenderer failed: %s\n", SDL_GetError());
        cleanup();
        SDL_Quit();
        return 1;
    }

    SDL_RenderSetLogicalSize(renderer, 240, 160);

    SDL_Texture *tex = SDL_CreateTexture(
        renderer,
        SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING,
        240,
        160
    );
    if (!tex) {
        fprintf(stderr, "pokeview: CreateTexture failed: %s\n", SDL_GetError());
        cleanup();
        SDL_Quit();
        return 1;
    }

    uint16_t *texbuf = (uint16_t *)malloc(240u * 160u * sizeof(uint16_t));
    if (!texbuf) {
        fprintf(stderr, "pokeview: malloc failed\n");
        cleanup();
        SDL_Quit();
        return 1;
    }

    uint32_t last_frame = 0;
    int running = 1;

    while (running) {
        SDL_Event ev;
        int new_event = 0;
        int new_frame = 0;
        int new_audio = 0;

        while (SDL_PollEvent(&ev)) {
            new_event = 1;

            if (ev.type == SDL_QUIT) {
                cleanup();
                running = 0;
                break;
            }

            if (ev.type == SDL_KEYDOWN &&
                ev.key.keysym.sym == SDLK_ESCAPE) {
                cleanup();
                running = 0;
                break;
            }
        }

        if (!running)
            break;

        pl->keys = read_keys();

        uint32_t f = pl->frame;
        if (f != last_frame) {
            last_frame = f;
            update_texture(tex, texbuf);
            present(renderer, tex);
            new_frame = 1;
        }

        uint32_t rate = pl->audioRate;
        if (rate != 0 && audio_dev == 0) {
            SDL_AudioSpec want = {0}, have;
            want.freq = OUT_RATE;               /* resampled here (to_device) */
            want.format = AUDIO_S16SYS;
            want.channels = 2;
            want.samples = 512;
            want.callback = NULL;

            audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
            if (audio_dev == 0) {
                fprintf(stderr, "pokeview: OpenAudioDevice failed: %s\n",
                        SDL_GetError());
                cleanup();
                SDL_Quit();
                return 1;
            }

            /* stays paused until there is a cushion (below) */
        }

        if (audio_dev != 0) {
            uint32_t write = pl->audioWrite;
            uint32_t read = pl->audioRead;
            uint32_t avail = write - read;

            if (avail > PORT_LIVE_AUDIO / 2u) {
                read = write - 4096u;
                pl->audioRead = read;
                avail = 4096u;
            }

            if (avail != 0) {
                uint32_t queued = SDL_GetQueuedAudioSize(audio_dev);
                uint32_t limit = OUT_RATE / 5u * 4u;            /* 200 ms of S16 stereo */

                if (queued < limit) {
                    uint32_t room = limit - queued;
                    uint32_t max_samples = (uint32_t)((uint64_t)(room / 4u) * rate / OUT_RATE);

                    if (avail > max_samples)
                        avail = max_samples;

                    if (avail != 0) {
                        static int16_t out[2 * 65536];
                        uint32_t nout = to_device(pl, read, avail, rate, out, 65536u);

                        if (SDL_QueueAudio(audio_dev, out, nout * 4u) != 0) {
                            fprintf(stderr,
                                    "pokeview: QueueAudio failed: %s\n",
                                    SDL_GetError());
                            cleanup();
                            SDL_Quit();
                            return 1;
                        }

                        pl->audioRead = read + avail;
                        new_audio = 1;
                    }
                }
            }
        }

        /* play only with about 80 ms queued; if the queue ever runs dry,
         * pause and refill: a device fed just in time clicks at every gap */
        if (audio_dev != 0) {
            static int playing = 0;
            uint32_t queued = SDL_GetQueuedAudioSize(audio_dev);
            uint32_t cushion = OUT_RATE * 80u / 1000u * 4u;  /* 80 ms of S16 stereo */
            if (!playing && queued >= cushion) {
                SDL_PauseAudioDevice(audio_dev, 0);
                playing = 1;
            } else if (playing && queued == 0) {
                SDL_PauseAudioDevice(audio_dev, 1);
                playing = 0;
            }
        }

        if (game_pid > 0) {
            int status = 0;
            int r = waitpid(game_pid, &status, WNOHANG);
            if (r != 0) {
                game_pid = -1;
                cleanup();
                running = 0;
            }
        }

        if (!new_event && !new_frame && !new_audio)
            SDL_Delay(2);
    }

    cleanup();
    SDL_Quit();
    return 0;
}
