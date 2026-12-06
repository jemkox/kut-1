// ddr_loop_tb.sv — the DDR loopback bring-up test (fpga/primer25k/bringup/
// ddr_loop.sv) with its two jumper wires modelled as delays (+wire=, time
// units; one system cycle is 2). Decodes the report line from the UART and
// passes when it says PASS (+open: no wires, and then it must say FAIL).
`default_nettype none
/* verilator lint_off BLKSEQ */
module ddr_loop_tb;
  logic clk = 1'b0;
  always #1 clk = ~clk;
  logic clk90;
  assign #0.5 clk90 = clk;

  realtime wd = 0.3;
  bit      open_w = 1'b0;                    // +open: no jumper wires (must FAIL)
  initial begin
    void'($value$plusargs("wire=%f", wd));
    open_w = $test$plusargs("open");
  end

  logic dq_o, dq_oen, ck_o, txd, lp, lf;
  logic dq_pin, dq_in, ck_in;
  assign dq_pin = dq_oen ? 1'b0 : dq_o;
  logic dq_w, ck_w;
  assign #(wd) dq_w = dq_pin;
  assign #(wd) ck_w = ck_o;
  assign dq_in = open_w ? 1'b1 : dq_w;       // an open input floats; the pull-up holds it high
  assign ck_in = open_w ? 1'b1 : ck_w;

  localparam int DIV = 4;
  ddr_loop_core #(.WIN_LOG2(12), .UART_DIV(DIV), .REPORT(3000)) DUT(
    .clk(clk), .clk90(clk90), .run(1'b1), .dq_o(dq_o), .dq_oen(dq_oen), .dq_i(dq_in),
    .ck_o(ck_o), .ck_i(ck_in), .txd(txd), .led_pass(lp), .led_fail(lf));

  // UART receiver: DIV cycles a bit
  string line = "";
  int    lines = 0;
  initial begin
    logic [7:0] b;
    forever begin
      @(negedge txd);
      repeat (DIV / 2) @(posedge clk);
      for (int k = 0; k < 8; k++) begin repeat (DIV) @(posedge clk); b[k] = txd; end
      repeat (DIV) @(posedge clk);
      if (b == 8'h0A) begin
        $display("%s", line);
        lines++;
        if (lines == 2) begin
          if (line.substr(line.len() - 4, line.len() - 1) == "PASS") $display("TEST PASSED");
          else $display("TEST FAILED");
          $finish;
        end
        line = "";
      end else if (b != 8'h0D) line = {line, string'(b)};
    end
  end
  initial begin
    #2_000_000;
    $display("TEST FAILED (timeout)");
    $finish;
  end
endmodule
`default_nettype wire
