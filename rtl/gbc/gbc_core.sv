// gbc_core.sv — Watch 1's own Game Boy Color: the CPU, the memory map,
// WRAM and VRAM with their CGB banks, HRAM, the I/O registers, interrupts,
// OAM DMA, HDMA, the double-speed switch, the joypad and the serial port,
// with the timer, PPU, APU and cartridge MBC as submodules
// (docs/watch1/GBC.md).
//
// Clocking: ce is an 8.39 MHz enable (2 × 4.19 MHz), from the shell's clock.
// Every ce is a tick; a CPU M-cycle is 8 ticks at normal speed and 4 in
// double speed; the PPU and APU take one dot every 2 ticks in both. HDMA
// moves one byte every 4 ticks, the same rate in both speeds.
//
// Cartridge ROM and RAM are the shell's (PSRAM on the watch): cart_req says
// the bus master is on a cartridge address this cycle, with cart_off /
// cart_ram / cart_we / cart_wd steady; cart_go marks the cycle's first clock.
// The shell answers with cart_ready (and cart_rdata for a read) before the
// cycle ends, or the whole core waits for it, so a slow memory never changes
// what the game sees.
module gbc_core (
    input  logic        clk,
    input  logic        rst,
    input  logic        ce,
    input  logic        cgb,            // CGB mode (header 0143h bit 7); 0 = DMG-compatible
    input  logic [7:0]  cart_type,
    input  logic [7:0]  rom_size,
    input  logic [7:0]  ram_size,
    input  logic        mbc1m,          // MBC1 multicart (gbc_cart.sv)
    output logic        cart_req,
    output logic        cart_go,
    output logic        cart_ram,       // 0: ROM, 1: cartridge RAM
    output logic [22:0] cart_off,
    output logic        cart_we,
    output logic [7:0]  cart_wd,
    input  logic [7:0]  cart_rdata,
    input  logic        cart_ready,
    input  logic        sec_tick,
    input  logic        rtc_load,
    input  logic [47:0] rtc_in,
    output logic [47:0] rtc_out,
    input  logic [7:0]  buttons,        // {Start, Select, B, A, Down, Up, Left, Right}, 1 = pressed
    output logic        px_valid,
    output logic [7:0]  px_x,
    output logic [7:0]  px_y,
    output logic [14:0] px_rgb,
    output logic        frame_start,
    output logic        lcd_on,
    output logic signed [15:0] aud_l,
    output logic signed [15:0] aud_r,
    output logic        ser_valid,      // a byte sent on the serial port (tests)
    output logic [7:0]  ser_data
);
    // ------------------------------------------------------------------ clocking
    logic [2:0] ph;
    logic       dsp /* verilator public_flat_rd */;    // double speed
    logic       hdma_busy;
    logic       cyc_end, stall, tick, mce_raw, cpu_ce, dce;

    assign cyc_end = hdma_busy ? ph[1:0] == 2'd3 : (dsp ? ph[1:0] == 2'd3 : ph == 3'd7);
    // the CPU takes its read data from a register (cdi_q), loaded every
    // clock: the address -> memory -> mux path and the CPU's decode are then
    // two clock periods, not one. It needs ce at most every third clock, so
    // that the data a cycle's end sees was in place a clock earlier; likewise
    // the cartridge must have been ready a clock before the cycle ends.
    logic cart_ok;
    always_ff @(posedge clk) cart_ok <= cart_ready;
    assign stall   = cyc_end && cart_req && !(cart_ready && cart_ok);
    assign tick    = ce && !stall;
    assign mce_raw = tick && (dsp ? ph[1:0] == 2'd3 : ph == 3'd7);
    assign dce     = tick && ph[0];

    always_ff @(posedge clk)
        if (rst) ph <= 3'd0;
        else if (tick) ph <= ph + 3'd1;

    // ------------------------------------------------------------------ CPU
    logic [15:0] ca;
    logic        crd, cwr, cpu_stop, cpu_wake, cpu_halted;
    logic [7:0]  cdo, cdi, cdi_q;
    logic [4:0]  irq_ack;
    logic [4:0]  if_r /* verilator public_flat_rd */;
    logic [7:0]  ie_r /* verilator public_flat_rd */;
    logic [11:0] pause /* verilator public_flat_rd */;                  // speed switch: the CPU waits 2050 M-cycles
    logic        stopped /* verilator public_flat_rd */;

    assign cpu_ce = mce_raw && !hdma_busy;

    gbc_cpu cpu (
        .clk, .rst, .ce(cpu_ce), .addr(ca), .rd(crd), .wr(cwr), .dout(cdo), .din(cdi_q),
        .irq(ie_r[4:0] & if_r), .irq_ack, .stop(cpu_stop), .wake(cpu_wake), .halted(cpu_halted)
    );

    // ------------------------------------------------------------------ registers
    logic       vbk;
    logic [2:0] svbk;
    logic       key1_prep /* verilator public_flat_rd */;
    logic [7:0] dma_hi;
    logic [7:0] dma_i;                   // OAM DMA: 0..159, 160 = idle
    logic       dma_setup;
    logic       dma_restart;             // FF46 written while a DMA ran: OAM stays blocked
    logic [7:0] sb, sc;
    logic [9:0] ser_cnt;
    logic [1:0] p1_sel;
    logic [3:0] joy_q;
    logic [7:0] ff72, ff73, ff74, ff75;
    // HDMA
    logic [11:0] h_src;                  // source, in 16-byte blocks (bits 15:4)
    logic [8:0]  h_dst;                  // destination in VRAM, bits 12:4
    logic [6:0]  h_len;                  // blocks left - 1
    logic        h_active, h_hblank, h_pend;
    logic [3:0]  h_byte;

    wire dma_on = dma_i < 8'd160 && !dma_setup;
    wire dma_block = dma_on || (dma_setup && dma_restart);
    wire [7:0] dma_src_hi = dma_hi >= 8'hE0 ? dma_hi - 8'h20 : dma_hi;

    // ------------------------------------------------------------------ the two buses
    // As in the real chip, the VRAM bus (8000-9FFF) and the external bus (the
    // cartridge and WRAM) are separate: OAM DMA holds the bus its source is
    // on and the CPU goes on using the other one. A CPU read on the DMA's bus
    // gets the byte the DMA is moving (a bus conflict); a write there is lost.
    wire [15:0] dma_a    = {dma_src_hi, dma_i};
    wire        dma_vram = dma_src_hi[7:5] == 3'b100;
    wire        dma_ext  = dma_on && !dma_vram;
    wire        dma_vbus = dma_on && dma_vram;
    wire        c_vram   = ca[15:13] == 3'b100;
    wire        c_ext    = !c_vram && ca < 16'hFE00;

    // the external bus: HDMA (the CPU waits), OAM DMA, or the CPU
    logic [15:0] ba;
    logic        b_rd, b_wr;
    always_comb begin
        if (hdma_busy) begin ba = {h_src, h_byte}; b_rd = 1'b1; b_wr = 1'b0; end
        else if (dma_ext) begin ba = dma_a; b_rd = 1'b1; b_wr = 1'b0; end
        else begin ba = ca; b_rd = crd && c_ext; b_wr = cwr && c_ext; end
    end

    // cartridge MBC
    logic [22:0] rom_off;
    logic [16:0] ram_off;
    logic        ram_hit, rtc_hit, is_mbc2;
    logic [7:0]  rtc_rdata;
    gbc_cart mbc (
        .clk, .rst, .mce(cpu_ce), .addr(ca), .map_addr(ba), .wr(cwr && !dma_ext), .wdata(cdo),
        .cart_type, .rom_size, .ram_size, .mbc1m,
        .rom_off, .ram_off, .ram_hit, .is_mbc2, .rtc_hit, .rtc_rdata,
        .sec_tick, .rtc_load, .rtc_in, .rtc_out
    );

    wire b_rom  = !ba[15];
    wire b_cram = ba[15:13] == 3'b101;
    wire b_wram = ba[15:14] == 2'b11;

    assign cart_req = (b_rom || (b_cram && ram_hit)) && (b_rd || b_wr);
    assign cart_ram = b_cram;
    assign cart_off = b_cram ? {6'd0, ram_off} : rom_off;
    assign cart_we  = b_wr && b_cram && ram_hit;
    assign cart_wd  = cdo;

    // the first clock of every bus cycle
    logic first;
    always_ff @(posedge clk)
        if (rst) first <= 1'b1;
        else first <= (tick && cyc_end) || (tick && hdma_busy && ph[1:0] == 2'd3);
    assign cart_go = first && cart_req;

    // ------------------------------------------------------------------ memories
    // WRAM 32 KB: bank 0 at C000, banks 1-7 at D000 (SVBK; 0 means 1)
    logic [7:0]  wram [32768] /* verilator public_flat_rd */;
    logic [14:0] wram_a;
    logic [7:0]  wram_q;
    logic        wram_we;
    assign wram_a = {ba[12] ? (cgb && svbk != 3'd0 ? svbk : 3'd1) : 3'd0, ba[11:0]};
    assign wram_we = cpu_ce && b_wr && b_wram;
    always_ff @(posedge clk) begin
        // a write cycle never reads, so the port has no read-during-write
        // case to model (and maps to one block RAM per 2 KB)
        if (wram_we) wram[wram_a] <= cdo;
        else wram_q <= wram[wram_a];
    end

    // what the external bus reads
    logic [7:0] e_rdata;
    always_comb begin
        if (b_rom) e_rdata = cart_rdata;
        else if (b_cram) e_rdata = rtc_hit ? rtc_rdata : !ram_hit ? 8'hFF :
                                   is_mbc2 ? (cart_rdata | 8'hF0) : cart_rdata;
        else e_rdata = wram_q;
    end

    // VRAM 16 KB in two banks: a write port for the CPU / HDMA and one read
    // port, which the PPU has while it draws a line (VRAM is locked to the CPU
    // then) and the CPU / OAM DMA otherwise. One read port and one write port
    // map to 8 block RAMs; a read-write port beside the PPU's would take 16.
    logic [7:0]  vram [16384];
    logic [13:0] vram_a, ppu_va;
    logic [7:0]  vram_q, vram_wd;
    logic        vram_we;
    logic        vram_lock, oam_lock, vram_busy;
    always_comb begin
        vram_wd = cdo; vram_we = 1'b0;
        if (hdma_busy) begin
            vram_a = {cgb & vbk, h_dst, h_byte};
            vram_we = tick && ph[1:0] == 2'd3;
            vram_wd = e_rdata;
        end else if (dma_vbus) begin
            vram_a = {cgb & vbk, dma_a[12:0]};
        end else begin
            vram_a = {cgb & vbk, ca[12:0]};
            vram_we = cpu_ce && cwr && c_vram && !vram_lock && !vram_busy;
        end
    end
    always_ff @(posedge clk) begin
        if (vram_we) vram[vram_a] <= vram_wd;
        vram_q <= vram[vram_busy ? ppu_va : vram_a];
    end

    // the byte OAM DMA is moving
    wire [7:0] dma_data = dma_vram ? vram_q : e_rdata;

    // OAM: a write port for the CPU / OAM DMA and one read port, the PPU's in
    // modes 2 and 3 (OAM is locked to the CPU then), the CPU's otherwise
    logic [7:0] oam [256];
    logic [7:0] oam_a, ppu_oa, oam_q, oam_wd;
    logic       oam_we;
    always_comb begin
        if (dma_on) begin
            oam_a = dma_i; oam_we = mce_raw; oam_wd = dma_data;
        end else begin
            oam_a = ca[7:0]; oam_we = cpu_ce && cwr && ca[15:8] == 8'hFE && ca[7:0] < 8'hA0 && !oam_lock && !dma_block;
            oam_wd = cdo;
        end
    end
    always_ff @(posedge clk) begin
        if (oam_we) oam[oam_a] <= oam_wd;
        oam_q <= oam[oam_lock ? ppu_oa : ca[7:0]];
    end

    // HRAM
    logic [7:0] hram [128];
    logic [7:0] hram_q;
    always_ff @(posedge clk) begin
        if (cpu_ce && cwr && ca[15:7] == 9'h1FF && ca != 16'hFFFF) hram[ca[6:0]] <= cdo;
        else hram_q <= hram[ca[6:0]];
    end

    // ------------------------------------------------------------------ PPU, APU, timer
    logic [7:0] ppu_rd, apu_rd, tim_rd;
    logic       irq_vblank, irq_stat, irq_timer, hblank;
    logic [1:0] ppu_mode;
    wire        io_wr = cpu_ce && cwr && ca[15:8] == 8'hFF;

    gbc_ppu ppu (
        .clk, .rst, .dce, .mce(cpu_ce), .cgb,
        .reg_a(ca[7:0]), .reg_wr(io_wr && ((ca[7:4] == 4'h4 && ca[7:0] != 8'h46 && ca[7:0] <= 8'h4B) ||
                                          (ca[7:0] >= 8'h68 && ca[7:0] <= 8'h6C))),
        .reg_wd(cdo), .reg_rd(ppu_rd),
        .vram_a(ppu_va), .vram_q(vram_q), .oam_a(ppu_oa), .oam_q(oam_q),
        .lcd_on, .mode(ppu_mode), .vram_lock, .oam_lock, .vram_busy, .irq_vblank, .irq_stat, .hblank,
        .px_valid, .px_x, .px_y, .px_rgb, .frame_start
    );

    gbc_apu apu (
        .clk, .rst, .tce(dce), .mce(cpu_ce), .reg_a(ca[7:0]),
        .reg_wr(io_wr && ((ca[7:0] >= 8'h10 && ca[7:0] <= 8'h3F))),
        .reg_wd(cdo), .reg_rd(apu_rd), .left(aud_l), .right(aud_r)
    );

    gbc_timer timer (
        .clk, .rst, .mce(mce_raw), .sel(ca[1:0]),
        .we(cpu_ce && cwr && ca[15:2] == 14'h3FC1), .wdata(cdo), .rdata(tim_rd), .irq(irq_timer)
    );

    // ------------------------------------------------------------------ CPU reads
    logic [3:0] joy_lo;
    always_comb begin
        logic [3:0] p;
        p = 4'h0;
        if (!p1_sel[0]) p = p | buttons[3:0];
        if (!p1_sel[1]) p = p | buttons[7:4];
        joy_lo = ~p;
    end

    logic [7:0] io_rd;
    always_comb begin
        case (ca[7:0])
            8'h00: io_rd = {2'b11, p1_sel, joy_lo};
            8'h01: io_rd = sb;
            8'h02: io_rd = {sc[7], 5'b11111, cgb ? sc[1] : 1'b1, sc[0]};
            8'h04, 8'h05, 8'h06, 8'h07: io_rd = tim_rd;
            8'h0F: io_rd = {3'b111, if_r};
            8'h46: io_rd = dma_hi;
            8'h4D: io_rd = cgb ? {dsp, 6'b111111, key1_prep} : 8'hFF;
            8'h4F: io_rd = cgb ? {7'h7F, vbk} : 8'hFF;
            8'h55: io_rd = cgb ? {!h_active, h_len} : 8'hFF;
            8'h70: io_rd = cgb ? {5'h1F, svbk} : 8'hFF;
            8'h72: io_rd = ff72;
            8'h73: io_rd = ff73;
            8'h74: io_rd = cgb ? ff74 : 8'hFF;
            8'h75: io_rd = {1'b1, ff75[6:4], 4'hF};
            8'h76, 8'h77: io_rd = cgb ? apu_rd : 8'h00;
            default:
                if (ca[7:0] >= 8'h10 && ca[7:0] <= 8'h3F) io_rd = apu_rd;
                else if ((ca[7:4] == 4'h4 && ca[7:0] <= 8'h4B) || (ca[7:0] >= 8'h68 && ca[7:0] <= 8'h6C)) io_rd = ppu_rd;
                else io_rd = 8'hFF;
        endcase
    end

    always_ff @(posedge clk) cdi_q <= cdi;
    always_comb begin
        if (ca == 16'hFFFF) cdi = ie_r;
        else if (ca[15:8] == 8'hFF) cdi = ca[7] ? hram_q : io_rd;
        else if (ca[15:8] == 8'hFE) cdi = (ca[7:0] < 8'hA0) ? ((oam_lock || dma_block) ? 8'hFF : oam_q) : 8'h00;
        else if (c_vram) cdi = dma_vbus ? dma_data : vram_lock ? 8'hFF : vram_q;
        else cdi = dma_ext ? dma_data : e_rdata;
    end

    // ------------------------------------------------------------------ the rest of the I/O
    wire hdma_slot_end = tick && ph[1:0] == 2'd3;

    always_ff @(posedge clk) begin
        ser_valid <= 1'b0;
        if (rst) begin
            if_r <= 5'h01; ie_r <= 8'h00; vbk <= 1'b0; svbk <= 3'd1; key1_prep <= 1'b0; dsp <= 1'b0;
            dma_hi <= 8'hFF; dma_i <= 8'd160; dma_setup <= 1'b0; dma_restart <= 1'b0;
            sb <= 8'h00; sc <= 8'h7E; ser_cnt <= 10'd0; p1_sel <= 2'b11; joy_q <= 4'hF;
            ff72 <= 8'h00; ff73 <= 8'h00; ff74 <= 8'h00; ff75 <= 8'h8F;
            h_src <= 12'hFFF; h_dst <= 9'h1FF; h_len <= 7'h7F; h_active <= 1'b0; h_hblank <= 1'b0;
            h_pend <= 1'b0; h_byte <= 4'd0; hdma_busy <= 1'b0;
            pause <= 12'd0; stopped <= 1'b0;
        end else begin
            // --- interrupt requests
            logic [4:0] set;
            set = {1'b0, 1'b0, irq_timer, irq_stat, irq_vblank};
            joy_q <= joy_lo;
            if ((joy_q & ~joy_lo) != 4'h0) set[4] = 1'b1;
            if (cpu_ce) begin
                if (cwr && ca == 16'hFF0F) if_r <= cdo[4:0] | set;
                else if_r <= (if_r & ~irq_ack) | set;
            end else
                if_r <= if_r | set;

            // --- the serial port: a byte goes out, 0xFF comes back (no partner)
            if (ser_cnt != 10'd0 && mce_raw) begin
                ser_cnt <= ser_cnt - 10'd1;
                if (ser_cnt == 10'd1) begin
                    sb <= 8'hFF; sc[7] <= 1'b0; if_r[3] <= 1'b1;
                end
            end

            // --- OAM DMA: a cycle of setup, then 160 bytes, one an M-cycle
            if (mce_raw) begin
                if (dma_setup) dma_setup <= 1'b0;
                else if (dma_i < 8'd160) dma_i <= dma_i + 8'd1;
            end

            // --- CPU writes
            if (cpu_ce && cwr && ca[15:8] == 8'hFF) begin
                case (ca[7:0])
                    8'h00: p1_sel <= cdo[5:4];
                    8'h01: sb <= cdo;
                    8'h02: begin
                        sc <= cdo;
                        if (cdo[7] && cdo[0]) begin
                            ser_valid <= 1'b1; ser_data <= sb;
                            ser_cnt <= (cgb && cdo[1]) ? 10'd32 : 10'd1023;
                        end
                    end
                    8'h46: begin dma_hi <= cdo; dma_i <= 8'd0; dma_setup <= 1'b1; dma_restart <= dma_on; end
                    8'h4D: if (cgb) key1_prep <= cdo[0];
                    8'h4F: if (cgb) vbk <= cdo[0];
                    8'h51: if (cgb) h_src[11:4] <= cdo;
                    8'h52: if (cgb) h_src[3:0] <= cdo[7:4];
                    8'h53: if (cgb) h_dst[8:4] <= cdo[4:0];
                    8'h54: if (cgb) h_dst[3:0] <= cdo[7:4];
                    8'h55: if (cgb) begin
                        if (h_active && h_hblank && !cdo[7]) h_active <= 1'b0;   // stop
                        else begin
                            h_len <= cdo[6:0]; h_active <= 1'b1; h_hblank <= cdo[7]; h_byte <= 4'd0;
                            // a general DMA starts now; an HBlank one at the next HBlank
                            // (straight away when the LCD is off)
                            if (!cdo[7] || !lcd_on) h_pend <= 1'b1;
                        end
                    end
                    8'h70: if (cgb) svbk <= cdo[2:0];
                    8'h72: ff72 <= cdo;
                    8'h73: ff73 <= cdo;
                    8'h74: if (cgb) ff74 <= cdo;
                    8'h75: ff75 <= cdo;
                    8'hFF: ie_r <= cdo;
                    default: ;
                endcase
            end

            // --- HDMA: 16 bytes a block, one byte every 4 ticks, the CPU waiting
            if (hblank && h_active && h_hblank) h_pend <= 1'b1;
            if (hdma_slot_end) begin
                if (hdma_busy) begin
                    h_byte <= h_byte + 4'd1;
                    if (h_byte == 4'd15) begin
                        h_src <= h_src + 12'd1; h_dst <= h_dst + 9'd1;
                        h_len <= h_len - 7'd1;
                        if (h_len == 7'd0) begin h_active <= 1'b0; hdma_busy <= 1'b0; end
                        else if (h_hblank) hdma_busy <= 1'b0;
                    end
                end else if (h_pend && h_active) begin
                    h_pend <= 1'b0; hdma_busy <= 1'b1; h_byte <= 4'd0;
                end
            end

            // --- STOP: the CGB speed switch, or wait for a button
            if (cpu_stop && !stopped) begin
                stopped <= 1'b1;
                if (cgb && key1_prep) begin dsp <= !dsp; key1_prep <= 1'b0; pause <= 12'd2050; end
            end
            if (stopped && mce_raw && pause != 12'd0) pause <= pause - 12'd1;
            // the CPU takes wake at its M-cycle end, so the flag drops then too
            if (stopped && cpu_wake && cpu_ce) stopped <= 1'b0;
        end
    end
    assign cpu_wake = stopped && (pause == 12'd1 || (pause == 12'd0 && buttons != 8'h00));
endmodule
