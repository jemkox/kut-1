// clint_dev.sv - memory-mapped CLINT device at 0x0200_0000 (L1).
// Slots: +0x000 msip, +0x800/+0x4000 mtimecmp_lo, +0x804/+0x4004 mtimecmp_hi,
//        +0x808/+0xBFF8 mtime_lo, +0x80C/+0xBFFC mtime_hi. mtime ticks once per
// instruction. Loads read the execute-point view (mtime includes this
// cycle's retire) so they match the ISS point-of-execution semantics.
`default_nettype none
// CPU_CLINT: the CLINT model with interrupts; off only in the iCE40 build.
`ifndef FPGA
  `define CPU_CLINT
`elsif GOWIN
  `define CPU_CLINT
`endif
/* verilator lint_off UNUSED */
module clint_dev (
  input  logic        clk,
  input  logic        reset,
  input  logic        halt_in,
  input  logic        retire_en,
  input  logic        commit,      // store commit (gated by cache32: dreq+ready)
  input  logic [31:0] ea,          // effective address (load select + commit)
  input  logic [31:0] wdata,       // store data (idex sd_raw)
  input  logic [31:0] mstatus_in,  // mstatus after-MEM view (MIE/SIE bits)
  input  logic [31:0] mie_in,      // mie after MEM-stage write
  input  logic [31:0] mideleg_in,  // interrupt delegation mask after MEM-stage write
  input  logic [1:0]  priv_cur,    // current privilege (3=M, 1=S, 0=U)
`ifdef SOC
  input  logic [31:0] ext_mip,     // SoC: MEIP/MTIP/MSIP from the PLIC and the bus CLINT
`endif
`ifdef CPU_CLINT
  input  logic [31:0] mip_sw_in,   // software-set mip pending bits (except live MSI/MTI)
`endif
  output logic [31:0] ld_data,
  output logic        pending,
  output logic        timer_ready,
  output logic [31:0] cause
`ifdef CPU_CLINT
  ,output logic [31:0] mip_out
  ,output logic [63:0] mt_out
  ,output logic [63:0] cmp_out
`endif
);
  localparam logic [31:0] CLINT_BASE = 32'h0200_0000;

`ifndef CPU_CLINT
  assign ld_data = 32'h0;
  assign pending = 1'b0;
  assign timer_ready = 1'b0;
  assign cause   = 32'h0;
`else
  logic [31:0] st_msip  = 32'h0;
  logic [31:0] st_mtl   = 32'h0;
  logic [31:0] st_mth   = 32'h0;
  logic [31:0] st_cml   = 32'hFFFF_FFFF;
  logic [31:0] st_cmh   = 32'hFFFF_FFFF;

`ifdef LINUX
  // mtime model: a real 64-bit tick counter advanced by the retire signal
  // (mt = (retires + SEED) / RATE; defaults 1/0 = one tick per retired insn
  // like the non-LINUX model). The Linux boot-compare runner re-tunes RATE/
  // SEED via -DMT_RATE / -DMT_SEED so RTL and pinned-spike timer IRQs land
  // on the same retire; the calibration values and their derivation live in
  // the Makefile's linux_mmu_* section, NOT baked into the CPU here.
`ifdef MT_RATE
  localparam int MT_RATE_C = `MT_RATE;
`else
  localparam int MT_RATE_C = 1;
`endif
`ifdef MT_SEED
  localparam int MT_SEED_C = `MT_SEED;
`else
  localparam int MT_SEED_C = 0;
`endif
  logic [63:0] st_ins = 64'd0;
  wire [63:0] ins_view = st_ins + (retire_en ? 64'd1 : 64'd0);
  wire [63:0] mt_now = MT_RATE_C == 1 ? (ins_view + 64'(MT_SEED_C))
                                      : (ins_view + 64'(MT_SEED_C)) / 64'(MT_RATE_C);
`else
  wire [63:0] mt_now = {st_mth, st_mtl} + (retire_en ? 64'd1 : 64'd0);
`endif
`ifdef LINUX
  wire        mtie    = (mt_now >= {st_cmh, st_cml});
`else
  // mtime >= mtimecmp, computed a cycle early for both cases (an instruction
  // retires this cycle or not) from the values the registers will hold, so
  // no 64-bit add and compare sits in front of the interrupt logic.
  logic        ge0_q, ge1_q;                // mtime >= cmp / mtime + 1 >= cmp
  wire        mtie    = retire_en ? ge1_q : ge0_q;
`endif
  wire        msie    = st_msip[0];
  wire [31:0] mip_live = ((mtie ? 32'd1 : 32'd0) << 7) |
                         ((msie ? 32'd1 : 32'd0) << 3);
