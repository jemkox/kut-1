// gowin_timing_top.sv — timing-study wrapper for the Tang Nano 20K: every CPU
// output folds into one registered LED, so the whole core survives synthesis
// with only three pins (clk, reset button, LED).
`default_nettype none
module gowin_timing_top (
  input  logic clk,
  input  logic reset,
  output logic led
);
  logic [7:0] tx;
  logic       txv, h;
  fpga_pipe_top U(.clk(clk), .reset(reset), .uart_tx(tx), .uart_tx_valid(txv), .halt(h));
  always_ff @(posedge clk) led <= ^{tx, txv, h};
endmodule
`default_nettype wire
