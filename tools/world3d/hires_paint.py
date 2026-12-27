# This file is part of OpenTTD-3D, licensed under GNU GPL version 2.
"""Paints clean 32-bit textures from the shape of a catalog model and the plan of its original picture.

Rules (docs/development/catalog-model-quality.md): bricks lie flat, one surface has one clean material,
windows, doors and stripes stay where the original has them. A chart is an RGBA float array.
Alpha says what a texel is: 1 its own colour, 1/2 a shade of the company colour (red 0..1),
0 water of phase red with glitter blue, n/255 the animated palette entry 226 + n.
"""
import json
import re
import struct
import numpy as np

LOW, HI, ANIM = 80, 160, 227  # Texels per tile of the plan and of the painted texture; first animated colour.
WARM, GREEN, GREY, GLASS, DARK, COMPANY, WATER, LIGHT = 1, 2, 3, 4, 5, 6, 7, 8  # Materials; 0 is plain, -1 nothing.
KINDS = range(-1, 9)
WAYS = ('terrain', 'road-', 'rail-', 'scenery', 'crossing', 'water')
MOVING = ('engine', 'buoy', 'truck-', 'bus-', 'disaster', 'effect', 'signal')


class Pack:
    def __init__(self, path):
        self.bytes = open(path, 'rb').read()
        size = struct.unpack_from('<I', self.bytes, 8)[0]
        d = self.json = json.loads(self.bytes[16:16 + size])
        self.vertices = np.frombuffer(self.bytes, '<f4', d['vertex_count'] * 5, 16 + size).reshape(-1, 5)
        at = 16 + size + self.vertices.nbytes
        self.indices = np.frombuffer(self.bytes, '<u2', d['index_count'], at)
        self.width, self.height = d['atlas']['width'], d['atlas']['height']
        self.atlas = np.frombuffer(self.bytes, np.uint8, self.width * self.height, at + (d['index_count'] + 1) // 2 * 4).reshape(self.height, self.width)
        self.models = {r['id']: r for r in d['models']}

    def part(self, name, part):
        """Corners of the triangles: x, y, z, u, v."""
        r = self.models[name]
        q = r[part]
        ix = self.indices[q['first_index']:q['first_index'] + q['index_count']].astype(int) + r['first_vertex']
        return self.vertices[ix].reshape(-1, 3, 5).astype(np.float64)


def palette(path='src/table/palettes.h'):
    t = open(path).read()
    t = t[t.index('static const Palette _palette'):]
    t = t[:t.index('// First dirty')]
    return np.array([(0, 0, 0)] + [tuple(map(int, x)) for x in re.findall(r'M\(\s*(\d+),\s*(\d+),\s*(\d+)\)', t)], np.float32) / 255


PAL = palette()
LUM = np.array([.35, .5, .15])


def _kind(c):
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    hi, lo = c.max(-1), c.min(-1)
    sat = (hi - lo) / np.maximum(hi, .01)
    k = np.zeros(c.shape[:-1], int)
    k[(sat > .28) & (r >= g) & (g >= b * .9) & (hi > .12)] = WARM
    k[(sat > .3) & (g > r) & (g > b)] = GREEN
    k[(sat <= .28) & (hi > .16)] = GREY
    k[(b > r * 1.12) & (b >= g)] = GLASS
    k[hi <= .16] = DARK
    k[(g >= r * 1.035) & (g > b * 1.06) & (hi - lo > .03) & (hi > .10)] = GREEN
    return k


KIND = _kind(PAL)
KIND[0] = -1
KIND[198:206] = COMPANY
KIND[ANIM:245] = LIGHT
KIND[245:255] = WATER
_rng = np.random.default_rng(3)
GRAIN = (_rng.random((1024, 1024)) - .5).astype(np.float32)
OWN = _rng.random((3, 4096)).astype(np.float32)  # One tone per brick, tile and mortar row.


def _smooth(size, cell, seed):
    """Soft noise that repeats without a seam."""
    n = size // cell
    g = np.random.default_rng(seed).random((n, n))
    t = np.arange(size) / cell
    i = t.astype(int) % n
    f = t - t.astype(int)
    f = f * f * (3 - 2 * f)
    q = lambda a, b: g[np.ix_((i + a) % n, (i + b) % n)]
    fy, fx = f[:, None], f[None]
    return (q(0, 0) * (1 - fx) + q(0, 1) * fx) * (1 - fy) + (q(1, 0) * (1 - fx) + q(1, 1) * fx) * fy


def _turf():
    """One tile of blades of grass around the mean 1."""
    r = np.random.default_rng(3)
    g = np.full((HI, HI, 3), .9)
    for _ in range(HI * HI // 5):
        x, y, tall, lean = int(r.integers(HI)), int(r.integers(HI)), int(r.integers(3, 7)), r.uniform(-.4, .4)
        t = r.uniform(.84, 1.16) * np.array([r.uniform(.92, 1.12), 1, 1])
        for q in range(tall):
            g[(y - q) % HI, int(x + lean * q) % HI] = t * (.88 + .22 * q / tall)
    return g / g.mean((0, 1))


TURF = _turf()
RIPPLE = np.clip((.5 * _smooth(HI, 20, 5) + .3 * _smooth(HI, 10, 6) + .2 * _smooth(HI, 4, 7) - .2) / .6, 0, 1)
GLINT = np.clip((_smooth(HI, 8, 8) * .6 + _smooth(HI, 4, 9) * .4 - .74) * 8, 0, 1)


def tiled(picture, h, w, x, y):
    return picture[np.ix_((np.arange(h) + y) % picture.shape[0], (np.arange(w) + x) % picture.shape[1])]


def label(m):
    """Connected pieces, numbered from one, and their boxes and sizes."""
    lab = np.zeros(m.shape, int)
    todo = set(zip(*(a.tolist() for a in np.nonzero(m))))
    out = []
    while todo:
        first = todo.pop()
        stack, cells = [first], [first]
        while stack:
            a, c = stack.pop()
            for q in ((a + 1, c), (a - 1, c), (a, c + 1), (a, c - 1)):
                if q in todo:
                    todo.remove(q)
                    stack.append(q)
                    cells.append(q)
        ys, xs = zip(*cells)
        out.append((len(cells), min(ys), max(ys) + 1, min(xs), max(xs) + 1))
        lab[list(ys), list(xs)] = len(out)
    return lab, out


def faces(T):
    """Triangles in one plane that share an edge."""
    P = T[:, :, :3]
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    size = np.linalg.norm(n, axis=1)
    n = n / np.maximum(size, 1e-12)[:, None]
    par = list(range(len(T)))

    def root(a):
        while par[a] != a:
            par[a] = par[par[a]]
            a = par[a]
        return a
    edge = {}
    corner = np.round(P * 1e4).astype(int).tolist()
    for k, q in enumerate(corner):
        q = [tuple(v) for v in q]
        for a in range(3):
            e = (q[a], q[(a + 1) % 3])
            e = e if e[0] < e[1] else (e[1], e[0])
            for o in edge.get(e, ()):
                if abs(n[k] @ n[o]) > .9995:
                    par[root(k)] = root(o)
            edge.setdefault(e, []).append(k)
    out = {}
    for k in range(len(T)):
        out.setdefault(root(k) if size[k] > 1e-9 else -1, []).append(k)
    return out, n


class Face:
    """One plane of a model: its original picture on a grid with level rows that meet at the corners."""

    def __init__(self, T, ks, n, pack):
        self.ks, self.n = ks, n
        self.flat = abs(n[1]) > .98
        self.roof = not self.flat and n[1] > .25
        P = T[ks][:, :, :3]
        if self.flat:
            self.h, a, c = np.array([1., 0, 0]), P[:, :, 0], P[:, :, 2]
        else:
            self.h = np.array([n[2], 0, -n[0]]) / np.hypot(n[0], n[2])
            a, c = P @ self.h, -P[:, :, 1] / max(np.hypot(n[0], n[2]), .05)
        self.a, self.c = a, c
        self.plane = float(P[0, 0] @ n)
        x0, y0 = int(np.floor(a.min() * LOW + 1e-4)), int(np.floor(c.min() * LOW + 1e-4))
        w, h = max(1, int(np.ceil(a.max() * LOW - 1e-4)) - x0), max(1, int(np.ceil(c.max() * LOW - 1e-4)) - y0)
        self.x0, self.y0 = x0, y0
        idx = np.zeros((h, w), np.uint8)
        best = np.full((h, w), 9.)
        X, Y = np.meshgrid((np.arange(w) + x0 + .5) / LOW, (np.arange(h) + y0 + .5) / LOW)
        W, H = pack.width, pack.height
        for j, k in enumerate(ks):
            A, C = a[j], c[j]
            D = (C[1] - C[2]) * (A[0] - A[2]) + (A[2] - A[1]) * (C[0] - C[2])
            if abs(D) < 1e-12:
                continue
            s = ((C[1] - C[2]) * (X - A[2]) + (A[2] - A[1]) * (Y - C[2])) / D
            t = ((C[2] - C[0]) * (X - A[2]) + (A[0] - A[2]) * (Y - C[2])) / D
            r = 1 - s - t
            off = np.maximum(0, -np.minimum(np.minimum(s, t), r))
            on = off < best
            sc, tc, rc = np.clip(s, 0, 1), np.clip(t, 0, 1), np.clip(r, 0, 1)
            z = sc + tc + rc
            q = T[k]
            lo, hi = q[:, 3:].min(0) * (W, H), q[:, 3:].max(0) * (W, H)
            u = np.clip((sc * q[0, 3] + tc * q[1, 3] + rc * q[2, 3]) / z * W, lo[0] + .02, max(hi[0] - .02, lo[0] + .02))
            v = np.clip((sc * q[0, 4] + tc * q[1, 4] + rc * q[2, 4]) / z * H, lo[1] + .02, max(hi[1] - .02, lo[1] + .02))
            pick = pack.atlas[np.clip(v.astype(int), 0, H - 1), np.clip(u.astype(int), 0, W - 1)]
            idx[on] = pick[on]
            best[on] = off[on]
        self.idx, self.mask = idx, best < 1e-6
        if not self.mask.any():
            self.mask = np.ones_like(self.mask)
        self.kind = KIND[idx]

    def light(self):
        """The share of light that the original pictures give to a side."""
        if self.flat:
            return 1.
        side = np.hypot(self.n[0], self.n[2])
        tilt = (.10 * abs(self.n[2]) + .02 * self.n[2] - .10 * abs(self.n[0]) - .03 * self.n[0]) / side
        return 1 + tilt * (1 if not self.roof else .8)

    def uv(self, chart):
        """Texel coordinates of the corners inside the chart."""
        h, w = chart.shape[:2]
        s = HI // LOW
        return np.stack([np.clip(self.a * HI - self.x0 * s, .02, w - .02), np.clip(self.c * HI - self.y0 * s, .02, h - .02)], -1)

    def grid(self):
        h, w = self.idx.shape
        s = HI // LOW
        return h * s, w * s, self.x0 * s + 160000, self.y0 * s + 160000


def spread(one):
    for ax in (1, 2):
        p = np.pad(one, [(0, 0)] + [(1, 1) if ax == q else (0, 0) for q in (1, 2)], mode='edge')
        cut = lambda a, b: tuple(slice(None) if q != ax else slice(a, b) for q in range(3))
        one = p[cut(0, -2)] + 1.3 * p[cut(1, -1)] + p[cut(2, None)]
    return one


def layers(k, on):
    return np.stack([(k == m) & on for m in KINDS], 0).astype(np.float32)


def majority(k, n=1):
    for _ in range(n):
        if (k == k.flat[0]).all():
            break
        k = spread(layers(k, True)).argmax(0) - 1
    return k


def fill(k, gone):
    """Closes the removed specks with the material around them."""
    while gone.any() and not gone.all():
        one = spread(layers(k, ~gone))
        now = gone & (one.max(0) > 0)
        k[now] = (one.argmax(0) - 1)[now]
        gone = gone & ~now
    return k


def specks(k, small, keep=(), soil=0):
    gone = np.zeros(k.shape, bool)
    for kind in np.unique(k):
        if kind in keep:
            continue
        lab, parts = label(k == kind)
        size = np.array([0] + [p[0] for p in parts])
        gone |= (lab > 0) & (size[lab] < (max(small, soil) if kind == WARM else small))
    return gone


def outline(k):
    """The materials at twice the density with calm edges instead of the steps of the original pixels."""
    if (k == k.flat[0]).all():
        return np.repeat(np.repeat(k, 2, 0), 2, 1)
    q = layers(k, True)
    for _ in range(4):
        q = spread(q)
    for ax in (1, 2):  # Halfway between the texels.
        n = q.shape[ax]
        at = np.clip((np.arange(2 * n) + .5) / 2 - .5, 0, n - 1)
        i = np.minimum(at.astype(int), max(n - 2, 0))
        part = (at - i).reshape([-1 if a == ax else 1 for a in range(3)])
        q = np.take(q, i, ax) * (1 - part) + np.take(q, np.minimum(i + 1, n - 1), ax) * part
    return q.argmax(0) - 1


def plan(f, ground):
    """Materials and windows of a face at the density of the plan."""
    k, mask, flat = f.kind.copy(), f.mask, f.flat
    if flat:
        if ground and ((k == WATER) & mask).sum() > .06 * mask.sum():
            k[k == GLASS] = WATER
        if (k == k.flat[0]).all():
            return k, []
        lights = k == LIGHT
        k = majority(k, 2)
        gone = specks(k, 30, (0,), 150 if ground and (k == GREEN).mean() > .4 else 0)
        rect = []
        if not ground:
            for kind in np.unique(k):
                for n, a, b, c, d in label(k == kind)[1]:
                    if n >= 30 and n < .7 * k.size and n > .6 * (b - a) * (d - c):
                        rect.append((n, a, b, c, d, kind))
        k = fill(k, gone)
        for n, a, b, c, d, kind in sorted(rect, reverse=True):
            k[a:b, c:d] = kind
        k[lights] = LIGHT
        return k, []
    count = np.bincount(k[mask] + 1, minlength=10)
    weight = count.astype(float)
    weight[0] = 0
    weight[DARK + 1] *= .45
    weight[COMPANY + 1] *= .6
    weight[LIGHT + 1] = 0
    dom = int(weight.argmax()) - 1
    out = np.full(k.shape, dom)
    if f.roof and not ground:
        blue = count[GLASS + 1] + count[COMPANY + 1] > .5 * count.sum()
        if dom == DARK or blue:
            dom = GREY if dom == DARK or count[GREY + 1] * 2 > count[COMPANY + 1] and dom != COMPANY else dom
            out[:] = dom
        out[k == LIGHT] = LIGHT
        if (k == COMPANY).sum() > .15 * k.size and dom != COMPANY:
            for n, a, b, c, d in label((k == COMPANY) & mask)[1]:
                if n > 20 and n > .5 * (b - a) * (d - c):
                    out[a:b, c:d] = COMPANY
        return out, []
    boxes = []
    if dom not in (GLASS, DARK, GREEN):
        lab, parts = label(((k == GLASS) | (k == DARK)) & mask)
        for m, (n, a, b, c, d) in enumerate(parts, 1):
            if n < 8 or b - a < 3 or d - c < 2:
                continue
            if n >= .5 * (b - a) * (d - c):
                boxes.append([a, b, c, d])
            elif n > .12 * mask.sum():
                out[lab == m] = GLASS
    boxes = windows(boxes, k.shape)
    for kind in KINDS:
        if kind in (-1, dom) or kind in (GLASS, DARK) and dom not in (GLASS, DARK):
            continue
        if not (k == kind).any():
            continue
        if kind == LIGHT:
            out[k == LIGHT] = LIGHT
            continue
        lab, parts = label((k == kind) & mask)
        for m, (n, a, b, c, d) in enumerate(parts, 1):
            share = n / ((b - a) * (d - c))
            edge = a == 0 or c == 0 or d == k.shape[1]
            if n >= .18 * mask.sum() or share > .6 and n >= 14 and min(b - a, d - c) >= 2 and not edge or kind == COMPANY and n >= 14 and share > .5:
                if share > .75:
                    out[a:b, c:d] = kind
                else:
                    out[lab == m] = kind
    return out, boxes


def windows(boxes, shape):
    """Panes of one window belong together; odd scraps at the edges are no windows."""
    again = True
    while again:
        again = False
        for i in range(len(boxes)):
            for j in range(i):
                a, c = boxes[i], boxes[j]
                gy, gx = max(a[0], c[0]) - min(a[1], c[1]), max(a[2], c[2]) - min(a[3], c[3])
                if gy <= 4 and gx <= 1 and -gx >= .5 * min(a[3] - a[2], c[3] - c[2]) or gy < 0 and gx <= 0:
                    boxes[j] = [min(a[0], c[0]), max(a[1], c[1]), min(a[2], c[2]), max(a[3], c[3])]
                    del boxes[i]
                    again = True
                    break
            if again:
                break
    if not boxes or shape[1] < 12:
        return []
    mid = np.median([(q[1] - q[0]) * (q[3] - q[2]) for q in boxes])
    out = []
    for a, b, c, d in boxes:
        size = (b - a) * (d - c)
        if size < .45 * mid or b - a < 4 or b == shape[0] and size < .8 * mid or (c == 0 or d == shape[1]) and d - c < 3:
            continue
        a, c, d = max(a, 1), max(c, 1), min(d, shape[1] - 1)
        if d - c >= 2 and b - a >= 3:
            out.append((a, b, c, d))
    return out


def shade_of(f, k, at):
    """Place of a company surface on the ramp of eight shades."""
    q = f.idx[(f.kind == COMPANY) & f.mask]
    return float(np.median(q) - 198) / 7 if len(q) else .5


def lights(f, big, out):
    """Blinking and burning texels keep their own entry of the palette."""
    on = big == LIGHT
    if on.any():
        idx = np.repeat(np.repeat(f.idx, 2, 0), 2, 1)
        own = on & (idx >= ANIM)
        rest = np.median(f.idx[f.kind == LIGHT]) if (f.kind == LIGHT).any() else ANIM + 5
        out[..., 3][on] = (np.where(own, idx, rest)[on] - ANIM + 1) / 255


def paint(f, k, colours, boxes, glass, ground, calm=False):
    h, w, x, y = f.grid()
    if f.flat and calm:
        big = outline(k)
    else:
        big = np.repeat(np.repeat(k, 2, 0), 2, 1)
        if f.flat:
            big = majority(big, 3)
    X, Y = np.meshgrid(np.arange(w) + x, np.arange(h) + y)
    grain = tiled(GRAIN, h, w, x, y)
    out = np.ones((h, w, 4), np.float32)
    lit = f.light()
    for m in np.unique(big):
        on = big == m
        if m in (-1, LIGHT):
            out[on] = (.2, .2, .2, 1)
            continue
        if m == WATER:
            out[on] = np.dstack([tiled(RIPPLE, h, w, x, y), np.zeros((h, w)), tiled(GLINT, h, w, x, y), np.zeros((h, w))])[on]
            continue
        c = np.array([1., 1, 1]) if m == COMPANY else np.asarray(colours[m]) * lit
        masonry = m != WARM or on.mean() > .25 or on.sum() > 2500  # Not a sign or a hatch.
        if m == WARM and not f.flat and not f.roof and not ground and masonry:  # Bricks lie flat.
            row = Y // 4
            xx = X + row % 2 * 4
            own = OWN[0][(row * 31 + xx // 9 * 17) % 4096]
            v = c * (.90 + .20 * own + .05 * grain)[..., None]
            v[..., 1:] *= (1 + .05 * (OWN[1][(row * 13 + xx // 9 * 37) % 4096] - .5))[..., None]
            v[Y % 4 == 0] *= 1.07
            mortar = (c * .30 + np.array([.66, .62, .56]) * .52 * lit) * (1 + .05 * grain)[..., None]
            v = np.where(((Y % 4 == 3) | (xx % 9 == 8))[..., None], mortar, v)
        elif f.roof and not ground and m not in (GREEN, GLASS, 0):
            row = Y // 5
            xx = X + row % 2 * 3
            own = OWN[2][(row * 29 + xx // 7 * 13) % 4096]
            v = c * (.93 + .13 * own + .04 * grain + .05 * (1 - Y % 5 / 5))[..., None]
            v[xx % 7 == 6] *= .82
            v[Y % 5 == 4] *= .66
        elif m == GREEN:
            v = c * (tiled(TURF, h, w, x, y) if f.flat or f.roof else (1 + .3 * grain)[..., None])
        elif m == GLASS and not f.flat:
            v = c * np.where((X % 8 == 7) | (Y % 12 == 11), .78, 1)[..., None]
        else:
            v = c * (1 + (.09 if f.flat else .05) * grain)[..., None]
            if ground and m == GREY and on.mean() < .3:  # Rocks keep their light and dark sides.
                form = spread(spread(spread((PAL[f.idx] @ LUM)[None])))[0] / 3.3 ** 6
                v *= np.repeat(np.repeat(np.clip(form / max(np.median(form[k == GREY]), .05), .6, 1.7), 2, 0), 2, 1)[..., None]
        if m == COMPANY:
            t = shade_of(f, k, on) * v[..., 0] + (lit - 1) * .8
            out[on] = np.dstack([np.clip(t, 0, 1)] * 3 + [np.full((h, w), .5)])[on]
        else:
            out[..., :3][on] = np.clip(v, 0, 1)[on]
    lights(f, big, out)
    frame = np.array([.80, .79, .74]) * lit
    for a, b, c, d in boxes:
        a, b, c, d = 2 * a, 2 * b, 2 * c, 2 * d
        yy, xx = np.mgrid[0:b - a, 0:d - c]
        pane = glass * (1.18 - .38 * (yy / max(b - a - 1, 1)))[..., None]
        pane[(xx + yy) % 14 < 2] *= 1.16
        if min(pane.shape[:2]) >= 6:
            pane[0] = pane[-1] = pane[:, 0] = pane[:, -1] = frame
            parts = max(2, round((d - c) / 9))
            for q in range(1, parts):
                pane[:, q * (d - c) // parts] = frame * .95
            if b - a >= 9:
                pane[(b - a) // 2] = frame * .95
        elif min(pane.shape[:2]) >= 4:
            pane[-1] = frame
        out[a:b, c:d, :3] = np.clip(pane, 0, 1)
        out[a:b, c:d, 3] = 1
    return out


def middle(v):
    return np.median(v, 0)


GRASS = []  # Colours of level ground; the same ground of another model takes exactly the same colour.


def grass_tone(idx):
    """The mean and not the middle one of a few entries of the palette, which would jump between neighbours."""
    return PAL[idx].mean(0)


def ground_colour(c):
    if GRASS:
        near = min(GRASS, key=lambda g: np.abs(g - c).max())
        if np.abs(near - c).max() < .09:
            c = near
    level = GRASS[0] @ LUM if GRASS else .25
    lift = np.clip((level / max(c @ LUM, .01)) ** .8, .72, 1.15)  # Sunny slopes stay softer than the grain of the original made them look.
    return np.clip(c * np.array([1.22, 1.30, 1.15]) * lift, 0, 1) if c[1] < .62 else c


def land(f):
    """Bare ground is one material, only rocks lie on it."""
    k, _ = plan(f, True)
    count = np.bincount(f.kind[f.mask] + 1, minlength=10)
    count[0] = 0
    dom = int(count.argmax()) - 1
    rocks = (k == GREY) & (dom == GREEN or dom == WARM)
    k[:] = dom
    k[rocks] = GREY
    c = PAL[f.idx[f.mask & ~rocks]].mean(0)
    if dom == GREEN or _kind(c[None])[0] == GREEN or dom == WARM and c[1] > .8 * c[0]:  # Dry grass is grass too.
        k[k == dom] = GREEN
        dom, c = GREEN, ground_colour(c)
    stone = middle(PAL[f.idx[f.mask & rocks]]) if (f.mask & rocks).any() else c
    return paint(f, k, {dom: c / f.light(), GREY: stone if dom != GREY else c / f.light()}, [], c, True)


def furrows(f):
    """A field: straight rows along x, level with those of the next tile, in the two main colours of the original."""
    h, w, x, y = f.grid()
    a, c = (np.arange(w) + .5 + x - 160000) / HI, (np.arange(h) + .5 + y - 160000) / HI
    side = np.hypot(f.n[0], f.n[2])
    if f.flat:
        z = np.repeat(c[:, None], w, 1)
    else:
        s = max(side, .05)
        z = a[None] * f.h[2] + (f.plane + f.n[1] * c[:, None] * s) / side * f.n[2] / side
    own = f.idx[f.mask]
    kind, tone = KIND[own], PAL[own]
    crop = kind == GREEN
    if .15 < crop.mean() < .85:
        high, low = tone[crop].mean(0) * 1.12, tone[~crop].mean(0)
    else:
        lum = tone @ LUM
        high, low = tone[lum >= np.median(lum)].mean(0) * 1.06, tone[lum <= np.median(lum)].mean(0) * .94
    wave = (z * 8) % 1
    t = np.clip(1.5 - 3.2 * np.abs(wave - .5) + .5 * tiled(GRAIN, h, w, x, y), 0, 1)[..., None]
    v = (high * t + low * (1 - t)) * (1 + .10 * tiled(GRAIN, h, w, x + 77, y + 33))[..., None] * f.light()
    return np.dstack([np.clip(v, 0, 1), np.ones((h, w))]).astype(np.float32)


TARMAC = np.array([.285, .285, .30])


def street(f):
    """The tarmac has one colour everywhere and so has a pavement."""
    mean = PAL[f.idx[f.mask]].mean(0)
    return np.full(f.idx.shape, GREY), {GREY: TARMAC if mean @ LUM < .36 else mean * 1.08}


def flowers(f, k, chart):
    """Every bright dot in the grass of the original is a flower at the same place."""
    c = PAL[f.idx]
    hi, lo = c.max(-1), c.min(-1)
    bloom = f.mask & (k == GREEN) & ~np.isin(f.kind, (GREEN, WATER, COMPANY, LIGHT)) & (hi > .5) & ((hi - lo > .3) | (lo > .6))
    if not .001 < bloom.mean() < .06:
        return
    big = np.repeat(np.repeat(bloom, 2, 0), 2, 1)
    chart[..., :3][big] = (np.repeat(np.repeat(c, 2, 0), 2, 1) * (1 + .35 * tiled(GRAIN, *f.grid())[..., None])).clip(0, 1)[big]


# Lines of the two stadiums on their four tiles, in texels of the plan: boxes x0, y0, x1, y1 and circles x, y, radius.
PITCH = {
    'house-20/': ([(43, 33, 104, 124), (43, 33, 104, 78.5), (58, 33, 89, 48), (58, 109, 89, 124)], [(73.5, 78.5, 11.5)]),
    'house-32/': ([(31, 11, 121, 151)] + [(31, 11, 121, y) for y in (31, 51, 71, 91, 111, 131)], []),
}


def pitch(f, lines, grass):
    """Mown grass with clean lines."""
    h, w, x, y = f.grid()
    X, Y = np.meshgrid((np.arange(w) + .5) / 2, (np.arange(h) + .5) / 2)
    far = np.full((h, w), 99.)
    for x0, y0, x1, y1 in lines[0]:
        dx, dy = np.abs(X - (x0 + x1) / 2) - (x1 - x0) / 2, np.abs(Y - (y0 + y1) / 2) - (y1 - y0) / 2
        far = np.minimum(far, np.abs(np.where((dx > 0) & (dy > 0), np.hypot(dx, dy), np.maximum(dx, dy))))
    for x0, y0, r in lines[1]:
        far = np.minimum(far, np.abs(np.hypot(X - x0, Y - y0) - r))
    x0, y0, x1, y1 = lines[0][0]
    inside = (X > x0) & (X < x1) & (Y > y0) & (Y < y1)
    mown = np.where(inside, np.where((Y - y0) // 7.6 % 2 < 1, 1.12, .98), .86)
    v = grass * tiled(TURF, h, w, x, y) * mown[..., None]
    t = np.clip(1.4 - far, 0, 1)[..., None] * .92
    return np.dstack([np.clip(v * (1 - t) + np.array([.90, .93, .88]) * t, 0, 1), np.ones((h, w))]).astype(np.float32)


def crowd(f):
    """People in rows on the steps of a stand, in the colours that the original picture has there."""
    c = PAL[f.idx]
    hi, lo = c.max(-1), c.min(-1)
    kinds = np.bincount(f.kind[f.mask] + 1, minlength=10) / f.mask.sum()
    if f.flat or f.mask.sum() < 1500 or -(kinds[kinds > 0] * np.log(kinds[kinds > 0])).sum() < 1.3:
        return None
    people = f.mask & (hi - lo > .4 * hi) & (hi > .18) & ((f.kind != WARM) | (hi > .7))
    rows, columns = np.nonzero(people.mean(1) > .12)[0], np.nonzero(people.mean(0) > .1)[0]
    if len(rows) < 6 or len(columns) < 20:
        return None
    h, w, x, y = f.grid()
    top, bottom, left, right = rows[0] * 2, rows[-1] * 2 + 2, columns[0] * 2, columns[-1] * 2 + 2
    lit = np.clip(f.light() * middle(c[people]).max() / .62, .6, 1.1)
    v = np.array([.78, .78, .76]) * lit * (1 + .05 * tiled(GRAIN, h, w, x, y))[..., None]
    X, Y = np.meshgrid(np.arange(w) - left, np.arange(h) - top)
    inside = (X >= 0) & (X < right - left) & (Y >= 0) & (Y < bottom - top)
    row, step = Y // 8, Y % 8
    v[inside] = (np.array([.50, .50, .50]) * lit * np.where(step == 7, .62, np.where(step == 6, 1.25, .8))[..., None])[inside]
    xx = X + row % 2 * 3
    seat, across = xx // 6, xx % 6
    own = OWN[0][(row * 31 + seat * 17) % 4096]
    taken = inside & (own < .88)
    shirts = c[people]
    shirts = shirts[np.argsort(shirts @ LUM)][len(shirts) // 5:]
    pick = shirts[(OWN[1][(row * 13 + seat * 37) % 4096] * len(shirts)).astype(int) % len(shirts)] * 1.12
    skin = np.array([.87, .66, .52]) * lit * (.72 + .36 * OWN[2][(row * 29 + seat * 11) % 4096])[..., None]
    body = taken & (step >= 3) & (step <= 6) & (across >= 1) & (across <= 4)
    head = taken & (step >= 1) & (step <= 2) & (across >= 2) & (across <= 3)
    v[body] = pick[body]
    v[head] = skin[head]
    return np.dstack([np.clip(v, 0, 1), np.ones((h, w))]).astype(np.float32)


def building(F, ground, road=False, calm=False, lines=None, stand=False):
    pool, plans = {}, []
    for f in F:
        plans.append(plan(f, ground))
        f.cls = 'f' if f.flat else 'r' if f.roof else 'w'
        for m in np.unique(f.kind[f.mask]):
            pool.setdefault((f.cls, m), []).append(PAL[f.idx[(f.kind == m) & f.mask]])
    mids = {}
    for q, v in pool.items():
        if q[0] == 'f' or q[1] not in (WARM, GREEN, GREY):
            mids[q] = middle(np.concatenate(v))
            continue
        tones = sorted(((float(middle(a) @ LUM), len(a), tuple(middle(a))) for a in v))
        total, run = sum(t[1] for t in tones), 0
        for _, n, c in tones:
            run += n
            if run >= .65 * total:
                mids[q] = np.array(c)
                break
    every = {m: middle(np.concatenate([a for q, v in pool.items() if q[1] == m for a in v])) for m in {q[1] for q in pool}}
    glass = every.get(GLASS, np.array([.33, .36, .55]))
    out = []
    for f, (k, boxes) in zip(F, plans):
        people = crowd(f) if stand else None
        if people is not None:
            out.append(people)
            continue
        colours = {}
        for m in np.unique(k):
            on = (f.kind == m) & f.mask
            own = None if not on.any() else grass_tone(f.idx[on]) if m == GREEN and (f.flat or ground) else middle(PAL[f.idx[on]])
            base = mids.get((f.cls, m), every.get(m, np.array([.5, .5, .5])))
            colours[m] = base if own is None or np.abs(own - base).max() < (.22 if f.flat or m not in (WARM, GREEN, GREY) else .3 if f.mask.sum() < 60 else .5) else own
            if m == GREEN and (f.flat or ground):
                colours[m] = ground_colour(colours[m])
        if road and f.flat and (f.kind[f.mask] == GREY).mean() > .7:
            k, colours = street(f)
        if lines and ground and f.flat and (f.kind == GREEN).mean() > .3 and (PAL[f.idx][f.mask].min(-1) > .55).mean() > .02:
            out.append(pitch(f, lines, ground_colour(PAL[f.idx[(f.kind == GREEN) & (PAL[f.idx].max(-1) < .5)]].mean(0))))
            continue
        out.append(paint(f, k, colours, boxes, glass, ground, calm and ground))
        if calm and ground and f.flat:
            flowers(f, k, out[-1])
    return out


def moving(F):
    pool, out = {}, []
    for f in F:
        for m in np.unique(f.kind[f.mask]):
            pool.setdefault(m, []).append(PAL[f.idx[(f.kind == m) & f.mask]])
    mid = {m: middle(np.concatenate(v)) for m, v in pool.items()}
    for f in F:
        k = f.kind.copy()
        burning = k == LIGHT
        if not (k == k.flat[0]).all():
            k = fill(k, specks(k, min(5, .2 * k.size)))
            rect = []
            for kind in np.unique(k):
                for n, a, b, c, d in label((k == kind) & f.mask)[1]:
                    if n > .62 * (b - a) * (d - c) and n < .6 * k.size:
                        rect.append((n, a, b, c, d, kind))
            for n, a, b, c, d, kind in sorted(rect, reverse=True):
                k[a:b, c:d] = kind
            k[burning] = LIGHT
        big = majority(np.repeat(np.repeat(k, 2, 0), 2, 1), 1)
        h, w = big.shape
        chart = np.ones((h, w, 4), np.float32)
        lit = 1 + (f.light() - 1) * .5
        for m in np.unique(big):
            on = big == m
            if m == COMPANY:
                chart[on] = (*[np.clip(shade_of(f, k, on) + (lit - 1) * .5, 0, 1)] * 3, .5)
                continue
            if m == WATER:  # Foam around a hull.
                chart[on] = (.6, 0, .5, 0)
                continue
            here = (f.kind == m) & f.mask
            own = middle(PAL[f.idx[here]]) if here.any() else mid.get(m, np.array([.4, .4, .4]))
            v = np.tile((.5 * own + .5 * mid.get(m, own)) * lit, (h, w, 1))
            if m == GLASS and not f.flat:
                v *= (1.12 - .25 * (np.arange(h) / max(h - 1, 1)))[:, None, None]
            chart[..., :3][on] = np.clip(v, 0, 1)[on]
        lights(f, big, chart)
        out.append(chart)
    return out


def tree(F):
    tones = [middle(PAL[f.idx[f.mask]]) for f in F]
    leaf = np.median([t for t in tones if t[1] > t[0] * .9 and t[1] > t[2]] or tones, 0)
    out = []
    for f, t in zip(F, tones):
        h, w, x, y = f.grid()
        wood = np.abs(t / max(t.sum(), .01) - leaf / max(leaf.sum(), .01)).sum() > .22
        c = t if wood else .82 * leaf + .25 * t
        spots = np.repeat(np.repeat(GRAIN[y // 2 % 512:][:h // 2 + 1, x // 3 % 512:][:, :w // 3 + 1], 2, 0), 3, 1)[:h, :w]
        g = 1 + (.16 * np.repeat(GRAIN[7, x % 512:][:w][None], h, 0) if wood else .34 * spots)
        out.append(np.dstack([np.clip(c * g[..., None], 0, 1), np.ones((h, w))]).astype(np.float32))
    return out


def charts(pack, name, part):
    """New picture of every face: triangles, chart and the texel coordinates of their corners."""
    T = pack.part(name, part)
    groups, n = faces(T)
    lost = groups.pop(-1, [])
    F = [Face(T, ks, n[ks[0]], pack) for ks in groups.values()]
    if name.startswith('tree'):
        C = tree(F)
    elif name.startswith(('scenery-field', 'terrain-4')):
        C = [furrows(f) for f in F]
    elif name.startswith(('terrain', 'scenery-ro')):
        C = [land(f) for f in F]
    elif name.startswith(MOVING) and part == 'body':
        C = moving(F)
    else:
        C = building(F, part != 'body' or name.startswith(WAYS) and not name.startswith(('rail-depot', 'rail-station', 'rail-waypoint', 'road-depot', 'road-waypoint')), name.startswith(('road-', 'crossing')),
                     name.startswith(('house', 'industry', 'station', 'airport', 'object')), next((v for q, v in PITCH.items() if name.startswith(q)), None),
                     name.startswith(tuple(PITCH)))
    out = []
    for f, c in zip(F, C):
        special = c[..., 3] < .75  # Numbers, not colours: the graphics card must read them back unchanged.
        v = c[..., :3][special]
        c[..., :3][special] = np.where(v <= .0031308, v * 12.92, 1.055 * np.maximum(v, 1e-6) ** (1 / 2.4) - .055)
        c = np.round(c * 255).astype(np.uint8)
        uv = f.uv(c)
        if (c == c[:1, :1]).all():  # One colour needs one block.
            c, uv = c[:1, :1].repeat(4, 0).repeat(4, 1), np.full(uv.shape, 2.)
        out.append((f.ks, c, uv))
    if lost:
        out.append((lost, np.full((4, 4, 4), 255, np.uint8), np.full((len(lost), 3, 2), 2.)))
    return T, out


def prepare(pack):
    for name in pack.models:
        if re.fullmatch(r'terrain-\d+-\d+/0', name):
            T = pack.part(name, 'body')
            u, v = T[..., 3] * pack.width, T[..., 4] * pack.height
            idx = pack.atlas[int(np.floor(v.min())):int(np.ceil(v.max())), int(np.floor(u.min())):int(np.ceil(u.max()))]
            on = KIND[idx] == GREEN
            if on.mean() > .3:
                GRASS.append(grass_tone(idx[on]))
