// w1_bmu.sv — v2 core: the Zbb operations that take a second cycle (M1).
// Operands are registers (the M1 copies of rs1 / rs2); the result is
// registered into M2 and written from W, like MUL (dependents wait for W).
// op: 1 CLZ 2 CTZ 3 CPOP 4 SEXT.B 5 SEXT.H 6 ZEXT.H 7 MIN 8 MINU 9 MAX
//     10 MAXU 11 ROL 12 ROR 13 RORI 14 ORC.B 15 REV8
`default_nettype none
module w1_bmu (
  input  logic [3:0]  op,
  input  logic [31:0] a,
  input  logic [31:0] b,
  input  logic [4:0]  shamt,       // RORI
  output logic [31:0] res
);
  logic [5:0]  lz, tz, pc;
  always_comb begin
    lz = 6'd32;
    for (int i = 0; i < 32; i++) if (a[i]) lz = 6'(31 - i);
    tz = 6'd32;
    for (int i = 31; i >= 0; i--) if (a[i]) tz = 6'(i);
    pc = 6'd0;
    for (int i = 0; i < 32; i++) pc = pc + 6'(a[i]);
  end
  logic        lts, ltu;
  assign lts = $signed(a) < $signed(b);
  assign ltu = a < b;
  logic [4:0]  rn;                        // right-rotate amount
  assign rn = (op == 4'd11) ? 5'(-b[4:0]) : (op == 4'd12) ? b[4:0] : shamt;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [63:0] rr;                        // only the low word is the result
  /* verilator lint_on UNUSEDSIGNAL */
  assign rr = {a, a} >> rn;
  always_comb begin
    case (op)
      4'd1:  res = {26'h0, lz};
      4'd2:  res = {26'h0, tz};
      4'd3:  res = {26'h0, pc};
      4'd4:  res = {{24{a[7]}}, a[7:0]};
      4'd5:  res = {{16{a[15]}}, a[15:0]};
      4'd6:  res = {16'h0, a[15:0]};
      4'd7:  res = lts ? a : b;
      4'd8:  res = ltu ? a : b;
      4'd9:  res = lts ? b : a;
      4'd10: res = ltu ? b : a;
      4'd11, 4'd12, 4'd13: res = rr[31:0];
      4'd14: res = {{8{|a[31:24]}}, {8{|a[23:16]}}, {8{|a[15:8]}}, {8{|a[7:0]}}};
      default: res = {a[7:0], a[15:8], a[23:16], a[31:24]};
    endcase
  end
endmodule
`default_nettype wire
