# GPL-2.0-only. Mesh builders for catalog shapes, in catalog trace units
# (x, y up, z); Part.link() puts the object into the "model" collection.
import bpy, bmesh, math
from mathutils import Vector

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
        obj = bpy.data.objects.new(self.name, mesh); bpy.data.collections['model'].objects.link(obj)
    def sphere(self, c, radius, n=10, m=6):
        v = [(c[0], c[1] - radius, c[2])]
        for j in range(1, m):
            p = math.pi * j / m - math.pi / 2
            v += [(c[0] + radius * math.cos(p) * math.cos(t), c[1] + radius * math.sin(p), c[2] + radius * math.cos(p) * math.sin(t))
                  for t in (2 * math.pi * i / n for i in range(n))]
        v.append((c[0], c[1] + radius, c[2])); top = len(v) - 1
        f = [(0, 1 + (i + 1) % n, 1 + i) for i in range(n)]
        for j in range(m - 2):
            a, b = 1 + j * n, 1 + (j + 1) * n
            f += [(a + i, a + (i + 1) % n, b + (i + 1) % n, b + i) for i in range(n)]
        last = 1 + (m - 2) * n
        f += [(last + i, last + (i + 1) % n, top) for i in range(n)]
        self.add(v, f)
