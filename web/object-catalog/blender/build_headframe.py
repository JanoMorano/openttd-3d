# GPL-2.0-only. Coal-mine headframe (industry tile 1) built from scratch.
#   Blender -b <empty scene.blend> --python build_headframe.py -- <params.json> <out.blend>
# All sizes in catalog trace units (x, y up, z): tile 16 x 16, height level 8.
# Objects go into the "model" collection with outward normals.
import bpy, bmesh, json, math, sys
from mathutils import Vector

params_file, out_blend = sys.argv[sys.argv.index('--') + 1:][:2]
P = json.load(open(params_file))
model = bpy.data.collections['model']
BL = lambda x, y, z: Vector((x, -z, y))  # catalog -> Blender

class Part:
    def __init__(self, name): self.name, self.verts, self.faces = name, [], []
    def add(self, verts, faces):
        base = len(self.verts); self.verts += verts
        self.faces += [[base + i for i in f] for f in faces]
    def box(self, lo, hi):
        (x0, y0, z0), (x1, y1, z1) = lo, hi
        v = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
        self.add(v, [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)])
    def bar(self, a, b, w):
        # Square beam of half-width w from a to b.
        a, b = Vector(a), Vector(b); d = (b - a).normalized()
        r = d.cross(Vector((0, 1, 0)) if abs(d.y) < .9 else Vector((1, 0, 0))).normalized(); u = r.cross(d)
        ring = lambda c: [tuple(c + (r * sx + u * sy) * w) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        self.add(ring(a) + ring(b), [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])
    def cylinder(self, a, b, radius, n=12):
        a, b = Vector(a), Vector(b); d = (b - a).normalized()
        r = d.cross(Vector((0, 1, 0)) if abs(d.y) < .9 else Vector((1, 0, 0))).normalized(); u = r.cross(d)
        ring = lambda c: [tuple(c + (r * math.cos(t) + u * math.sin(t)) * radius) for t in (2 * math.pi * i / n for i in range(n))]
        sides = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
        self.add(ring(a) + ring(b), sides + [tuple(reversed(range(n))), tuple(range(n, 2 * n))])
    def torus(self, centre, R, r, z, n=24, m=6, stretch=1):
        # Ring in the x-y plane at depth z; stretch > 1 makes it taller than wide.
        v = []
        for i in range(n):
            t = 2 * math.pi * i / n
            for j in range(m):
                s = 2 * math.pi * j / m
                rad = R + r * math.cos(s)
                v.append((centre[0] + rad * math.cos(t), centre[1] + rad * math.sin(t) * stretch, z + r * math.sin(s)))
        self.add(v, [(i * m + j, i * m + (j + 1) % m, ((i + 1) % n) * m + (j + 1) % m, ((i + 1) % n) * m + j) for i in range(n) for j in range(m)])
    def link(self):
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata([BL(*v) for v in self.verts], [], self.faces)
        bm = bmesh.new(); bm.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(mesh); bm.free()
        obj = bpy.data.objects.new(self.name, mesh); model.objects.link(obj)

H = P['house']; x0, z0, x1, z1 = H['footprint']
plinth = Part('plinth'); o = H.get('plinth_overhang', .3); ph = H.get('plinth_height', H['floor'])
if ph > 0: plinth.box((x0 - o, 0, z0 - o), (x1 + o, ph, z1 + o))
# Optional steel stilts under a raised house: corner legs, ties and X-braces
# on all four sides from the plinth top to the floor.
stilts = Part('stilts'); S = H.get('stilts')
if S:
    lo, hi, i = ph, H['floor'], S.get('inset', .3)
    xs, zs = (x0 + i, x1 - i), (z0 + i, z1 - i)
    for x in xs:
        for z in zs: stilts.bar((x, lo, z), (x, hi, z), S['leg'])
    for a, b in (((xs[0], zs[0]), (xs[1], zs[0])), ((xs[0], zs[1]), (xs[1], zs[1])),
                 ((xs[0], zs[0]), (xs[0], zs[1])), ((xs[1], zs[0]), (xs[1], zs[1]))):
        stilts.bar((a[0], hi - .4, a[1]), (b[0], hi - .4, b[1]), S['brace'])
        if S.get('cross', True):
            stilts.bar((a[0], lo, a[1]), (b[0], hi, b[1]), S['brace'])
            stilts.bar((b[0], lo, b[1]), (a[0], hi, a[1]), S['brace'])
house = Part('house'); house.box((x0, H['floor'], z0), (x1, H['eaves'], z1))
roof = Part('roof')
# Low hipped cap: the top face is the grating the sprite shows from above.
e, k = H['eaves'], H['roof_inset']
roof.add([(x0, e, z0), (x1, e, z0), (x1, e, z1), (x0, e, z1),
          (x0 + k, H['ridge'], z0 + k), (x1 - k, H['ridge'], z0 + k), (x1 - k, H['ridge'], z1 - k), (x0 + k, H['ridge'], z1 - k)],
         [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)])

