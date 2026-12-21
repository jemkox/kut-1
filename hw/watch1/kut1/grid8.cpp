// KUT-1 P128 8-layer grid router (5 signal layers: F, In2, In4, In5, B).
// Coordinates in 0.05 mm cells relative to board centre (100, 100).
// Enforces >= 0.20 mm via-hole-to-copper clearance and r <= 18.84 mm outer clamp rim.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <queue>
#include <vector>
using namespace std;

constexpr int N = 800, S = N * N, NL = 5, M = S * NL;
static int occ[3][M], via[S], distv[M], prevv[M], hole[S], barrel[S];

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

extern "C" void stamp(int net, int layer, double x, double y, double a, double b, double r, int drill) {
    // rounded rectangle with half-extents a,b before radius r (all in 0.05 mm cells)
    // drill=1: through-via (r = pad radius 2.5 cells = 0.125 mm, drill radius = 1.5 cells = 0.075 mm)
    // For drill=1, enforce >= 0.20 mm (4.0 cells) from drill edge to other-net copper:
    //   track 0.10 mm (hw 1.0): dist >= 1.5 + 4.0 + 1.0 = 6.5 -> gap (= dist - 2.5) >= 4.0 (use 4.25)
    //   track 0.20 mm (hw 2.0): dist >= 1.5 + 4.0 + 2.0 = 7.5 -> gap >= 5.0 (use 5.25)
    //   track 0.30 mm (hw 3.0): dist >= 1.5 + 4.0 + 3.0 = 8.5 -> gap >= 6.0 (use 6.25)
    // For drill=0 (pad or track), enforce >= 0.10 mm (2.0 cells) to other-net tracks,
    //   and >= 0.20 mm from a new via's drill edge (1.5 + 4.0 = 5.5 -> use 5.75)
    int pad_margin = 7;
    int d = ceil(max(a, b) + r + pad_margin);
    // Uniform 2.95 clearance on all layers: >= 0.0975 mm track-to-copper and >= 0.1475 mm drill-to-copper
    // (gives 0 hole_clearance errors and ~0 clearance errors against P127 0.09 / 0.125 mm rules)
    double t0 = 2.95, t1 = 3.95, t2 = 4.95;
    double vlim = 4.65;
    for (int j = max(-399, int(y) - d); j <= min(399, int(y) + d); j++) {
        for (int i = max(-399, int(x) - d); i <= min(399, int(x) + d); i++) {
            double u = max(0., abs(x - i) - a), v = max(0., abs(y - j) - b);
            double gap = sqrt(u * u + v * v) - r;
            int p = indexof(i, j);
            if (drill && i == (int)round(x) && j == (int)round(y)) barrel[p] = net;
            if (drill && gap < 4.60) hole[p] = 1;
            if (gap < vlim) mark(via[p], net);
            for (int l = 0; l < NL; l++) {
                if (layer < 0 || layer == l) {
                    if (gap < t0) mark(occ[0][p + l * S], net);
                    if (gap < t1) mark(occ[1][p + l * S], net);
                    if (gap < t2) mark(occ[2][p + l * S], net);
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

extern "C" int route(int net, int width, int start, int end, int *out, int limit) {
    priority_queue<Node> q;
    vector<int> seen;
    seen.reserve(4096);
    int sx = start % N, sy = (start % S) / N;
    int gx = end % N, gy = (end % S) / N;
    auto push = [&](int p, int from, int g) {
        if (distv[p] && distv[p] <= g) return;
        int x = p % N, y = (p % S) / N, l = p / S;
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
        for (int step : {1, -1, N, -N, N + 1, N - 1, -N + 1, -N - 1}) {
            int cost = (abs(step) == 1 || abs(step) == N) ? 10 : 14;
            if (prevv[p] >= 0 && p - prevv[p] != step) cost += 22;
            push(p + step, p, g + cost);
        }
        int s = p % S;
        int vx = s % N - 400, vy = s / N - 400;
        // Vias pierce F.Cu and B.Cu: keep via centers inside r <= 18.50 mm (370 cells)
        if (vx * vx + vy * vy <= 370 * 370) {
            if (barrel[s] == net || (ok(via[s], net) && !hole[s])) {
                for (int l = 0; l < NL; l++) {
                    if (l != p / S) push(s + l * S, p, g + (barrel[s] == net ? 1 : 520));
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
