// spinand_model.sv — behavioural XTX XT26G08D SPI NAND (datasheet rev 1.1)
// for testing rtl/soc/nand_ctrl.sv: 4096 + 256-byte pages, 64 pages a block.
//  * SPI mode 0: inputs sampled at SCK rising edges, outputs change at
//    falling edges; 1-line commands, 4-line 6Bh (read x4) and 32h (load x4)
//  * 06h / 04h, 0Fh / 1Fh (features A0h lock, B0h QE / ECC_EN, C0h status),
//    13h page read, 03h / 0Bh / 6Bh read from cache (column, dummy byte),
//    02h / 32h program load (the cache starts as all FFh), 10h program
//    execute, D8h block erase, FFh reset, 9Fh read ID (0Bh 37h)
//  * OIP for T_RD / T_PROG / T_ERS / T_RST clk cycles; WEL needed and
//    cleared by 10h / D8h; blocks start locked (A0h = 38h): program or erase
//    there fails (P_FAIL / E_FAIL); programming only clears bits
//  * +bad=N: block N carries the factory bad-block mark (byte 4096 of page
//    0 is 00h); +ecc_row=R +ecc=S: reading page R reports ECCS = S
//  * +nand_img=FILE +nand_at=OFFSET: the file's bytes in the pages' main
//    areas from byte OFFSET on (a multiple of 4096: page OFFSET / 4096), as
//    tools/w1_image.py lays a partition out
// Counts protocol errors: unknown command, a command other than 0Fh / FFh
// while busy, 6Bh / 32h with QE clear, 10h / D8h without WEL, CS# rising in
// the middle of a byte, the host and the NAND driving an IO line together.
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
  localparam int PAGE = 4352;
  logic [7:0] mem [int];                 // byte address: row * 8192 + column; absent = FFh
  logic [7:0] cache [PAGE];
  logic [7:0] f_lock = 8'h38, f_feat = 8'h10, f_stat = 8'h00;
  int         busy = 0;                  // cycles of OIP left
  int         bad_blk = -1, ecc_row = -1;
  logic [3:0] ecc_s = 4'd0;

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
      if ($value$plusargs("ecc=%d", e) != 0) ecc_s = 4'(e);
    end
    if (bad_blk >= 0) mem[bad_blk * 64 * 8192 + 4096] = 8'h00;
    begin
      string f;
      int fd, at = 0, i = 0, c;
      if ($value$plusargs("nand_img=%s", f)) begin
        void'($value$plusargs("nand_at=%d", at));
        fd = $fopen(f, "rb");
        if (fd == 0) begin $display("spinand: cannot open %s", f); $finish; end
        for (c = $fgetc(fd); c >= 0; c = $fgetc(fd)) begin
          if (c != 255) mem[(at / 4096 + i / 4096) * 8192 + i % 4096] = 8'(c);
          i++;
        end
        $fclose(fd);
        $display("spinand: %0d bytes of %s at page %0d", i, f, at / 4096);
      end
    end
  end

  function automatic logic [7:0] rd(input int row, input int col);
    int a = row * 8192 + col;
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
      8'h03, 8'h0B: begin nab = 2; ndum = 1; d_out = 1; end
      8'h6B: begin nab = 2; ndum = 1; d_out = 1; quad = 1; if (!f_feat[0]) errors++; end
      8'h02: begin nab = 2; d_in = 1; for (int c = 0; c < PAGE; c++) cache[c] = 8'hFF; end
      8'h32: begin nab = 2; d_in = 1; quad = 1; if (!f_feat[0]) errors++;
                   for (int c = 0; c < PAGE; c++) cache[c] = 8'hFF; end
      8'h9F: begin nab = 1; d_out = 1; end
      default: errors++;
    endcase
    if (busy > 0 && cmd != 8'h0F && cmd != 8'hFF) errors++;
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
      8'h9F: out_at = (k % 2 == 0) ? 8'h0B : 8'h37;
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
            col = int'({ab[0][4:0], ab[1]});
        end else if (nr < hdr) ;           // dummy
        else if (d_in) begin               // data in
          if (cmd == 8'h1F) begin
            case (ab[0])
              8'hA0: f_lock = sb;
              8'hB0: f_feat = {f_feat[7], sb[6:0]};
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
               f_stat[7:4] = (row == ecc_row) ? ecc_s : 4'd0;
               f_stat[0] = 1'b1; busy = T_RD; n_read++;
             end
      8'h10: if (nb == 3) begin
               if (!f_stat[1]) errors++;
               f_stat[3] = f_lock[5:3] != 3'b000;            // locked: program fails
               if (!f_stat[3]) for (int c = 0; c < PAGE; c++)
                 if (cache[c] != 8'hFF) mem[row * 8192 + c] = rd(row, c) & cache[c];
               f_stat[1] = 1'b0; f_stat[0] = 1'b1; busy = T_PROG; n_prog++;
             end
      8'hD8: if (nb == 3) begin
               if (!f_stat[1]) errors++;
               f_stat[2] = f_lock[5:3] != 3'b000;
               if (!f_stat[2]) for (int p = 0; p < 64; p++) for (int c = 0; c < PAGE; c++) begin
                 int a = ((row & ~63) + p) * 8192 + c;
                 if (mem.exists(a) != 0) mem.delete(a);
               end
               f_stat[1] = 1'b0; f_stat[0] = 1'b1; busy = T_ERS; n_erase++;
             end
      default: ;
    endcase
  end
endmodule
`default_nettype wire
