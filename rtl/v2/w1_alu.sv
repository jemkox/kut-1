// w1_alu.sv — v2 core ALU: the base ALU (alu.sv) plus the Zba / Zbb
// operations that finish in X.
// op: 0 ADD 1 SUB 2 AND 3 OR 4 XOR 5 SLL 6 SRL 7 SRA 8 SLT 9 SLTU
//     10 SH1ADD 11 SH2ADD 12 SH3ADD 13 ANDN 14 ORN 15 XNOR
`default_nettype none
module w1_alu (
  input  logic [31:0] a,
  input  logic [31:0] b,
  input  logic [3:0]  op,
  output logic [31:0] res,
  output logic        eq,          // a == b
  output logic        slt_r,       // signed a < b
  output logic        sltu_r       // unsigned a < b
);
  logic [31:0] sub, shadd;
  logic [4:0]  sh;
  assign sh     = b[4:0];
  assign sub    = a - b;
  assign eq     = (a == b);
  assign slt_r  = ($signed(a) < $signed(b));
  assign sltu_r = (a < b);
  // one adder for the three shift-adds, beside the main one
  assign shadd  = (op[1:0] == 2'b10 ? {a[30:0], 1'b0} :
                   op[1:0] == 2'b11 ? {a[29:0], 2'b00} : {a[28:0], 3'b000}) + b;

  always_comb begin
    case (op)
      4'd0:  res = a + b;
      4'd1:  res = sub;
      4'd2:  res = a & b;
      4'd3:  res = a | b;
      4'd4:  res = a ^ b;
      4'd5:  res = a << sh;
      4'd6:  res = a >> sh;
      4'd7:  res = $signed(a) >>> sh;
      4'd8:  res = {31'b0, slt_r};
      4'd9:  res = {31'b0, sltu_r};
`ifdef W1_NO_ZB                 // (ops 10-15 never come)
      default: res = {31'b0, sltu_r};
`else
      4'd10, 4'd11, 4'd12: res = shadd;
      4'd13: res = a & ~b;
      4'd14: res = a | ~b;
      default: res = ~(a ^ b);
`endif
    endcase
  end
endmodule
`default_nettype wire
