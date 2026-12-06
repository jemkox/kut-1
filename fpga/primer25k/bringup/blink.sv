// blink.sv — bring-up step 1: the toolchain, the bitstream and the board work.
// READY blinks from a counter on the 50 MHz oscillator at about 0.75 Hz, four
// times faster while S1 is held. (DONE stays lit: the open toolchain cannot
// free the GW5A's DONE pin, measured 2026-11-19.)
`default_nettype none
module blink (
  input  wire clk_50,
  input  wire btn,               // S1, high while pressed (no resistor on the Dock)
  input  wire uart_rxd,          // unused here; keeps one pin file for all steps
  output wire uart_txd,
  output wire led_ready,
  output wire led_done
);
  reg [25:0] c = 26'd0;
  always @(posedge clk_50) c <= c + 26'd1;
  assign led_ready = btn ? c[23] : c[25];
  assign led_done  = c[23];
  assign uart_txd  = 1'b1 | uart_rxd;     // idle line
endmodule
`default_nettype wire
