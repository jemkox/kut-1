// KUT-1 P128 0.025 mm fine-grid 5-layer finisher (F, In2, In4, In5, B).
// 1 cell = 0.025 mm (40 cells/mm), N = 1600 (-20..+20 mm), 5 layers.
// Only routes 0.09 mm tracks for stubborn fine-pitch nets (~100 MB RAM, <5s).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <queue>
#include <vector>
using namespace std;

constexpr int N = 1600, S = N * N, NL = 6, M = S * NL;
static int16_t occ[M], via[S], barrel[S];
static uint8_t hole[S], fixed_occ[M];
static int32_t distv[M], prevv[M];

extern "C" void reset_grid() {
    memset(occ, 0, sizeof(occ));
    memset(fixed_occ, 0, sizeof(fixed_occ));
    memset(via, 0, sizeof(via));
    memset(barrel, 0, sizeof(barrel));
    memset(hole, 0, sizeof(hole));
    memset(distv, 0, sizeof(distv));
}

static inline void mark(int16_t &old, int16_t n) {
    if (!old) old = n;
    else if (old != n) old = -1;
}
static inline int indexof(int x, int y) { return x + 800 + (y + 800) * N; }

extern "C" void stamp(int net_i, int layer, double x, double y, double a, double b, double r, int drill_mask) {
    // drill_mask == 0: pad or track on `layer`
    // drill_mask > 0: through-via; bit l of (drill_mask >> 1) is 1 if via has a connected pad on layer l!
    // Unconnected inner layers have their non-functional pad removed (SetRemoveUnconnected=True),
    // so only drill (r=3.0) + 0.130mm hole_clr (5.2) + 0.045mm hw (1.8) = 10.0 cells -> gap (dist-5.0) < 4.95!
    int16_t net = (int16_t)net_i;
    int drill = (drill_mask > 0) ? 1 : 0;
    int pad_mask = drill ? (drill_mask >> 1) : 0x3F;
    int d = ceil(max(a, b) + r + 11);
    double t_pad = 5.50;
    double t_nopad = 4.78;
    double vlim = 9.2;
    for (int j = max(-799, int(y) - d); j <= min(799, int(y) + d); j++) {
        for (int i = max(-799, int(x) - d); i <= min(799, int(x) + d); i++) {
            double u = max(0., abs(x - i) - a), v = max(0., abs(y - j) - b);
            double gap = sqrt(u * u + v * v) - r;
            int p = indexof(i, j);
            if (drill && i == (int)round(x) && j == (int)round(y)) barrel[p] = net;
            if (drill && gap < 9.2) hole[p] = 1;
            if (gap < vlim) mark(via[p], net);
            for (int l = 0; l < NL; l++) {
                if (layer < 0 || layer == l) {
                    bool has_pad = (!drill) || ((pad_mask & (1 << l)) != 0);
                    if (gap < (has_pad ? t_pad : t_nopad)) {
                        mark(occ[p + l * S], net);
                        // Mark pads & vias (drill_mask != 0 or caller passed drill_mask == -1 for pad) as fixed
                        if (drill || drill_mask == -1) fixed_occ[p + l * S] = 1;
                    }
                }
            }
        }
    }
}

static inline bool ok(int16_t o, int16_t n) { return !o || o == n; }

struct Node {
    int f, g, p;
    bool operator<(const Node &b) const { return f != b.f ? f > b.f : g < b.g; }
};

extern "C" int route(int net_i, int start, int end, int *out, int limit) {
    int16_t net = (int16_t)net_i;
    priority_queue<Node> q;
    vector<int> seen;
    seen.reserve(16384);
    int gx = end % N, gy = (end % S) / N;
    auto push = [&](int p, int from, int g) {
        if (distv[p] && distv[p] <= g) return;
        int x = p % N, y = (p % S) / N, l = p / S;
        bool at_end = (p == start || p == end);
        if (!at_end && !ok(occ[p], net)) return;
        int r2 = (x - 800) * (x - 800) + (y - 800) * (y - 800);
        int rmax2 = (l == 0 || l == NL - 1) ? (746 * 746) : (760 * 760); // 18.65 mm outer, 19.0 mm inner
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
            if (prevv[p] >= 0 && p - prevv[p] != step) cost += 20;
            push(p + step, p, g + cost);
        }
        int s = p % S;
        int vx = s % N - 800, vy = s / N - 800;
        if (vx * vx + vy * vy <= 740 * 740) {
            if (barrel[s] == net || (ok(via[s], net) && !hole[s])) {
                for (int l = 0; l < NL; l++) {
                    if (l != p / S) push(s + l * S, p, g + (barrel[s] == net ? 1 : 480));
                }
            }
        }
    }
    for (int i : seen) distv[i] = 0;
    return len;
}

extern "C" int route_soft(int net_i, int start, int end, int *out, int limit) {
    // Pathfinder soft-obstacle A*: pads/vias (fixed_occ) are hard obstacles,
    // other-net tracks are soft obstacles with +6000 penalty so we find the exact 1-2 blocking tracks!
    int16_t net = (int16_t)net_i;
    priority_queue<Node> q;
    vector<int> seen;
    seen.reserve(16384);
    int gx = end % N, gy = (end % S) / N;
    auto push = [&](int p, int from, int g) {
        if (distv[p] && distv[p] <= g) return;
        int x = p % N, y = (p % S) / N, l = p / S;
        bool at_end = (p == start || p == end);
        if (!at_end && !ok(occ[p], net)) {
            if (fixed_occ[p]) return;
            g += 6000;
            if (distv[p] && distv[p] <= g) return;
        }
        int r2 = (x - 800) * (x - 800) + (y - 800) * (y - 800);
        int rmax2 = (l == 0 || l == NL - 1) ? (746 * 746) : (760 * 760);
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
            if (prevv[p] >= 0 && p - prevv[p] != step) cost += 20;
            push(p + step, p, g + cost);
        }
        int s = p % S;
        int vx = s % N - 800, vy = s / N - 800;
        if (vx * vx + vy * vy <= 740 * 740) {
            if (barrel[s] == net || (ok(via[s], net) && !hole[s])) {
                for (int l = 0; l < NL; l++) {
                    if (l != p / S) push(s + l * S, p, g + (barrel[s] == net ? 1 : 480));
                }
            }
        }
    }
    for (int i : seen) distv[i] = 0;
    return len;
}