T = P['tower']; cx, hub = T['centre_x'], T['hub']
tower = Part('tower')
for z in T['frames']:
    feet, tops = [cx - T['foot_half'], cx + T['foot_half']], [cx - T['top_half'], cx + T['top_half']]
    for f, t in zip(feet, tops): tower.bar((f, T['base'], z), (t, hub, z), T['leg'])
    for level in T['ties']:  # horizontal ties and X-braces between the legs
        q = (level - T['base']) / (hub - T['base'])
        l, r = [f + (t - f) * q for f, t in zip(feet, tops)]
        tower.bar((l, level, z), (r, level, z), T['brace'])
    levels = [T['base']] + T['ties']
    for lo, hi in zip(levels, levels[1:]):
        q0, q1 = [(y - T['base']) / (hub - T['base']) for y in (lo, hi)]
        at = lambda q, i: feet[i] + (tops[i] - feet[i]) * q
        tower.bar((at(q0, 0), lo, z), (at(q1, 1), hi, z), T['brace'])
for level in T['ties'] + [hub - 1]:  # cross beams joining the two frames
    q = (level - T['base']) / (hub - T['base'])
    for i in (0, 1):
        u = [cx - T['foot_half'], cx + T['foot_half']][i] + ([cx - T['top_half'], cx + T['top_half']][i] - [cx - T['foot_half'], cx + T['foot_half']][i]) * q
        tower.bar((u, level, T['frames'][0]), (u, level, T['frames'][1]), T['brace'])

W = P['wheels']
rim, spoke, axle = Part('wheel-rim'), Part('wheel-spoke'), Part('wheel-axle')
for z in W['planes']:
    rim.torus((cx, hub), W['radius'], W['rim'], z, stretch=W.get('stretch', 1))
    for i in range(W['spokes']):
        t = 2 * math.pi * (i / W['spokes'] + W.get('turn', 0))
        spoke.bar((cx, hub, z), (cx + W['radius'] * math.cos(t), hub + W['radius'] * math.sin(t) * W.get('stretch', 1), z), W['spoke'])
axle.cylinder((cx, hub, W['planes'][0] - .6), (cx, hub, W['planes'][1] + .6), W['axle'])

R = P['ropes']; rope = Part('rope')
for z, dy in zip(R.get('planes', W['planes']), R.get('end_dy', [0, 0])):
    rope.cylinder((cx + R['start_dx'], hub + W['radius'] * W.get('stretch', 1) + R['start_dy'], z), (R['end'][0], R['end'][1] + dy, z), R['radius'], 8)

parts = [p for p in (plinth, stilts, house, roof, tower, rim, spoke, axle, rope) if p.faces]
for part in parts: part.link()
bpy.ops.wm.save_as_mainfile(filepath=out_blend)
print('BUILT', {p.name: len(p.faces) for p in parts})
