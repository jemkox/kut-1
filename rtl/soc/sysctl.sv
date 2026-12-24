// sysctl.sv — SYSCTL at 0x1000_5000 (contract §5.1).
`default_nettype none
module sysctl #(
  parameter logic [31:0] SYS_CLK_HZ = 32'd75_000_000,
  parameter logic [31:0] VERSION    = 32'h0001_0000
) (
  input  logic        clk,
  input  logic        rst,                  // power-on / PLL reset
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  input  logic [3:0]  sel,                  // registers are 32-bit (contract §3.2)
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  output logic        ack,
  output logic [31:0] dat_r,
  input  logic        bus_timeout,          // pulse from the interconnect
  input  logic        ram_ready,
  input  logic [1:0]  ram_cal = 2'b00,      // PSRAM calibration phases [1:0]
  output logic        soft_reset,           // one-cycle pulse
  output logic [5:0]  leds
);
  logic        st_timeout;
  logic [31:0] scratch;
  logic [7:0]  off;
  assign off = adr[7:0];

  always_ff @(posedge clk) begin
    ack <= stb && !ack;
    soft_reset <= 1'b0;
    if (rst) begin
      st_timeout <= 1'b0; leds <= 6'h0; scratch <= 32'h0;   // SCRATCH survives soft reset only
    end else begin
      if (bus_timeout) st_timeout <= 1'b1;
      if (stb && we && !ack) begin
        case (off)
          8'h0C: if (dat_w[0]) st_timeout <= 1'b0;
          8'h10: soft_reset <= dat_w == 32'hDEAD_0001;
          8'h14: scratch <= dat_w;
          8'h18: leds <= dat_w[5:0];
          default: ;
        endcase
      end
    end
  end

  always_comb begin
    case (off)
      8'h00:   dat_r = 32'h5731_0001;
      8'h04:   dat_r = VERSION;
      8'h08:   dat_r = SYS_CLK_HZ;
      8'h0C:   dat_r = {28'h0, ram_cal, ram_ready, st_timeout};
      8'h14:   dat_r = scratch;
      8'h18:   dat_r = {26'h0, leds};
      default: dat_r = 32'h0;
    endcase
  end
endmodule
`default_nettype wire
