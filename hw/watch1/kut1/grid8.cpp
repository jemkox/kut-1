// KUT-1 P129 8-layer grid router (5 signal layers: F, In2, In4, In5, B).
// Coordinates in 0.05 mm cells relative to board centre (100, 100).
// Enforces >= 0.200 mm via-hole-to-other-net-copper clearance, >= 0.200 mm hole-to-hole,
// zero fine-pad via overhangs, r <= 18.84 mm outer clamp rim, and optional layer masking (RF on B.Cu).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <queue>
#include <vector>
using namespace std;

constexpr int N = 800, S = N * N, NL = 5, M = S * NL;
static int occ[4][M], via[S], distv[M], prevv[M], hole[S], barrel[S];

extern "C" void reset_grid() {
    memset(occ, 0, sizeof(occ));
    memset(via, 0, sizeof(via));
    memset(distv, 0, sizeof(distv));
    memset(prevv, 0, sizeof(prevv));
    memset(hole, 0, sizeof(hole));
    memset(barrel, 0, sizeof(barrel));
}

static inline void mark(int &old, int n) {
    if (!old) old = n;
    else if (old != n) old = -1;
}
static inline int indexof(int x, int y) { return x + 400 + (y + 400) * N; }

extern "C" void stamp(int net, int layer, double x, double y, double a, double b, double r, int kind) {
    // kind == 0: track or wide pad (>= 0.28 mm, same-net via allowed)
    // kind == 1: through-via (r = pad radius 2.5 or 3.0 cells, drill radius 1.5 cells = 0.075 mm)
    // kind == 2: fine SMT pad (< 0.28 mm) — forbid landing any new via overhanging this pad
    int pad_margin = (kind == 1) ? 9 : 8;
    int d = ceil(max(a, b) + r + pad_margin);

    // Track clearances (in 0.05 mm cells, where gap = dist_to_center - r):
    //   kind == 1 (via, r=2.5, drill_r=1.5): drill_edge_to_track_edge = gap + (r - 1.5) - hw
    //     For >= 0.200 mm (4.00 cells):
    //       w0 (0.09mm, hw=0.90): gap >= 3.95 + 0.15 = 4.10 -> dist >= 6.60 = 0.330mm -> edge >= 0.210mm (diag >= 0.201mm)
    //       w1 (0.20mm, hw=2.00): gap >= 5.20 -> dist >= 7.70 = 0.385mm -> edge >= 0.210mm
    //       w2 (0.30mm, hw=3.00): gap >= 6.20 -> dist >= 8.70 = 0.435mm -> edge >= 0.210mm
    //       w3 (0.35mm, hw=3.50): gap >= 6.70 -> dist >= 9.20 = 0.460mm -> edge >= 0.210mm
    //   kind != 1 (pad/track): >= 0.095 mm (1.90 cells) copper-to-copper
    double dr = (kind == 1) ? (2.5 - r) : 0.0;
    double t0 = (kind == 1) ? (4.10 + dr) : 2.85;
    double t1 = (kind == 1) ? (5.20 + dr) : 3.95;
    double t2 = (kind == 1) ? (6.20 + dr) : 4.95;
    double t3 = (kind == 1) ? (6.70 + dr) : 5.45;
    // Via-to-via hole-to-other-via-pad >= 0.205 mm: dist >= 1.5 + 2.5 + 4.10 = 8.10 -> gap >= 5.60 + dr
    // New via drill (r=1.5) to other-net copper >= 0.205 mm: dist - r >= 5.65 -> gap >= 5.65
    double vlim = (kind == 1) ? (5.60 + dr) : 5.65;

    for (int j = max(-399, int(y) - d); j <= min(399, int(y) + d); j++) {
        for (int i = max(-399, int(x) - d); i <= min(399, int(x) + d); i++) {
            double u = max(0., abs(x - i) - a), v = max(0., abs(y - j) - b);
            double gap = sqrt(u * u + v * v) - r;
            int p = indexof(i, j);
            if (kind == 1 && i == (int)round(x) && j == (int)round(y)) barrel[p] = net;
            if (kind == 1 && gap < (5.60 + dr)) hole[p] = 1;
            if (kind == 2 && gap < 2.55) hole[p] = 1;
            if (gap < vlim) mark(via[p], net);
            for (int l = 0; l < NL; l++) {
                if (layer < 0 || layer == l) {
                    if (gap < t0) mark(occ[0][p + l * S], net);
                    if (gap < t1) mark(occ[1][p + l * S], net);
                    if (gap < t2) mark(occ[2][p + l * S], net);
                    if (gap < t3) mark(occ[3][p + l * S], net);
                }
            }
        }
    }
}

