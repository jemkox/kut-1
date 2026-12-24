"""P129 placement fixes after the greedy packer (floorplan.py), 2026-12-22.

The packer put L103 (TPS62840 inductor) 12.7 mm from U106's SW ball and C107 (TPS22916 input
cap) 11.3 mm from U104.A2, because their neighbours had taken the space first. This moves:
  L103  into the pocket beside U106 (SW about 2 mm, as on P127/P128),
  C111  turned 90 degrees, closer to U106.B1,
  C107 <-> C207 (C207 is only the ESP_EN delay cap),
  C114, R105, R615, R404 to the nearest free place to the pin they serve.
Every courtyard must stay apart and inside r = 18.84 mm, or it raises.
"""
import math
import pcbnew as k

GAP = 0.004
# ref: (courtyard centre x, y, angle)
MOVES = {
    "L103": (-13.892, -7.195, 0),
    "C109": (-14.0, -10.07, 90),
    "C111": (-15.712, -5.065, 180),
    "C309": (-16.6, -3.53, 90),
    "R307": (-17.655, -4.2, 90),
    "R616": (-15.4, -9.295, 90),
}
SWAP = ("C107", "C207")
NEAREST = [("C114", "U107", "1"), ("R105", "U105", "5"), ("R615", "U608", "4"), ("R404", "U402", "7")]


def box(f):
    b = f.GetCourtyard(k.F_CrtYd).BBox()
    return [b.GetX() / 1e6 - 100, b.GetY() / 1e6 - 100, b.GetRight() / 1e6 - 100, b.GetBottom() / 1e6 - 100]


def put(f, x, y, angle):
    f.SetOrientationDegrees(angle)
    a, t, c, d = box(f)
    f.Move(k.VECTOR2I(round((x - (a + c) / 2) * 1e6), round((y - (t + d) / 2) * 1e6)))


def clash(b, others, gap=GAP):
    return [r for r, o in others.items()
            if not (b[2] + gap <= o[0] or o[2] + gap <= b[0] or b[3] + gap <= o[1] or o[3] + gap <= b[1])]


def inside(b):
    return math.hypot(max(abs(b[0]), abs(b[2])), max(abs(b[1]), abs(b[3]))) <= 18.84


# flex exits of J501 and J603 (floorplan.py keeps the same two) and U103's cap/via strip
KEEP = {"exit501": [-5.80, 10.4, 5.8, 12.98], "exit501b": [-5.45, 17.41, 5.45, 20], "exit603": [-3.8, -20, 3.8, -18.45]}


def apply(board):
    fps = {f.GetReference(): f for f in board.GetFootprints()}
    top = {r: f for r, f in fps.items() if not f.IsFlipped()}
    a, b = (top[r] for r in SWAP)
    (ax0, ay0, ax1, ay1), (bx0, by0, bx1, by1) = box(a), box(b)
    aa, ba = a.GetOrientationDegrees(), b.GetOrientationDegrees()
    put(a, (bx0 + bx1) / 2, (by0 + by1) / 2, ba)
    put(b, (ax0 + ax1) / 2, (ay0 + ay1) / 2, aa)
    for r, (x, y, ang) in MOVES.items():
        put(top[r], x, y, ang)
    loose = {r for r, _, _ in NEAREST}
    used = {r: box(f) for r, f in top.items() if r not in loose}
    used.update(KEEP)
    for r in MOVES:
        c = clash(box(top[r]), {q: o for q, o in used.items() if q != r}, 0.0)
        assert not c and inside(box(top[r])), (r, c, box(top[r]))
    for r, u, n in NEAREST:
        p = fps[u].FindPadByNumber(n).GetPosition()
        px, py = p.x / 1e6 - 100, p.y / 1e6 - 100
        best = None
        for ang in (0, 90, 180, 270):
            put(top[r], 0, 0, ang)
            w, h = [(v[1] - v[0]) / 2 for v in ((box(top[r])[0], box(top[r])[2]), (box(top[r])[1], box(top[r])[3]))]
            net = next(q for q in top[r].Pads() if q.GetNetname() == fps[u].FindPadByNumber(n).GetNetname())
            ox, oy = net.GetPosition().x / 1e6 - 100, net.GetPosition().y / 1e6 - 100
            for i in range(-376, 377):
                for j in range(-376, 377):
                    x, y = i * .05, j * .05
                    s = math.hypot(x + ox - px, y + oy - py)
                    if best and s >= best[0]:
                        continue
                    bb = [x - w, y - h, x + w, y + h]
                    if inside(bb) and not clash(bb, used, .02):
                        best = (s, x, y, ang)
        assert best, ("no space", r)
        put(top[r], *best[1:])
        used[r] = box(top[r])
        print("placed %s %.2f mm from %s.%s at (%.2f, %.2f) %d" % (r, best[0], u, n, *best[1:]))
    return set(MOVES) | set(SWAP) | loose
