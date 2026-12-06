// uart_hello.sv — bring-up step 2: the serial link to the PC works both ways.
// Every second it prints a line at 115200 baud over the Dock's USB-C port;
// every character typed in the terminal comes back (echo). READY blinks
// once per line, DONE toggles on each received character.
`default_nettype none
module uart_hello (
  input  wire clk_50,
  input  wire btn,               // S1, high while pressed: hold to pause the lines (echo still works)
  input  wire uart_rxd,
  output wire uart_txd,
  output reg  led_ready = 1'b0,
  output reg  led_done  = 1'b0
);
  localparam integer DIV = 434;                       // 50 MHz / 115200
  localparam integer LEN = 34;
  function automatic [7:0] msg(input [5:0] i);
    case (i)
      0: msg = "W";  1: msg = "a";  2: msg = "t";  3: msg = "c";  4: msg = "h";
      5: msg = " ";  6: msg = "1";  7: msg = " ";  8: msg = "b";  9: msg = "r";
      10: msg = "i"; 11: msg = "n"; 12: msg = "g"; 13: msg = "-"; 14: msg = "u";
      15: msg = "p"; 16: msg = ":"; 17: msg = " "; 18: msg = "U"; 19: msg = "A";
      20: msg = "R"; 21: msg = "T"; 22: msg = " "; 23: msg = "O"; 24: msg = "K";
      25: msg = " "; 26: msg = "1"; 27: msg = "1"; 28: msg = "5"; 29: msg = "2";
      30: msg = "0"; 31: msg = "0"; 32: msg = 8'h0D; 33: msg = 8'h0A;
      default: msg = " ";
    endcase
  endfunction

  wire       busy, rx_v;
  wire [7:0] rx_d;
  reg        go = 1'b0;
  reg  [7:0] d  = 8'd0;
  uart_tx #(.DIV(DIV)) TX(.clk(clk_50), .go(go), .d(d), .busy(busy), .txd(uart_txd));
  uart_rx #(.DIV(DIV)) RX(.clk(clk_50), .rxd(uart_rxd), .v(rx_v), .d(rx_d));

  reg [25:0] sec = 26'd0;                             // one-second tick
  reg [5:0]  i   = 6'd0;
  reg        line = 1'b0;                             // a line is being sent
  reg        echo = 1'b0;
  reg [7:0]  echo_d = 8'd0;
  always @(posedge clk_50) begin
    go <= 1'b0;
    sec <= (sec == 26'd49_999_999) ? 26'd0 : sec + 26'd1;
    if (sec == 26'd0 && !btn && !line) begin line <= 1'b1; i <= 6'd0; led_ready <= ~led_ready; end
    if (rx_v) begin echo <= 1'b1; echo_d <= rx_d; led_done <= ~led_done; end
    if (!busy && !go) begin
      if (echo) begin d <= echo_d; go <= 1'b1; echo <= 1'b0; end
      else if (line) begin
        d <= msg(i); go <= 1'b1;
        if (i == 6'(LEN - 1)) line <= 1'b0; else i <= i + 6'd1;
      end
    end
  end
endmodule
`default_nettype wire
