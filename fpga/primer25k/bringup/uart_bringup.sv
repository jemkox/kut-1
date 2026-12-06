// uart_bringup.sv — 8N1 transmitter and receiver for the bring-up designs.
`default_nettype none
module uart_tx #(parameter integer DIV = 434) (       // clocks per bit
  input  wire       clk,
  input  wire       go,                               // send `d` (when !busy)
  input  wire [7:0] d,
  output wire       busy,
  output wire       txd
);
  reg [9:0]  sh = 10'h3FF;                            // stop, data, start (LSB first)
  reg [3:0]  n  = 4'd0;
  reg [15:0] t  = 16'd0;
  always @(posedge clk)
    if (n == 4'd0) begin
      if (go) begin sh <= {1'b1, d, 1'b0}; n <= 4'd10; t <= 16'd0; end
    end else if (t == 16'(DIV - 1)) begin
      t <= 16'd0; sh <= {1'b1, sh[9:1]}; n <= n - 4'd1;
    end else t <= t + 16'd1;
  assign busy = n != 4'd0;
  assign txd  = sh[0];
endmodule

module uart_rx #(parameter integer DIV = 434) (
  input  wire       clk,
  input  wire       rxd,
  output reg        v = 1'b0,                         // a byte arrived (one cycle)
  output reg  [7:0] d = 8'd0
);
  reg [2:0]  s = 3'b111;                              // synchroniser
  reg [3:0]  n = 4'd0;                                // bits left (0: idle)
  reg [15:0] t = 16'd0;
  reg [7:0]  sh = 8'd0;
  always @(posedge clk) begin
    s <= {s[1:0], rxd};
    v <= 1'b0;
    if (n == 4'd0) begin
      if (s[2:1] == 2'b10) begin n <= 4'd10; t <= 16'(DIV / 2); end   // start bit edge
    end else if (t == 16'(DIV - 1)) begin
      t <= 16'd0; n <= n - 4'd1;
      if (n == 4'd10) begin
        if (s[2]) n <= 4'd0;                          // start bit gone: a glitch
      end else if (n >= 4'd2) sh <= {s[2], sh[7:1]};
      else begin v <= s[2]; d <= sh; end              // stop bit must be high
    end else t <= t + 16'd1;
  end
endmodule
`default_nettype wire
