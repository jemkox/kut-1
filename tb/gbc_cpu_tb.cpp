// gbc_cpu_tb.cpp — runs rtl/gbc/gbc_cpu.sv through the SingleStepTests sm83
// vectors (tools/gbc_sst.py): every M-cycle's bus access and the registers
// and memory after each instruction. make gbc_cpu_test
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <map>
#include <string>
#include "Vgbc_cpu.h"
#include "Vgbc_cpu___024root.h"
#include "verilated.h"

static uint8_t mem[65536];

struct Regs { unsigned pc, sp, a, b, c, d, e, f, h, l, ime; };

static bool rdregs(FILE *fp, char tag, Regs &r) {
    char t;
    return fscanf(fp, " %c %u %u %u %u %u %u %u %u %u %u %u", &t, &r.pc, &r.sp, &r.a, &r.b, &r.c,
                  &r.d, &r.e, &r.f, &r.h, &r.l, &r.ime) == 12 && t == tag;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    const char *vf = argc > 1 ? argv[1] : "gbc_sst.txt";
    FILE *fp = fopen(vf, "r");
    if (!fp) { perror(vf); return 2; }
    Vgbc_cpu *m = new Vgbc_cpu;
    auto *r = m->rootp;
    m->ce = 1; m->irq = 0; m->wake = 0; m->din = 0;
    m->clk = 0; m->rst = 1; m->eval(); m->clk = 1; m->eval(); m->clk = 0; m->rst = 0; m->eval();
    long tests = 0, fails = 0;
    std::map<std::string, long> failops;
    char name[64], t;
    while (fscanf(fp, " %c %63s", &t, name) == 2 && t == 'T') {
        Regs in, fin; unsigned n, ad, v, k;
        if (!rdregs(fp, 'I', in)) break;
        std::memset(mem, 0, sizeof mem);
        if (fscanf(fp, " %c %u", &t, &n) != 2) break;
        for (unsigned i = 0; i < n; i++) { if (fscanf(fp, "%u %u", &ad, &v) != 2) return 2; mem[ad] = v; }
        if (!rdregs(fp, 'F', fin)) break;
        std::map<unsigned, unsigned> fram;
        if (fscanf(fp, " %c %u", &t, &n) != 2) break;
        for (unsigned i = 0; i < n; i++) { if (fscanf(fp, "%u %u", &ad, &v) != 2) return 2; fram[ad] = v; }
        if (fscanf(fp, " %c %u", &t, &n) != 2) break;
        unsigned ck[8], ca[8], cd[8];
        for (unsigned i = 0; i < n; i++) if (fscanf(fp, "%u %u %u", &ck[i], &ca[i], &cd[i]) != 3) return 2;

        // a clean instruction boundary with the test's registers
        m->rst = 1; m->clk = 1; m->eval(); m->clk = 0; m->rst = 0; m->eval();
        r->gbc_cpu__DOT__pc = in.pc; r->gbc_cpu__DOT__sp = in.sp;
        r->gbc_cpu__DOT__a = in.a; r->gbc_cpu__DOT__b = in.b; r->gbc_cpu__DOT__c = in.c;
        r->gbc_cpu__DOT__d = in.d; r->gbc_cpu__DOT__e = in.e; r->gbc_cpu__DOT__f = in.f;
        r->gbc_cpu__DOT__h = in.h; r->gbc_cpu__DOT__l = in.l; r->gbc_cpu__DOT__ime = 0;
        m->eval();

        std::string why;
        for (unsigned i = 0; i < n; i++) {
            m->eval();
            unsigned kind = m->rd ? 1 : m->wr ? 2 : 0;
            if (m->rd) m->din = mem[m->addr];
            m->eval();
            unsigned data = m->rd ? m->din : m->dout;
            if (kind != ck[i] || (kind && (m->addr != ca[i] || data != cd[i]))) {
                char b[160];
                snprintf(b, sizeof b, " cycle %u: got %u %04x %02x want %u %04x %02x", i, kind, m->addr, data, ck[i], ca[i], cd[i]);
                if (why.empty()) why = b;
            }
            if (m->wr) mem[m->addr] = m->dout;
            m->clk = 1; m->eval(); m->clk = 0; m->eval();
        }
        if (r->gbc_cpu__DOT__mc != 0 && why.empty()) why = " not finished after the test's cycles";
        Regs got = { r->gbc_cpu__DOT__pc, r->gbc_cpu__DOT__sp, r->gbc_cpu__DOT__a, r->gbc_cpu__DOT__b,
                     r->gbc_cpu__DOT__c, r->gbc_cpu__DOT__d, r->gbc_cpu__DOT__e, r->gbc_cpu__DOT__f,
                     r->gbc_cpu__DOT__h, r->gbc_cpu__DOT__l, 0 };
        const char *nm[] = {"pc", "sp", "a", "b", "c", "d", "e", "f", "h", "l"};
        unsigned *g = &got.pc, *w = &fin.pc;
        for (k = 0; k < 10 && why.empty(); k++)
            if (g[k] != w[k]) { char b[96]; snprintf(b, sizeof b, " %s=%x want %x", nm[k], g[k], w[k]); why = b; }
        for (auto &p : fram)
            if (why.empty() && mem[p.first] != p.second) {
                char b[96]; snprintf(b, sizeof b, " mem[%04x]=%02x want %02x", p.first, mem[p.first], p.second); why = b;
            }
        tests++;
        if (!why.empty()) {
            std::string op(name, strchr(name, '_') ? strrchr(name, '_') - name : strlen(name));
            if (failops[op]++ < 2) printf("FAIL %s%s\n", name, why.c_str());
            fails++;
        }
    }
    printf("gbc_cpu: %ld tests, %ld failed, %zu opcodes failing\n", tests, fails, failops.size());
    delete m;
    return fails ? 1 : 0;
}
