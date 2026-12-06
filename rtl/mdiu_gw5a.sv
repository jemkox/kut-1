// mdiu_gw5a.sv - multiply/divide unit for the GW5A (watch) build. Same ports
// and handshake as mdiu_fpga.sv; built so no long path starts at the
// forwarded operands: the start cycle only registers a, b and op.
//
// MUL*: two GW5A DSPs (MULT27X36) multiply non-negative slices,
//   a[25:0] * b and a[31:26] * b, so the result is the same whether the DSP
//   treats its inputs as signed or unsigned. MULH/MULHSU sign corrections are
//   summed next to the partial products and subtracted in the last cycle.
//   start -> M1 (DSP) -> M2 (sum, correction) -> M3 (result): 4 cycles.
// DIV*/REM*: operand magnitudes in their own cycle, 32 restoring steps, then
//   the sign fix in its own cycle.
`ifdef GOWIN
`default_nettype none
module mdiu_gw5a (
  input  logic        clk,
  input  logic        reset,
  input  logic        idex_valid,
  input  logic        is_m,
  input  logic        is_ill,
  input  logic        idex_done,
  input  logic        ex_stall,
  input  logic        abort,                // drop the operation (its instruction was killed)
  input  logic [2:0]  op,
  input  logic [31:0] a,
  input  logic [31:0] b,
  output logic        md_active,
  output logic        md_done_now,
  output logic [31:0] result
);
  typedef enum logic [2:0] {S_IDLE, S_M1, S_M2, S_M3, S_D0, S_DIV, S_DFIX} st_t;
  st_t s;

  logic [31:0] ra, rb;
  logic [2:0]  rop;
  logic        start;
  assign start = s == S_IDLE && idex_valid && is_m && !is_ill && !idex_done && !ex_stall;

  // ---- multiply ----
  logic [62:0] p0;                          // a[25:0] * b (58 bits used)
  /* verilator lint_off UNUSEDSIGNAL */
  logic [62:0] p1;                          // a[31:26] * b (38 bits used)
  /* verilator lint_on UNUSEDSIGNAL */
  logic [63:0] prod;
  logic [31:0] corr;
`ifdef GOWIN_DSP
  MULT27X36 #(.OREG_CLK("CLK0")) M0(
    .DOUT(p0), .A({1'b0, ra[25:0]}), .B({4'h0, rb}), .D(26'h0),
    .CLK({1'b0, clk}), .CE(2'b01), .RESET(2'b00), .PSEL(1'b0), .PADDSUB(1'b0));
  MULT27X36 #(.OREG_CLK("CLK0")) M1(
    .DOUT(p1), .A({21'h0, ra[31:26]}), .B({4'h0, rb}), .D(26'h0),
    .CLK({1'b0, clk}), .CE(2'b01), .RESET(2'b00), .PSEL(1'b0), .PADDSUB(1'b0));
`else
  always_ff @(posedge clk) begin
    p0 <= 63'({37'h0, ra[25:0]} * {31'h0, rb});
    p1 <= 63'({57'h0, ra[31:26]} * {31'h0, rb});
  end
`endif

  // ---- divide ----
  logic [31:0] Dm, Bm, Rem, Q;
  logic [4:0]  step;
  logic        neg_q, neg_r;
  logic [32:0] nr, ssub;
  assign nr   = {Rem, Dm[31]};
  assign ssub = nr - {1'b0, Bm};

  logic sgn_a, sgn_b, div_s;
  assign sgn_a = rop == 3'd1 || rop == 3'd2;          // MULH, MULHSU
  assign sgn_b = rop == 3'd1;                          // MULH
  assign div_s = rop == 3'd4 || rop == 3'd6;           // DIV, REM

  assign md_active   = s != S_IDLE;
  assign md_done_now = s == S_M3 || s == S_DFIX || (s == S_D0 && rb == 32'h0);

  always_ff @(posedge clk) begin
    if (reset) begin
      s <= S_IDLE;
      result <= 32'h0;
    end else if (abort && s != S_IDLE) begin
      s <= S_IDLE;
    end else begin
      case (s)
        S_IDLE: if (start) begin
          ra <= a; rb <= b; rop <= op;
          s <= (op <= 3'd3) ? S_M1 : S_D0;
        end
        S_M1: s <= S_M2;                                // DSPs register p0/p1
        S_M2: begin
          prod <= {1'b0, p0} + {p1[37:0], 26'h0};
          corr <= ((sgn_a && ra[31]) ? rb : 32'h0) + ((sgn_b && rb[31]) ? ra : 32'h0);
          s <= S_M3;
        end
        S_M3: begin
          result <= (rop == 3'd0) ? prod[31:0] : prod[63:32] - corr;
          s <= S_IDLE;
        end
        S_D0: begin
          if (rb == 32'h0) begin
            result <= (rop == 3'd4 || rop == 3'd5) ? 32'hFFFF_FFFF : ra;
            s <= S_IDLE;
          end else begin
            Bm <= (div_s && rb[31]) ? -rb : rb;
            Dm <= (div_s && ra[31]) ? -ra : ra;
            neg_q <= div_s && (ra[31] ^ rb[31]);
            neg_r <= div_s && ra[31];
            Rem <= 32'h0; Q <= 32'h0; step <= 5'd0;
            s <= S_DIV;
          end
        end
        S_DIV: begin
          Dm <= Dm << 1;
          if (!ssub[32]) begin Rem <= ssub[31:0]; Q <= {Q[30:0], 1'b1}; end
          else           begin Rem <= nr[31:0];   Q <= {Q[30:0], 1'b0}; end
          step <= step + 5'd1;
          if (step == 5'd31) s <= S_DFIX;
        end
        S_DFIX: begin
          if (rop == 3'd4 || rop == 3'd5) result <= neg_q ? -Q : Q;
          else                            result <= neg_r ? -Rem : Rem;
          s <= S_IDLE;
        end
        default: s <= S_IDLE;
      endcase
    end
  end
endmodule
`default_nettype wire
`endif

`ifdef GOWIN_DSP
`ifndef SYNTHESIS
// Simulation model of the GW5A MULT27X36 as used above (output register only,
// non-negative inputs, so signedness does not matter).
/* verilator lint_off UNUSEDPARAM */
/* verilator lint_off DECLFILENAME */
module MULT27X36 #(
  parameter AREG_CLK = "BYPASS", BREG_CLK = "BYPASS", OREG_CLK = "BYPASS"
) (
/* verilator lint_on UNUSEDPARAM */
/* verilator lint_on DECLFILENAME */
  output logic [62:0] DOUT,
  input  logic [26:0] A,
  input  logic [35:0] B,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [25:0] D,
  input  logic [1:0]  CLK, CE, RESET,
  input  logic        PSEL, PADDSUB
  /* verilator lint_on UNUSEDSIGNAL */
);
  always_ff @(posedge CLK[0]) if (CE[0]) DOUT <= 63'({36'h0, A} * {27'h0, B});
endmodule
`endif
`endif