`ifdef SOC
  // the model above never fires in the SoC (stores go to the bus CLINT)
  wire [31:0] mip_all  = mip_live | (mip_sw_in & 32'hFFFF_FF77) | (ext_mip & 32'h0000_0888);
  assign mip_out = mip_live | (ext_mip & 32'h0000_0888);
`else
  wire [31:0] mip_all  = mip_live | (mip_sw_in & 32'hFFFF_FF77);
  assign mip_out = mip_live;
`endif
  assign mt_out  = mt_now;
  assign cmp_out = {st_cmh, st_cml};
`ifdef LINUX
  assign timer_ready = ({st_mth, st_mtl} >= {st_cmh, st_cml});
`else
  assign timer_ready = ge0_q;
`endif
  wire [31:0] mid     = mideleg_in;
  wire [31:0] ready   = mie_in & mip_all;
  wire [31:0] nd      = ready & ~mid;
  wire [31:0] dl      = ready & mid;
  // Spec/Spike: interrupts handled by a MORE-privileged mode are taken regardless of
  // that mode's enable bit; the enable gate (MIE/SIE) applies when priv == handler
  // priv; interrupts delegated to a LESS-privileged handler are never taken at M.
  wire [31:0] sel     = (priv_cur == 2'b11)
                      ? (((mstatus_in & 32'h0000_0008) != 0) ? nd : 32'h0)
                      : ((ready & ~mid) |
                         (((priv_cur == 2'b01) ? ((mstatus_in & 32'h0000_0002) != 0)
                                               : 1'b1) ? dl : 32'h0));
  // index of the lowest pending bit (same order the ISS uses)
  function automatic logic [4:0] low_idx(input logic [31:0] v);
    low_idx = 5'd0;
    for (int k = 31; k >= 0; k--) if (v[k]) low_idx = 5'(k);
  endfunction
  wire        match   = ((ea & 32'hFFFF_0000) == CLINT_BASE);

  assign pending = (sel != 0);
  assign cause   = (sel != 0) ? (32'h8000_0000 | {27'h0, low_idx(sel)}) : 32'h0;

  always_comb begin
    ld_data = 32'h0;
    if (match) begin
      case (ea[15:0])
        16'h0000: ld_data = st_msip;
        16'h0800: ld_data = st_cml;
        16'h0804: ld_data = st_cmh;
        16'h0808: ld_data = mt_now[31:0];
        16'h080C: ld_data = mt_now[63:32];
        16'h4000: ld_data = st_cml;
        16'h4004: ld_data = st_cmh;
        16'hBFF8: ld_data = mt_now[31:0];
        16'hBFFC: ld_data = mt_now[63:32];
        default: ld_data = 32'h0;
      endcase
    end
  end

  always_ff @(posedge clk) begin
    if (reset) begin
      st_msip <= 32'h0;
      st_mtl  <= 32'h0;
      st_mth  <= 32'h0;
      st_cml  <= 32'hFFFF_FFFF;
      st_cmh  <= 32'hFFFF_FFFF;
    end else if (!halt_in) begin
`ifdef LINUX
      st_ins <= st_ins + (retire_en ? 64'd1 : 64'd0);
`else
      st_mtl <= st_mtl + (retire_en ? 32'd1 : 32'd0);
      if (retire_en && st_mtl == 32'hFFFF_FFFF) st_mth <= st_mth + 32'd1;
`endif
      if (commit) begin
`ifdef LINUX_DEBUG
        if ((ea[15:0] == 16'h4000) || (ea[15:0] == 16'h4004) ||
            (ea[15:0] == 16'h0800) || (ea[15:0] == 16'h0804) ||
            (ea[15:0] == 16'hBFF8) || (ea[15:0] == 16'hBFFC))
          $display("DBG CLINT-W ea=%08x off=%04x val=%08x old=%08x mt=%016x cmp=%016x mtie=%d msie=%d",
                   ea, ea[15:0], wdata,
                   (ea[15:0] == 16'h4004 || ea[15:0] == 16'h0804) ? st_cmh : st_cml,
                   mt_now, {st_cmh, st_cml}, mtie, msie);
`endif
        case (ea[15:0])
          16'h0000: st_msip <= wdata & 32'h1;
          16'h0800: st_cml  <= wdata;
          16'h0804: st_cmh  <= wdata;
          16'h0808: st_mtl  <= wdata;   // direct mtime write overrides tick
          16'h080C: st_mth  <= wdata;
          16'h4000: st_cml  <= wdata;
          16'h4004: st_cmh  <= wdata;
          16'hBFF8: st_mtl  <= wdata;   // Linux mtime low half
          16'hBFFC: st_mth  <= wdata;   // Linux mtime high half
          default: begin end
        endcase
      end
    end
  end
`ifndef LINUX
  // the values st_mt*/st_cm* take at this edge (mirrors the block above)
  logic [31:0] n_mtl, n_mth, n_cml, n_cmh;
  logic [63:0] n_mt, n_cmp;
  always_comb begin
    n_mtl = st_mtl; n_mth = st_mth; n_cml = st_cml; n_cmh = st_cmh;
    if (reset) begin
      n_mtl = 32'h0; n_mth = 32'h0; n_cml = 32'hFFFF_FFFF; n_cmh = 32'hFFFF_FFFF;
    end else if (!halt_in) begin
      n_mtl = st_mtl + (retire_en ? 32'd1 : 32'd0);
      if (retire_en && st_mtl == 32'hFFFF_FFFF) n_mth = st_mth + 32'd1;
      if (commit) begin
        case (ea[15:0])
          16'h0800, 16'h4000: n_cml = wdata;
          16'h0804, 16'h4004: n_cmh = wdata;
          16'h0808, 16'hBFF8: n_mtl = wdata;
          16'h080C, 16'hBFFC: n_mth = wdata;
          default: ;
        endcase
      end
    end
  end
  assign n_mt  = {n_mth, n_mtl};
  assign n_cmp = {n_cmh, n_cml};
  always_ff @(posedge clk) begin
    ge0_q <= n_mt >= n_cmp;
    ge1_q <= n_mt + 64'd1 >= n_cmp;
  end
`endif
`endif
endmodule
`default_nettype wire
