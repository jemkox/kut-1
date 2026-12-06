// gbc_mcu_tb.sv — runs one riscv-tests rv32ui program (env/riscv_test.h,
// code at 0, data at 0x1000) on the shell controller rtl/gbc/gbc_mcu.sv with
// 16 KB of RAM answering every other cycle. make gbc_mcu_test
`timescale 1ns/1ps
module gbc_mcu_tb;
  logic clk = 0, rst = 1;
  always #5 clk = ~clk;
  logic cyc, stb, we, ack, tw;
  logic [31:0] adr, dw, dr, th;
  logic [3:0] sel;
  logic [31:0] mem [4096];
  string hex;
  initial begin
    if (!$value$plusargs("hex=%s", hex)) $fatal(1, "+hex=file");
    for (int i = 0; i < 4096; i++) mem[i] = 32'h0;
    $readmemh(hex, mem);
  end
  gbc_mcu DUT(.clk, .rst, .cyc, .stb, .we, .adr, .dat_w(dw), .sel, .ack, .dat_r(dr),
              .tohost_we(tw), .tohost(th));
  // a RAM that takes a wait cycle, as the shell's bus does
  always_ff @(posedge clk) begin
    ack <= 1'b0;
    if (cyc && stb && !ack) begin
      ack <= 1'b1;
      dr <= mem[adr[13:2]];
      if (we) for (int b = 0; b < 4; b++) if (sel[b]) mem[adr[13:2]][8*b +: 8] <= dw[8*b +: 8];
    end
  end
  initial begin
    repeat (4) @(posedge clk);
    rst = 0;
    repeat (200000) begin
      @(posedge clk);
      if (tw) begin
        if (th == 32'd1) $display("PASS %s", hex);
        else $display("FAIL %s (test %0d)", hex, th >> 1);
        $finish;
      end
    end
    $display("TIMEOUT %s", hex);
    $finish;
  end
endmodule
