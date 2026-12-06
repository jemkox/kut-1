// gbc_sys_tb.cpp — runs a Game Boy test ROM on rtl/gbc/gbc_core.sv:
// the cartridge from the file, serial output printed (Blargg's tests), the
// Mooneye pass / fail register signature, and a screenshot as a PPM.
//
// gbc_sys_tb rom.gb [--frames N] [--ppm out.ppm] [--quiet]
// Exit: 0 passed (Blargg "Passed", Mooneye signature) or ran its frames,
//       1 failed, 2 setup error, 3 timed out without a verdict.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include "Vgbc_core.h"
#include "Vgbc_core___024root.h"
#include "verilated.h"

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    const char *romf = nullptr, *ppm = nullptr;
    long frames = 0; bool quiet = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--ppm") && i + 1 < argc) ppm = argv[++i];
        else if (!strcmp(argv[i], "--quiet")) quiet = true;
        else romf = argv[i];
    }
    if (!romf) { fprintf(stderr, "usage: gbc_sys_tb rom.gb [--frames N] [--ppm out.ppm]\n"); return 2; }
    FILE *fp = fopen(romf, "rb");
    if (!fp) { perror(romf); return 2; }
    std::vector<uint8_t> rom;
    { uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, fp)) > 0) rom.insert(rom.end(), b, b + n); }
    fclose(fp);
    if (rom.size() < 0x150) { fprintf(stderr, "%s: too small\n", romf); return 2; }
    size_t rsz = 32768; while (rsz < rom.size()) rsz <<= 1;
    rom.resize(rsz, 0xFF);
    std::vector<uint8_t> ram(131072, 0xFF);
    std::vector<uint16_t> fb(160 * 144, 0x7FFF);

    Vgbc_core *m = new Vgbc_core;
    auto *r = m->rootp;
    m->cgb = (rom[0x143] & 0x80) ? 1 : 0;
    m->cart_type = rom[0x147]; m->rom_size = rom[0x148]; m->ram_size = rom[0x149];
    // an MBC1 multicart: 1 MB, MBC1, and a second Nintendo logo in bank 10h
    m->mbc1m = rom[0x147] >= 1 && rom[0x147] <= 3 && rom.size() == 0x100000 &&
               !memcmp(&rom[0x104], &rom[0x40104], 48);
    m->buttons = 0; m->sec_tick = 0; m->rtc_load = 0; m->cart_ready = 1; m->ce = 0;
    m->rst = 1;
    for (int i = 0; i < 8; i++) { m->clk = 0; m->eval(); m->clk = 1; m->eval(); }
    m->rst = 0;

    std::string ser;
    long nframes = 0, clk = 0;
    const long max_clk = (frames ? frames + 2 : 1200) * 70224L * 8;     // 8 clocks a dot
    int verdict = -1;
    const char *why = "";
    // GBC_TRACE=<pc>: print the last 4096 instructions when the CPU first fetches at <pc>
    long trace_at = getenv("GBC_TRACE") ? strtol(getenv("GBC_TRACE"), nullptr, 16) : -1;
    struct Step { long clk; unsigned pc, ir, a, f, b, c, d, e, h, l, sp; } ring[4096];
    unsigned nring = 0, last_mc = 1, last_pc = 0x10000;
    while (clk < max_clk && verdict < 0) {
        m->clk = 0;
        m->ce = (clk & 3) == 0;
        m->eval();
        // the cartridge answers straight away
        if (m->cart_req) {
            uint32_t off = m->cart_off;
            if (m->cart_ram) {
                m->cart_rdata = ram[off & 0x1FFFF];
                if (m->cart_we && m->cart_go) ram[off & 0x1FFFF] = m->cart_wd;
            } else m->cart_rdata = rom[off % rom.size()];
            m->eval();
        }
        m->clk = 1; m->eval();
        clk++;
        if (m->px_valid && m->px_x < 160 && m->px_y < 144) fb[m->px_y * 160 + m->px_x] = m->px_rgb;
        if (m->ser_valid) {
            char c = (char)m->ser_data;
            ser += c;
            if (!quiet) { putchar(c); fflush(stdout); }
            if (ser.find("Passed") != std::string::npos) verdict = 0, why = " (serial)";
            if (ser.find("Failed") != std::string::npos) verdict = 1, why = " (serial)";
        }
        if (m->frame_start) {
            nframes++;
            if (frames && nframes >= frames) verdict = 0, why = " (frames ran)";
        }
        if (trace_at >= 0) {
            unsigned mc = r->gbc_core__DOT__cpu__DOT__mc;
            if (mc == 0 && (last_mc != 0 || r->gbc_core__DOT__cpu__DOT__pc != last_pc)) {
                auto *cpu = r;
                Step st = {clk, cpu->gbc_core__DOT__cpu__DOT__pc, cpu->gbc_core__DOT__cpu__DOT__ir,
                           cpu->gbc_core__DOT__cpu__DOT__a, cpu->gbc_core__DOT__cpu__DOT__f,
                           cpu->gbc_core__DOT__cpu__DOT__b, cpu->gbc_core__DOT__cpu__DOT__c,
                           cpu->gbc_core__DOT__cpu__DOT__d, cpu->gbc_core__DOT__cpu__DOT__e,
                           cpu->gbc_core__DOT__cpu__DOT__h, cpu->gbc_core__DOT__cpu__DOT__l,
                           cpu->gbc_core__DOT__cpu__DOT__sp};
                ring[nring++ & 4095] = st;
                if (st.pc == (unsigned)trace_at) {
                    for (unsigned i = nring > 4096 ? nring - 4096 : 0; i < nring; i++) {
                        Step &q = ring[i & 4095];
                        printf("%10ld pc %04x ir %02x a %02x f %02x bc %02x%02x de %02x%02x hl %02x%02x sp %04x\n",
                               q.clk, q.pc, q.ir, q.a, q.f, q.b, q.c, q.d, q.e, q.h, q.l, q.sp);
                    }
                    verdict = 1; why = " (trace)";
                }
            }
            last_mc = mc; last_pc = r->gbc_core__DOT__cpu__DOT__pc;
        }
        // Mooneye: LD B,B with the Fibonacci registers (pass) or 42h everywhere (fail)
        if (r->gbc_core__DOT__cpu__DOT__mc == 0 && r->gbc_core__DOT__cpu__DOT__ir == 0x40) {
            unsigned b = r->gbc_core__DOT__cpu__DOT__b, c = r->gbc_core__DOT__cpu__DOT__c,
                     d = r->gbc_core__DOT__cpu__DOT__d, e = r->gbc_core__DOT__cpu__DOT__e,
                     h = r->gbc_core__DOT__cpu__DOT__h, l = r->gbc_core__DOT__cpu__DOT__l;
            if (b == 3 && c == 5 && d == 8 && e == 13 && h == 21 && l == 34) verdict = 0, why = " (mooneye)";
            else if (!getenv("GBC_NOFAIL") && b == 0x42 && c == 0x42 && d == 0x42 && e == 0x42 && h == 0x42 && l == 0x42) verdict = 1, why = " (mooneye)";
        }
    }
    if (ppm) {
        FILE *o = fopen(ppm, "wb");
        if (o) {
            fprintf(o, "P6\n160 144\n255\n");
            for (int i = 0; i < 160 * 144; i++) {
                uint16_t p = fb[i];
                unsigned R = p & 31, G = (p >> 5) & 31, B = (p >> 10) & 31;
                fputc(R * 255 / 31, o); fputc(G * 255 / 31, o); fputc(B * 255 / 31, o);
            }
            fclose(o);
        }
    }
    if (getenv("GBC_DUMP")) {
        unsigned a0 = strtoul(getenv("GBC_DUMP"), nullptr, 16);
        for (unsigned a = a0; a < a0 + 64; a++)
            printf("%s%02x", (a - a0) % 16 ? " " : "\n", (unsigned)r->gbc_core__DOT__wram[a & 0x1FFF]);
        printf("\nsp %04x a %02x f %02x b %02x c %02x d %02x e %02x h %02x l %02x ie %02x if %02x ime %d lcdc %02x ly %d\n",
               (unsigned)r->gbc_core__DOT__cpu__DOT__sp, (unsigned)r->gbc_core__DOT__cpu__DOT__a,
               (unsigned)r->gbc_core__DOT__cpu__DOT__f, (unsigned)r->gbc_core__DOT__cpu__DOT__b,
               (unsigned)r->gbc_core__DOT__cpu__DOT__c, (unsigned)r->gbc_core__DOT__cpu__DOT__d,
               (unsigned)r->gbc_core__DOT__cpu__DOT__e, (unsigned)r->gbc_core__DOT__cpu__DOT__h,
               (unsigned)r->gbc_core__DOT__cpu__DOT__l, (unsigned)r->gbc_core__DOT__ie_r,
               (unsigned)r->gbc_core__DOT__if_r, (int)r->gbc_core__DOT__cpu__DOT__ime,
               (unsigned)r->gbc_core__DOT__ppu__DOT__lcdc, (int)r->gbc_core__DOT__ppu__DOT__ly);
        printf("stopped %d pause %d dsp %d stop_r %d key1 %d\n", (int)r->gbc_core__DOT__stopped,
               (int)r->gbc_core__DOT__pause, (int)r->gbc_core__DOT__dsp,
               (int)r->gbc_core__DOT__cpu__DOT__stop_r, (int)r->gbc_core__DOT__key1_prep);
    }
    printf("\n%s: %s%s after %ld frames (pc %04x)\n", romf,
           verdict == 0 ? "PASS" : verdict == 1 ? "FAIL" : "TIMEOUT", why, nframes,
           (unsigned)r->gbc_core__DOT__cpu__DOT__pc);
    delete m;
    return verdict == 0 ? 0 : verdict == 1 ? 1 : 3;
}
