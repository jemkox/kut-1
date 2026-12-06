// esp_fw_dpi.sv — the ESP32's end of the link running the ESP32 firmware's
// own code (esp32/w1esp, common/w1link) through DPI-C, in
// tb/esp_fw_sim.c: the UART is modelled here, everything above it is the
// real thing. Its "board" (NAND file, clock, touch script) is described in
// esp_fw_sim.c.
//   +nand_img=FILE +nand_at=OFFSET  the NAND contents (shared with tb/spinand_model.sv)
//   +bad=N                          a factory bad block
//   +esp_unix=S +esp_tz=MIN          the wall clock it sends (default 2026-11-13 14:27:05 UTC, +60)
//   +esp_swipe                      a swipe left on the touch panel once the FPGA runs
//   +esp_phone                      Gadgetbridge's lines once the FPGA runs (esp_fw_sim.c)
// UART: 8N1 at +esp_bit=N cycles a bit (default 80: 937 500 baud at 75 MHz).
`default_nettype none
/* verilator lint_off BLKSEQ */
module esp_fw_dpi (
  input  logic clk,
  input  logic rxd,            // from the FPGA's UART1 TX
  output logic txd,            // to the FPGA's UART1 RX
  output int   errors,
  output int   n_hello
);
  import "DPI-C" function void esp_sim_init(input string nand_file, input longint nand_at, input int bad,
                                             input longint unix_s, input int tz, input int swipe,
                                             input int phone);
  import "DPI-C" function void esp_sim_tick(input longint cyc);
  import "DPI-C" function void esp_sim_rx(input byte b, input longint cyc);
  import "DPI-C" function int  esp_sim_tx();
  import "DPI-C" function int  esp_sim_errors();
  import "DPI-C" function int  esp_sim_hellos();

  int bitc = 80;
  longint cyc = 0;
  initial begin
    string  nf = "";
    longint at = 0, unix_s = 64'd1794580025;
    int     bad = -1, tz = 60;
    void'($value$plusargs("esp_bit=%d", bitc));
    void'($value$plusargs("nand_img=%s", nf));
    void'($value$plusargs("nand_at=%d", at));
    void'($value$plusargs("bad=%d", bad));
    void'($value$plusargs("esp_unix=%d", unix_s));
    void'($value$plusargs("esp_tz=%d", tz));
    errors = 0; n_hello = 0; txd = 1'b1;
    esp_sim_init(nf, at, bad, unix_s, tz, $test$plusargs("esp_swipe") ? 1 : 0,
                 $test$plusargs("esp_phone") ? 1 : 0);
  end

  always @(posedge clk) begin
    cyc++;
    if (cyc % 750 == 0) begin        // every 10 µs at 75 MHz
      esp_sim_tick(cyc);
      errors = esp_sim_errors();
      n_hello = esp_sim_hellos();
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
        else esp_sim_rx(rx_sh, cyc);
      end
    end
  end

  // ---- UART transmit ----
  int tx_cnt = 0, tx_bit = -1;
  logic [7:0] tx_b;
  always @(posedge clk) begin
    if (tx_bit < 0) begin
      int b = esp_sim_tx();
      if (b >= 0) begin tx_b = 8'(b); txd = 1'b0; tx_bit = 0; tx_cnt = bitc; end
    end else if (--tx_cnt == 0) begin
      if (tx_bit < 8) begin txd = tx_b[tx_bit]; tx_bit++; tx_cnt = bitc; end
      else if (tx_bit == 8) begin txd = 1'b1; tx_bit++; tx_cnt = bitc; end
      else tx_bit = -1;
    end
  end
endmodule
