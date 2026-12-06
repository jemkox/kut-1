// w1_dist.sv — v2 core: DIST_APPROX (Xw1game, contract §18), in M1.
// a, b are packed points (lane 0 = x, lane 1 = y, signed 16-bit). With
// dx = a.x - b.x, dy = a.y - b.y (exact, 17 bits), M = max(|dx|,|dy|) and
// m = min(|dx|,|dy|): res = M + (m >> 2) + (m >> 3).
// Kept short: each |d| takes both subtractions at once and the sign picks
// one; both candidate sums are formed beside the max/min compare, which
// only selects the result.
`default_nettype none
module w1_dist (
  input  logic [31:0] a,
  input  logic [31:0] b,
  output logic [31:0] res
);
  function automatic logic [16:0] absdiff(input logic [15:0] p, input logic [15:0] q);
    logic [16:0] d, e;
    d = {p[15], p} - {q[15], q};
    e = {q[15], q} - {p[15], p};
    absdiff = d[16] ? e : d;
  endfunction
  logic [16:0] ax, ay;
  logic [17:0] sx, sy;                    // ax (or ay) as the max
  assign ax = absdiff(a[15:0], b[15:0]);
  assign ay = absdiff(a[31:16], b[31:16]);
  assign sx = {1'b0, ax} + {3'b0, ay[16:2]} + {4'b0, ay[16:3]};
  assign sy = {1'b0, ay} + {3'b0, ax[16:2]} + {4'b0, ax[16:3]};
  assign res = {14'h0, (ax >= ay) ? sx : sy};
endmodule
`default_nettype wire
