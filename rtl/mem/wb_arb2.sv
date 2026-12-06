// wb_arb2.sv — two-master Wishbone B4 arbiter. Master 1 (data cache) wins a
// tie; the winner keeps the bus until it drops CYC, so a burst is never split.
// One idle cycle between owners keeps a late ACK from reaching the new owner.
`default_nettype none
module wb_arb2 (
  input  logic        clk,
  input  logic        reset,
  // master 0 (instruction cache, read-only)
  input  logic        m0_cyc,
  input  logic        m0_stb,
  input  logic [31:0] m0_adr,
  input  logic [2:0]  m0_cti,
  output logic        m0_ack,
  output logic        m0_err,
  // master 1 (data cache)
  input  logic        m1_cyc,
  input  logic        m1_stb,
  input  logic        m1_we,
  input  logic [31:0] m1_adr,
  input  logic [31:0] m1_dat,
  input  logic [3:0]  m1_sel,
  input  logic [2:0]  m1_cti,
  output logic        m1_ack,
  output logic        m1_err,
  // slave side
  output logic        s_cyc,
  output logic        s_stb,
  output logic        s_we,
  output logic [31:0] s_adr,
  output logic [31:0] s_dat,
  output logic [3:0]  s_sel,
  output logic [2:0]  s_cti,
  input  logic        s_ack,
  input  logic        s_err
);
  logic locked, owner_q, owner;
  assign owner = locked ? owner_q : m1_cyc;

  always_ff @(posedge clk) begin
    if (reset) begin
      locked <= 1'b0; owner_q <= 1'b0;
    end else begin
      locked  <= owner ? m1_cyc : m0_cyc;
      owner_q <= owner;
    end
  end

  assign s_cyc = owner ? m1_cyc : m0_cyc;
  assign s_stb = owner ? m1_stb : m0_stb;
  assign s_we  = owner && m1_we;
  assign s_adr = owner ? m1_adr : m0_adr;
  assign s_dat = m1_dat;
  assign s_sel = owner ? m1_sel : 4'hF;
  assign s_cti = owner ? m1_cti : m0_cti;
  // a response comes at least a cycle after its request, when the bus is
  // locked: route it with the registered owner (no CYC on the way back)
  assign m0_ack = locked && !owner_q && s_ack;
  assign m1_ack = locked &&  owner_q && s_ack;
  assign m0_err = locked && !owner_q && s_err;
  assign m1_err = locked &&  owner_q && s_err;
endmodule
`default_nettype wire
