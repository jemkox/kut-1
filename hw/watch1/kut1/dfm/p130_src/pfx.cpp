// pf8: negotiated-congestion (PathFinder) router for the KUT-1 8-layer board.
// Grid 0.025 mm, 6 routed layers: F, In2, In3 (plane layer, dear), In4, In5, B.
// usage: pf8 in.txt out.txt iterations
// Every net may cross others at a price that rises each round; nets in conflict are
// ripped and rerouted until nobody shares copper. Pads and "fixed" copper are hard.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <set>
#include <string>
#include <thread>
#include <vector>
using namespace std;
constexpr int N = 1600, S = N * N, L = 6, M = S * L;
constexpr double E = 0.05;                   // safety, cells
constexpr double TW = 1.8, CL = 3.6;         // half track 0.045 mm, clearance 0.09 mm
#ifndef HCV
#define HCV 5
#endif
constexpr double VP = 5, VH = 3, HC = HCV, CV = HC + VH - VP > CL ? HC + VH - VP : CL, HCP = HC < 6 ? HC : 6, CP = HCP + VH - VP > CL ? HCP + VH - VP : CL;
constexpr double HALO = 3 + 8 + 1.8;         // hole to copper 0.20 mm: preferred, not required
constexpr double VV = 8 + HC;      // hole to a neighbour's via pad
static int16_t fo[M], fv[S];
static uint8_t fh[S], cnt[M], vcnt[S], halo[S], vip[S];
static uint16_t hist[M], vhist[S];
static thread_local int *dist;                // per thread search state
static thread_local uint8_t *from, *tag, *own;
static inline int id(int x, int y) { return x + 800 + (y + 800) * N; }
struct Pad { int net, l, vip; double x, y, a, b, r; bool fine; };
struct Seg { int net, l; double x0, y0, x1, y1, hw; };
struct Via { int net; double x, y, pr = 5; };      // pr: pad radius
struct Net { bool plane = false; vector<int> pads; vector<Seg> fs, ms; vector<Via> fvv, mv; vector<int> occ, vocc, hocc; bool open = false; };
static vector<Pad> pads;
static vector<Net> nets;
static double isl[4];
static int islnet, aonet, gndnet;
template <class F> static void capsule(double x0, double y0, double x1, double y1, double r, F f) {
    int a = max(-799, (int)floor(min(x0, x1) - r)), b = min(799, (int)ceil(max(x0, x1) + r));
    int c = max(-799, (int)floor(min(y0, y1) - r)), d = min(799, (int)ceil(max(y0, y1) + r));
    double dx = x1 - x0, dy = y1 - y0, q = dx * dx + dy * dy, r2 = r * r;
    for (int j = c; j <= d; j++) for (int i = a; i <= b; i++) {
        double t = q ? max(0., min(1., ((i - x0) * dx + (j - y0) * dy) / q)) : 0;
        double u = i - x0 - t * dx, v = j - y0 - t * dy;
        if (u * u + v * v < r2) f(id(i, j));
    }
}
static void mk(int16_t &o, int n) { if (!o) o = n; else if (o != n) o = -1; }
static inline bool ok(int o, int n) { return !o || o == n; }
static bool outer(int l) { return l == 0 || l == L - 1; }
static bool touches(const Seg &s, const Via &v) {
    return hypot(s.x0 - v.x, s.y0 - v.y) < 6 || hypot(s.x1 - v.x, s.y1 - v.y) < 6;
}
static vector<uint8_t> mark8;
static void unstamp(Net &n) {
    for (int p : n.occ) cnt[p]--;
    for (int p : n.vocc) vcnt[p]--;
    for (int p : n.hocc) halo[p]--;
    n.occ.clear(); n.vocc.clear(); n.hocc.clear();
}
static void stamp(Net &n) {
    auto addo = [&](int p) { if (!(mark8[p] & 1)) { mark8[p] |= 1; n.occ.push_back(p); cnt[p]++; } };
    auto addv = [&](int p) { if (!(mark8[p] & 2)) { mark8[p] |= 2; n.vocc.push_back(p); vcnt[p]++; } };
    for (auto &s : n.ms) {
        capsule(s.x0, s.y0, s.x1, s.y1, s.hw + CL + TW + E, [&](int p) { addo(p + s.l * S); });
        capsule(s.x0, s.y0, s.x1, s.y1, s.hw + (outer(s.l) ? CV + VP : HC + VH) + E, addv);    // unused inner pads are removed
        for (auto *vv : {&n.fvv, &n.mv}) for (auto &v : *vv)
            if (touches(s, v)) capsule(v.x, v.y, v.x, v.y, VP + CL + TW + E, [&](int p) { addo(p + s.l * S); });
    }
    for (auto &v : n.mv) {
        for (int l = 0; l < L; l++)
            capsule(v.x, v.y, v.x, v.y, (outer(l) ? VP + CV : VH + HC) + TW + E, [&](int p) { addo(p + l * S); });
        capsule(v.x, v.y, v.x, v.y, VV - E, addv);
        capsule(v.x, v.y, v.x, v.y, HALO, [&](int p) { n.hocc.push_back(p); halo[p]++; });
    }
    for (int p : n.occ) mark8[p] = 0;
    for (int p : n.vocc) mark8[p] = 0;
}
struct Q { int f, g, p; bool operator<(const Q &o) const { return f != o.f ? f > o.f : g < o.g; } };
static const int DX[8] = {1, -1, 0, 0, 1, -1, -1, 1}, DY[8] = {0, 0, 1, -1, 1, 1, -1, -1};
// component = cells of connected copper of one net
struct Comp { vector<int> cells; bool plane = false; int bx0 = 9999, by0 = 9999, bx1 = -9999, by1 = -9999; };
static bool inisl(double x, double y) { return x > isl[0] && x < isl[2] && y > isl[1] && y < isl[3]; }
static vector<pair<double, double>> lone;      // plane vias whose plane piece is cut off: need a track
static bool onplane(int net, double x, double y) {
    for (auto &q : lone) if (hypot(q.first - x, q.second - y) < 2) return false;
    if (net == gndnet) return true;
    if (net == islnet) return inisl(x, y);
    if (net == aonet) return !inisl(x, y);
    return false;
}
static vector<Comp> comps(int ni) {
    Net &n = nets[ni];
    vector<int> items; vector<vector<int>> cs; vector<uint8_t> pl;
    for (int i : n.pads) {
        Pad &p = pads[i]; vector<int> c;
        double a = max(0., p.a + p.r - 2), b = max(0., p.b + p.r - 2);
        if (p.r) a = b = max(0., (p.r - 2) * .7);
        for (int y = (int)ceil(p.y - b); y <= p.y + b; y++) for (int x = (int)ceil(p.x - a); x <= p.x + a; x++)
            if (p.r || fabs(x - p.x) / (a + .01) + fabs(y - p.y) / (b + .01) < 1.4) c.push_back(id(x, y) + p.l * S);   // not on a rounded corner
        c.push_back(id(lround(p.x), lround(p.y)) + p.l * S);
        cs.push_back(c); pl.push_back(0);
    }
    for (auto &s : n.fs) {
        vector<int> c; int k = max(1., ceil(hypot(s.x1 - s.x0, s.y1 - s.y0) * 1.2));
        for (int i = 0; i <= k; i++) c.push_back(id(lround(s.x0 + (s.x1 - s.x0) * i / k), lround(s.y0 + (s.y1 - s.y0) * i / k)) + s.l * S);
        cs.push_back(c); pl.push_back(0);
    }
    for (auto &v : n.fvv) {
        vector<int> c; for (int l = 0; l < L; l++) c.push_back(id(lround(v.x), lround(v.y)) + l * S);
        cs.push_back(c); pl.push_back(n.plane && onplane(ni, v.x, v.y));
    }
    int m = cs.size(); vector<int> uf(m); for (int i = 0; i < m; i++) uf[i] = i;
    auto fd = [&](int a) { while (uf[a] != a) a = uf[a] = uf[uf[a]]; return a; };
    auto un = [&](int a, int b) { uf[fd(a)] = fd(b); };
    // geometric contact
    int np = n.pads.size(), ns = n.fs.size();
    auto inpad = [&](Pad &p, double x, double y, double e) {
        double u = max(0., fabs(x - p.x) - p.a), v = max(0., fabs(y - p.y) - p.b); return hypot(u, v) <= p.r + e && (p.r || u + v > 0 || fabs(x - p.x) / p.a + fabs(y - p.y) / p.b < 1.7); };
    auto d2seg = [&](Seg &s, double x, double y) {
        double dx = s.x1 - s.x0, dy = s.y1 - s.y0, q = dx * dx + dy * dy, t = q ? max(0., min(1., ((x - s.x0) * dx + (y - s.y0) * dy) / q)) : 0;
        return hypot(x - s.x0 - t * dx, y - s.y0 - t * dy); };
    for (int i = 0; i < np; i++) {
        Pad &p = pads[n.pads[i]];
        for (int j = 0; j < i; j++) { Pad &q = pads[n.pads[j]]; if (p.l == q.l && inpad(q, p.x, p.y, 0)) un(i, j); }
        for (int j = 0; j < ns; j++) { Seg &s = n.fs[j]; if (s.l == p.l && (inpad(p, s.x0, s.y0, 0) || inpad(p, s.x1, s.y1, 0) || d2seg(s, p.x, p.y) < s.hw)) un(i, np + j); }
        for (int j = 0; j < (int)n.fvv.size(); j++) if (inpad(p, n.fvv[j].x, n.fvv[j].y, 1)) un(i, np + ns + j);
    }
    for (int i = 0; i < ns; i++) {
        Seg &s = n.fs[i];
        for (int j = 0; j < i; j++) { Seg &t = n.fs[j]; if (s.l == t.l && min({d2seg(t, s.x0, s.y0), d2seg(t, s.x1, s.y1), d2seg(s, t.x0, t.y0), d2seg(s, t.x1, t.y1)}) < min(s.hw, t.hw)) un(np + i, np + j); }
        for (int j = 0; j < (int)n.fvv.size(); j++) if (d2seg(s, n.fvv[j].x, n.fvv[j].y) < 4) un(np + i, np + ns + j);
    }
    int first = -1;
    for (int i = 0; i < m; i++) if (pl[i]) { if (first < 0) first = i; else un(i, first); }
    vector<int> pos(m, -1); vector<Comp> out;
    vector<uint8_t> haspad(m, 0); for (int i = 0; i < np; i++) haspad[fd(i)] = 1;
    for (int i = 0; i < m; i++) {
        int r = fd(i);
        if (!haspad[r] && !(first >= 0 && fd(first) == r)) continue;   // floating stub without a pad
        if (pos[r] < 0) { pos[r] = out.size(); out.push_back({}); }
        Comp &c = out[pos[r]]; if (pl[i]) c.plane = true;
        for (int p : cs[i]) { c.cells.push_back(p); int x = p % N, y = p % S / N; c.bx0 = min(c.bx0, x); c.bx1 = max(c.bx1, x); c.by0 = min(c.by0, y); c.by1 = max(c.by1, y); }
    }
    if (n.plane) for (auto &c : out) if (c.plane) swap(c, out[0]);
    return out;
}
static vector<string> name;
static const char *name_of(int i) { return name[i].c_str(); }
static double pres = 5;
static thread_local long pops;
static bool route(int ni, bool hard) {
    Net &n = nets[ni];
    n.ms.clear(); n.mv.clear(); n.open = false;
    auto cs = comps(ni);
    vector<int> ownc;
    auto ownhole = [&](double x, double y) { capsule(x, y, x, y, 14 + E, [&](int p) { if (!own[p]) { own[p] = 1; ownc.push_back(p); } }); };
    vector<int> tagged;
    vector<uint8_t> done(cs.size(), 0);
    int left = (int)cs.size() - 1;
    // the tree starts at the first (plane or largest) component
    size_t st = 0; if (!n.plane) for (size_t i = 0; i < cs.size(); i++) if (cs[i].cells.size() > cs[st].cells.size()) st = i;
    vector<int> tree;
    vector<vector<int>> group;
    bool good = true;
    if (cs.size() < 2) return true;
    bool hasplane = n.plane;
    done[st] = 1; tree = cs[st].cells;
    if (hasplane && !cs[st].plane) { done[st] = 0; left++; tree.clear(); }
    while (left > 0) {
        // nearest unconnected component (box distance)
        int bi = -1; double bd = 1e18;
        for (size_t i = 0; i < cs.size(); i++) if (!done[i]) {
            double d = 1e17;
            for (size_t k = 0; k < tree.size(); k += 1 + tree.size() / 400) { int x = tree[k] % N, y = tree[k] % S / N;
                d = min(d, hypot(max({0, cs[i].bx0 - x, x - cs[i].bx1}), max({0, cs[i].by0 - y, y - cs[i].by1}))); }
            if (d < bd) bd = d, bi = i;
        }
        Comp &c = cs[bi];
        // search from the component to the tree (or any legal plane via)
        int x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999;
        for (int p : tree) { tag[p] = 1; tagged.push_back(p); int x = p % N, y = p % S / N; x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y); }
        vector<int> seen; priority_queue<Q> q;
        auto push = [&](int p, int g, int fr) {
            if ((tag[p] & 2) || (dist[p] && dist[p] <= g)) return;     // 2 = closed, never reopened
            if (!dist[p]) seen.push_back(p);
            dist[p] = g; from[p] = fr; int h = 0;
            if (!hasplane) { int x = p % N, y = p % S / N, a = max({0, x0 - x, x - x1}), b = max({0, y0 - y, y - y1}); h = 13 * max(a, b) + 6 * min(a, b); }
            q.push({g + h, g, p}); };
        for (int p : c.cells) push(p, 1, 255);
        int end = -1; bool endvia = false; long lim = 40000000;
        set<int> comp0;
        while (!q.empty() && lim-- > 0) {
            Q t = q.top(); q.pop(); int p = t.p; if (t.g != dist[p] || (tag[p] & 2)) continue; pops++;
            if (tag[p] & 1) { end = p; break; }
            tag[p] |= 2;
            int l = p / S, s = p % S, x = s % N, y = s / N; int cx = x - 800, cy = y - 800, r2 = cx * cx + cy * cy;
            bool vok = r2 <= 740 * 740 && ok(fv[s], ni) && !fh[s] && !own[s] && (!hard || !vcnt[s]);
            if (vip[s] && ok(fv[s], ni) && !own[s]) vok = !hard || !vcnt[s];
            if (vok && hasplane && onplane(ni, cx, cy) && !vcnt[s]) { end = p; endvia = true; break; }
            for (int d = 0; d < 8; d++) {
                int e = p + DX[d] + DY[d] * N; int ex = cx + DX[d], ey = cy + DY[d], er = ex * ex + ey * ey;
                if (er > (outer(l) ? 744 * 744 : 760 * 760)) continue;
                if (!ok(fo[e], ni) || (hard && cnt[e])) continue;
                int w = d < 4 ? 10 : 14, g = t.g + w + (l == 2 ? (inisl(ex, ey) ? 12 * w : w * 3 / 2) : 0) + hist[e] + (int)(cnt[e] * pres) + (halo[e % S] ? 3 : 0);
                if (from[p] < 8 && from[p] != d) g += 5;
                push(e, g, d);
            }
            if (vok || (from[p] >= 8 && from[p] < 8 + L)) {     // 255 marks a start cell, not a via
                int g = t.g + 260 + vhist[s] + (int)(vcnt[s] * pres * 6);
                for (int k = 0; k < L; k++) if (k != l && ok(fo[s + k * S], ni) && (!hard || !cnt[s + k * S])) push(s + k * S, g, 8 + l);
            } else {   // an existing barrel of this net
                for (auto &v : n.fvv) if (lround(v.x) == cx && lround(v.y) == cy) { for (int k = 0; k < L; k++) if (k != l) push(s + k * S, t.g + 1, 8 + l); break; }
            }
        }
        if (getenv("PFDBG")) printf("%s comp %d/%zu cells %zu tree %zu end %d seen %zu lim left %ld at (%d,%d) box %d %d %d %d\n", name_of(ni), bi, cs.size(), c.cells.size(), tree.size(), end, seen.size(), lim, c.bx0 - 800, c.by0 - 800, x0 - 800, y0 - 800, x1 - 800, y1 - 800);
        if (end < 0) { good = false; }
        else {
            vector<int> path; int p = end;
            while (true) { path.push_back(p); int f = from[p]; if (f == 255) break; if (f >= 8) p = p % S + (f - 8) * S; else p -= DX[f] + DY[f] * N; }
            auto addvia = [&](int s) {
                double x = s % N - 800, y = s / N - 800;
                for (auto *vv : {&n.fvv, &n.mv}) for (auto &v : *vv) if (hypot(v.x - x, v.y - y) < 1.01) return;
                n.mv.push_back({ni, x, y}); ownhole(x, y); };
            if (endvia) addvia(end % S);
            for (size_t i = 0; i + 1 < path.size();) {
                if (path[i] / S != path[i + 1] / S) { addvia(path[i] % S); i++; continue; }
                size_t j = i + 1; int d = path[j] - path[i];
                while (j + 1 < path.size() && path[j + 1] - path[j] == d && path[j + 1] / S == path[i] / S) j++;
                int a = path[i], b = path[j];
                n.ms.push_back({ni, a / S, double(a % N - 800), double(a % S / N - 800), double(b % N - 800), double(b % S / N - 800), TW}); i = j;
            }
            for (int a : path) tree.push_back(a);
            for (auto &v : n.mv) for (int l = 0; l < L; l++) tree.push_back(id(v.x, v.y) + l * S);
        }
        for (int a : seen) dist[a] = 0, tag[a] = 0;
        for (int a : tagged) tag[a] = 0; tagged.clear();
        for (int a : c.cells) if (end >= 0) tree.push_back(a);
        done[bi] = 1; left--;
    }
    for (int p : ownc) own[p] = 0;
    n.open = !good; return good;
}
static bool conflict(int ni, bool bump) {
    Net &n = nets[ni]; bool c = false;
    for (auto &s : n.ms) {
        int k = max(1., ceil(max(fabs(s.x1 - s.x0), fabs(s.y1 - s.y0))));
        for (int i = 0; i <= k; i++) { int p = id(lround(s.x0 + (s.x1 - s.x0) * i / k), lround(s.y0 + (s.y1 - s.y0) * i / k)) + s.l * S;
            if (cnt[p] > 1) { c = true; if (!bump) return true; hist[p] = min(6000, hist[p] + 25); } }
    }
    for (auto &v : n.mv) { int s = id(lround(v.x), lround(v.y)); if (vcnt[s] > 1) { c = true; if (bump) vhist[s] = min(6000, vhist[s] + 200); } }
    return c;
}
static void dumpc(FILE *o, int ni) {     // where this net shares copper
    Net &n = nets[ni];
    for (auto &s : n.ms) { int k = max(1., ceil(max(fabs(s.x1 - s.x0), fabs(s.y1 - s.y0))));
        for (int i = 0; i <= k; i++) { int x = lround(s.x0 + (s.x1 - s.x0) * i / k), y = lround(s.y0 + (s.y1 - s.y0) * i / k); if (cnt[id(x, y) + s.l * S] > 1) fprintf(o, "C %s %d %.2f %.2f\n", name_of(ni), s.l, x / 40., y / 40.); } }
    for (auto &v : n.mv) if (vcnt[id(lround(v.x), lround(v.y))] > 1) fprintf(o, "C %s v %.2f %.2f\n", name_of(ni), v.x / 40, v.y / 40);
}
static bool hardbad(int ni) {   // warm route over fixed copper
    Net &n = nets[ni];
    for (auto &s : n.ms) { int k = max(1., ceil(max(fabs(s.x1 - s.x0), fabs(s.y1 - s.y0))));
        for (int i = 0; i <= k; i++) { int o = fo[id(lround(s.x0 + (s.x1 - s.x0) * i / k), lround(s.y0 + (s.y1 - s.y0) * i / k)) + s.l * S]; if (!ok(o, ni)) return true; } }
    for (auto &v : n.mv) if (!ok(fv[id(lround(v.x), lround(v.y))], ni)) return true;
    return false;
}
int main(int c, char **v) {
    FILE *f = fopen(v[1], "r"); char t[8]; int nn;
    mark8.assign(M, 0); vector<uint8_t> todo;
    while (fscanf(f, "%7s", t) == 1) {
        if (!strcmp(t, "N")) { if (fscanf(f, "%d", &nn) != 1) return 1; nets.resize(nn + 1); name.resize(nn + 1); todo.assign(nn + 1, 0); }
        else if (!strcmp(t, "n")) { int i, a, b; char s[99]; if (fscanf(f, "%d %98s %d %d", &i, s, &a, &b) != 4) return 1; name[i] = s; nets[i].plane = a; todo[i] = b;
            if (!strcmp(s, "GND")) gndnet = i; if (!strcmp(s, "1V0_SW")) islnet = i; if (!strcmp(s, "3V3_AO")) aonet = i; }
        else if (!strcmp(t, "L")) { double x, y; if (fscanf(f, "%lf %lf", &x, &y) != 2) return 1; lone.push_back({x, y}); }
        else if (!strcmp(t, "I")) { for (double &d : isl) if (fscanf(f, "%lf", &d) != 1) return 1; }
        else if (!strcmp(t, "P") || !strcmp(t, "O")) { Pad p; int fine; if (fscanf(f, "%d %d %lf %lf %lf %lf %lf %d %d", &p.net, &p.l, &p.x, &p.y, &p.a, &p.b, &p.r, &fine, &p.vip) != 9) return 1; p.fine = fine; pads.push_back(p); if (p.net > 0 && t[0] == 'P') nets[p.net].pads.push_back(pads.size() - 1); }
        else if (!strcmp(t, "S")) { Seg s; int fx; if (fscanf(f, "%d %d %lf %lf %lf %lf %lf %d", &s.net, &s.l, &s.x0, &s.y0, &s.x1, &s.y1, &s.hw, &fx) != 8) return 1; (fx ? nets[s.net].fs : nets[s.net].ms).push_back(s); }
        else if (!strcmp(t, "V")) { Via w; int fx; if (fscanf(f, "%d %lf %lf %d", &w.net, &w.x, &w.y, &fx) != 4) return 1; if (fx == 2) w.pr = 6; (fx ? nets[w.net].fvv : nets[w.net].mv).push_back(w); }
    }
    fclose(f);
    for (auto &p : pads) {
        double r = p.r, a = p.a, b = p.b; int m = 12;
        for (int y = max(-799., floor(p.y - b - r - m)); y <= min(799., ceil(p.y + b + r + m)); y++) for (int x = max(-799., floor(p.x - a - r - m)); x <= min(799., ceil(p.x + a + r + m)); x++) {
            double g = hypot(max(0., fabs(x - p.x) - a), max(0., fabs(y - p.y) - b)) - r; int s = id(x, y);
            if (g < CL + TW + E) mk(fo[s + p.l * S], p.net);
            if (g < (p.fine && p.r > 0 ? CP : CV) + VP + E) mk(fv[s], p.net);
            if (p.fine && g < 5.15) fh[s] = 1;
        }
        if (p.vip) vip[id(lround(p.x), lround(p.y))] = 1;
    }
    for (int i = 1; i <= nn; i++) {
        for (auto &s : nets[i].fs) {
            capsule(s.x0, s.y0, s.x1, s.y1, s.hw + CL + TW + E, [&](int p) { mk(fo[p + s.l * S], i); });
            capsule(s.x0, s.y0, s.x1, s.y1, s.hw + (outer(s.l) ? CV + VP : HC + VH) - .02, [&](int p) { mk(fv[p], i); });
            for (auto &w : nets[i].fvv) if (touches(s, w)) capsule(w.x, w.y, w.x, w.y, VP + CL + TW + E, [&](int p) { mk(fo[p + s.l * S], i); });
        }
        for (auto &w : nets[i].fvv) {
            for (int l = 0; l < L; l++) capsule(w.x, w.y, w.x, w.y, (outer(l) || (l == 2 && nets[i].plane && i != gndnet && onplane(i, w.x, w.y)) ? max(w.pr + CL, VH + HC) : VH + HC) + TW + E, [&](int p) { mk(fo[p + l * S], i); });
            capsule(w.x, w.y, w.x, w.y, max(VV, w.pr + CV + VP) - E, [&](int p) { fh[p] = 1; vip[p] = 0; mk(fv[p], i); });
            capsule(w.x, w.y, w.x, w.y, HALO, [&](int p) { halo[p] = 1; });
        }
    }
    for (int i = 1; i <= nn; i++) { stamp(nets[i]); if (hardbad(i)) todo[i] = 1; }
    printf("open at start:");
    for (int i = 1; i <= nn; i++) {      // all copper counted: is the net in one piece?
        Net keep = nets[i]; auto &n = nets[i];
        n.fs.insert(n.fs.end(), n.ms.begin(), n.ms.end()); n.fvv.insert(n.fvv.end(), n.mv.begin(), n.mv.end());
        bool o = n.pads.size() > 1 && comps(i).size() > 1; nets[i] = keep;
        if (o) { todo[i] = 1; printf(" %s", name[i].c_str()); } }
    puts("");
    if (c > 4) {     // "pf8 in out 0 diag": flood from every pad against fixed copper only, list walled-in pads
        vector<uint8_t> see(M, 0);
        for (size_t i = 0; i < pads.size(); i++) {
            Pad &p = pads[i]; int ni = p.net; if (ni < 1 || nets[ni].pads.size() < 2) continue;
            vector<int> q{id(lround(p.x), lround(p.y)) + p.l * S}; see[q[0]] = 1; bool out = false;
            for (size_t h = 0; h < q.size() && q.size() < 300000; h++) {
                int a = q[h], s = a % S, x = s % N - 800, y = s / N - 800;
                if (ok(fv[s], ni) && (!fh[s] || vip[s])) for (int k = 0; k < L; k++) { int e = s + k * S; if (!see[e] && ok(fo[e], ni)) see[e] = 1, q.push_back(e); }
                bool bar = false; for (auto &w : nets[ni].fvv) bar |= lround(w.x) == x && lround(w.y) == y;
                if (bar) for (int k = 0; k < L; k++) { int e = s + k * S; if (!see[e]) see[e] = 1, q.push_back(e); }
                for (int d = 0; d < 8; d++) { int e = a + DX[d] + DY[d] * N, ex = x + DX[d], ey = y + DY[d];
                    if (ex * ex + ey * ey > 744 * 744 || see[e] || !ok(fo[e], ni)) continue; see[e] = 1; q.push_back(e); }
            }
            if (!out && q.size() < 300000) {
                set<string> w; for (int a : q) for (int d = 0; d < 4; d++) { int o = fo[a + DX[d] * 2 + DY[d] * 2 * N]; if (!ok(o, ni)) w.insert(o > 0 ? name[o] : "several"); }
                printf("WALLED %s pad (%.2f, %.2f) layer %d cells %zu by:", name[ni].c_str(), p.x / 40, p.y / 40, p.l, q.size()); for (auto &s : w) printf(" %s", s.c_str()); puts("");
            }
            for (int a : q) see[a] = 0;
        }
        return 0;
    }
    int iters = atoi(v[3]); srand(getenv("SEED") ? atoi(getenv("SEED")) : 7); auto T0 = chrono::steady_clock::now();
    int bestbad = 1 << 30; if (getenv("PRES")) pres = atof(getenv("PRES"));
    for (int i = 1; i <= nn; i++) if (conflict(i, true)) todo[i] = 1;
    for (int it = 0; it < iters; it++) {
        vector<int> w; for (int i = 1; i <= nn; i++) if (todo[i]) w.push_back(i);
        if (it) for (int i = (int)w.size() - 1; i > 0; i--) swap(w[i], w[rand() % (i + 1)]);
        else stable_sort(w.begin(), w.end(), [&](int a, int b) { return nets[a].plane > nets[b].plane; });
        // four at a time while many are left, one by one at the end (so they see each other)
        size_t T = it < 5 && !getenv("PRES") ? 4 : w.size() > 12 ? 2 : 1, did = 0;
        for (size_t a = 0; a < w.size(); a += T) {
            size_t e = min(w.size(), a + T);
            if (it > 1) {        // a rival moved away meanwhile: nothing to do for this net
                while (a < w.size() && !nets[w[a]].open && !conflict(w[a], false)) a++;
                if (a >= w.size()) break;
                e = min(w.size(), a + T);
            }
            did += e - a;
            for (size_t i = a; i < e; i++) unstamp(nets[w[i]]);
            vector<thread> th;
            for (size_t i = a; i < e; i++) th.emplace_back([&, i] {
                static vector<vector<uint8_t>> mem(4); auto &m = mem[i - a];
                if (m.empty()) m.assign((size_t)M * 6 + S, 0);
                dist = (int *)m.data(); from = m.data() + 4ul * M; tag = from + M; own = tag + M;
                route(w[i], false); });
            for (auto &x : th) x.join();
            for (size_t i = a; i < e; i++) stamp(nets[w[i]]);
        }
        int bad = 0, op = 0; string names;
        for (int i = 1; i <= nn; i++) { bool k = conflict(i, true); todo[i] = k || nets[i].open; bad += k; op += nets[i].open; if (nets[i].open) names += " " + name[i] + "!"; }
        if (bad <= 14) for (int i = 1; i <= nn; i++) if (todo[i] && !nets[i].open) names += " " + name[i];
        printf("it %d routed %zu conflict %d open %d t %.0fs%s\n", it, did, bad, op, chrono::duration<double>(chrono::steady_clock::now() - T0).count(), names.c_str()); fflush(stdout);
        if (bad + op < bestbad || !(bad + op)) {
            bestbad = bad + op; FILE *o = fopen(v[2], "w"); fprintf(o, "B %d %d\n", bad, op);
            for (int i = 1; i <= nn; i++) { for (auto &s : nets[i].ms) fprintf(o, "S %d %d %.3f %.3f %.3f %.3f %.3f\n", i, s.l, s.x0, s.y0, s.x1, s.y1, s.hw); for (auto &q : nets[i].mv) fprintf(o, "V %d %.3f %.3f\n", i, q.x, q.y);
                fflush(o); dumpc(o, i);
                if (todo[i]) fprintf(o, "X %s %d\n", name[i].c_str(), nets[i].open); }
            fclose(o);
        }
        if (!bad && (!op || it > 25)) break;
        static int same = 0; static int lastb = -1; same = bad + op == lastb ? same + 1 : 0; lastb = bad + op; if (same > 150) break;   // stuck
        pres = min(800., pres * (getenv("GROW") ? atof(getenv("GROW")) : 1.12));
    }
}
