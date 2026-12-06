// clint_wb.sv — CLINT at 0x0200_0000 (contract §6.3), SiFive layout:
// msip +0x0000, mtimecmp +0x4000/+0x4004, mtime +0xBFF8/+0xBFFC.
// mtime is 64-bit and ticks once every TICK_DIV sys_clk cycles (1 MHz).
// mtip and msip are registered.
`default_nettype none
module clint_wb #(
  parameter int TICK_DIV = 75               // sys_clk / 1 MHz
) (
  input  logic        clk,
  input  logic        rst,
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  input  logic [3:0]  sel,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  output logic        ack,
  output logic [31:0] dat_r,
  output logic        mtip,
  output logic        msip
);
  localparam int DW = (TICK_DIV > 1) ? $clog2(TICK_DIV) : 1;
  logic [63:0] mtime, mtimecmp;
  logic [DW-1:0] div;
  logic        tick, wr;
  logic [15:0] off;
  assign off  = adr[15:0];
  assign tick = (TICK_DIV <= 1) || div == DW'(TICK_DIV - 1);
  assign wr   = stb && we && !ack;

  always_ff @(posedge clk) begin
    ack <= stb && !ack;
    if (rst) begin
      mtime <= 64'h0; mtimecmp <= '1; msip <= 1'b0; div <= '0; mtip <= 1'b0;
    end else begin
      div <= tick ? '0 : div + 1'b1;
      if (tick) mtime <= mtime + 64'd1;
      if (wr) begin
        case (off)
          16'h0000: msip <= dat_w[0];
          16'h4000: mtimecmp[31:0]  <= dat_w;
          16'h4004: mtimecmp[63:32] <= dat_w;
          16'hBFF8: mtime[31:0]     <= dat_w;
          16'hBFFC: mtime[63:32]    <= dat_w;
          default: ;
        endcase
      end
      mtip <= mtime >= mtimecmp;
    end
  end

  always_comb begin
    case (off)
      16'h0000: dat_r = {31'h0, msip};
      16'h4000: dat_r = mtimecmp[31:0];
      16'h4004: dat_r = mtimecmp[63:32];
      16'hBFF8: dat_r = mtime[31:0];
      16'hBFFC: dat_r = mtime[63:32];
      default:  dat_r = 32'h0;
    endcase
  end
endmodule
`default_nettype wire
