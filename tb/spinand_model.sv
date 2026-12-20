// spinand_model.sv — behavioural Winbond W25N04KV SPI NAND (datasheet rev
// D) for testing rtl/soc/nand_ctrl.sv: 2048 + 128-byte pages, 64 pages a
// block, buffer read mode (BUF = 1, ECC-E = 1, the power-up defaults).
//  * SPI mode 0: inputs sampled at SCK rising edges, outputs change at
//    falling edges; 1-line commands, 4-line 6Bh (read x4) and 32h (load x4)
//  * 06h / 04h, 0Fh / 1Fh (status registers A0h protection, B0h
//    configuration, C0h status: ECC-1:0 in bits 5:4), 13h page data read,
//    03h / 0Bh / 6Bh read from the buffer (column, dummy byte), 02h / 32h
//    program data load (the buffer starts as all FFh), 10h program execute,
//    D8h block erase, FFh reset, 9Fh JEDEC ID (dummy, EFh AAh 23h)
//  * BUSY for T_RD / T_PROG / T_ERS / T_RST clk cycles; WEL needed and
//    cleared by 10h / D8h; the array starts protected (A0h = 7Ch, BP3:0 and
//    TB set): program or erase fails (P-FAIL / E-FAIL) while any BP bit is
//    set; programming only clears bits
//  * +bad=N: logical block N is bad: chip block 2N + 1, the pair's second,
//    carries the factory mark (spare byte 0 of page 0, column 2048, is 00h);
//    +ecc_row=R +ecc=S: reading chip page R reports ECC-1:0 = S
//  * +nand_img=FILE +nand_at=OFFSET: the file's bytes in the logical pages'
//    data from logical byte OFFSET on (a multiple of 4096), as
//    tools/w1_image.py lays a partition out; logical block L is chip blocks
//    2L and 2L + 1 (rtl/soc/nand_ctrl.sv)
// Counts protocol errors: unknown command, a command other than 0Fh / FFh /
// 9Fh while busy, 6Bh / 32h with WP-E set, reads with BUF clear (sequential
// mode, not used), 10h / D8h without WEL, CS# rising in the middle of a
// byte, the host and the NAND driving an IO line together.
`default_nettype none
/* verilator lint_off BLKSEQ */
module spinand_model #(
  parameter int T_RD   = 300,            // clk cycles (scaled down from 230 us etc.)
  parameter int T_PROG = 900,
  parameter int T_ERS  = 3000,
  parameter int T_RST  = 200
) (
  input  logic       clk,
  input  logic       sck, cs_n,
  input  logic [3:0] io_i,               // the lines as the host drives them
  input  logic [3:0] host_oe,
  output logic [3:0] io_o,
  output logic [3:0] io_oe,
  output int         errors,
  output int         n_read, n_prog, n_erase
);
  localparam int PAGE = 2176;
  logic [7:0] mem [int];                 // byte address: row * 4096 + column; absent = FFh
  logic [7:0] cache [PAGE];
  logic [7:0] f_lock = 8'h7C, f_feat = 8'h18, f_stat = 8'h00;
  int         busy = 0;                  // cycles of OIP left
  int         bad_blk = -1, ecc_row = -1;
  logic [1:0] ecc_s = 2'd0;

  initial begin
    errors = 0; n_read = 0; n_prog = 0; n_erase = 0;
    io_o = 4'b0; io_oe = 4'b0;
    for (int i = 0; i < PAGE; i++) cache[i] = 8'hFF;
    void'($value$plusargs("bad=%d", bad_blk));
    void'($value$plusargs("ecc_row=%d", ecc_row));
    begin
      /* verilator lint_off UNUSEDSIGNAL */
      int e;
      /* verilator lint_on UNUSEDSIGNAL */
      if ($value$plusargs("ecc=%d", e) != 0) ecc_s = 2'(e);
    end
    if (bad_blk >= 0) mem[(2 * bad_blk + 1) * 64 * 4096 + 2048] = 8'h00;
    begin
      string f;
      int fd, at = 0, i = 0, c;
      if ($value$plusargs("nand_img=%s", f)) begin
        void'($value$plusargs("nand_at=%d", at));
        fd = $fopen(f, "rb");
        if (fd == 0) begin $display("spinand: cannot open %s", f); $finish; end
        for (c = $fgetc(fd); c >= 0; c = $fgetc(fd)) begin
          int lp = at / 4096 + i / 4096, h = (i % 4096) / 2048;
          if (c != 255) mem[((lp / 64 * 2 + h) * 64 + lp % 64) * 4096 + i % 2048] = 8'(c);
          i++;
        end
        $fclose(fd);
        $display("spinand: %0d bytes of %s at page %0d", i, f, at / 4096);
      end
    end
  end

  function automatic logic [7:0] rd(input int row, input int col);
    int a = row * 4096 + col;
    rd = (mem.exists(a) != 0) ? mem[a] : 8'hFF;
  endfunction

  always @(posedge clk) begin
    if (busy > 0) begin
      busy = busy - 1;
      if (busy == 0) f_stat[0] = 1'b0;
    end
  end

  // ---- one CS# low period ----
  logic [7:0]  cmd;
  int          nr;                       // rising edges so far
  int          nab, ndum, hdr;           // address bytes, dummy bytes, header bits
  bit          d_in, d_out, quad;        // data phase
  logic [7:0]  sb;                       // byte being shifted in
  int          sbits;
  logic [7:0]  ab [4];                   // header bytes after the command
  int          nb;                       // header / data bytes collected
  int          col;                      // cache column
  logic [7:0]  ob;                       // byte going out

  always @(negedge cs_n) begin
    nr = 0; nb = 0; sbits = 0; cmd = 8'h00; d_in = 0; d_out = 0; quad = 0;
    nab = 0; ndum = 0; hdr = 8; col = 0;
  end

  // setup once the command byte is in
  task automatic decode();
    case (cmd)
      8'h06, 8'h04, 8'hFF: ;
      8'h0F: begin nab = 1; d_out = 1; end
      8'h1F: begin nab = 1; d_in = 1; end
      8'h13, 8'h10, 8'hD8: nab = 3;
      8'h03, 8'h0B: begin nab = 2; ndum = 1; d_out = 1; if (!f_feat[3]) errors++; end
      8'h6B: begin nab = 2; ndum = 1; d_out = 1; quad = 1;
                   if (f_lock[1] || !f_feat[3]) errors++; end
      8'h02: begin nab = 2; d_in = 1; for (int c = 0; c < PAGE; c++) cache[c] = 8'hFF; end
      8'h32: begin nab = 2; d_in = 1; quad = 1; if (f_lock[1]) errors++;
                   for (int c = 0; c < PAGE; c++) cache[c] = 8'hFF; end
      8'h9F: begin nab = 1; d_out = 1; end
      default: errors++;
    endcase
    if (busy > 0 && cmd != 8'h0F && cmd != 8'hFF && cmd != 8'h9F) errors++;
    hdr = 8 * (1 + nab + ndum);
  endtask

  // the byte the NAND sends at data byte k
  function automatic logic [7:0] out_at(input int k);
    case (cmd)
      8'h0F: case (ab[0])
               8'hA0: out_at = f_lock;
               8'hB0: out_at = f_feat;
               8'hC0: out_at = f_stat;
               default: out_at = 8'h00;
             endcase
      8'h9F: out_at = (k % 3 == 0) ? 8'hEF : (k % 3 == 1) ? 8'hAA : 8'h23;
      default: out_at = cache[(col + k) % PAGE];
    endcase
  endfunction

  always @(posedge sck) if (!cs_n) begin
    if (nr < hdr || !d_out) begin
      // command, address, dummy (1 line) or data in (1 or 4 lines)
      if (nr >= hdr && quad) begin sb = {sb[3:0], io_i}; sbits += 4; end
      else begin sb = {sb[6:0], io_i[0]}; sbits += 1; end
      if (sbits == 8) begin
        sbits = 0;
        if (nr < 8) begin cmd = sb; decode(); end
        else if (nr < 8 + 8 * nab) begin ab[nb] = sb; nb++;
          if (nb == 2 && (cmd == 8'h02 || cmd == 8'h32 || cmd == 8'h03 || cmd == 8'h0B || cmd == 8'h6B))
            col = int'({ab[0][3:0], ab[1]});           // CA[11:0]
        end else if (nr < hdr) ;           // dummy
        else if (d_in) begin               // data in
          if (cmd == 8'h1F) begin
            case (ab[0])
              8'hA0: f_lock = sb;
              8'hB0: f_feat = {f_feat[7:5], sb[4:0]};    // OTP-L, OTP-E, SR1-L fixed here
              default: ;
            endcase
          end else if (col < PAGE) begin cache[col] = sb; col++; end
        end
      end
    end
    // contention: both sides driving a line
    if ((io_oe & host_oe) != 4'b0) errors++;
    nr++;
  end

  // outputs: data unit (nr - hdr) after the falling edge that follows bit hdr
  always @(negedge sck) if (!cs_n && d_out && nr >= hdr) begin
    int u = nr - hdr;
    if (quad) begin
      ob = out_at(u / 2);
      io_oe = 4'b1111; io_o = (u % 2 == 0) ? ob[7:4] : ob[3:0];
    end else begin
      ob = out_at(u / 8);
      io_oe = 4'b0010; io_o = {2'b00, ob[7 - u % 8], 1'b0};
    end
  end

  always @(posedge cs_n) begin
    int row;
    io_oe = 4'b0;
    if (sbits != 0) errors++;            // CS# rose in the middle of a byte
    row = int'({ab[0][1:0], ab[1], ab[2]});
    case (cmd)
      8'h06: f_stat[1] = 1'b1;
      8'h04: f_stat[1] = 1'b0;
      8'hFF: begin f_stat = 8'h01; busy = T_RST; end
      8'h13: if (nb == 3) begin
               for (int c = 0; c < PAGE; c++) cache[c] = rd(row, c);
               f_stat[5:4] = (row == ecc_row) ? ecc_s : 2'd0;
               f_stat[0] = 1'b1; busy = T_RD; n_read++;
             end
      8'h10: if (nb == 3) begin
               if (!f_stat[1]) errors++;
               f_stat[3] = f_lock[6:3] != 4'b0000;           // protected: program fails
               if (!f_stat[3]) for (int c = 0; c < PAGE; c++)
                 if (cache[c] != 8'hFF) mem[row * 4096 + c] = rd(row, c) & cache[c];
               f_stat[1] = 1'b0; f_stat[0] = 1'b1; busy = T_PROG; n_prog++;
             end
      8'hD8: if (nb == 3) begin
               if (!f_stat[1]) errors++;
               f_stat[2] = f_lock[6:3] != 4'b0000;
               if (!f_stat[2]) for (int p = 0; p < 64; p++) for (int c = 0; c < PAGE; c++) begin
                 int a = ((row & ~63) + p) * 4096 + c;
                 if (mem.exists(a) != 0) mem.delete(a);
               end
               f_stat[1] = 1'b0; f_stat[0] = 1'b1; busy = T_ERS; n_erase++;
             end
      default: ;
    endcase
  end
endmodule
`default_nettype wire
