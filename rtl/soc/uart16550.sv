// uart16550.sv — ns16550a-compatible UART (contract §5.2): 16-byte TX and RX
// FIFOs, register stride 4 (reg-shift = 2), data in byte lane 0, 8N1 only
// (LCR is stored; only DLAB is acted on). Baud = clk / (16 * divisor).
// Interrupt sources (IIR order): receive data available (IER[0]) and
// transmitter holding register empty (IER[1], level while the TX FIFO is empty).
// `tap_valid`/`tap_byte` report every byte written to THR, for testbenches.
`default_nettype none
module uart16550 (
  input  logic        clk,
  input  logic        rst,
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  input  logic [3:0]  sel,
  input  logic [31:0] dat_w,
  /* verilator lint_on UNUSEDSIGNAL */
  output logic        ack,
  output logic [31:0] dat_r,
  output logic        txd,
  input  logic        rxd,
  output logic        irq,
  output logic        tap_valid,
  output logic [7:0]  tap_byte
);
  logic [7:0] ier, lcr, mcr, scr, dll, dlm;
  logic       dlab;
  assign dlab = lcr[7];
  // the request is registered first (busy) and performed a cycle later, so
  // the bus decode does not reach the FIFO enables; ACK follows the access
  logic       busy, we_q;
  logic [2:0] r;
  logic [7:0]  dw;
  logic wr, rd;
  assign wr = busy && we_q;
  assign rd = busy && !we_q;

  // ---- FIFOs ----
  // registers: nextpnr cannot place GW5A LUT-RAM (RAM16SDP4)
  (* ram_style = "registers" *) logic [7:0] txf [0:15];
  (* ram_style = "registers" *) logic [7:0] rxf [0:15];
  logic [3:0] tx_wp, tx_rp, rx_wp, rx_rp;
  logic [4:0] tx_n, rx_n;
  logic       tx_push, tx_pop, rx_push, rx_pop, rx_ovf;
  logic [7:0] rx_byte;
  assign tx_push = wr && r == 3'd0 && !dlab && tx_n != 5'd16;
  assign rx_pop  = rd && r == 3'd0 && !dlab && rx_n != 5'd0;

  // ---- baud: one tick per 16th of a bit ----
  logic [15:0] div, bcnt;
  logic        btick;
  assign div   = {dlm, dll};
  assign btick = div != 16'd0 && bcnt == div - 16'd1;

  // ---- transmitter ----
  /* verilator lint_off UNUSEDSIGNAL */
  logic [9:0] tsh;                         // stop, data[7:0], start ([0] mirrors txd)
  /* verilator lint_on UNUSEDSIGNAL */
  logic [3:0] tbits, tsub;
  logic       tbusy;
  assign tx_pop = !tbusy && tx_n != 5'd0 && btick;

  // ---- receiver (16x oversampled, centre sampling) ----
  logic [1:0] rsync;
  logic       rbusy;
  logic [3:0] rsub, rbits;
  logic [7:0] rsh;

  always_ff @(posedge clk) begin
    busy <= stb && !busy && !ack && !rst;
    if (stb && !busy && !ack) begin r <= adr[4:2]; we_q <= we; dw <= dat_w[7:0]; end
    ack <= busy;
    tap_valid <= tx_push;
    tap_byte  <= dw;
    rx_push <= 1'b0;
    if (rst) begin
      ier <= 8'h0; lcr <= 8'h03; mcr <= 8'h0; scr <= 8'h0; dll <= 8'h0; dlm <= 8'h0;
      tx_wp <= '0; tx_rp <= '0; tx_n <= '0; rx_wp <= '0; rx_rp <= '0; rx_n <= '0; rx_ovf <= 1'b0;
      bcnt <= '0; tbusy <= 1'b0; txd <= 1'b1; rbusy <= 1'b0; rsync <= 2'b11;
    end else begin
      // registers
      if (wr) begin
        case (r)
          3'd0: if (dlab) dll <= dw;
          3'd1: if (dlab) dlm <= dw; else ier <= {4'h0, dw[3:0]};
          3'd2: begin                                  // FCR: [1] clear RX, [2] clear TX
            if (dw[1]) begin rx_wp <= '0; rx_rp <= '0; rx_n <= '0; end
            if (dw[2]) begin tx_wp <= '0; tx_rp <= '0; tx_n <= '0; end
          end
          3'd3: lcr <= dw;
          3'd4: mcr <= dw;
          3'd7: scr <= dw;
          default: ;
        endcase
      end
      if (rd && r == 3'd5) rx_ovf <= 1'b0;             // LSR read clears OE

      bcnt <= (btick || div == 16'd0) ? 16'd0 : bcnt + 16'd1;

      // TX FIFO / shifter
      if (tx_push) begin txf[tx_wp] <= dw; tx_wp <= tx_wp + 1'b1; end
      // each bit lasts 16 ticks; tsh[0] is the bit on the line
      if (tx_pop) begin
        tsh <= {1'b1, txf[tx_rp], 1'b0}; tx_rp <= tx_rp + 1'b1;
        tbusy <= 1'b1; tbits <= 4'd0; tsub <= 4'd0; txd <= 1'b0;   // start bit
      end else if (tbusy && btick) begin
        if (tsub == 4'd15) begin
          tsub <= 4'd0; tbits <= tbits + 4'd1; tsh <= {1'b1, tsh[9:1]};
          if (tbits == 4'd9) tbusy <= 1'b0;            // stop bit done
          txd <= (tbits == 4'd9) ? 1'b1 : tsh[1];
        end else tsub <= tsub + 4'd1;
      end
      tx_n <= tx_n + 5'(tx_push) - 5'(tx_pop);

      // RX
      rsync <= {rsync[0], rxd};
      if (btick) begin
        if (!rbusy) begin
          if (!rsync[1]) begin rbusy <= 1'b1; rsub <= 4'd0; rbits <= 4'd0; end
        end else begin
          rsub <= rsub + 4'd1;
          if (rsub == 4'd7) begin                        // middle of a bit
            if (rbits == 4'd0 && rsync[1]) rbusy <= 1'b0; // false start
            else if (rbits == 4'd9) begin
              rbusy <= 1'b0;
              rx_push <= rsync[1];                       // valid stop bit
              rx_byte <= rsh;
            end else if (rbits != 4'd0) rsh <= {rsync[1], rsh[7:1]};
            rbits <= rbits + 4'd1;
          end
        end
      end
      if (rx_push) begin
        if (rx_n != 5'd16 || rx_pop) begin rxf[rx_wp] <= rx_byte; rx_wp <= rx_wp + 1'b1; end
        else rx_ovf <= 1'b1;
      end
      if (rx_pop) rx_rp <= rx_rp + 1'b1;
      rx_n <= rx_n + 5'(rx_push && (rx_n != 5'd16 || rx_pop)) - 5'(rx_pop);
    end
  end

  // ---- read side ----
  logic thre, rda;
  assign thre = tx_n == 5'd0;
  assign rda  = rx_n != 5'd0;
  assign irq  = (ier[0] && rda) || (ier[1] && thre);
  logic [31:0] rdat;
  always_comb begin
    case (r)
      3'd0: rdat = {24'h0, dlab ? dll : rxf[rx_rp]};
      3'd1: rdat = {24'h0, dlab ? dlm : ier};
      3'd2: rdat = {24'h0, 2'b11, 2'b00, (ier[0] && rda) ? 4'h4 : (ier[1] && thre) ? 4'h2 : 4'h1};
      3'd3: rdat = {24'h0, lcr};
      3'd4: rdat = {24'h0, mcr};
      3'd5: rdat = {24'h0, 1'b0, thre && !tbusy, thre, 3'b000, rx_ovf, rda};
      3'd6: rdat = 32'h0;
      default: rdat = {24'h0, scr};
    endcase
  end
  always_ff @(posedge clk) if (busy) dat_r <= rdat;
endmodule
`default_nettype wire
