// mdiu_gw5a_tb.sv - random and edge-case check of the GW5A MDU against the
// RV32M definitions. `make mdiu_gw5a_test` (runs with and without GOWIN_DSP).
`default_nettype none
/* verilator lint_off UNUSEDSIGNAL */
module mdiu_gw5a_tb;
  logic clk = 0, reset = 1;
  logic idex_valid = 0, is_m = 0, idex_done = 0;
  logic [2:0] op = 0;
  logic [31:0] a = 0, b = 0, result;
  logic active, done_now;
  mdiu_gw5a dut(.clk(clk), .reset(reset), .idex_valid(idex_valid), .is_m(is_m), .is_ill(1'b0), .abort(1'b0),
                .idex_done(idex_done), .ex_stall(1'b0), .op(op), .a(a), .b(b),
                .md_active(active), .md_done_now(done_now), .result(result));
  always #1 clk <= ~clk;

  function automatic logic [31:0] ref_md(input logic [2:0] o, input logic [31:0] x, y);
    logic signed [63:0] ss; logic [63:0] uu; logic signed [64:0] su;
    ss = $signed(x) * $signed(y);
    uu = {32'h0, x} * {32'h0, y};
    su = $signed({x[31], x}) * $signed({1'b0, y});
    case (o)
      3'd0: ref_md = uu[31:0];
      3'd1: ref_md = ss[63:32];
      3'd2: ref_md = su[63:32];
      3'd3: ref_md = uu[63:32];
      3'd4: ref_md = (y == 0) ? 32'hFFFF_FFFF : (x == 32'h8000_0000 && y == 32'hFFFF_FFFF) ? x : 32'($signed(x) / $signed(y));
      3'd5: ref_md = (y == 0) ? 32'hFFFF_FFFF : x / y;
      3'd6: ref_md = (y == 0) ? x : (x == 32'h8000_0000 && y == 32'hFFFF_FFFF) ? 32'h0 : 32'($signed(x) % $signed(y));
      default: ref_md = (y == 0) ? x : x % y;
    endcase
  endfunction

  int errors = 0, n = 0, cyc;
  logic [31:0] edges [0:7] = '{32'h0, 32'h1, 32'hFFFF_FFFF, 32'h8000_0000, 32'h7FFF_FFFF,
                               32'h0000_FFFF, 32'hFFFF_0000, 32'h0400_0000};
  task automatic run(input logic [2:0] o, input logic [31:0] x, y);
    @(negedge clk); op = o; a = x; b = y; idex_valid = 1; is_m = 1; idex_done = 0;
    cyc = 0;
    while (!done_now) begin @(negedge clk); cyc++; if (cyc > 64) break; end
    @(negedge clk); idex_done = 1; is_m = 0; idex_valid = 0;   // EX moves on
    n++;
    if (result !== ref_md(o, x, y)) begin
      errors++;
      if (errors < 10) $display("FAIL op=%0d a=%08x b=%08x got=%08x want=%08x", o, x, y, result, ref_md(o, x, y));
    end
  endtask

  initial begin
    repeat (3) @(negedge clk); reset = 0;
    for (int o = 0; o < 8; o++)
      for (int i = 0; i < 8; i++) for (int j = 0; j < 8; j++) run(3'(o), edges[i], edges[j]);
    for (int k = 0; k < 4000; k++) run(3'($urandom), $urandom, (k % 7 == 0) ? 32'($urandom % 8) : $urandom);
    if (errors == 0) $display("TEST PASSED (%0d ops)", n);
    else $display("TEST FAILED: %0d of %0d", errors, n);
    $finish;
  end
endmodule
/* verilator lint_on UNUSEDSIGNAL */
`default_nettype wire
