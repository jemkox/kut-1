// co5300_model.sv — behavioural CO5300-class AMOLED on QSPI, for the SoC
// testbench (contract §5.6 / §5.7): 466 × 466 RGB565 frame memory.
//  * a transaction is CS low .. CS high; the first 4 bytes go on line 0:
//    opcode, then a 24-bit address whose middle byte is the command
//  * command opcode (0x02): parameters follow on line 0; CASET (0x2A) and
//    RASET (0x2B) set the window
//  * pixel opcode (0x32) with RAMWR (0x2C): RGB565 pixels on lines 3..0,
//    high nibble first, written across the window row by row
//  * TE: high for TE_WIDTH cycles every TE_PERIOD cycles
// Counts frames (pixel transactions that filled the window exactly) and
// protocol errors; dump() writes the frame memory as hex, one pixel a line.
// +panel_real: behave like the TOH143XRT-01CG2 module (Tailor Pixels' QSPI
// init code): its 466 columns are driver columns 6..471, TE runs only after
// TEON (35h), pixels need C4h = 80h (QSPI) and COLMOD 3Ah = 55h (RGB565)
// first, and windows need even starts and sizes; anything else counts as an
// error.
`default_nettype none
/* verilator lint_off BLKSEQ */
module co5300_model #(
  parameter int TE_PERIOD = 1_250_000,         // 60 Hz at 75 MHz
  parameter int TE_WIDTH  = 64
) (
  input  logic       clk,
  input  logic       sclk, cs_n,
  input  logic [3:0] d,
  output logic       te,
  output int         frames,
  output int         errors,
  output int         cmds
);
  localparam int W = 466;
  logic [15:0] gram [W * W];
  initial for (int i = 0; i < W * W; i++) gram[i] = 16'h0000;

  bit        real_p = 1'b0;                // +panel_real
  int        col0 = 0;                      // driver column of the first pixel
  bit        te_on = 1'b0, qspi_ok = 1'b0, colmod_ok = 1'b0;
  initial if ($test$plusargs("panel_real")) begin real_p = 1'b1; col0 = 6; end

  int        tec = 0;
  always @(posedge clk) begin
    tec = (tec == TE_PERIOD - 1) ? 0 : tec + 1;
    te <= tec < TE_WIDTH && (!real_p || te_on);
  end

  // decode, sampled on SCLK rising edges (SCLK is at most clk / 2)
  logic        sclk_q = 1'b0, cs_q = 1'b1;
  int          nb;                            // bits of the header / parameters seen
  logic [31:0] hdr;
  logic [7:0]  pb;
  logic [7:0]  par [8];
  int          np;
  logic        quad;
  logic [15:0] pxs;
  int          nn;                            // nibbles of the current pixel
  int          xs = 0, xe = W - 1, ys = 0, ye = W - 1, cx, cy, npx;
  initial begin frames = 0; errors = 0; cmds = 0; end
  always @(posedge clk) begin
    sclk_q <= sclk; cs_q <= cs_n;
    if (cs_q && !cs_n) begin                   // transaction starts
      nb = 0; hdr = 0; np = 0; quad = 1'b0; nn = 0; npx = 0;
    end
    if (!cs_n && sclk && !sclk_q) begin
      if (nb < 32) begin
        hdr = {hdr[30:0], d[0]}; nb = nb + 1;
        if (nb == 32 && hdr[31:24] == 8'h32) begin
          if (hdr[15:8] != 8'h2C) errors = errors + 1;
          if (real_p && !(qspi_ok && colmod_ok)) errors = errors + 1;
          quad = 1'b1; cx = xs; cy = ys;
        end
      end else if (quad) begin
        pxs = {pxs[11:0], d}; nn = nn + 1;
        if (nn == 4) begin
          nn = 0;
          if (cy <= ye && cx >= col0 && cx < col0 + W && cy < W) gram[cy * W + cx - col0] = pxs;
          else errors = errors + 1;
          npx = npx + 1;
          if (cx == xe) begin cx = xs; cy = cy + 1; end else cx = cx + 1;
        end
      end else begin                           // command parameters, line 0
        pb = {pb[6:0], d[0]}; nb = nb + 1;
        if ((nb - 32) % 8 == 0) begin if (np < 8) par[np] = pb; np = np + 1; end
      end
    end
    if (!cs_q && cs_n) begin                   // transaction ends
      if (nb >= 32 && hdr[31:24] == 8'h02) begin
        cmds = cmds + 1;
        if (hdr[15:8] == 8'h2A && np == 4) begin xs = int'({par[0], par[1]}); xe = int'({par[2], par[3]}); end
        if (hdr[15:8] == 8'h2B && np == 4) begin ys = int'({par[0], par[1]}); ye = int'({par[2], par[3]}); end
        if ((hdr[15:8] == 8'h2A || hdr[15:8] == 8'h2B) && (np != 4 || (nb - 32) % 8 != 0))
          errors = errors + 1;
        // CO5300: start and size even (datasheet CASET / RASET restriction)
        if (real_p && (hdr[15:8] == 8'h2A || hdr[15:8] == 8'h2B) && np == 4 &&
            (par[1][0] || !par[3][0]))
          errors = errors + 1;
        if (hdr[15:8] == 8'h35) te_on = 1'b1;
        if (hdr[15:8] == 8'h34) te_on = 1'b0;
        if (hdr[15:8] == 8'hC4 && np >= 1) qspi_ok = par[0] == 8'h80;
        if (hdr[15:8] == 8'h3A && np >= 1) colmod_ok = par[0] == 8'h55;
      end else if (quad) begin
        if (npx == (xe - xs + 1) * (ye - ys + 1) && nn == 0) frames = frames + 1;
        else errors = errors + 1;
      end else if (nb != 0) errors = errors + 1;
    end
  end

  task automatic dump(input string file);
    int f;
    f = $fopen(file, "w");
    for (int i = 0; i < W * W; i++) $fwrite(f, "%04x\n", gram[i]);
    $fclose(f);
  endtask
endmodule
/* verilator lint_on BLKSEQ */
`default_nettype wire
