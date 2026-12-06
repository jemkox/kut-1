// agb2d_cache.sv — AGB2D's read cache in front of VRAM in the PSRAM
// (docs/watch1/AGB2D.md): 8 KB, direct-mapped, 32-byte lines (one 4 bpp
// tile), filled by 8-word Wishbone bursts. A miss answers as soon as its
// word comes in; the rest of the line follows.
//
// One request at a time: rq (one cycle, while idle) with a VRAM word
// address; rv (one cycle, combinational) with the word. A hit answers on
// the cycle after the request; the next request waits for idle.
//
// Coherence: the CPU writes VRAM straight to the PSRAM. Every write the
// PSRAM takes is shown on the snoop port, and the line with that index is
// invalidated, whatever its tag. A snoop of the line being filled spoils
// the fill: the word goes back to the requester but the line stays
// invalid.
`default_nettype none
module agb2d_cache #(
  parameter logic [31:0] BASE = 32'h8000_0000   // VRAM's byte address in the PSRAM
) (
  input  logic        clk, rst,
  input  logic        rq,
  input  logic [14:0] wa,                       // VRAM word address
  output logic        rv,
  output logic [31:0] rd,
  output logic        idle,
  input  logic        sn_v,                     // a write the PSRAM took
  input  logic [14:0] sn_wa,                    // ... its VRAM word address
  output logic        m_cyc, m_stb,
  output logic [31:0] m_adr,
  output logic [2:0]  m_cti,
  input  logic        m_ack,
  input  logic [31:0] m_dat,
  output logic        ready                     // the tags are cleared
);
  // address: tag [14:11], index [10:3], word [2:0]
  logic [31:0] data [2048];
  (* ram_style = "block" *) logic [4:0] tags [256];   // {valid, tag}; block RAM: the chip's distributed RAM sites run out
  logic [31:0] d_q;
  logic [4:0]  t_q;
  logic [10:0] d_ra, d_wa;
  logic        d_we;
  logic [7:0]  t_ra, t_wa;
  logic [4:0]  t_wd;
  logic        t_we;
  always_ff @(posedge clk) begin
    if (d_we) data[d_wa] <= m_dat;
    d_q <= data[d_ra];
  end
  always_ff @(posedge clk) begin
    if (t_we) tags[t_wa] <= t_wd;
    t_q <= tags[t_ra];
  end

  typedef enum logic [2:0] {S_CLR, S_IDLE, S_LOOK, S_FILL, S_TAG} st_t;
  st_t         st;
  logic [14:0] a;                               // the request
  logic [2:0]  beat;
  logic        spoil;
  logic [7:0]  clr;

  // reads: the request's line, as it comes
  assign d_ra = wa[10:0];
  assign t_ra = wa[10:3];
  assign d_wa = {a[10:3], beat};
  assign d_we = st == S_FILL && m_ack;

  // tag writes: the snoop first, then a fill's tag, then the clear sweep
  always_comb begin
    t_we = 1'b0; t_wa = clr; t_wd = 5'd0;
    if (sn_v) begin
      t_we = 1'b1; t_wa = sn_wa[10:3];
    end else if (st == S_TAG) begin
      t_we = !spoil; t_wa = a[10:3]; t_wd = {1'b1, a[14:11]};
    end else if (st == S_CLR) begin
      t_we = 1'b1;
    end
  end
  assign ready = st != S_CLR;
  assign idle  = st == S_IDLE;
  logic        hit;
  assign hit = st == S_LOOK && t_q == {1'b1, a[14:11]};
  assign rv  = hit || (st == S_FILL && m_ack && beat == a[2:0]);
  assign rd  = st == S_LOOK ? d_q : m_dat;

  always_ff @(posedge clk) begin
    if (rst) begin
      st <= S_CLR; clr <= 7'd0;
      m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000;
    end else case (st)
      S_CLR: begin
        clr <= clr + 8'd1;
        if (clr == 8'd255) st <= S_IDLE;
      end
      S_IDLE: if (rq) begin a <= wa; st <= S_LOOK; end
      S_LOOK:
        if (hit) st <= S_IDLE;
        else begin
          st <= S_FILL; beat <= 3'd0; spoil <= 1'b0;
          m_cyc <= 1'b1; m_stb <= 1'b1; m_cti <= 3'b010;
          m_adr <= BASE + {15'd0, a[14:3], 5'd0};
        end
      S_FILL: begin
        if (sn_v && sn_wa[10:3] == a[10:3]) spoil <= 1'b1;
        if (m_ack) begin
          beat <= beat + 3'd1;
          m_adr <= m_adr + 32'd4;
          if (beat == 3'd6) m_cti <= 3'b111;
          if (beat == 3'd7) begin
            m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000;
            st <= S_TAG;
          end
        end
      end
      // the tag waits while snoops come; a spoiled fill answers anyway
      S_TAG: if (sn_v) begin
        if (sn_wa[10:3] == a[10:3]) spoil <= 1'b1;
      end else st <= S_IDLE;
      default: st <= S_IDLE;
    endcase
  end
endmodule
`default_nettype wire
