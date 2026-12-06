// esp_console_dpi.sv — the ESP32's end of the link in console mode for the
// GBC console bench: the UART here, the script and the real link engine in
// tb/esp_console_sim.c (its plusargs are listed there and in gbc_console_tb.sv).
// UART: 8N1 at +esp_bit=N cycles a bit (default 80: 937 500 baud at 75 MHz).
`default_nettype none
/* verilator lint_off BLKSEQ */
module esp_console_dpi (
  input  logic clk,
  input  logic rxd,            // from the FPGA's UART1 TX
  output logic txd,            // to the FPGA's UART1 RX
  output int   errors,
  output int   state,          // 1 HELLO seen, 2 console started, 4 PWR_DOWN_ACK
  output int   heartbeats
);
  import "DPI-C" function void esp_con_init(input string save_in, input string save_out,
                                             input int asset_at, input int asset_len,
                                             input int down_ms, input int press_ms);
  import "DPI-C" function void esp_con_tick(input longint cyc);
  import "DPI-C" function void esp_con_rx(input byte b, input longint cyc);
  import "DPI-C" function int  esp_con_tx();
  import "DPI-C" function int  esp_con_errors();
  import "DPI-C" function int  esp_con_state();
  import "DPI-C" function int  esp_con_heartbeats();

  int bitc = 80;
  longint cyc = 0;
  initial begin
    string si = "", so = "";
    int at = 32'h0900_0000, len = 32768, down = 0, press = 0;
    void'($value$plusargs("esp_bit=%d", bitc));
    void'($value$plusargs("save_in=%s", si));
    void'($value$plusargs("save_out=%s", so));
    void'($value$plusargs("nand_at=%d", at));
    void'($value$plusargs("asset_len=%d", len));
    void'($value$plusargs("down_ms=%d", down));
    void'($value$plusargs("press_ms=%d", press));
    errors = 0; state = 0; heartbeats = 0; txd = 1'b1;
    esp_con_init(si, so, at, len, down, press);
  end

  always @(posedge clk) begin
    cyc++;
    if (cyc % 750 == 0) begin        // every 10 µs at 75 MHz
      esp_con_tick(cyc);
      errors = esp_con_errors();
      state = esp_con_state();
      heartbeats = esp_con_heartbeats();
    end
  end

  // ---- UART receive (8N1, sampled mid-bit), once the line has idled ----
  int rx_cnt = 0, rx_bit = -1, idle = 0;
  logic [7:0] rx_sh;
  always @(posedge clk) begin
    if (idle < 10 * bitc) idle = rxd ? idle + 1 : 0;
    else if (rx_bit < 0) begin
      if (!rxd) begin rx_bit = 0; rx_cnt = bitc + bitc / 2; end
    end else if (--rx_cnt == 0) begin
      if (rx_bit < 8) begin rx_sh = {rxd, rx_sh[7:1]}; rx_bit++; rx_cnt = bitc; end
      else begin
        rx_bit = -1;
        if (!rxd) $display("#ESP framing error");
        else esp_con_rx(rx_sh, cyc);
      end
    end
  end

  // ---- UART transmit ----
  int tx_cnt = 0, tx_bit = -1;
  logic [7:0] tx_b;
  always @(posedge clk) begin
    if (tx_bit < 0) begin
      int b = esp_con_tx();
      if (b >= 0) begin tx_b = 8'(b); txd = 1'b0; tx_bit = 0; tx_cnt = bitc; end
    end else if (--tx_cnt == 0) begin
      if (tx_bit < 8) begin txd = tx_b[tx_bit]; tx_bit++; tx_cnt = bitc; end
      else if (tx_bit == 8) begin txd = 1'b1; tx_bit++; tx_cnt = bitc; end
      else tx_bit = -1;
    end
  end
endmodule
