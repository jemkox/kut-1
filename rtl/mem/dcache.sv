// dcache.sv — direct-mapped, write-through data cache with a write buffer,
// 32-byte lines refilled by 8-beat Wishbone bursts.
//
// CPU side uses cache32's EX-stage handshake: the instruction stays in EX
// until mem_ready. Cycle 1 reads the data and tag RAMs with only the address
// bits (nothing else in front of the RAM address); cycle 2 compares the tag
// and answers. Accesses that xword a word boundary take a second phase for
// the next word. Stores write through a 4-entry write buffer and update the
// line on a hit (no allocate on a store miss), so RAM is always current and
// the display DMA never sees stale pixels.
// Atomics (sim CPU only): an AMO/SC completes like a load, and amo_new is
// written in the same cycle the old value is returned.
`default_nettype none
module dcache #(
  parameter int LINES = 256,                // 256 x 32 B = 8 KB
  parameter int WBUF  = 4,
  parameter bit SOC   = 1'b0                // 1: only RAM and boot ROM are cacheable
) (
  input  logic        clk,
  input  logic        reset,
  input  logic        flush_all,
  input  logic        dreq,                 // RAM load/store in EX this cycle
  input  logic        ld,
  input  logic        st,
  input  logic [31:0] ea,
  input  logic [31:0] sd_raw,
  input  logic [1:0]  ssz,                  // store size
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [2:0]  ld_f3,                // load funct3 (size in [1:0])
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic        amo_v,                // AMO/LR/SC (completes like a load)
  input  logic        amo_lr,
  input  logic        amo_sc,
  input  logic [31:0] amo_new,
  output logic        amo_sc_ok,
  output logic [31:0] ld_raw,
  output logic        ready,                // this request completes now
  output logic        busy,                 // working on a request (not idle)
  output logic        inv_req,              // a store reached RAM order
  output logic [31:0] inv_addr,
  output logic        wbuf_empty,
  output logic        refill_start,
  // Wishbone master
  output logic        wb_cyc,
  output logic        wb_stb,
  output logic        wb_we,
  output logic [31:0] wb_adr,
  output logic [31:0] wb_dat_o,
  output logic [3:0]  wb_sel,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack,
  input  logic        wb_err,
  input  logic [31:0] wb_dat_i
);
  localparam int IW = $clog2(LINES);
  localparam int TW = 32 - IW - 5;
  localparam int BW = $clog2(WBUF);

  // S_UNC: uncached load on the bus; S_UDONE: answer it (also used to answer
  // a load whose refill got a bus error, with all-ones)
  typedef enum logic [2:0] {S_IDLE, S_LOOK, S_REFILL, S_REISSUE, S_UNC, S_UDONE} st_t;
  st_t s;

  logic [31:0]   data [0:LINES*8-1];
  logic [TW-1:0] tags [0:LINES-1];
  logic [LINES-1:0] valid;

  // request latched in cycle 1
  logic [31:0] q_ea, q_sd, lo_part;
  logic [29:0] q_wa;                        // word address of the current phase
  logic        q_ld, q_st, q_amo, q_lr, q_sc;
  logic [2:0]  q_nby;
  logic        phase;
  logic [31:0] rd_word, unc_data;
  logic [TW-1:0] rd_tag;

  // reservation for LR/SC
  logic        res_v;
  logic [31:0] res_a;

  // write buffer
  (* ram_style = "registers" *) logic [29:0] wq_adr [0:WBUF-1];
  (* ram_style = "registers" *) logic [31:0] wq_dat [0:WBUF-1];
  (* ram_style = "registers" *) logic [3:0]  wq_sel [0:WBUF-1];
  logic [BW:0] wq_n;
  logic [BW-1:0] wq_rp, wq_wp;

  // refill bookkeeping
  logic [2:0]    beat;
  logic [IW-1:0] fill_idx;
  logic [TW-1:0] fill_tag;
  logic          bus_write;                 // a buffered write is on the bus

  // ---- current phase ----
  logic [29:0] wa;                          // word address of this phase
  /* verilator lint_off UNUSEDSIGNAL */
  logic [29:0] wa_nx;                       // next word (second phase)
  /* verilator lint_on UNUSEDSIGNAL */
  logic [IW-1:0] wa_idx;
  logic        same, hit, xword, last_phase;
  logic [1:0]  off;
  logic [2:0]  nby_now;
  logic [3:0]  be_lo, be_hi, be;
  logic [31:0] sd_lo, sd_hi, sd_ph, merged, bmask;
  logic [63:0] sd_wide;
  logic [7:0]  be_wide;
  assign wa      = q_wa;                    // registered: no adder before the tag compare
  assign wa_nx   = q_wa + 30'd1;
  assign wa_idx  = wa[IW+2:3];
  assign hit     = valid[wa_idx] && rd_tag == wa[29:IW+3];
  assign off     = q_ea[1:0];
  assign xword   = ({1'b0, off} + q_nby) > 3'd4;
  assign last_phase = !xword || phase;
  // the same instruction is still asking. EX only changes after `ready`, so
  // the request flags are enough (no address compare on the ALU output, which
  // would put the adder in front of mem_ready and the pipeline stall).
  assign same    = dreq && ld == q_ld && st == q_st && amo_v == q_amo;
  // contract §4: RAM (0x8000_0000) and BOOT_ROM (0x0001_0000, 16 KB) are
  // cacheable, everything else is uncached and strongly ordered
  logic cacheable;
  assign cacheable = !SOC || q_ea[31] || q_ea[31:14] == 18'h0004;

  assign nby_now = st ? ((ssz == 2'b00) ? 3'd1 : (ssz == 2'b01) ? 3'd2 : 3'd4)
                      : ((ld_f3[1:0] == 2'b00) ? 3'd1 : (ld_f3[1:0] == 2'b01) ? 3'd2 : 3'd4);

  assign be_wide = ((q_nby == 3'd1) ? 8'h01 : (q_nby == 3'd2) ? 8'h03 : 8'h0F) << off;
  assign sd_wide = {32'h0, q_sd} << {off, 3'b000};
  assign be_lo = be_wide[3:0];
  assign be_hi = be_wide[7:4];
  assign sd_lo = sd_wide[31:0];
  assign sd_hi = sd_wide[63:32];
  assign be    = phase ? be_hi : be_lo;
  assign sd_ph = (q_amo && !q_lr) ? amo_new : (phase ? sd_hi : sd_lo);
  assign bmask = {{8{be[3]}}, {8{be[2]}}, {8{be[1]}}, {8{be[0]}}};
  assign merged = (rd_word & ~bmask) | (sd_ph & bmask);

  // ---- answer ----
  logic wq_full, do_write, sc_ok, look_ok;
  assign wq_full  = wq_n == (BW+1)'(WBUF);
  assign sc_ok    = q_sc && res_v && res_a == q_ea;
  assign amo_sc_ok = ready && sc_ok;
  // stores need a buffer slot; AMOs (not LR, failed SC) write amo_new too
  assign do_write = s == S_LOOK && same && (q_st || (q_amo && !q_lr && (!q_sc || sc_ok)));
  assign look_ok  = s == S_LOOK && same && (q_st ? !wq_full : (hit && (!do_write || !wq_full)));
  assign ready    = (look_ok && last_phase) || (s == S_UDONE && same);

  always_comb begin
    ld_raw = 32'h0;
    if (ready) begin
      if (s == S_UDONE) ld_raw = unc_data >> {off, 3'b000};
      else if (q_sc) ld_raw = sc_ok ? 32'h0 : 32'h1;
      else if (!xword) ld_raw = rd_word >> {off, 3'b000};
      else ld_raw = lo_part | (rd_word << {3'd4 - {1'b0, off}, 3'b000});
    end
  end

  // ---- array ports: one read and one write address each, so both arrays
  // map to block RAM ----
  logic            run, d_re, d_we, t_we;
  logic [IW+2:0]   d_ra, d_wa;
  logic [IW-1:0]   t_ra;
  logic [31:0]     d_wd;
  logic            fill_ack;
  assign run      = !reset && !flush_all;
  assign fill_ack = s == S_REFILL && wb_cyc && !wb_we && wb_ack;
  assign d_ra = (s == S_IDLE) ? ea[IW+4:2] : (s == S_LOOK) ? wa_nx[IW+2:0] : {wa_idx, wa[2:0]};
  assign t_ra = (s == S_IDLE) ? ea[IW+4:5] : (s == S_LOOK) ? wa_nx[IW+2:3] : wa_idx;
  assign d_re = run && ((s == S_IDLE && dreq) || (look_ok && !last_phase) || s == S_REISSUE);
  assign d_we = run && (fill_ack || (look_ok && do_write && hit));
  assign d_wa = (s == S_REFILL) ? {fill_idx, beat} : {wa_idx, wa[2:0]};
  assign d_wd = (s == S_REFILL) ? wb_dat_i : (q_amo ? sd_ph : merged);
  assign t_we = run && fill_ack && beat == 3'd7;

  always_ff @(posedge clk) begin
    if (d_re) begin
      rd_word <= data[d_ra];
      rd_tag  <= tags[t_ra];
    end
    if (d_we) data[d_wa] <= d_wd;
    if (t_we) tags[fill_idx] <= fill_tag;
  end

  assign inv_req    = look_ok && do_write;
  assign inv_addr   = {wa, 2'b00};
  assign wbuf_empty = wq_n == '0 && !bus_write;
  assign busy       = s != S_IDLE;

  always_ff @(posedge clk) begin
    refill_start <= 1'b0;
    if (reset || flush_all) begin
      s <= S_IDLE; valid <= '0; res_v <= 1'b0;
      wq_n <= '0; wq_rp <= '0; wq_wp <= '0; bus_write <= 1'b0;
      wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_we <= 1'b0; wb_cti <= 3'b000;
    end else begin
      // ---- write buffer drain (one single-beat write at a time) ----
      if (bus_write) begin
        if (wb_ack || wb_err) begin              // a failed write is dropped
          wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_we <= 1'b0;
          bus_write <= 1'b0;
        end
      end else if (wq_n != '0 && !wb_cyc) begin   // a refill starts only once this is empty
        wb_cyc <= 1'b1; wb_stb <= 1'b1; wb_we <= 1'b1; wb_cti <= 3'b000;
        wb_adr <= {wq_adr[wq_rp], 2'b00};
        wb_dat_o <= wq_dat[wq_rp];
        wb_sel <= wq_sel[wq_rp];
        wq_rp <= wq_rp + 1'b1;
        bus_write <= 1'b1;
      end

      // ---- cache state machine ----
      case (s)
        S_IDLE: if (dreq) begin
          q_ea <= ea; q_wa <= ea[31:2]; q_sd <= sd_raw; q_ld <= ld; q_st <= st;
          q_amo <= amo_v; q_lr <= amo_v && amo_lr; q_sc <= amo_v && amo_sc;
          q_nby <= (amo_v ? 3'd4 : nby_now);
          phase <= 1'b0;
          s <= S_LOOK;
        end
        S_LOOK: begin
          if (!same) s <= S_IDLE;                       // request vanished or changed
          else if (!q_st && !cacheable) s <= S_UNC;
          else if (!q_st && !hit) begin
            fill_idx <= wa_idx; fill_tag <= wa[29:IW+3];
            s <= S_REFILL;
          end else if (look_ok) begin
            if (do_write) begin
              wq_adr[wq_wp] <= wa; wq_dat[wq_wp] <= sd_ph; wq_sel[wq_wp] <= (q_amo ? 4'hF : be);
              wq_wp <= wq_wp + 1'b1;
              if (res_v && res_a[31:2] == wa) res_v <= 1'b0;
            end
            if (q_lr && last_phase) begin res_v <= 1'b1; res_a <= q_ea; end
            if (q_sc && last_phase) res_v <= 1'b0;
            if (last_phase) s <= S_IDLE;
            else begin
              // second phase: the next word, possibly in the next line
              lo_part <= rd_word >> {off, 3'b000};
              phase   <= 1'b1;
              q_wa    <= wa_nx;
            end
          end
        end
        S_REFILL: begin
          if (!wb_cyc && !bus_write && wq_n == '0) begin
            wb_cyc <= 1'b1; wb_stb <= 1'b1; wb_we <= 1'b0; wb_cti <= 3'b010;
            wb_adr <= {fill_tag, fill_idx, 5'b00000};
            beat <= 3'd0;
            refill_start <= 1'b1;
          end else if (wb_cyc && !wb_we && wb_err) begin
            // bus error: the line stays invalid; answer this load with all-ones
            wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
            unc_data <= 32'hFFFF_FFFF;
            s <= S_UDONE;
          end else if (wb_cyc && !wb_we && wb_ack) begin
            beat   <= beat + 3'd1;
            wb_adr <= wb_adr + 32'd4;
            if (beat == 3'd6) wb_cti <= 3'b111;
            if (beat == 3'd7) begin
              wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
              valid[fill_idx] <= 1'b1;
              s <= S_REISSUE;
            end
          end
        end
        S_REISSUE: s <= S_LOOK;          // the array read happens this cycle
        S_UNC: begin
          // strongly ordered: wait until earlier buffered stores are out
          if (!wb_cyc && !bus_write && wq_n == '0) begin
            wb_cyc <= 1'b1; wb_stb <= 1'b1; wb_we <= 1'b0; wb_cti <= 3'b000;
            wb_adr <= {q_wa, 2'b00}; wb_sel <= 4'hF;
          end else if (wb_cyc && !wb_we && (wb_ack || wb_err)) begin
            wb_cyc <= 1'b0; wb_stb <= 1'b0;
            unc_data <= wb_err ? 32'hFFFF_FFFF : wb_dat_i;
            s <= S_UDONE;
          end
        end
        S_UDONE: s <= S_IDLE;
        default: s <= S_IDLE;
      endcase

      // write-buffer occupancy: +1 on a push, -1 when a write is issued
      wq_n <= wq_n + (BW+1)'(look_ok && do_write)
                   - (BW+1)'(!bus_write && wq_n != '0 && !wb_cyc);
    end
  end
endmodule
`default_nettype wire
