#!/usr/bin/env python3
# gbc_ei_halt_rom.py — writes a 32 KB test ROM for EI then HALT with an
# interrupt already pending: the CPU takes it at once and returns to the
# HALT (a HALT bug left over would instead run the handler's first opcode
# twice: Tobu Tobu Girl's PUSH HL, whose extra copy then became the return
# address). The handler pushes HL, asks for the interrupt once more and pops;
# the main code then checks SP and HL. Mooneye's result signature: B C D E H L
# = 3 5 8 13 21 34 at LD B,B on a pass, 42h everywhere on a failure.
# Usage: gbc_ei_halt_rom.py out.gb
import sys

rom = bytearray(32768)
rom[0x40:0x41] = bytes([0xD9])                         # VBlank: RETI (wakes the last HALT)
rom[0x50:0x5B] = bytes([0xE5,                          # timer: PUSH HL
                        0x04, 0x78, 0xFE, 0x01,        # INC B; LD A,B; CP 1
                        0x20, 0x04, 0x3E, 0x04, 0xE0, 0x0F,   # JR NZ,+4; LD A,4; LDH (IF),A
                        ])
rom[0x5B:0x5D] = bytes([0xE1, 0xD9])                   # POP HL; RETI
rom[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])
code = bytes([
    0xF3, 0x31, 0xFE, 0xFF,                            # DI; LD SP,FFFE
    0x06, 0x00, 0x21, 0x34, 0x12,                      # LD B,0; LD HL,1234
    0xAF, 0xE0, 0x0F,                                  # XOR A; LDH (IF),A
    0x3E, 0x05, 0xE0, 0xFF,                            # IE = VBlank | timer
    0x3E, 0x04, 0xE0, 0x0F,                            # IF = timer: pending
    0xFB, 0x76, 0x00,                                  # EI; HALT; NOP
    0x08, 0x00, 0xC0,                                  # LD (C000),SP
    0x78, 0xB7, 0x28, 0x27,                            # B = 0: the handler never ran
    0xFA, 0x00, 0xC0, 0xFE, 0xFE, 0x20, 0x20,          # SP low
    0xFA, 0x01, 0xC0, 0xFE, 0xFF, 0x20, 0x19,          # SP high
    0x7C, 0xFE, 0x12, 0x20, 0x14,                      # H
    0x7D, 0xFE, 0x34, 0x20, 0x0F,                      # L
    0x06, 3, 0x0E, 5, 0x16, 8, 0x1E, 13, 0x26, 21, 0x2E, 34,   # pass signature
    0x40, 0x18, 0xFE,                                  # LD B,B; JR $
    0x3E, 0x42, 0x47, 0x4F, 0x57, 0x5F, 0x67, 0x6F,    # fail: 42h everywhere
    0x40, 0x18, 0xFE,
])
rom[0x150:0x150 + len(code)] = code
rom[0x134:0x144] = b'EI HALT'.ljust(16, b'\0')
c = 0
for i in range(0x134, 0x14D):
    c = (c - rom[i] - 1) & 0xFF
rom[0x14D] = c
open(sys.argv[1], 'wb').write(rom)
