// gbc_ppu.sv — the picture unit of Watch 1's GBC core: LCD timing, STAT and
// its interrupts, the OAM scan, and background, window and sprite drawing in
// both CGB mode and the DMG-compatible mode (Pan Docs, "Rendering").
//
// Timing runs on the 4.19 MHz dot enable (dce): 456 dots a line, 154 lines,
// mode 2 for dots 0–79 of lines 0–143, then mode 3 for 172 dots plus the
// usual extras (SCX mod 8, 6 for the window, 6–11 per sprite), then mode 0;
// lines 144–153 are mode 1.
//
// Drawing does not follow the real pixel FIFO: when mode 3 starts, a fast
// state machine (one VRAM read per clock) draws the whole line from the
// registers as they are at that moment and sends the pixels out (px_*), done
// well within the mode's length when clk is at least 4 × the dot rate. Writes
// in the middle of mode 3 (rare in games) therefore act on the next line.
//
// VRAM and OAM are read through their second ports (one clock of latency).
// The sprite line buffer is a 160 × 8 RAM, cleared during mode 2 while the
// OAM scan picks up to 10 sprites; sprites are drawn into it from the lowest
// priority to the highest, so the winner's opaque pixels are the ones left.
module gbc_ppu (
    input  logic        clk,
    input  logic        rst,
    input  logic        dce,           // dot enable, 4.19 MHz
    input  logic        mce,           // CPU M-cycle end (register writes)
    input  logic        cgb,           // CGB mode; 0 = DMG-compatible mode
    // registers FF40–FF4B (except FF46), FF68–FF6C
    input  logic [7:0]  reg_a,
    input  logic        reg_wr,
    input  logic [7:0]  reg_wd,
    output logic [7:0]  reg_rd,
    // VRAM (bank in bit 13) and OAM, second ports
    output logic [13:0] vram_a,
    input  logic [7:0]  vram_q,
    output logic [7:0]  oam_a,
    input  logic [7:0]  oam_q,
    // status
    output logic        lcd_on,
    output logic [1:0]  mode,
    output logic        vram_lock,     // CPU may not touch VRAM / OAM / palettes
    output logic        oam_lock,
    output logic        vram_busy,     // the PPU is reading VRAM (drawing a line)
    output logic        irq_vblank,
    output logic        irq_stat,
    output logic        hblank,        // one clock as mode 0 starts (HDMA)
    // pixels
    output logic        px_valid,
    output logic [7:0]  px_x,
    output logic [7:0]  px_y,
    output logic [14:0] px_rgb,
    output logic        frame_start    // one clock as line 0 starts
);
    // ------------------------------------------------------------------ registers
    logic [7:0] lcdc /* verilator public_flat_rd */, stat_en, scy, scx, lyc, bgp, obp0, obp1, wy, wx;
    logic [7:0] bcps, ocps;
    logic       opri;
    logic [7:0] bg_cram [64];
    logic [7:0] ob_cram [64];

    // ------------------------------------------------------------------ timing
    logic [8:0] dot;
    logic [7:0] ly /* verilator public_flat_rd */;
    logic [8:0] m3_len;
    logic       stat_line_q;
    logic       wy_hit;
    logic [7:0] win_line;
    logic       win_used;           // the window was drawn on this line

    wire  [7:0] ly_reg = (ly == 8'd153 && dot >= 9'd4) ? 8'd0 : ly;
    // the LY=LYC flag: compared while the LCD runs, held while it is off
    // (Mooneye stat_lyc_onoff), so turning the LCD on only raises the STAT
    // line if the comparison changes
    logic       lyc_held;
    wire        lyc_eq = lcdc[7] ? ly_reg == lyc : lyc_held;
    assign lcd_on = lcdc[7];

    // the first line after the LCD is switched on has no mode 2: STAT shows
    // mode 0 until mode 3 (Pan Docs, Mooneye stat_lyc_onoff)
    logic first_line;
    always_comb begin
        if (!lcdc[7]) mode = 2'd0;
        else if (ly >= 8'd144) mode = 2'd1;
        else if (dot < 9'd80) mode = first_line ? 2'd0 : 2'd2;
        else if (dot < 9'd80 + m3_len) mode = 2'd3;
        else mode = 2'd0;
    end
    assign vram_lock = mode == 2'd3;
    assign oam_lock  = mode == 2'd2 || mode == 2'd3;

    wire stat_line = (lcdc[7] && ((mode == 2'd0 && stat_en[3]) || (mode == 2'd1 && stat_en[4]) ||
                                  (mode == 2'd2 && stat_en[5]))) || (lyc_eq && stat_en[6]);

    // ------------------------------------------------------------------ CPU side
    always_comb begin
        case (reg_a)
            8'h40: reg_rd = lcdc;
            8'h41: reg_rd = {1'b1, stat_en[6:3], lyc_eq, mode};
            8'h42: reg_rd = scy;
            8'h43: reg_rd = scx;
            8'h44: reg_rd = lcdc[7] ? ly_reg : 8'h00;
            8'h45: reg_rd = lyc;
            8'h47: reg_rd = bgp;
            8'h48: reg_rd = obp0;
            8'h49: reg_rd = obp1;
            8'h4A: reg_rd = wy;
            8'h4B: reg_rd = wx;
            8'h68: reg_rd = cgb ? {bcps[7], 1'b1, bcps[5:0]} : 8'hFF;
            8'h69: reg_rd = !cgb ? 8'hFF : vram_lock ? 8'hFF : bg_cram[bcps[5:0]];
            8'h6A: reg_rd = cgb ? {ocps[7], 1'b1, ocps[5:0]} : 8'hFF;
            8'h6B: reg_rd = !cgb ? 8'hFF : vram_lock ? 8'hFF : ob_cram[ocps[5:0]];
            8'h6C: reg_rd = cgb ? {7'h7F, opri} : 8'hFF;
            default: reg_rd = 8'hFF;
        endcase
    end

    // ------------------------------------------------------------------ the renderer
    typedef enum logic [4:0] {
        R_IDLE, R_SPICK, R_STILE, R_SATTR, R_SWAIT, R_SLO, R_SHI, R_SGOT, R_SPIX,
        R_TMAP, R_TATTR, R_TWAIT, R_TLO, R_THI, R_TGOT, R_PIX, R_DONE
    } rstate_t;
    rstate_t rs;

    // OAM scan results
    logic [5:0] s_idx [10];
    logic [7:0] s_y   [10];
    logic [7:0] s_x   [10];
    logic [3:0] s_n;
    logic [9:0] s_done;
    logic [3:0] s_cur;
    logic [6:0] scan_i;              // OAM entry 0..39, two reads each
    logic       scan_ph;
    logic [7:0] scan_y;
    logic       scan_ev;             // oam_q holds X of entry scan_ev_i, scan_y its Y
    logic [7:0] spr_pen;             // mode 3 extra dots for the sprites found so far
    logic [21:0] spr_tiles;          // BG tiles that already cost a sprite its wait
    logic [5:0] scan_ev_i;
    logic [7:0] clr_i;               // sprite buffer clear

    // line snapshot
    logic [7:0] q_lcdc, q_scx, q_scy, q_wx, q_bgp, q_obp0, q_obp1;
    logic       q_win;               // the window shows on this line

    // sprite being drawn
    logic [7:0] sp_tile, sp_attr, sp_lo, sp_hi;
    logic [2:0] sp_i;

    // sprite line buffer: {opaque, color[1:0], pal[2:0], behind_bg, dmg_pal}
    logic [7:0] sbuf [160];
    logic [7:0] sbuf_wa, sbuf_ra;
    logic [7:0] sbuf_wd, sbuf_q;
    logic       sbuf_we;
    always_ff @(posedge clk) begin
        if (sbuf_we) sbuf[sbuf_wa] <= sbuf_wd;
        sbuf_q <= sbuf[sbuf_ra];
    end

    // background fetch
    logic [7:0] x;                   // next screen pixel
    logic [2:0] tcol;                // column inside the tile for the next pixel
    logic       in_win;
    logic [7:0] t_map, t_attr, t_lo, t_hi;
    // pixel pipeline stage
    logic       p_v;
    logic [7:0] p_x;
    logic [1:0] p_c;
    logic [2:0] p_pal;
    logic       p_pri;

    // sprite pick: the lowest-priority sprite not drawn yet, by a tournament
    // (four levels of compare, not a chain of ten). In CGB order the later
    // OAM entry has the lower priority; in DMG order the larger X does, then
    // the later entry.
    logic [3:0] pick;
    logic       pick_ok;
    always_comb begin
        logic       v [16];
        logic [3:0] k [16];
        for (int i = 0; i < 16; i++) begin
            v[i] = i < 10 && 4'(i) < s_n && !s_done[i];
            k[i] = 4'(i);
        end
        for (int w = 8; w >= 1; w = w / 2)
            for (int i = 0; i < w; i++) begin
                logic a_lo;       // keep the left (lower index) entry
                if (!v[2*i+1]) a_lo = 1'b1;
                else if (!v[2*i]) a_lo = 1'b0;
                else a_lo = opri && s_x[k[2*i]] > s_x[k[2*i+1]];
                v[i] = v[2*i] || v[2*i+1];
                k[i] = a_lo ? k[2*i] : k[2*i+1];
            end
        pick = k[0]; pick_ok = v[0];
    end

    // the sprite row and tile data address
    logic [13:0] sp_va;
    always_comb begin
        logic [7:0] r; logic [7:0] t;
        r = ly + 8'd16 - s_y[s_cur];
        if (sp_attr[6]) r = (q_lcdc[2] ? 8'd15 : 8'd7) - r;
        t = q_lcdc[2] ? {sp_tile[7:1], r[3]} : sp_tile;
        sp_va = {cgb & sp_attr[3], 1'b0, t, r[2:0], 1'b0};
    end

    // background / window tile address
    logic [7:0] bx, by;
    logic [13:0] map_a, dat_a;
    always_comb begin
        logic [7:0] row;
        if (in_win) begin bx = x + 8'd7 - q_wx; by = win_line; end
        else begin bx = x + q_scx; by = ly + q_scy; end
        map_a = {1'b0, 2'b11, (in_win ? q_lcdc[6] : q_lcdc[3]), by[7:3], bx[7:3]};
        row = t_attr[6] && cgb ? 8'd7 - {5'd0, by[2:0]} : {5'd0, by[2:0]};
        if (q_lcdc[4]) dat_a = {cgb & t_attr[3], 1'b0, t_map, row[2:0], 1'b0};
        else dat_a = {cgb & t_attr[3], ~t_map[7], t_map, row[2:0], 1'b0};
    end

    // DMG shades through BGP / OBPx
    function automatic logic [1:0] shade(input logic [7:0] p, input logic [1:0] c);
        shade = p[{c, 1'b0} +: 2];
    endfunction

    // final colour of the pixel in the pipeline stage
    always_comb begin
        logic sv; logic [1:0] sc; logic [2:0] spal; logic sbehind, sdmg;
        logic use_spr; logic [5:0] ci;
        sv = sbuf_q[7] && q_lcdc[1]; sc = sbuf_q[6:5]; spal = sbuf_q[4:2];
        sbehind = sbuf_q[1]; sdmg = sbuf_q[0];
        if (!sv) use_spr = 1'b0;
        else if (p_c == 2'd0) use_spr = 1'b1;
        else if (cgb) use_spr = !q_lcdc[0] || (!p_pri && !sbehind);
        else use_spr = !sbehind;
        if (use_spr) begin
            if (cgb) ci = {spal, sc, 1'b0};
            else ci = {2'b00, sdmg, shade(sdmg ? q_obp1 : q_obp0, sc), 1'b0};
            px_rgb = {ob_cram[ci | 6'd1][6:0], ob_cram[ci]};
        end else begin
            if (cgb) ci = {p_pal, p_c, 1'b0};
            else ci = {3'b000, shade(q_bgp, p_c), 1'b0};
            px_rgb = {bg_cram[ci | 6'd1][6:0], bg_cram[ci]};
        end
    end
    assign px_valid = p_v;
    assign px_x = p_x;
    assign px_y = ly;

    always_comb begin
        vram_a = 14'h0000;
        case (rs)
            R_SLO:  vram_a = sp_va;
            R_SHI:  vram_a = sp_va | 14'h0001;
            R_TMAP: vram_a = map_a;
            R_TATTR: vram_a = map_a | 14'h2000;
            R_TLO:  vram_a = dat_a;
            R_THI:  vram_a = dat_a | 14'h0001;
            default: ;
        endcase
        if (rs == R_STILE) oam_a = {s_idx[s_cur], 2'd2};
        else if (rs == R_SATTR) oam_a = {s_idx[s_cur], 2'd3};
        else oam_a = {scan_i[5:0], 1'b0, scan_ph};
    end

    // ------------------------------------------------------------------ sequencing
    always_ff @(posedge clk) begin
        logic [8:0] dot_n;
        logic [7:0] ly_n;
        irq_vblank <= 1'b0; irq_stat <= 1'b0; hblank <= 1'b0; frame_start <= 1'b0;
        sbuf_we <= 1'b0;
        p_v <= 1'b0;
        if (rst) begin
            lcdc <= 8'h91; stat_en <= 8'h00; scy <= 8'h00; scx <= 8'h00; lyc <= 8'h00;
            bgp <= 8'hFC; obp0 <= 8'hFF; obp1 <= 8'hFF; wy <= 8'h00; wx <= 8'h00;
            bcps <= 8'h00; ocps <= 8'h00; opri <= !cgb;
            dot <= 9'd0; ly <= 8'd0; m3_len <= 9'd172; stat_line_q <= 1'b0; lyc_held <= 1'b0;
            wy_hit <= 1'b0; win_line <= 8'd0; win_used <= 1'b0; first_line <= 1'b0;
            rs <= R_IDLE; s_n <= 4'd0; scan_i <= 7'd0; scan_ph <= 1'b0; clr_i <= 8'd0;
            for (int k = 0; k < 64; k++) begin
                // white everywhere in CGB mode, as the boot ROM leaves it
                bg_cram[k] <= (k[0] ? 8'h7F : 8'hFF);
                ob_cram[k] <= (k[0] ? 8'h7F : 8'hFF);
            end
            if (!cgb)
                // the palette a CGB's boot ROM gives a DMG game it has no entry
                // for: white, green, blue, black; the sprites white, pink, red, black
                for (int p = 0; p < 2; p++) begin
                    {bg_cram[1], bg_cram[0]} <= 16'h7FFF; {bg_cram[3], bg_cram[2]} <= 16'h1BEF;
                    {bg_cram[5], bg_cram[4]} <= 16'h6180; {bg_cram[7], bg_cram[6]} <= 16'h0000;
                    {ob_cram[8*p+1], ob_cram[8*p]}   <= 16'h7FFF; {ob_cram[8*p+3], ob_cram[8*p+2]} <= 16'h421F;
                    {ob_cram[8*p+5], ob_cram[8*p+4]} <= 16'h1CF2; {ob_cram[8*p+7], ob_cram[8*p+6]} <= 16'h0000;
                end
        end else begin
            // --- CPU writes, at the end of the M-cycle
            if (mce && reg_wr) begin
                case (reg_a)
                    8'h40: lcdc <= reg_wd;
                    8'h41: stat_en <= {1'b0, reg_wd[6:3], 3'b000};
                    8'h42: scy <= reg_wd;
                    8'h43: scx <= reg_wd;
                    8'h45: lyc <= reg_wd;
                    8'h47: bgp <= reg_wd;
                    8'h48: obp0 <= reg_wd;
                    8'h49: obp1 <= reg_wd;
                    8'h4A: wy <= reg_wd;
                    8'h4B: wx <= reg_wd;
                    8'h68: if (cgb) bcps <= reg_wd;
                    8'h6A: if (cgb) ocps <= reg_wd;
                    8'h69: if (cgb) begin
                        if (!vram_lock) bg_cram[bcps[5:0]] <= reg_wd;
                        if (bcps[7]) bcps[5:0] <= bcps[5:0] + 6'd1;
                    end
                    8'h6B: if (cgb) begin
                        if (!vram_lock) ob_cram[ocps[5:0]] <= reg_wd;
                        if (ocps[7]) ocps[5:0] <= ocps[5:0] + 6'd1;
                    end
                    8'h6C: if (cgb) opri <= reg_wd[0];
                    default: ;
                endcase
            end

            // --- STAT interrupt on a rising edge of the combined line
            stat_line_q <= stat_line;
            lyc_held <= lyc_eq;
            if (stat_line && !stat_line_q) irq_stat <= 1'b1;

            // --- the dot counter
            if (!lcdc[7]) begin
                dot <= 9'd0; ly <= 8'd0; wy_hit <= 1'b0; win_line <= 8'd0;
                rs <= R_IDLE; first_line <= 1'b1;
            end else if (dce) begin
                dot_n = dot + 9'd1; ly_n = ly;
                if (dot == 9'd455) begin
                    dot_n = 9'd0;
                    ly_n = (ly == 8'd153) ? 8'd0 : ly + 8'd1;
                    if (win_used) win_line <= win_line + 8'd1;
                    win_used <= 1'b0;
                end
                dot <= dot_n; ly <= ly_n;
                if (dot == 9'd455) first_line <= 1'b0;
                if (dot == 9'd455 && ly_n == 8'd144) irq_vblank <= 1'b1;
                if (dot == 9'd455 && ly_n == 8'd0) begin
                    frame_start <= 1'b1; wy_hit <= 1'b0; win_line <= 8'd0;
                end
                // WY matches at the start of a line, and holds for the frame
                if (dot == 9'd0 && ly == wy) wy_hit <= 1'b1;
                // mode 3 starts: take the line's registers, start drawing
                if (dot == 9'd79 && ly < 8'd144) begin
                    logic [8:0] len;
                    logic w;
                    q_lcdc <= lcdc; q_scx <= scx; q_scy <= scy; q_wx <= wx;
                    q_bgp <= bgp; q_obp0 <= obp0; q_obp1 <= obp1;
                    w = lcdc[5] && (cgb || lcdc[0]) && (wy_hit || ly == wy) && wx <= 8'd166;
                    q_win <= w;
                    len = 9'd172 + {6'd0, scx[2:0]} + (w ? 9'd6 : 9'd0);
                    if (lcdc[1]) len = len + {1'b0, spr_pen};
                    m3_len <= len;
                    s_done <= 10'd0;
                    rs <= R_SPICK;
                end
                if (ly < 8'd144 && dot == 9'd80 + m3_len - 9'd1) hblank <= 1'b1;
            end

            // --- mode 2: OAM scan (two OAM reads an entry) and buffer clear
            scan_ev <= 1'b0;
            if (lcdc[7] && ly < 8'd144) begin
                if (dce && dot == 9'd0) begin
                    scan_i <= 7'd0; scan_ph <= 1'b0; s_n <= 4'd0; clr_i <= 8'd0; spr_pen <= 8'd0; spr_tiles <= 22'd0;
                end else if (scan_i < 7'd40 && rs == R_IDLE && dot < 9'd79) begin
                    // Y address out (phase 0), then X; the data trails by a clock
                    if (!scan_ph) scan_ph <= 1'b1;
                    else begin
                        scan_ph <= 1'b0; scan_i <= scan_i + 7'd1;
                        scan_ev <= 1'b1; scan_ev_i <= scan_i[5:0];
                    end
                    if (scan_ph) scan_y <= oam_q;
                end
                if (clr_i < 8'd160 && rs == R_IDLE && dot < 9'd79 && !(dce && dot == 9'd0)) begin
                    sbuf_we <= 1'b1; sbuf_wa <= clr_i; sbuf_wd <= 8'h00; clr_i <= clr_i + 8'd1;
                end
            end
            if (scan_ev && s_n < 4'd10) begin
                logic [8:0] top, row;
                top = {1'b0, ly} + 9'd16;
                row = top - {1'b0, scan_y};
                if (top >= {1'b0, scan_y} && row < (lcdc[2] ? 9'd16 : 9'd8)) begin
                    logic [8:0] px; logic [4:0] tile;
                    s_idx[s_n] <= scan_ev_i; s_y[s_n] <= scan_y; s_x[s_n] <= oam_q;
                    s_n <= s_n + 4'd1;
                    // its mode 3 cost, added up as the scan goes (Pan Docs' penalty
                    // algorithm, Mooneye intr_2_mode0_timing_sprites): 6 dots, plus
                    // for the first sprite over a BG tile the wait for that tile's
                    // fetch, 5 - its pixel offset in the tile (at least 0); none at
                    // X >= 168, off the right edge
                    px = {1'b0, oam_q} + {6'd0, scx[2:0]};
                    tile = px[7:3];
                    if (oam_q < 8'd168) begin
                        if (!spr_tiles[tile]) begin
                            spr_tiles[tile] <= 1'b1;
                            spr_pen <= spr_pen + 8'd6 + {5'd0, px[2:0] > 3'd5 ? 3'd0 : 3'd5 - px[2:0]};
                        end else spr_pen <= spr_pen + 8'd6;
                    end
                end
            end

            // --- mode 3: draw the line
            case (rs)
                R_IDLE, R_DONE: ;
                R_SPICK: begin
                    if (pick_ok && q_lcdc[1]) begin
                        s_cur <= pick; s_done[pick] <= 1'b1; rs <= R_STILE;
                    end else begin
                        x <= 8'd0; in_win <= q_win && q_wx <= 8'd7;
                        rs <= R_TMAP;
                    end
                end
                R_STILE: rs <= R_SATTR;                    // OAM tile address out
                R_SATTR: begin sp_tile <= oam_q; rs <= R_SWAIT; end
                R_SWAIT: begin sp_attr <= oam_q; rs <= R_SLO; end
                R_SLO:   rs <= R_SHI;                      // VRAM low byte address out
                R_SHI:   begin sp_lo <= vram_q; rs <= R_SGOT; end
                R_SGOT:  begin sp_hi <= vram_q; sp_i <= 3'd0; rs <= R_SPIX; end
                R_SPIX: begin
                    // eight pixels into the line buffer, opaque ones only
                    logic [2:0] bit_i; logic [1:0] col; logic [8:0] sxp;
                    bit_i = sp_attr[5] ? sp_i : 3'd7 - sp_i;
                    col = {sp_hi[bit_i], sp_lo[bit_i]};
                    sxp = {1'b0, s_x[s_cur]} + {6'd0, sp_i} - 9'd8;
                    if (col != 2'd0 && sxp < 9'd160) begin
                        sbuf_we <= 1'b1; sbuf_wa <= sxp[7:0];
                        sbuf_wd <= {1'b1, col, cgb ? sp_attr[2:0] : 3'd0, sp_attr[7], sp_attr[4]};
                    end
                    sp_i <= sp_i + 3'd1;
                    if (sp_i == 3'd7) rs <= R_SPICK;
                end
                R_TMAP:  rs <= R_TATTR;
                R_TATTR: begin t_map <= vram_q; rs <= R_TWAIT; end
                R_TWAIT: begin t_attr <= cgb ? vram_q : 8'h00; rs <= R_TLO; end
                R_TLO:   rs <= R_THI;
                R_THI:   begin t_lo <= vram_q; rs <= R_TGOT; end
                R_TGOT:  begin t_hi <= vram_q; tcol <= bx[2:0]; rs <= R_PIX; end
                R_PIX: begin
                    logic [2:0] bit_i; logic [1:0] col;
                    bit_i = t_attr[5] ? tcol : 3'd7 - tcol;
                    col = {t_hi[bit_i], t_lo[bit_i]};
                    if (!cgb && !q_lcdc[0]) col = 2'd0;
                    p_v <= 1'b1; p_x <= x; p_c <= col; p_pal <= t_attr[2:0]; p_pri <= t_attr[7];
                    x <= x + 8'd1;
                    if (in_win) win_used <= 1'b1;
                    tcol <= tcol + 3'd1;
                    if (x == 8'd159) rs <= R_DONE;
                    else if (!in_win && q_win && x + 8'd8 >= q_wx) begin
                        // the window starts at the next pixel
                        in_win <= 1'b1; rs <= R_TMAP;
                    end else if (tcol == 3'd7) rs <= R_TMAP;
                end
                default: rs <= R_IDLE;
            endcase
            if (dce && dot == 9'd455) rs <= R_IDLE;
        end
    end
    assign sbuf_ra = rs == R_PIX ? x : 8'd0;
    assign vram_busy = rs != R_IDLE && rs != R_DONE;
endmodule
