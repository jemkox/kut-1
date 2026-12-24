// aps_psram_model.sv — behavioural x8 Octal DDR PSRAM (APS256XXN-OBx9
// datasheet rev 1.2; the watch's APS512XXN is two such dies), for testing
// rtl/soc/psram_ctrl.sv.
//  * edges of CK while CE# is low: INST on edge 0, address A3..A0 on 2-5
//  * 00h/20h read, 80h/A0h write, 40h/C0h mode register read/write, FFh
//    Global Reset (registers to their defaults); bursts wrap in the 2 KB page
//  * reads: DQS driven low from clock 3, data from edge 6 + 2 x latency, DQS
//    high with byte 0; variable latency doubles every push_every-th read (a
//    refresh), fixed latency always doubles
//  * writes: data from edge 6 + 2 x WLC, DQS/DM high masks the byte; mode
//    register writes take the byte on edge 8 (latency 1)
//  * outputs change t_out after the CK edge (+t_out=, time units) and hold
//    wrong values for t_settle more (+t_settle=), like a real eye's edges;
//    either may be longer than the time between CK edges
// Counts protocol errors: unknown command, odd start address, a command
// within t_rst of Global Reset, the host driving DQ while the model does, a
// read of never-written memory.
`default_nettype none
/* verilator lint_off BLKSEQ */
module aps_psram_model #(
  parameter realtime T_RST = 20.0           // Global Reset to the next command
) (
  input  logic       ce_n, ck,
  input  logic [7:0] dq_i,
  input  logic       dq_host_oe,
  output logic [7:0] dq_o,
  output logic       dq_oe,
  input  logic       dqs_i,
  input  logic       dqs_host_oe,
  output logic       dqs_o,
  output logic       dqs_oe,
  output int         errors,
  output int         reads,
  output int         writes,
  output int         pushouts
);
  logic [7:0] mem [int];
  logic [7:0] mr  [16];
  realtime    t_out = 0.6;
  realtime    t_settle = 0.0;
  int         push_every = 3;
  realtime    reset_done = 0.0;

  // load a program: hex words (as tools/bin2hex.py writes them) from byte 0
  logic [31:0] pre_img [0:(1 << 20) - 1];
  task automatic preload(string file, int words);
    $readmemh(file, pre_img);
    for (int w = 0; w < words; w++)
      for (int b = 0; b < 4; b++) mem[4 * w + b] = pre_img[w][8 * b +: 8];
  endtask

  task automatic mr_defaults;
    for (int i = 0; i < 16; i++) mr[i] = 8'h00;
    mr[0] = 8'h08;                          // variable latency, LC 5, full drive
    mr[1] = 8'h8D;                          // ULP, APM
    mr[2] = 8'hDE;                          // good die, generation 4, 512 Mb
    mr[4] = 8'h40;                          // WLC 5
    mr[8] = 8'h05;                          // 32-byte hybrid wrap
  endtask

  initial begin
    errors = 0; reads = 0; writes = 0; pushouts = 0;
    dq_oe = 1'b0; dqs_oe = 1'b0; dq_o = '0; dqs_o = 1'b0;
    mr_defaults();
    void'($value$plusargs("t_out=%f", t_out));
    void'($value$plusargs("t_settle=%f", t_settle));
    void'($value$plusargs("push_every=%d", push_every));
  end

  function automatic int wlc(input logic [2:0] c);
    case (c)
      3'b000: wlc = 3; 3'b100: wlc = 4; 3'b010: wlc = 5; 3'b110: wlc = 6;
      3'b001: wlc = 7; 3'b101: wlc = 8; default: wlc = 9;
    endcase
  endfunction

  int          n;                           // edge of the access
  logic [7:0]  inst;
  logic [31:0] addr;
  int          dstart;                      // first data edge
  logic        rd, wr, mrr, mrw, rst_cmd;
  // what the outputs become t_out after this edge
  logic [7:0]  p_dq;
  logic        p_dq_oe, p_dqs, p_dqs_oe;
  logic        ck_d, ck_v;
  // what each edge of the access drives, played out t_out (and t_settle)
  // later by its own edge counters, so the delays may exceed an edge
  logic [7:0]  q_dq  [512];
  logic        q_dqs [512], q_oe [512], q_soe [512], q_on [512];
  int          nd, nv;
  // four short steps each: one long delay swallows a pulse shorter than itself
  // (Verilator 5.032 does, as the standard says), and CK's halves are 1 unit
  // (bits of one vector feeding each other: Verilator 5.020 calls that a loop)
  /* verilator lint_off UNOPTFLAT */
  logic [2:0] d_s, v_s;
  /* verilator lint_on UNOPTFLAT */
  assign #(t_out / 4) d_s[0] = ck;
  assign #(t_out / 4) d_s[1] = d_s[0];
  assign #(t_out / 4) d_s[2] = d_s[1];
  assign #(t_out / 4) ck_d = d_s[2];
  assign #((t_out + t_settle) / 4) v_s[0] = ck;
  assign #((t_out + t_settle) / 4) v_s[1] = v_s[0];
  assign #((t_out + t_settle) / 4) v_s[2] = v_s[1];
  assign #((t_out + t_settle) / 4) ck_v = v_s[2];

  /* verilator lint_off UNUSEDSIGNAL */
  function automatic logic [31:0] at(input int k);  // byte k of the burst, in the page
    at = {addr[31:11], 11'(addr[10:0] + 11'(k))};
  endfunction
  /* verilator lint_on UNUSEDSIGNAL */

  always @(negedge ce_n) begin
    n = 0; nd = 0; nv = 0;
    for (int i = 0; i < 512; i++) q_on[i] = 1'b0;
    if ($realtime < reset_done) errors++;
  end
  always @(posedge ce_n) begin
    if (rst_cmd && n >= 2) begin mr_defaults(); reset_done = $realtime + T_RST; end
    dq_oe = 1'b0; dqs_oe = 1'b0; p_dq_oe = 1'b0; p_dqs_oe = 1'b0; p_dq = '0; p_dqs = 1'b0;
    rd = 0; wr = 0; mrr = 0; mrw = 0; rst_cmd = 0;
  end

  always @(posedge ck or negedge ck) if (!ce_n) begin
    if (n == 0) begin
      inst = dq_i; addr = '0;
      rd = inst == 8'h00 || inst == 8'h20; wr = inst == 8'h80 || inst == 8'hA0;
      mrr = inst == 8'h40; mrw = inst == 8'hC0; rst_cmd = inst == 8'hFF;
      if (!(rd || wr || mrr || mrw || rst_cmd)) errors++;
    end else if (n >= 2 && n <= 5) begin
      addr = {addr[23:0], dq_i};
      if (n == 5) begin
        if ((rd || wr) && addr[0]) errors++;
        if (rd || mrr) begin
          int lat = 3 + int'(mr[0][4:2]);
          if (mr[0][5]) lat = 2 * lat;                    // fixed latency
          else if (rd && push_every > 0 && (reads % push_every) == push_every - 1) begin
            lat = 2 * lat; pushouts++;
          end
          dstart = 6 + 2 * lat;
          if (rd) reads++;
        end
        if (wr)  begin dstart = 6 + 2 * wlc(mr[4][7:5]); writes++; end
        if (mrw) dstart = 8;
      end
    end
    // reads: DQS low from clock 3, then the bytes
    if ((rd || mrr) && n >= 4) begin
      p_dqs_oe = 1'b1;
      p_dq_oe  = n >= dstart;
      p_dqs    = n >= dstart && ((n - dstart) % 2 == 0);
      if (n >= dstart) begin
        if (mrr) p_dq = mr[addr[3:0]];
        else if (mem.exists(int'(at(n - dstart))) != 0) p_dq = mem[int'(at(n - dstart))];
        else p_dq = 8'hXX;
      end
    end
    // writes
    if (wr && n >= dstart && !dqs_i) mem[int'(at(n - dstart))] = dq_i;
    if (mrw && n == dstart) mr[addr[3:0]] = dq_i;
    if (n < 512) begin
      q_on[n] = (rd || mrr) && n >= 4;
      q_dq[n] = p_dq; q_dqs[n] = p_dqs; q_oe[n] = p_dq_oe; q_soe[n] = p_dqs_oe;
    end
    n++;
  end

  // outputs t_out after the edge; the host must not drive at the same time
  always @(posedge ck_d or negedge ck_d) if (!ce_n) begin
    if (nd < 512 && q_on[nd]) begin
      dq_oe = q_oe[nd]; dqs_oe = q_soe[nd];
      if (t_settle > 0.0) begin dq_o = ~q_dq[nd]; dqs_o = ~q_dqs[nd]; end   // in transition
      else begin dq_o = q_dq[nd]; dqs_o = q_dqs[nd]; end
    end
    nd++;
  end
  always @(posedge ck_v or negedge ck_v) if (!ce_n && t_settle > 0.0) begin
    if (nv < 512 && q_on[nv]) begin dq_o = q_dq[nv]; dqs_o = q_dqs[nv]; end
    nv++;
  end
  always @(posedge ck) if (!ce_n && ((dq_oe && dq_host_oe) || (dqs_oe && dqs_host_oe))) errors++;
endmodule
`default_nettype wire