static inline bool ok(int o, int n) { return !o || o == n; }

struct Node {
    int f, g, p;
    bool operator<(const Node &b) const { return f != b.f ? f > b.f : g < b.g; }
};

extern "C" int route(int net, int width, int start, int end, int *out, int limit, int layer_mask, int f_pen) {
    priority_queue<Node> q;
    vector<int> seen;
    seen.reserve(4096);
    int gx = end % N, gy = (end % S) / N;
    auto push = [&](int p, int from, int g) {
        if (distv[p] && distv[p] <= g) return;
        int x = p % N, y = (p % S) / N, l = p / S;
        if (!(layer_mask & (1 << l))) return;
        bool at_end = (p == start || p == end);
        if (!at_end && !ok(occ[width][p], net)) return;
        int r2 = (x - 400) * (x - 400) + (y - 400) * (y - 400);
        // Outer layers (F=0, B=4): keep inside r <= 18.60 mm (372 cells) for clamp rim (18.84 mm)
        // Inner layers (In2=1, In4=2, In5=3): keep inside r <= 19.00 mm (380 cells)
        int rmax2 = (l == 0 || l == NL - 1) ? (372 * 372) : (380 * 380);
        if (!at_end && r2 > rmax2) return;
        if (!distv[p]) seen.push_back(p);
        distv[p] = g;
        prevv[p] = from;
        int a = abs(gx - x), b = abs(gy - y);
        q.push({g + 16 * max(a, b) + 6 * min(a, b), g, p});
    };
    push(start, -1, 1);
    if (barrel[start % S] == net) {
        for (int l = 0; l < NL; l++) if (l != start / S) push(start % S + l * S, start, 2);
    }
    int len = 0;
    while (!q.empty() && limit-- > 0) {
        auto [f, g, p] = q.top();
        q.pop();
        if (g != distv[p]) continue;
        if (p == end || (barrel[end % S] == net && (p % S) == (end % S))) {
            for (; p >= 0; p = prevv[p]) out[len++] = p;
            break;
        }
        int cur_l = p / S;
        for (int step : {1, -1, N, -N, N + 1, N - 1, -N + 1, -N - 1}) {
            int cost = (abs(step) == 1 || abs(step) == N) ? 10 : 14;
            if (cur_l == 0 && f_pen > 0) cost += f_pen;
            if (prevv[p] >= 0 && p - prevv[p] != step) cost += 22;
            push(p + step, p, g + cost);
        }
        int s = p % S;
        int vx = s % N - 400, vy = s / N - 400;
        // Vias pierce F.Cu and B.Cu: keep via centers inside r <= 18.50 mm (370 cells)
        if (vx * vx + vy * vy <= 370 * 370) {
            if (barrel[s] == net || (ok(via[s], net) && !hole[s])) {
                int vcost = (barrel[s] == net) ? 1 : (f_pen > 0 ? 120 : 520);
                for (int l = 0; l < NL; l++) {
                    if (l != cur_l) push(s + l * S, p, g + vcost);
                }
            }
        }
    }
    for (int i : seen) distv[i] = 0;
    return len;
}

extern "C" int freevia(int n, int x, int y) {
    if (x * x + y * y > 370 * 370) return 0;
    int p = indexof(x, y);
    return !hole[p] && ok(via[p], n);
}
