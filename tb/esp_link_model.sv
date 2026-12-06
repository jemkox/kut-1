// esp_link_model.sv — the ESP32's end of the link (contract §10) for the
// NAND boot ROM: UART 8N1 at +esp_bit=N cycles a bit (default 80: 937 500
// baud at 75 MHz), COBS frames with CRC-16/CCITT-FALSE. It answers HELLO
// with an ACK and HELLO_RSP(boot_slot = +boot_slot=N, default 0), ACKs
// every other frame except ACK, and prints "#ESP <type> ..." for each frame
// it receives. Bad frames (COBS, length, CRC) count as errors.
`default_nettype none
/* verilator lint_off BLKSEQ */
module esp_link_model (
  input  logic clk,
  input  logic rxd,            // from the FPGA's UART1 TX
  output logic txd,            // to the FPGA's UART1 RX
  output int   errors,
  output int   n_hello
);
  int bitc = 80;
  logic [7:0] slot = 8'd0;
  initial begin
    /* verilator lint_off UNUSEDSIGNAL */
    int sl;
    /* verilator lint_on UNUSEDSIGNAL */
    void'($value$plusargs("esp_bit=%d", bitc));
    if ($value$plusargs("boot_slot=%d", sl) != 0) slot = 8'(sl);
    errors = 0; n_hello = 0; txd = 1'b1;
  end

  function automatic logic [15:0] crc16(input logic [7:0] d[$]);
    logic [15:0] c = 16'hFFFF;
    foreach (d[i]) begin
      c ^= {d[i], 8'h00};
      for (int k = 0; k < 8; k++) c = c[15] ? (c << 1) ^ 16'h1021 : c << 1;
    end
    return c;
  endfunction

  // ---- transmit queue: whole COBS-encoded frames ----
  logic [7:0] txq[$];
  task automatic send(input logic [7:0] typ, input logic [7:0] seq, input logic [7:0] p[$]);
    logic [7:0] raw[$], enc[$];
    logic [15:0] c;
    int code_at, code;
    raw = {typ, seq, 8'(p.size()), 8'(p.size() >> 8)};
    foreach (p[i]) raw.push_back(p[i]);
    c = crc16(raw);
    raw.push_back(c[7:0]); raw.push_back(c[15:8]);
    enc.push_back(8'h01); code_at = 0; code = 1;
    foreach (raw[i]) begin
      if (raw[i] == 8'h00) begin
        enc[code_at] = 8'(code); code_at = enc.size(); enc.push_back(8'h01); code = 1;
      end else begin
        enc.push_back(raw[i]); code++;
        if (code == 255) begin enc[code_at] = 8'(code); code_at = enc.size(); enc.push_back(8'h01); code = 1; end
      end
    end
    enc[code_at] = 8'(code);
    foreach (enc[i]) txq.push_back(enc[i]);
    txq.push_back(8'h00);
  endtask

  // ---- received frames ----
  task automatic got_frame(input logic [7:0] e[$]);
    logic [7:0] f[$], p[$];
    int i = 0, len;
    while (i < e.size()) begin
      int code = int'(e[i]); i++;
      if (code == 0 || i + code - 1 > e.size()) begin errors++; $display("#ESP bad COBS"); return; end
      for (int k = 1; k < code; k++) begin f.push_back(e[i]); i++; end
      if (code != 255 && i < e.size()) f.push_back(8'h00);
    end
    if (f.size() < 6) begin errors++; $display("#ESP short frame"); return; end
    len = int'(f[2]) | (int'(f[3]) << 8);
    if (f.size() != 6 + len) begin errors++; $display("#ESP bad length"); return; end
    begin
      logic [7:0] body[$];
      for (int k = 0; k < 4 + len; k++) body.push_back(f[k]);
      if (crc16(body) != {f[5 + len], f[4 + len]}) begin errors++; $display("#ESP bad CRC"); return; end
    end
    case (f[0])
      8'h00: $display("#ESP ACK seq=%0d status=%0d", f[4], f[5]);
      8'h01: begin
        n_hello++;
        $display("#ESP HELLO stage=%0d image=%c%c%c%c proto=%0d", f[4], f[9], f[10], f[11], f[12], f[13]);
        send(8'h00, f[1], '{f[1], 8'h00});               // ACK
        // HELLO_RSP: boot_slot, esp_fw_version, unix_ms, wake_reason, proto
        p = '{slot, 8'h01, 8'h00, 8'h01, 8'h00};
        for (int k = 0; k < 8; k++) p.push_back(8'h00);
        p.push_back(8'h00); p.push_back(8'h01);
        send(8'h02, 8'h00, p);
      end
      default: begin
        $display("#ESP frame type %02h", f[0]);
        send(8'h00, f[1], '{f[1], 8'h00});
      end
    endcase
  endtask

  // ---- UART receive (8N1, sampled mid-bit) ----
  // (listens only once the line has been idle for a frame's time: before
  // the FPGA sets its UART up the line is not a UART yet)
  int rx_cnt = 0, rx_bit = -1, idle = 0;
  logic [7:0] rx_sh;
  logic [7:0] rx_buf[$];
  always @(posedge clk) begin
    if (idle < 10 * bitc) idle = rxd ? idle + 1 : 0;
    else if (rx_bit < 0) begin
      if (!rxd) begin rx_bit = 0; rx_cnt = bitc + bitc / 2; end     // start bit
    end else if (--rx_cnt == 0) begin
      if (rx_bit < 8) begin rx_sh = {rxd, rx_sh[7:1]}; rx_bit++; rx_cnt = bitc; end
      else begin                                                  // stop bit
        rx_bit = -1;
        if (!rxd) begin errors++; $display("#ESP framing error"); end
        else if (rx_sh == 8'h00) begin got_frame(rx_buf); rx_buf = {}; end
        else rx_buf.push_back(rx_sh);
      end
    end
  end

  // ---- UART transmit ----
  int tx_cnt = 0, tx_bit = -1;
  logic [7:0] tx_b;
  always @(posedge clk) begin
    if (tx_bit < 0) begin
      if (txq.size() != 0) begin tx_b = txq.pop_front(); txd = 1'b0; tx_bit = 0; tx_cnt = bitc; end
    end else if (--tx_cnt == 0) begin
      if (tx_bit < 8) begin txd = tx_b[tx_bit]; tx_bit++; tx_cnt = bitc; end
      else if (tx_bit == 8) begin txd = 1'b1; tx_bit++; tx_cnt = bitc; end
      else tx_bit = -1;
    end
  end
endmodule
