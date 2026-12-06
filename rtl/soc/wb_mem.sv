// wb_mem.sv — block-RAM Wishbone slave for the boot ROM, the TCMs and the
// simulation RAM. Registered ACK after LAT-1 wait states; a linear burst
// (CTI 010) then acks every cycle from its own address counter and stops
// after the beat the master marks with CTI 111 (the masters in this SoC raise
// CTI 111 once the second-to-last beat is acknowledged). One read and one
// byte-masked write port, so it maps to block RAM. READONLY answers writes
// with ERR (contract §4: BOOT_ROM).
`default_nettype none
module wb_mem #(
  parameter int    WORDS    = 4096,
  parameter bit    READONLY = 1'b0,
  parameter int    LAT      = 1,
  parameter        INIT_HEX = ""
) (
  input  logic        clk,
  input  logic        rst,
  input  logic        stb,                  // CYC & STB, decoded
  input  logic        we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,                  // byte address; the bus decoded the region
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  input  logic [3:0]  sel,
  input  logic [2:0]  cti,
  output logic        ack,
  output logic        err,
  output logic [31:0] dat_r
);
  localparam int AW = $clog2(WORDS);
  (* ram_style = "block" *) logic [31:0] mem [0:WORDS-1];
  initial if (INIT_HEX != "") $readmemh(INIT_HEX, mem);

  logic          burst, re, wr, first;
  logic [7:0]    wcnt;
  logic [AW-1:0] badr, wa, ra;
  assign wa    = adr[AW+1:2];
  assign first = stb && !rst && !burst && !ack && !err && wcnt == 8'(LAT - 1);
  assign wr    = first && we && !READONLY;
  assign re    = (first && !we) || (stb && !rst && burst && !(ack && cti == 3'b111));
  assign ra    = burst ? badr : wa;

  always_ff @(posedge clk) begin
    if (re) dat_r <= mem[ra];
    if (wr) begin
      if (sel[0]) mem[wa][7:0]   <= dat_w[7:0];
      if (sel[1]) mem[wa][15:8]  <= dat_w[15:8];
      if (sel[2]) mem[wa][23:16] <= dat_w[23:16];
      if (sel[3]) mem[wa][31:24] <= dat_w[31:24];
    end
  end

  always_ff @(posedge clk) begin
    ack <= re || wr;
    err <= first && we && READONLY;
    if (rst || !stb) begin
      burst <= 1'b0; wcnt <= 8'd0;
    end else if (burst) begin
      if (re) badr <= badr + 1'b1;
      else burst <= 1'b0;
    end else if (!ack && !err) begin
      if (first) begin
        wcnt <= 8'd0;
        if (!we && cti == 3'b010) begin burst <= 1'b1; badr <= wa + 1'b1; end
      end else wcnt <= wcnt + 8'd1;
    end
  end
endmodule
`default_nettype wire
