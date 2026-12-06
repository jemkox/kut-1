// gbc_apu.sv — the sound unit of Watch 1's GBC core (Pan Docs, "Audio"):
// two square channels (the first with a frequency sweep), the wave channel
// and the noise channel, the 512 Hz frame sequencer (length, sweep,
// envelope), NR50 / NR51 mixing and NR52 power.
//
// Runs on the 4.19 MHz dot enable (tce), which does not change in CGB
// double speed. The frame sequencer is an 8192-tick divider of its own
// rather than DIV's bit 4: the difference only shows when a game resets DIV
// in the middle of a note. Register writes take effect at the M-cycle end
// (mce). left / right are signed 16-bit samples at the tick rate; the shell
// filters them down to the speaker's rate.
module gbc_apu (
    input  logic        clk,
    input  logic        rst,
    input  logic        tce,           // 4.19 MHz
    input  logic        mce,
    input  logic [7:0]  reg_a,         // FF10–FF3F, FF76, FF77 (low byte)
    input  logic        reg_wr,
    input  logic [7:0]  reg_wd,
    output logic [7:0]  reg_rd,
    output logic signed [15:0] left,
    output logic signed [15:0] right
);
    // ------------------------------------------------------------------ registers
    logic       on;                    // NR52 bit 7
    logic [7:0] nr10, nr11, nr12, nr13, nr14;
    logic [7:0] nr21, nr22, nr23, nr24;
    logic [7:0] nr30, nr31, nr32, nr33, nr34;
    logic [7:0] nr41, nr42, nr43, nr44;
    logic [7:0] nr50, nr51;
    logic [7:0] wave [16];

    // channel state
    logic        c1_on, c2_on, c3_on, c4_on;
    logic [6:0]  c1_len, c2_len, c4_len;
    logic [8:0]  c3_len;
    logic [3:0]  c1_vol, c2_vol, c4_vol;
    logic [2:0]  c1_et, c2_et, c4_et;  // envelope timers
    logic [12:0] c1_tmr, c2_tmr;       // period timers, in ticks
    logic [11:0] c3_tmr;
    logic [21:0] c4_tmr;
    logic [2:0]  c1_duty, c2_duty;
    logic [4:0]  c3_pos;
    logic [14:0] lfsr;
    logic [10:0] sw_shadow;
    logic [2:0]  sw_tmr;
    logic        sw_en;
    logic [12:0] fs_div;
    logic [2:0]  fs_step;

    // ------------------------------------------------------------------ helpers
    function automatic logic duty_bit(input logic [1:0] d, input logic [2:0] p);
        case (d)
            2'd0: duty_bit = p == 3'd7;
            2'd1: duty_bit = p >= 3'd6;
            2'd2: duty_bit = p >= 3'd4;
            default: duty_bit = p < 3'd6;
        endcase
    endfunction

    wire c1_dac = nr12[7:3] != 5'd0;
    wire c2_dac = nr22[7:3] != 5'd0;
    wire c3_dac = nr30[7];
    wire c4_dac = nr42[7:3] != 5'd0;

    // the four channels' outputs, 0–15
    logic [3:0] o1, o2, o3, o4;
    always_comb begin
        logic [3:0] ws;
        o1 = (c1_on && duty_bit(nr11[7:6], c1_duty)) ? c1_vol : 4'd0;
        o2 = (c2_on && duty_bit(nr21[7:6], c2_duty)) ? c2_vol : 4'd0;
        ws = c3_pos[0] ? wave[c3_pos[4:1]][3:0] : wave[c3_pos[4:1]][7:4];
        case (nr32[6:5])
            2'd0: o3 = 4'd0;
            2'd1: o3 = ws;
            2'd2: o3 = ws >> 1;
            default: o3 = ws >> 2;
        endcase
        if (!c3_on) o3 = 4'd0;
        o4 = (c4_on && !lfsr[0]) ? c4_vol : 4'd0;
    end

    // mixing: each DAC that is on gives -15..+15
    always_comb begin
        logic signed [7:0] d1, d2, d3, d4, sl, sr;
        d1 = c1_dac ? 8'sd2 * $signed({4'd0, o1}) - 8'sd15 : 8'sd0;
        d2 = c2_dac ? 8'sd2 * $signed({4'd0, o2}) - 8'sd15 : 8'sd0;
        d3 = c3_dac ? 8'sd2 * $signed({4'd0, o3}) - 8'sd15 : 8'sd0;
        d4 = c4_dac ? 8'sd2 * $signed({4'd0, o4}) - 8'sd15 : 8'sd0;
        sl = (nr51[4] ? d1 : 8'sd0) + (nr51[5] ? d2 : 8'sd0) + (nr51[6] ? d3 : 8'sd0) + (nr51[7] ? d4 : 8'sd0);
        sr = (nr51[0] ? d1 : 8'sd0) + (nr51[1] ? d2 : 8'sd0) + (nr51[2] ? d3 : 8'sd0) + (nr51[3] ? d4 : 8'sd0);
        left  = on ? 16'(sl * $signed({5'd0, nr50[6:4]} + 8'sd1)) * 16'sd64 : 16'sd0;
        right = on ? 16'(sr * $signed({5'd0, nr50[2:0]} + 8'sd1)) * 16'sd64 : 16'sd0;
    end

    // ------------------------------------------------------------------ CPU reads
    always_comb begin
        case (reg_a)
            8'h10: reg_rd = nr10 | 8'h80;  8'h11: reg_rd = nr11 | 8'h3F;
            8'h12: reg_rd = nr12;          8'h13: reg_rd = 8'hFF;  8'h14: reg_rd = nr14 | 8'hBF;
            8'h16: reg_rd = nr21 | 8'h3F;  8'h17: reg_rd = nr22;
            8'h18: reg_rd = 8'hFF;         8'h19: reg_rd = nr24 | 8'hBF;
            8'h1A: reg_rd = nr30 | 8'h7F;  8'h1B: reg_rd = 8'hFF;
            8'h1C: reg_rd = nr32 | 8'h9F;  8'h1D: reg_rd = 8'hFF;  8'h1E: reg_rd = nr34 | 8'hBF;
            8'h20: reg_rd = 8'hFF;         8'h21: reg_rd = nr42;
            8'h22: reg_rd = nr43;          8'h23: reg_rd = nr44 | 8'hBF;
            8'h24: reg_rd = nr50;          8'h25: reg_rd = nr51;
            8'h26: reg_rd = {on, 3'b111, c4_on, c3_on, c2_on, c1_on};
            8'h76: reg_rd = {o2, o1};
            8'h77: reg_rd = {o4, o3};
            default: reg_rd = (reg_a[7:4] == 4'h3) ? wave[reg_a[3:0]] : 8'hFF;
        endcase
    end

    // ------------------------------------------------------------------ the sequencer
    always_ff @(posedge clk) begin
        if (rst) begin
            on <= 1'b1;
            nr10 <= 8'h80; nr11 <= 8'hBF; nr12 <= 8'hF3; nr13 <= 8'hFF; nr14 <= 8'hBF;
            nr21 <= 8'h3F; nr22 <= 8'h00; nr23 <= 8'hFF; nr24 <= 8'hBF;
            nr30 <= 8'h7F; nr31 <= 8'hFF; nr32 <= 8'h9F; nr33 <= 8'hFF; nr34 <= 8'hBF;
            nr41 <= 8'hFF; nr42 <= 8'h00; nr43 <= 8'h00; nr44 <= 8'hBF;
            nr50 <= 8'h77; nr51 <= 8'hF3;
            c1_on <= 1'b0; c2_on <= 1'b0; c3_on <= 1'b0; c4_on <= 1'b0;
            c1_len <= 7'd0; c2_len <= 7'd0; c3_len <= 9'd0; c4_len <= 7'd0;
            c1_vol <= 4'd0; c2_vol <= 4'd0; c4_vol <= 4'd0;
            c1_et <= 3'd0; c2_et <= 3'd0; c4_et <= 3'd0;
            c1_tmr <= 13'd0; c2_tmr <= 13'd0; c3_tmr <= 12'd0; c4_tmr <= 22'd0;
            c1_duty <= 3'd0; c2_duty <= 3'd0; c3_pos <= 5'd0; lfsr <= 15'h7FFF;
            sw_shadow <= 11'd0; sw_tmr <= 3'd0; sw_en <= 1'b0;
            fs_div <= 13'd0; fs_step <= 3'd0;
            for (int k = 0; k < 16; k++) wave[k] <= (k[0] ? 8'hFF : 8'h00);
        end else begin
            // --- the channels' period timers
            if (tce && on) begin
                if (c1_tmr == 13'd0) begin
                    c1_tmr <= (13'd2048 - {2'b00, nr14[2:0], nr13}) * 13'd4 - 13'd1;
                    c1_duty <= c1_duty + 3'd1;
                end else c1_tmr <= c1_tmr - 13'd1;
                if (c2_tmr == 13'd0) begin
                    c2_tmr <= (13'd2048 - {2'b00, nr24[2:0], nr23}) * 13'd4 - 13'd1;
                    c2_duty <= c2_duty + 3'd1;
                end else c2_tmr <= c2_tmr - 13'd1;
                if (c3_tmr == 12'd0) begin
                    c3_tmr <= 12'((13'd2048 - {2'b00, nr34[2:0], nr33}) * 13'd2 - 13'd1);
                    if (c3_on) c3_pos <= c3_pos + 5'd1;
                end else c3_tmr <= c3_tmr - 12'd1;
                if (c4_tmr == 22'd0) begin
                    logic x;
                    c4_tmr <= ((nr43[2:0] == 3'd0 ? 22'd8 : {15'd0, nr43[2:0], 4'd0}) << nr43[7:4]) - 22'd1;
                    x = lfsr[0] ^ lfsr[1];
                    lfsr <= {x, lfsr[14:1]};
                    if (nr43[3]) lfsr[6] <= x;
                end else c4_tmr <= c4_tmr - 22'd1;

                // --- the frame sequencer: 512 Hz
                fs_div <= fs_div + 13'd1;
                if (fs_div == 13'h1FFF) begin
                    fs_step <= fs_step + 3'd1;
                    if (!fs_step[0]) begin                      // length: 256 Hz
                        if (nr14[6] && c1_len != 7'd0) begin c1_len <= c1_len - 7'd1; if (c1_len == 7'd1) c1_on <= 1'b0; end
                        if (nr24[6] && c2_len != 7'd0) begin c2_len <= c2_len - 7'd1; if (c2_len == 7'd1) c2_on <= 1'b0; end
                        if (nr34[6] && c3_len != 9'd0) begin c3_len <= c3_len - 9'd1; if (c3_len == 9'd1) c3_on <= 1'b0; end
                        if (nr44[6] && c4_len != 7'd0) begin c4_len <= c4_len - 7'd1; if (c4_len == 7'd1) c4_on <= 1'b0; end
                    end
                    if (fs_step == 3'd2 || fs_step == 3'd6) begin   // sweep: 128 Hz
                        if (sw_tmr != 3'd0) sw_tmr <= sw_tmr - 3'd1;
                        if (sw_tmr <= 3'd1) begin
                            sw_tmr <= nr10[6:4] == 3'd0 ? 3'd7 : nr10[6:4] - 3'd1;
                            if (sw_en && nr10[6:4] != 3'd0) begin
                                logic [11:0] nf;
                                nf = nr10[3] ? {1'b0, sw_shadow} - {1'b0, sw_shadow >> nr10[2:0]}
                                             : {1'b0, sw_shadow} + {1'b0, sw_shadow >> nr10[2:0]};
                                if (nf > 12'd2047) c1_on <= 1'b0;
                                else if (nr10[2:0] != 3'd0) begin
                                    sw_shadow <= nf[10:0];
                                    {nr14[2:0], nr13} <= nf[10:0];
                                end
                            end
                        end
                    end
                    if (fs_step == 3'd7) begin                  // envelope: 64 Hz
                        if (nr12[2:0] != 3'd0) begin
                            if (c1_et <= 3'd1) begin
                                c1_et <= nr12[2:0];
                                if (nr12[3] && c1_vol != 4'hF) c1_vol <= c1_vol + 4'd1;
                                if (!nr12[3] && c1_vol != 4'h0) c1_vol <= c1_vol - 4'd1;
                            end else c1_et <= c1_et - 3'd1;
                        end
                        if (nr22[2:0] != 3'd0) begin
                            if (c2_et <= 3'd1) begin
                                c2_et <= nr22[2:0];
                                if (nr22[3] && c2_vol != 4'hF) c2_vol <= c2_vol + 4'd1;
                                if (!nr22[3] && c2_vol != 4'h0) c2_vol <= c2_vol - 4'd1;
                            end else c2_et <= c2_et - 3'd1;
                        end
                        if (nr42[2:0] != 3'd0) begin
                            if (c4_et <= 3'd1) begin
                                c4_et <= nr42[2:0];
                                if (nr42[3] && c4_vol != 4'hF) c4_vol <= c4_vol + 4'd1;
                                if (!nr42[3] && c4_vol != 4'h0) c4_vol <= c4_vol - 4'd1;
                            end else c4_et <= c4_et - 3'd1;
                        end
                    end
                end
            end

            // --- CPU writes
            if (mce && reg_wr) begin
                if (reg_a[7:4] == 4'h3) wave[reg_a[3:0]] <= reg_wd;
                else if (reg_a == 8'h26) begin
                    if (on && !reg_wd[7]) begin
                        // power off clears every register
                        {nr10, nr11, nr12, nr13, nr14, nr21, nr22, nr23, nr24} <= '0;
                        {nr30, nr31, nr32, nr33, nr34, nr41, nr42, nr43, nr44, nr50, nr51} <= '0;
                        {c1_on, c2_on, c3_on, c4_on} <= 4'b0000;
                        {c1_len, c2_len, c4_len} <= '0; c3_len <= 9'd0;
                    end
                    if (!on && reg_wd[7]) begin fs_step <= 3'd0; fs_div <= 13'd0; end
                    on <= reg_wd[7];
                end else if (on) begin
                    case (reg_a)
                        8'h10: nr10 <= reg_wd;
                        8'h11: begin nr11 <= reg_wd; c1_len <= 7'd64 - {1'b0, reg_wd[5:0]}; end
                        8'h12: begin nr12 <= reg_wd; if (reg_wd[7:3] == 5'd0) c1_on <= 1'b0; end
                        8'h13: nr13 <= reg_wd;
                        8'h14: begin
                            nr14 <= reg_wd;
                            if (reg_wd[7]) begin
                                c1_on <= c1_dac; c1_vol <= nr12[7:4]; c1_et <= nr12[2:0];
                                if (c1_len == 7'd0) c1_len <= 7'd64;
                                c1_tmr <= (13'd2048 - {2'b00, reg_wd[2:0], nr13}) * 13'd4 - 13'd1;
                                sw_shadow <= {reg_wd[2:0], nr13};
                                sw_tmr <= nr10[6:4] == 3'd0 ? 3'd7 : nr10[6:4];
                                sw_en <= nr10[6:4] != 3'd0 || nr10[2:0] != 3'd0;
                                if (nr10[2:0] != 3'd0 && !nr10[3] &&
                                    {1'b0, reg_wd[2:0], nr13} + ({1'b0, reg_wd[2:0], nr13} >> nr10[2:0]) > 12'd2047)
                                    c1_on <= 1'b0;
                            end
                        end
                        8'h16: begin nr21 <= reg_wd; c2_len <= 7'd64 - {1'b0, reg_wd[5:0]}; end
                        8'h17: begin nr22 <= reg_wd; if (reg_wd[7:3] == 5'd0) c2_on <= 1'b0; end
                        8'h18: nr23 <= reg_wd;
                        8'h19: begin
                            nr24 <= reg_wd;
                            if (reg_wd[7]) begin
                                c2_on <= c2_dac; c2_vol <= nr22[7:4]; c2_et <= nr22[2:0];
                                if (c2_len == 7'd0) c2_len <= 7'd64;
                                c2_tmr <= (13'd2048 - {2'b00, reg_wd[2:0], nr23}) * 13'd4 - 13'd1;
                            end
                        end
                        8'h1A: begin nr30 <= reg_wd; if (!reg_wd[7]) c3_on <= 1'b0; end
                        8'h1B: begin nr31 <= reg_wd; c3_len <= 9'd256 - {1'b0, reg_wd}; end
                        8'h1C: nr32 <= reg_wd;
                        8'h1D: nr33 <= reg_wd;
                        8'h1E: begin
                            nr34 <= reg_wd;
                            if (reg_wd[7]) begin
                                c3_on <= c3_dac; c3_pos <= 5'd0;
                                if (c3_len == 9'd0) c3_len <= 9'd256;
                                c3_tmr <= 12'((13'd2048 - {2'b00, reg_wd[2:0], nr33}) * 13'd2 - 13'd1);
                            end
                        end
                        8'h20: begin nr41 <= reg_wd; c4_len <= 7'd64 - {1'b0, reg_wd[5:0]}; end
                        8'h21: begin nr42 <= reg_wd; if (reg_wd[7:3] == 5'd0) c4_on <= 1'b0; end
                        8'h22: nr43 <= reg_wd;
                        8'h23: begin
                            nr44 <= reg_wd;
                            if (reg_wd[7]) begin
                                c4_on <= c4_dac; c4_vol <= nr42[7:4]; c4_et <= nr42[2:0];
                                if (c4_len == 7'd0) c4_len <= 7'd64;
                                lfsr <= 15'h7FFF;
                            end
                        end
                        8'h24: nr50 <= reg_wd;
                        8'h25: nr51 <= reg_wd;
                        default: ;
                    endcase
                end
            end
        end
    end
endmodule
