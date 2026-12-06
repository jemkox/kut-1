/*
 * port_fault.c — the game's stray reads through NULL pointers. On the GBA the
 * low addresses are BIOS ROM and a load from there returns a value; Linux
 * cannot map them, so a SIGSEGV below 0x02000000 is caught, the x86 load (or
 * compare, or store) is decoded and skipped, and a load's register reads 0.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), from a spec;
 * the handler's argument order and the A0-A3 forms fixed in review.
 * SPDX-License-Identifier: Apache-2.0
 */
#define _GNU_SOURCE

#include <signal.h>
#include <ucontext.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>

#ifdef __i386__

static int low_reads_printed = 0;

static void write_str(int fd, const char *s)
{
    size_t n = strlen(s);
    while (n > 0) {
        ssize_t w = write(fd, s, n);
        if (w <= 0)
            break;
        s += (size_t)w;
        n -= (size_t)w;
    }
}

static void write_hex32(int fd, uint32_t v)
{
    char buf[16];
    int n = 0;

    write_str(fd, "0x");

    if (v == 0) {
        write_str(fd, "0");
        return;
    }

    while (v != 0) {
        uint32_t d = v & 0xfu;
        buf[n++] = (char)(d < 10 ? '0' + d : 'a' + (d - 10));
        v >>= 4;
    }

    while (n > 0) {
        char c = buf[--n];
        write(fd, &c, 1);
    }
}

static void write_dec32(int fd, uint32_t v)
{
    char buf[16];
    int n = 0;

    if (v == 0) {
        write_str(fd, "0");
        return;
    }

    while (v != 0) {
        buf[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }

    while (n > 0) {
        char c = buf[--n];
        write(fd, &c, 1);
    }
}

static void print_sigsegv(uint32_t fault, uint32_t eip)
{
    write_str(2, "SIGSEGV at ");
    write_hex32(2, fault);
    write_str(2, " eip ");
    write_hex32(2, eip);
    write_str(2, "\n");
}

static void print_unhandled(uint32_t opcode, uint32_t eip)
{
    write_str(2, "unhandled fault opcode ");
    write_hex32(2, opcode);
    write_str(2, " at ");
    write_hex32(2, eip);
    write_str(2, "\n");
}

static void print_low_read(uint32_t fault, uint32_t eip)
{
    if (low_reads_printed >= 20)
        return;

    low_reads_printed++;

    write_str(2, "low read ");
    write_hex32(2, fault);
    write_str(2, " at eip ");
    write_hex32(2, eip);
    write_str(2, "\n");
}

static void set_reg_zero(ucontext_t *uc, int reg, int width)
{
    switch (reg) {
    case 0:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_EAX] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_EAX] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_EAX] = 0;
        break;

    case 1:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_ECX] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_ECX] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_ECX] = 0;
        break;

    case 2:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_EDX] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_EDX] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_EDX] = 0;
        break;

    case 3:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_EBX] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_EBX] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_EBX] = 0;
        break;

    case 4:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_ESP] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_ESP] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_ESP] = 0;
        break;

    case 5:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_EBP] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_EBP] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_EBP] = 0;
        break;

    case 6:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_ESI] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_ESI] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_ESI] = 0;
        break;

    case 7:
        if (width == 8)
            uc->uc_mcontext.gregs[REG_EDI] &= (greg_t)~0xff;
        else if (width == 16)
            uc->uc_mcontext.gregs[REG_EDI] &= (greg_t)~0xffff;
        else
            uc->uc_mcontext.gregs[REG_EDI] = 0;
        break;

    default:
        break;
    }
}

static void set_reg_zero_high(ucontext_t *uc, int reg)
{
    switch (reg) {
    case 0:
        uc->uc_mcontext.gregs[REG_EAX] &= (greg_t)~0xff00;
        break;
    case 1:
        uc->uc_mcontext.gregs[REG_ECX] &= (greg_t)~0xff00;
        break;
    case 2:
        uc->uc_mcontext.gregs[REG_EDX] &= (greg_t)~0xff00;
        break;
    case 3:
        uc->uc_mcontext.gregs[REG_EBX] &= (greg_t)~0xff00;
        break;
    default:
        break;
    }
}

static int is_prefix(uint8_t b, int *operand16)
{
    switch (b) {
    case 0x66:
        *operand16 = 1;
        return 1;
    case 0xF3:
    case 0xF2:
    case 0x2E:
    case 0x3E:
    case 0x26:
    case 0x64:
    case 0x65:
    case 0x36:
        return 1;
    default:
        return 0;
    }
}

static int immediate_size(uint8_t op, int operand16)
{
    switch (op) {
    case 0x80:
    case 0x83:
    case 0xC6:
    case 0xF6:
        return 1;

    case 0x81:
    case 0xC7:
    case 0xF7:
        return operand16 ? 2 : 4;

    default:
        return 0;
    }
}

