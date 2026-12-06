// gbc_cart.sv — the cartridge's memory bank controller for Watch 1's GBC
// core: no MBC, MBC1, MBC2, MBC3 (with its real-time clock) and MBC5, which
// together cover nearly every GB and GBC game (Pan Docs, "MBCs").
//
// The ROM and the cartridge RAM live in the shell's memory (PSRAM on the
// watch). This module turns the bus master's address (map_addr: the CPU,
// OAM DMA or HDMA) into an offset there:
// rom_off for 0000–7FFF, ram_off for A000–BFFF, with ram_hit saying that
// the access reaches cartridge RAM at all (RAM enabled and present, and not
// an MBC3 clock register). MBC2's built-in 512 × 4 bits are the first 512
// bytes of the RAM area; their upper nibble reads as 1s (the core does that).
//
// The header bytes come from the shell: cart_type (0147h), rom_size (0148h),
// ram_size (0149h). Registers change at the M-cycle end of a CPU write to
// 0000–7FFF (wr with mce).
//
// MBC1 multicarts (a few 8 Mbit compilations) look like normal MBC1 carts in
// their header; the shell spots them by the second Nintendo logo at 40104h
// and sets mbc1m.
//
// MBC3's clock: sec_tick (one clock wide, once a second, from the shell)
// moves the live counters unless HALT is set; writing 1 after 0 to
// 6000–7FFF latches them for reading. The shell restores the counters from
// a save with rtc_load / rtc_in and reads them back with rtc_out.
module gbc_cart (
    input  logic        clk,
    input  logic        rst,
    input  logic        mce,
    input  logic [15:0] addr,          // CPU address (register writes, latch)
    input  logic [15:0] map_addr,      // bus master's address (CPU, OAM DMA or HDMA) to map
    input  logic        wr,
    input  logic [7:0]  wdata,
    input  logic [7:0]  cart_type,
    input  logic [7:0]  rom_size,
    input  logic [7:0]  ram_size,
    input  logic        mbc1m,         // MBC1 multicart wiring (the shell detects it)
    output logic [22:0] rom_off,
    output logic [16:0] ram_off,
    output logic        ram_hit,
    output logic        is_mbc2,
    output logic        rtc_hit,       // A000–BFFF reads an MBC3 clock register
    output logic [7:0]  rtc_rdata,
    input  logic        sec_tick,
    input  logic        rtc_load,
    input  logic [47:0] rtc_in,        // {dh, dl, h, m, s} as stored
    output logic [47:0] rtc_out
);
    // which MBC
    logic mbc1, mbc2, mbc3, mbc5;
    always_comb begin
        mbc1 = cart_type >= 8'h01 && cart_type <= 8'h03;
        mbc2 = cart_type == 8'h05 || cart_type == 8'h06;
        mbc3 = cart_type >= 8'h0F && cart_type <= 8'h13;
        mbc5 = cart_type >= 8'h19 && cart_type <= 8'h1E;
    end
    assign is_mbc2 = mbc2;

    logic       ramg;              // RAM (and clock) enabled
    logic [8:0] romb;              // ROM bank for 4000–7FFF
    logic [1:0] bank2;             // MBC1 upper bits
    logic       mode;              // MBC1 banking mode
    logic [3:0] ramb;              // RAM bank, or MBC3 clock register 8–C
    logic       latch_prev;

    // MBC3 clock: live and latched {s, m, h, dl, dh}
    logic [5:0] rs, rm; logic [4:0] rh; logic [8:0] rd; logic rhalt, rcarry;
    logic [5:0] ls, lm; logic [4:0] lh; logic [8:0] ld; logic lhalt, lcarry;

    // sizes
    logic [22:0] rom_mask;
    logic [16:0] ram_mask;
    logic        ram_present;
    always_comb begin
        rom_mask = (23'h8000 << rom_size[3:0]) - 23'd1;
        case (ram_size)
            8'h01: ram_mask = 17'h007FF;
            8'h02: ram_mask = 17'h01FFF;
            8'h03: ram_mask = 17'h07FFF;
            8'h04: ram_mask = 17'h1FFFF;
            8'h05: ram_mask = 17'h0FFFF;
            default: ram_mask = 17'h00000;
        endcase
        if (mbc2) ram_mask = 17'h001FF;
        ram_present = mbc2 || ram_size != 8'h00;
    end

    // mapping
    always_comb begin
        logic [8:0] lo_bank, hi_bank;
        logic [3:0] rbank;
        lo_bank = 9'd0; hi_bank = romb; rbank = 4'd0;
        if (mbc1) begin
            // a multicart wires BANK2 one bit lower and leaves BANK1 bit 4 off
            // the ROM, so each 2 Mbit game sees banks 0-15 (Mooneye, gb-ctr)
            lo_bank = !mode ? 9'd0 : mbc1m ? {3'b000, bank2, 4'b0000} : {2'b00, bank2, 5'b00000};
            hi_bank = mbc1m ? {3'b000, bank2, romb[3:0]} : {2'b00, bank2, romb[4:0]};
            rbank   = mode ? {2'b00, bank2} : 4'd0;
        end else if (mbc2) begin
            hi_bank = {5'b00000, romb[3:0]};
        end else if (mbc3) begin
            hi_bank = {2'b00, romb[6:0]};
            rbank   = {2'b00, ramb[1:0]};
        end else if (mbc5) begin
            hi_bank = romb;
            rbank   = ramb;
        end else begin
            hi_bank = 9'd1;
        end
        rom_off = ({map_addr[14] ? hi_bank : lo_bank, map_addr[13:0]}) & rom_mask;
        ram_off = (mbc2 ? {8'h00, map_addr[8:0]} : {rbank, map_addr[12:0]}) & ram_mask;
        rtc_hit = mbc3 && ramg && ramb[3];
        ram_hit = (ramg || !(mbc1 || mbc2 || mbc3 || mbc5)) && ram_present && !rtc_hit;
        case (ramb)
            4'h8: rtc_rdata = {2'b00, ls};
            4'h9: rtc_rdata = {2'b00, lm};
            4'hA: rtc_rdata = {3'b000, lh};
            4'hB: rtc_rdata = ld[7:0];
            default: rtc_rdata = {lcarry, lhalt, 5'b11111, ld[8]};
        endcase
    end
    assign rtc_out = {8'h00, {rcarry, rhalt, 5'b00000, rd[8]}, rd[7:0], {3'b000, rh}, {2'b00, rm}, {2'b00, rs}};

    always_ff @(posedge clk) begin
        if (rst) begin
            ramg <= 1'b0; romb <= 9'd1; bank2 <= 2'd0; mode <= 1'b0; ramb <= 4'd0;
            latch_prev <= 1'b1;
        end else if (mce && wr && !addr[15]) begin
            if (mbc2) begin
                if (addr[14] == 1'b0) begin
                    if (addr[8]) romb <= {5'b00000, wdata[3:0] == 4'h0 ? 4'h1 : wdata[3:0]};
                    else ramg <= wdata[3:0] == 4'hA;
                end
            end else case (addr[14:13])
                2'd0: ramg <= wdata[3:0] == 4'hA;
                2'd1: begin
                    if (mbc1) romb <= {4'b0000, wdata[4:0] == 5'd0 ? 5'd1 : wdata[4:0]};
                    else if (mbc3) romb <= {2'b00, wdata[6:0] == 7'd0 ? 7'd1 : wdata[6:0]};
                    else if (mbc5) begin
                        if (!addr[12]) romb[7:0] <= wdata;
                        else romb[8] <= wdata[0];
                    end
                end
                2'd2: begin
                    if (mbc1) bank2 <= wdata[1:0];
                    else ramb <= wdata[3:0];
                end
                default: begin
                    if (mbc1) mode <= wdata[0];
                    if (mbc3) latch_prev <= wdata[0];
                end
            endcase
        end
    end

    // the MBC3 clock
    always_ff @(posedge clk) begin
        if (rst) begin
            {rs, rm, rh, rd, rhalt, rcarry} <= '0;
            {ls, lm, lh, ld, lhalt, lcarry} <= '0;
        end else if (rtc_load) begin
            rs <= rtc_in[5:0]; rm <= rtc_in[13:8]; rh <= rtc_in[20:16];
            rd <= {rtc_in[32], rtc_in[31:24]}; rhalt <= rtc_in[38]; rcarry <= rtc_in[39];
        end else begin
            if (mce && wr && addr[15:13] == 3'b011 && mbc3 && !latch_prev && wdata[0])
                {ls, lm, lh, ld, lhalt, lcarry} <= {rs, rm, rh, rd, rhalt, rcarry};
            if (mce && wr && addr[15:13] == 3'b101 && rtc_hit) begin
                // writes set the live counters (and clear the sub-second count in hardware)
                case (ramb)
                    4'h8: rs <= wdata[5:0];
                    4'h9: rm <= wdata[5:0];
                    4'hA: rh <= wdata[4:0];
                    4'hB: rd[7:0] <= wdata;
                    default: begin rd[8] <= wdata[0]; rhalt <= wdata[6]; rcarry <= wdata[7]; end
                endcase
            end else if (sec_tick && !rhalt) begin
                if (rs != 6'd59) rs <= rs + 6'd1;
                else begin
                    rs <= 6'd0;
                    if (rm != 6'd59) rm <= rm + 6'd1;
                    else begin
                        rm <= 6'd0;
                        if (rh != 5'd23) rh <= rh + 5'd1;
                        else begin
                            rh <= 5'd0;
                            if (rd == 9'd511) begin rd <= 9'd0; rcarry <= 1'b1; end
                            else rd <= rd + 9'd1;
                        end
                    end
                end
            end
        end
    end
endmodule
