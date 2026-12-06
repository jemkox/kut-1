// gbc_timer.sv — DIV, TIMA, TMA, TAC (FF04–FF07) for Watch 1's GBC core.
//
// Runs once per CPU M-cycle (mce), which is exact: every TAC rate taps bit 3
// or above of the 16-bit T-cycle counter, so the two bits below an M-cycle
// never matter. The counter here counts M-cycles: DIV is cnt[13:6] and the
// TAC taps (T-cycle bits 9, 3, 5, 7) are bits 7, 1, 3, 5.
//
// TIMA counts on a falling edge of (TAC enable AND the tapped bit), so the
// known side effects come out on their own: writing DIV, or a TAC write that
// drops the signal, can count once.
//
// Overflow (Pan Docs, Mooneye): TIMA reads 00 for one M-cycle (A), then is
// loaded from TMA and the interrupt is raised. A TIMA write during A cancels
// both; during the reload cycle (B) a TIMA write is ignored and a TMA write
// goes to TIMA too.
module gbc_timer (
    input  logic       clk,
    input  logic       rst,
    input  logic       mce,          // one per CPU M-cycle
    input  logic [1:0] sel,          // FF04 + sel
    input  logic       we,           // CPU write this M-cycle (takes effect at mce)
    input  logic [7:0] wdata,
    output logic [7:0] rdata,
    output logic       irq           // one clock after an mce: set IF bit 2
);
    logic [13:0] cnt;
    logic [7:0]  tima, tma;
    logic [2:0]  tac;
    logic        ovf_a, reload_b;

    function automatic logic tap(input logic [13:0] k, input logic [2:0] t);
        case (t[1:0])
            2'd0: tap = k[7]; 2'd1: tap = k[1]; 2'd2: tap = k[3]; default: tap = k[5];
        endcase
        tap = tap & t[2];
    endfunction

    // Each M-cycle the timer steps first and then the CPU's access happens, as
    // in mooneye-gb. Here both fall on the mce edge: the ending cycle's write
    // is applied, then the step for the next cycle, so a read during a cycle
    // sees that cycle's step. Overflow: the step that wraps TIMA leaves it at
    // 00 for that cycle (A); the next step loads TMA and raises the interrupt
    // (that cycle is B). A TIMA write in A cancels both; one in B is lost, and
    // a TMA write in B also goes to TIMA.
    always_comb
        case (sel)
            2'd0: rdata = cnt[13:6];
            2'd1: rdata = tima;
            2'd2: rdata = tma;
            default: rdata = {5'b11111, tac};
        endcase

    always_ff @(posedge clk) begin
        if (rst) begin
            cnt <= 14'h0000;
            tima <= 8'h00; tma <= 8'h00; tac <= 3'b000;
            ovf_a <= 1'b0; reload_b <= 1'b0; irq <= 1'b0;
        end else if (mce) begin
            logic [13:0] c; logic [2:0] t; logic [7:0] ti, tm; logic ov, inc;
            c = cnt; t = tac; ti = tima; tm = tma; ov = ovf_a; inc = 1'b0;
            // --- the CPU's write in the ending cycle
            if (we) case (sel)
                2'd0: begin inc = tap(c, t); c = 14'h0000; end
                2'd1: if (!reload_b) begin ti = wdata; ov = 1'b0; end
                2'd2: begin tm = wdata; if (reload_b) ti = wdata; end
                default: begin inc = tap(c, t) && !tap(c, wdata[2:0]); t = wdata[2:0]; end
            endcase
            if (inc) begin
                if (ti == 8'hFF) begin ti = 8'h00; ov = 1'b1; end else ti = ti + 8'd1;
            end
            // --- the step for the next cycle
            irq <= 1'b0; reload_b <= 1'b0;
            if (ov) begin ti = tm; ov = 1'b0; irq <= 1'b1; reload_b <= 1'b1; end
            if (tap(c, t) && !tap(c + 14'd1, t)) begin
                if (ti == 8'hFF) begin ti = 8'h00; ov = 1'b1; end else ti = ti + 8'd1;
            end
            cnt <= c + 14'd1; tac <= t; tma <= tm; tima <= ti; ovf_a <= ov;
        end else
            irq <= 1'b0;
    end
endmodule
