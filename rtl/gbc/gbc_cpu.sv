// gbc_cpu.sv — the Game Boy Color's SM83 CPU, written for Watch 1's own GBC
// core (docs/watch1/GBC.md). One bus access per machine cycle (M-cycle),
// cycle-for-cycle the access pattern of the real chip, checked against the
// SingleStepTests sm83 suite (make gbc_cpu_test).
//
// Bus: every ce pulse ends one M-cycle. During an M-cycle the CPU holds
// addr / rd / wr / dout steady (they come from its state); at the ce that
// ends it, it takes din (for a read) and moves on. A memory therefore has a
// whole M-cycle to answer. ce is the 1.05 MHz M-cycle rate, or 2.10 MHz in
// CGB double speed; the system decides.
//
// Instruction timing follows the tests' model: an instruction starts with
// its opcode fetch and its register results are in place at the end of its
// last M-cycle. A one-cycle instruction (NOP, LD r,r', ALU A,r ...) is
// decoded straight from din at the end of its fetch.
//
// Interrupts: irq = IE & IF from the system. At an instruction boundary with
// IME set and irq non-zero, the CPU dispatches in 5 M-cycles (a discarded
// read at PC, an idle cycle, PCh and PCl pushed, the jump). The vector is
// chosen after PCh is pushed, from irq at that moment (a push over IE can
// cancel it: the jump then goes to 0000h); irq_ack names the bit for the
// system to clear in IF. EI takes effect after the next instruction; HALT
// with IME clear and an interrupt pending repeats the next opcode byte (the
// halt bug); EI then HALT with one pending takes it and returns to the HALT.
// STOP raises stop for one ce and waits for wake (the system's
// speed switch or a joypad press).
module gbc_cpu (
    input  logic        clk,
    input  logic        rst,
    input  logic        ce,
    output logic [15:0] addr,
    output logic        rd,
    output logic        wr,
    output logic [7:0]  dout,
    input  logic [7:0]  din,
    input  logic [4:0]  irq,
    output logic [4:0]  irq_ack,
    output logic        stop,
    input  logic        wake,
    output logic        halted
);
    // architectural state (public for the test harness)
    logic [7:0]  a /* verilator public_flat_rw */, f /* verilator public_flat_rw */;
    logic [7:0]  b /* verilator public_flat_rw */, c /* verilator public_flat_rw */;
    logic [7:0]  d /* verilator public_flat_rw */, e /* verilator public_flat_rw */;
    logic [7:0]  h /* verilator public_flat_rw */, l /* verilator public_flat_rw */;
    logic [15:0] sp /* verilator public_flat_rw */, pc /* verilator public_flat_rw */;
    logic        ime /* verilator public_flat_rw */;
    // sequencing
    logic [7:0]  ir /* verilator public_flat_rw */;   // opcode in flight
    logic [7:0]  cbop;          // CB-prefixed opcode
    logic [2:0]  mc /* verilator public_flat_rw */;   // M-cycle of the instruction, 0 = fetch
    logic [7:0]  z, w;          // operand bytes
    logic        ei_pend /* verilator public_flat_rw */;
    logic        disp;          // interrupt dispatch in progress
    logic        halt_r, halt_bug, stop_r /* verilator public_flat_rd */;
    logic [4:0]  vec;           // dispatch: the chosen interrupt, one-hot

    // next state
    logic [7:0]  a_n, f_n, b_n, c_n, d_n, e_n, h_n, l_n, ir_n, cbop_n, z_n, w_n;
    logic [15:0] sp_n, pc_n;
    logic [2:0]  mc_n;
    logic        ime_n, ei_pend_n, disp_n, halt_n, halt_bug_n, stop_n;
    logic [4:0]  vec_n;

    wire  [15:0] hl = {h, l}, bc = {b, c}, de = {d, e}, wz = {w, z};
    wire         fz = f[7], fn = f[6], fh = f[5], fc = f[4];

    // ------------------------------------------------------------------ helpers
    function automatic logic [7:0] r8(input logic [2:0] i);
        case (i)
            3'd0: r8 = b;  3'd1: r8 = c;  3'd2: r8 = d;  3'd3: r8 = e;
            3'd4: r8 = h;  3'd5: r8 = l;  3'd6: r8 = 8'h00; default: r8 = a;
        endcase
    endfunction

    function automatic logic [15:0] r16(input logic [1:0] i);   // BC DE HL SP
        case (i)
            2'd0: r16 = bc; 2'd1: r16 = de; 2'd2: r16 = hl; default: r16 = sp;
        endcase
    endfunction

    function automatic logic cond(input logic [1:0] cc);
        case (cc)
            2'd0: cond = !fz; 2'd1: cond = fz; 2'd2: cond = !fc; default: cond = fc;
        endcase
    endfunction

    // 8-bit ALU: ADD ADC SUB SBC AND XOR OR CP; returns {flags[7:4], result}
    function automatic logic [11:0] alu(input logic [2:0] op, input logic [7:0] x, input logic [7:0] y);
        logic [8:0] r; logic [4:0] hn; logic ci; logic [7:0] res; logic [3:0] fl;
        ci = (op == 3'd1 || op == 3'd3) ? fc : 1'b0;
        res = 8'h00; fl = 4'h0;
        case (op)
            3'd0, 3'd1: begin
                r  = {1'b0, x} + {1'b0, y} + {8'h00, ci};
                hn = {1'b0, x[3:0]} + {1'b0, y[3:0]} + {4'h0, ci};
                res = r[7:0]; fl = {r[7:0] == 8'h00, 1'b0, hn[4], r[8]};
            end
            3'd2, 3'd3, 3'd7: begin
                r  = {1'b0, x} - {1'b0, y} - {8'h00, ci};
                hn = {1'b0, x[3:0]} - {1'b0, y[3:0]} - {4'h0, ci};
                res = (op == 3'd7) ? x : r[7:0];
                fl = {r[7:0] == 8'h00, 1'b1, hn[4], r[8]};
            end
            3'd4: begin res = x & y; fl = {res == 8'h00, 1'b0, 1'b1, 1'b0}; end
            3'd5: begin res = x ^ y; fl = {res == 8'h00, 3'b000}; end
            default: begin res = x | y; fl = {res == 8'h00, 3'b000}; end
        endcase
        alu = {fl, res};
    endfunction

    // CB rotates and shifts: RLC RRC RL RR SLA SRA SWAP SRL; {flags, result}
    function automatic logic [11:0] rot(input logic [2:0] op, input logic [7:0] x);
        logic [7:0] res; logic co;
        case (op)
            3'd0: begin res = {x[6:0], x[7]}; co = x[7]; end
            3'd1: begin res = {x[0], x[7:1]}; co = x[0]; end
            3'd2: begin res = {x[6:0], fc};   co = x[7]; end
            3'd3: begin res = {fc, x[7:1]};   co = x[0]; end
            3'd4: begin res = {x[6:0], 1'b0}; co = x[7]; end
            3'd5: begin res = {x[7], x[7:1]}; co = x[0]; end
            3'd6: begin res = {x[3:0], x[7:4]}; co = 1'b0; end
            default: begin res = {1'b0, x[7:1]}; co = x[0]; end
        endcase
        rot = {res == 8'h00, 2'b00, co, res};
    endfunction

    // the whole CB operation on a value: {write, flags, result}
    function automatic logic [12:0] cbx(input logic [7:0] op, input logic [7:0] x);
        logic [11:0] t;
        case (op[7:6])
            2'd0: begin t = rot(op[5:3], x); cbx = {1'b1, t}; end
            2'd1: cbx = {1'b0, !x[op[5:3]], 1'b0, 1'b1, fc, x};                 // BIT
            2'd2: cbx = {1'b1, f[7:4], x & ~(8'h01 << op[5:3])};                // RES
            default: cbx = {1'b1, f[7:4], x | (8'h01 << op[5:3])};              // SET
        endcase
    endfunction

    // DAA: {flags, result}
    function automatic logic [11:0] daa(input logic [7:0] x);
        logic [7:0] r; logic co;
        r = x; co = fc;
        if (!fn) begin
            if (fc || x > 8'h99) begin r = r + 8'h60; co = 1'b1; end
            if (fh || x[3:0] > 4'h9) r = r + 8'h06;
        end else begin
            if (fc) r = r - 8'h60;
            if (fh) r = r - 8'h06;
        end
        daa = {r == 8'h00, fn, 1'b0, co, r};
    endfunction

    // SP + signed byte, with the flags ADD SP,e and LD HL,SP+e set
    function automatic logic [19:0] spe(input logic [7:0] x);
        logic [8:0] lo; logic [4:0] hn;
        lo = {1'b0, sp[7:0]} + {1'b0, x};
        hn = {1'b0, sp[3:0]} + {1'b0, x[3:0]};
        spe = {2'b00, hn[4], lo[8], sp + {{8{x[7]}}, x}};
    endfunction

    // ------------------------------------------------------------------ the sequencer
    always_comb begin
        logic [7:0]  op;
        logic [11:0] t;
        logic [12:0] cx;
        logic [16:0] s17;
        logic [19:0] sx;
        logic [4:0]  pick;
        logic [15:0] rr;
        logic        w8, w16;           // one 8-bit and one 16-bit register write
        logic [2:0]  w8i;
        logic [1:0]  w16i;
        logic [7:0]  w8v;
        logic [15:0] w16v;

        a_n = a; f_n = f; b_n = b; c_n = c; d_n = d; e_n = e; h_n = h; l_n = l;
        sp_n = sp; pc_n = pc; ir_n = ir; cbop_n = cbop; z_n = z; w_n = w;
        mc_n = 3'd0; ime_n = ime; ei_pend_n = ei_pend; disp_n = disp;
        halt_n = halt_r; halt_bug_n = halt_bug; stop_n = stop_r; vec_n = vec;
        addr = pc; rd = 1'b0; wr = 1'b0; dout = 8'h00; irq_ack = 5'h00;
        op = ir; t = 12'h0; cx = 13'h0; s17 = 17'h0; sx = 20'h0; pick = 5'h0; rr = 16'h0;
        w8 = 1'b0; w8i = 3'd0; w8v = 8'h00; w16 = 1'b0; w16i = 2'd0; w16v = 16'h0000;

        if (stop_r) begin
            // STOP: no bus, until the system says go on
            if (wake) stop_n = 1'b0;
        end else if (halt_r && irq == 5'h00) begin
            // halted: no bus. An interrupt ends HALT in the same M-cycle it is
            // seen: the instruction boundary below then dispatches it (IME
            // set) or fetches on (IME clear), the same timing as a loop of NOPs
            // waiting for it (Mooneye halt_ime0_nointr_timing, intr_2_*)
        end else if (disp) begin
            mc_n = mc + 3'd1;
            case (mc)
                3'd1: sp_n = sp - 16'd1;
                3'd2: begin addr = sp; wr = 1'b1; dout = pc[15:8]; sp_n = sp - 16'd1; end
                3'd3: begin addr = sp; wr = 1'b1; dout = pc[7:0];
                      // the vector is picked now, after the high byte went out
                      // (a push over IE has taken effect)
                      pick = irq & (~irq + 5'd1); vec_n = pick; irq_ack = pick; end
                default: begin                  // 4: the jump
                    disp_n = 1'b0; mc_n = 3'd0;
                    case (vec)
                        5'b00001: pc_n = 16'h0040; 5'b00010: pc_n = 16'h0048;
                        5'b00100: pc_n = 16'h0050; 5'b01000: pc_n = 16'h0058;
                        5'b10000: pc_n = 16'h0060; default: pc_n = 16'h0000;
                    endcase
                end
            endcase
        end else if (mc == 3'd0) begin
            halt_n = 1'b0;
            if (ime && irq != 5'h00) begin
                // dispatch: this read is discarded and PC stays
                rd = 1'b1; disp_n = 1'b1; ime_n = 1'b0; mc_n = 3'd1;
            end else begin
                rd = 1'b1; op = din; ir_n = din;
                pc_n = halt_bug ? pc : pc + 16'd1;
                halt_bug_n = 1'b0;
                if (ei_pend) begin ime_n = 1'b1; ei_pend_n = 1'b0; end
                mc_n = 3'd1;                       // multi-cycle by default
                // one-cycle instructions finish here
                casez (op)
                    8'h00: mc_n = 3'd0;                                    // NOP
                    8'h07, 8'h0F, 8'h17, 8'h1F: begin                     // RLCA RRCA RLA RRA
                        t = rot({1'b0, op[4:3]}, a); a_n = t[7:0];
                        f_n = {1'b0, 2'b00, t[8], 4'h0}; mc_n = 3'd0; end
                    8'b00???100: if (op[5:3] != 3'd6) begin                // INC r
                        begin w8 = 1'b1; w8i = op[5:3]; w8v = r8(op[5:3]) + 8'd1; end
                        f_n = {r8(op[5:3]) == 8'hFF, 1'b0, (r8(op[5:3]) & 8'h0F) == 8'h0F, fc, 4'h0};
                        mc_n = 3'd0; end
                    8'b00???101: if (op[5:3] != 3'd6) begin                // DEC r
                        begin w8 = 1'b1; w8i = op[5:3]; w8v = r8(op[5:3]) - 8'd1; end
                        f_n = {r8(op[5:3]) == 8'h01, 1'b1, (r8(op[5:3]) & 8'h0F) == 8'h00, fc, 4'h0};
                        mc_n = 3'd0; end
                    8'h27: begin t = daa(a); a_n = t[7:0]; f_n = {t[11:8], 4'h0}; mc_n = 3'd0; end
                    8'h2F: begin a_n = ~a; f_n = {fz, 1'b1, 1'b1, fc, 4'h0}; mc_n = 3'd0; end
                    8'h37: begin f_n = {fz, 3'b001, 4'h0}; mc_n = 3'd0; end
                    8'h3F: begin f_n = {fz, 2'b00, !fc, 4'h0}; mc_n = 3'd0; end
                    8'h76: begin                                           // HALT
                        // EI just before (IME is set by this fetch) with an
                        // interrupt pending: it is taken now, and returns to
                        // this HALT, which then runs again
                        if (ei_pend && irq != 5'h00) pc_n = pc;
                        else if (!ime && irq != 5'h00) halt_bug_n = 1'b1;
                        else halt_n = 1'b1;
                        mc_n = 3'd0; end
                    8'b01??????: if (op[5:3] != 3'd6 && op[2:0] != 3'd6) begin   // LD r,r'
                        begin w8 = 1'b1; w8i = op[5:3]; w8v = r8(op[2:0]); end mc_n = 3'd0; end
                    8'b10??????: if (op[2:0] != 3'd6) begin                // ALU A,r
                        t = alu(op[5:3], a, r8(op[2:0])); a_n = t[7:0];
                        f_n = {t[11:8], 4'h0}; mc_n = 3'd0; end
                    8'h10: begin stop_n = 1'b1; mc_n = 3'd0; end           // STOP
                    8'hE9: begin pc_n = hl; mc_n = 3'd0; end               // JP HL
                    8'hF3: begin ime_n = 1'b0; ei_pend_n = 1'b0; mc_n = 3'd0; end   // DI
                    8'hFB: begin ei_pend_n = 1'b1; mc_n = 3'd0; end        // EI
                    // the eleven unused opcodes lock the CPU up: stay here
                    8'hD3, 8'hDB, 8'hDD, 8'hE3, 8'hE4, 8'hEB, 8'hEC, 8'hED, 8'hF4, 8'hFC, 8'hFD:
                        begin pc_n = pc; mc_n = 3'd0; end
                    default: ;
                endcase
            end
        end else begin
            // M-cycles 1..5 of a multi-cycle instruction
            mc_n = mc + 3'd1;
            casez (ir)
                // LD rr,nn
                8'b00??0001: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    default: begin rd = 1'b1; pc_n = pc + 16'd1; begin w16 = 1'b1; w16i = ir[5:4]; w16v = {din, z}; end mc_n = 3'd0; end
                endcase
                // LD (BC),A  LD (DE),A  LD (HL+),A  LD (HL-),A
                8'b00??0010: begin
                    addr = (ir[5:4] == 2'd0) ? bc : (ir[5:4] == 2'd1) ? de : hl;
                    wr = 1'b1; dout = a; mc_n = 3'd0;
                    if (ir[5:4] == 2'd2) {h_n, l_n} = hl + 16'd1;
                    if (ir[5:4] == 2'd3) {h_n, l_n} = hl - 16'd1;
                end
                // LD A,(BC)  LD A,(DE)  LD A,(HL+)  LD A,(HL-)
                8'b00??1010: begin
                    addr = (ir[5:4] == 2'd0) ? bc : (ir[5:4] == 2'd1) ? de : hl;
                    rd = 1'b1; a_n = din; mc_n = 3'd0;
                    if (ir[5:4] == 2'd2) {h_n, l_n} = hl + 16'd1;
                    if (ir[5:4] == 2'd3) {h_n, l_n} = hl - 16'd1;
                end
                // INC rr / DEC rr
                8'b00??0011: begin begin w16 = 1'b1; w16i = ir[5:4]; w16v = r16(ir[5:4]) + 16'd1; end mc_n = 3'd0; end
                8'b00??1011: begin begin w16 = 1'b1; w16i = ir[5:4]; w16v = r16(ir[5:4]) - 16'd1; end mc_n = 3'd0; end
                // ADD HL,rr
                8'b00??1001: begin
                    rr = r16(ir[5:4]);
                    s17 = {1'b0, hl} + {1'b0, rr};
                    {h_n, l_n} = s17[15:0];
                    f_n = {fz, 1'b0, ({1'b0, hl[11:0]} + {1'b0, rr[11:0]}) > 13'h0FFF, s17[16], 4'h0};
                    mc_n = 3'd0;
                end
                // INC (HL) / DEC (HL)
                8'h34, 8'h35: case (mc)
                    3'd1: begin addr = hl; rd = 1'b1; z_n = din; end
                    default: begin
                        addr = hl; wr = 1'b1; mc_n = 3'd0;
                        if (!ir[0]) begin
                            dout = z + 8'd1; f_n = {z == 8'hFF, 1'b0, z[3:0] == 4'hF, fc, 4'h0};
                        end else begin
                            dout = z - 8'd1; f_n = {z == 8'h01, 1'b1, z[3:0] == 4'h0, fc, 4'h0};
                        end
                    end
                endcase
                // LD (HL),n
                8'h36: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    default: begin addr = hl; wr = 1'b1; dout = z; mc_n = 3'd0; end
                endcase
                // LD r,n
                8'b00???110: begin rd = 1'b1; pc_n = pc + 16'd1; begin w8 = 1'b1; w8i = ir[5:3]; w8v = din; end mc_n = 3'd0; end
                // LD (nn),SP
                8'h08: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    3'd2: begin rd = 1'b1; w_n = din; pc_n = pc + 16'd1; end
                    3'd3: begin addr = wz; wr = 1'b1; dout = sp[7:0]; end
                    default: begin addr = wz + 16'd1; wr = 1'b1; dout = sp[15:8]; mc_n = 3'd0; end
                endcase
                // JR e
                8'h18: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    default: begin pc_n = pc + {{8{z[7]}}, z}; mc_n = 3'd0; end
                endcase
                // JR cc,e
                8'b001??000: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1;
                          if (!cond(ir[4:3])) mc_n = 3'd0; end
                    default: begin pc_n = pc + {{8{z[7]}}, z}; mc_n = 3'd0; end
                endcase
                // LD r,(HL)
                8'b01???110: begin addr = hl; rd = 1'b1; begin w8 = 1'b1; w8i = ir[5:3]; w8v = din; end mc_n = 3'd0; end
                // LD (HL),r
                8'b01110???: begin addr = hl; wr = 1'b1; dout = r8(ir[2:0]); mc_n = 3'd0; end
                // ALU A,(HL)
                8'b10???110: begin addr = hl; rd = 1'b1; t = alu(ir[5:3], a, din);
                    a_n = t[7:0]; f_n = {t[11:8], 4'h0}; mc_n = 3'd0; end
                // ALU A,n
                8'b11???110: begin rd = 1'b1; pc_n = pc + 16'd1; t = alu(ir[5:3], a, din);
                    a_n = t[7:0]; f_n = {t[11:8], 4'h0}; mc_n = 3'd0; end
                // RET cc
                8'b110??000: case (mc)
                    3'd1: if (!cond(ir[4:3])) mc_n = 3'd0;
                    3'd2: begin addr = sp; rd = 1'b1; z_n = din; sp_n = sp + 16'd1; end
                    3'd3: begin addr = sp; rd = 1'b1; w_n = din; sp_n = sp + 16'd1; end
                    default: begin pc_n = wz; mc_n = 3'd0; end
                endcase
                // RET / RETI
                8'hC9, 8'hD9: case (mc)
                    3'd1: begin addr = sp; rd = 1'b1; z_n = din; sp_n = sp + 16'd1; end
                    3'd2: begin addr = sp; rd = 1'b1; w_n = din; sp_n = sp + 16'd1; end
                    default: begin pc_n = wz; mc_n = 3'd0; if (ir[4]) ime_n = 1'b1; end
                endcase
                // POP rr
                8'b11??0001: case (mc)
                    3'd1: begin addr = sp; rd = 1'b1; z_n = din; sp_n = sp + 16'd1; end
                    default: begin addr = sp; rd = 1'b1; sp_n = sp + 16'd1; mc_n = 3'd0;
                        case (ir[5:4])
                            2'd0: {b_n, c_n} = {din, z}; 2'd1: {d_n, e_n} = {din, z};
                            2'd2: {h_n, l_n} = {din, z}; default: {a_n, f_n} = {din, z[7:4], 4'h0};
                        endcase
                    end
                endcase
                // PUSH rr
                8'b11??0101: case (mc)
                    3'd1: sp_n = sp - 16'd1;
                    3'd2: begin addr = sp; wr = 1'b1; sp_n = sp - 16'd1;
                        case (ir[5:4]) 2'd0: dout = b; 2'd1: dout = d; 2'd2: dout = h; default: dout = a; endcase end
                    default: begin addr = sp; wr = 1'b1; mc_n = 3'd0;
                        case (ir[5:4]) 2'd0: dout = c; 2'd1: dout = e; 2'd2: dout = l; default: dout = f; endcase end
                endcase
                // JP nn / JP cc,nn
                8'hC3, 8'b110??010: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    3'd2: begin rd = 1'b1; w_n = din; pc_n = pc + 16'd1;
                          if (ir != 8'hC3 && !cond(ir[4:3])) mc_n = 3'd0; end
                    default: begin pc_n = wz; mc_n = 3'd0; end
                endcase
                // CALL nn / CALL cc,nn
                8'hCD, 8'b110??100: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    3'd2: begin rd = 1'b1; w_n = din; pc_n = pc + 16'd1;
                          if (ir != 8'hCD && !cond(ir[4:3])) mc_n = 3'd0; end
                    3'd3: sp_n = sp - 16'd1;
                    3'd4: begin addr = sp; wr = 1'b1; dout = pc[15:8]; sp_n = sp - 16'd1; end
                    default: begin addr = sp; wr = 1'b1; dout = pc[7:0]; pc_n = wz; mc_n = 3'd0; end
                endcase
                // RST
                8'b11???111: case (mc)
                    3'd1: sp_n = sp - 16'd1;
                    3'd2: begin addr = sp; wr = 1'b1; dout = pc[15:8]; sp_n = sp - 16'd1; end
                    default: begin addr = sp; wr = 1'b1; dout = pc[7:0];
                          pc_n = {10'h000, ir[5:3], 3'b000}; mc_n = 3'd0; end
                endcase
                // LDH (n),A  LDH A,(n)
                8'hE0, 8'hF0: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    default: begin addr = {8'hFF, z}; mc_n = 3'd0;
                        if (ir[4]) begin rd = 1'b1; a_n = din; end
                        else begin wr = 1'b1; dout = a; end
                    end
                endcase
                // LD (C),A  LD A,(C)
                8'hE2, 8'hF2: begin addr = {8'hFF, c}; mc_n = 3'd0;
                    if (ir[4]) begin rd = 1'b1; a_n = din; end
                    else begin wr = 1'b1; dout = a; end
                end
                // LD (nn),A  LD A,(nn)
                8'hEA, 8'hFA: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    3'd2: begin rd = 1'b1; w_n = din; pc_n = pc + 16'd1; end
                    default: begin addr = wz; mc_n = 3'd0;
                        if (ir[4]) begin rd = 1'b1; a_n = din; end
                        else begin wr = 1'b1; dout = a; end
                    end
                endcase
                // ADD SP,e
                8'hE8: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    3'd2: ;
                    default: begin sx = spe(z); sp_n = sx[15:0];
                          f_n = {2'b00, sx[17], sx[16], 4'h0}; mc_n = 3'd0; end
                endcase
                // LD HL,SP+e
                8'hF8: case (mc)
                    3'd1: begin rd = 1'b1; z_n = din; pc_n = pc + 16'd1; end
                    default: begin sx = spe(z); {h_n, l_n} = sx[15:0];
                          f_n = {2'b00, sx[17], sx[16], 4'h0}; mc_n = 3'd0; end
                endcase
                // LD SP,HL
                8'hF9: begin sp_n = hl; mc_n = 3'd0; end
                // CB prefix
                8'hCB: case (mc)
                    3'd1: begin rd = 1'b1; pc_n = pc + 16'd1; cbop_n = din;
                        if (din[2:0] != 3'd6) begin
                            cx = cbx(din, r8(din[2:0]));
                            f_n = {cx[11:8], 4'h0};
                            if (cx[12]) begin w8 = 1'b1; w8i = din[2:0]; w8v = cx[7:0]; end
                            mc_n = 3'd0;
                        end
                    end
                    3'd2: begin addr = hl; rd = 1'b1; cx = cbx(cbop, din);
                        f_n = {cx[11:8], 4'h0}; z_n = cx[7:0];
                        if (!cx[12]) mc_n = 3'd0; end
                    default: begin addr = hl; wr = 1'b1; dout = z; mc_n = 3'd0; end
                endcase
                default: mc_n = 3'd0;
            endcase
        end
        if (w8)
            case (w8i)
                3'd0: b_n = w8v; 3'd1: c_n = w8v; 3'd2: d_n = w8v; 3'd3: e_n = w8v;
                3'd4: h_n = w8v; 3'd5: l_n = w8v; 3'd7: a_n = w8v; default: ;
            endcase
        if (w16)
            case (w16i)
                2'd0: {b_n, c_n} = w16v; 2'd1: {d_n, e_n} = w16v;
                2'd2: {h_n, l_n} = w16v; default: sp_n = w16v;
            endcase
        halted = halt_r;
        stop = stop_r && !wake;
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            // the state the boot ROM leaves on a CGB, so the core can skip it
            a <= 8'h11; f <= 8'h80; b <= 8'h00; c <= 8'h00; d <= 8'hFF; e <= 8'h56;
            h <= 8'h00; l <= 8'h0D; sp <= 16'hFFFE; pc <= 16'h0100;
            ir <= 8'h00; cbop <= 8'h00; z <= 8'h00; w <= 8'h00; mc <= 3'd0;
            ime <= 1'b0; ei_pend <= 1'b0; disp <= 1'b0; halt_r <= 1'b0;
            halt_bug <= 1'b0; stop_r <= 1'b0; vec <= 5'h00;
        end else if (ce) begin
            a <= a_n; f <= {f_n[7:4], 4'h0}; b <= b_n; c <= c_n; d <= d_n; e <= e_n;
            h <= h_n; l <= l_n; sp <= sp_n; pc <= pc_n; ir <= ir_n; cbop <= cbop_n;
            z <= z_n; w <= w_n; mc <= mc_n; ime <= ime_n; ei_pend <= ei_pend_n;
            disp <= disp_n; halt_r <= halt_n; halt_bug <= halt_bug_n; stop_r <= stop_n;
            vec <= vec_n;
        end
    end
endmodule