static void port_fault_handler(int sig, siginfo_t *si, void *ctx)
{
    (void)sig;

    ucontext_t *u = (ucontext_t *)ctx;

    uint32_t fault = (uint32_t)(uintptr_t)si->si_addr;
    uint32_t eip = (uint32_t)u->uc_mcontext.gregs[REG_EIP];

    if (fault >= 0x02000000u) {
        print_sigsegv(fault, eip);
        signal(SIGSEGV, SIG_DFL);
        return;
    }

    const uint8_t *ip = (const uint8_t *)(uintptr_t)eip;
    int len = 0;
    int operand16 = 0;

    while (is_prefix(ip[len], &operand16))
        len++;

    uint8_t op = ip[len];
    len++;

    /* A0-A3: mov between AL / EAX (AX) and an absolute address, no ModRM */
    if (op >= 0xA0 && op <= 0xA3) {
        if (op == 0xA0)
            set_reg_zero(u, 0, 8);
        else if (op == 0xA1)
            set_reg_zero(u, 0, operand16 ? 16 : 32);
        u->uc_mcontext.gregs[REG_EIP] = eip + len + 4;
        return;
    }

    uint8_t op2 = 0;
    int is_0f = 0;

    if (op == 0x0F) {
        is_0f = 1;
        op2 = ip[len];
        len++;
    }

    uint8_t modrm = ip[len];
    len++;

    int mod = (modrm >> 6) & 3;
    int reg = (modrm >> 3) & 7;
    int rm = modrm & 7;

    if (mod != 3 && rm == 4) {
        uint8_t sib = ip[len];
        len++;

        int base = sib & 7;

        if (mod == 0 && base == 5)
            len += 4;
        else if (mod == 1)
            len += 1;
        else if (mod == 2)
            len += 4;
    } else {
        if (mod == 0 && rm == 5)
            len += 4;
        else if (mod == 1)
            len += 1;
        else if (mod == 2)
            len += 4;
    }

    if (!is_0f) {
        switch (op) {
        case 0x8A:
            if (reg < 4)
                set_reg_zero(u, reg, 8);
            else
                set_reg_zero_high(u, reg - 4);
            break;

        case 0x8B:
            set_reg_zero(u, reg, operand16 ? 16 : 32);
            break;

        case 0x38:
        case 0x39:
        case 0x3A:
        case 0x3B:
        case 0x84:
        case 0x85:
        case 0x88:
        case 0x89:
            break;

        case 0x80:
        case 0x81:
        case 0x83:
            if (reg != 7) {
                print_unhandled(op, eip);
                signal(SIGSEGV, SIG_DFL);
                return;
            }
            len += immediate_size(op, operand16);
            break;

        case 0xC6:
        case 0xC7:
            if (reg != 0) {
                print_unhandled(op, eip);
                signal(SIGSEGV, SIG_DFL);
                return;
            }
            len += immediate_size(op, operand16);
            break;

        case 0xF6:
        case 0xF7:
            if (reg != 0) {
                print_unhandled(op, eip);
                signal(SIGSEGV, SIG_DFL);
                return;
            }
            len += immediate_size(op, operand16);
            break;

        default:
            print_unhandled(op, eip);
            signal(SIGSEGV, SIG_DFL);
            return;
        }
    } else {
        switch (op2) {
        case 0xB6:
        case 0xB7:
        case 0xBE:
        case 0xBF:
            set_reg_zero(u, reg, operand16 ? 16 : 32);
            break;

        default:
            print_unhandled(op2, eip);
            signal(SIGSEGV, SIG_DFL);
            return;
        }
    }

    print_low_read(fault, eip);

    u->uc_mcontext.gregs[REG_EIP] = (greg_t)(eip + (uint32_t)len);
}

void Port_InstallFaultHandler(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sa.sa_sigaction = port_fault_handler;

    sigaction(SIGSEGV, &sa, NULL);
}

#else
#error "32-bit x86 only"
#endif

#ifdef PORT_FAULT_TEST

#include <stdio.h>
#include <stdint.h>

int main(void)
{
    Port_InstallFaultHandler();

    volatile uint8_t a = *(volatile uint8_t *)0x1e22;
    volatile uint16_t b = *(volatile uint16_t *)0x10;
    volatile uint32_t c = *(volatile uint32_t *)0x100;
    volatile int8_t d = *(volatile int8_t *)0x5;

    *(volatile uint32_t *)0x40 = 5u;

    printf("fault ok %d %d %d %d\n", (int)a, (int)b, (int)c, (int)d);
    return 0;
}

#endif
