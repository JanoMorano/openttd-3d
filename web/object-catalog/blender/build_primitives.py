# GPL-2.0-only. Generic shape from primitives in a JSON file.
#   Blender -b <empty scene.blend> --python build_primitives.py -- <params.json> <out.blend>
# {"parts": [{"name": "wall", "type": "box", "lo": [x,y,z], "hi": [x,y,z]},
#            {"name": "roof", "type": "gable", "lo": [...], "hi": [...], "axis": "x"|"z", "ridge": y},
#            {"name": "stack", "type": "cyl", "a": [...], "b": [...], "r": 1, "n": 12},
#            {"name": "shed", "type": "lean", "lo": [...], "hi": [...], "side": "z0", "ridge": y},
#            {"name": "beam", "type": "bar", "a": [...], "b": [...], "w": .2}]}
# Units are catalog trace units in tile coordinates; parts sharing a name
# become one object (and one catalog part).
import json, os, sys
sys.path.insert(0, os.path.dirname(__file__))
from blender_parts import Part
import bpy

params_file, out_blend = sys.argv[sys.argv.index('--') + 1:][:2]
P = json.load(open(params_file))
objects = {}
for p in P['parts']:
    part = objects.setdefault(p['name'], Part(p['name']))
    t = p['type']
    if t == 'box': part.box(p['lo'], p['hi'])
    elif t == 'cyl': part.cylinder(p['a'], p['b'], p['r'], p.get('n', 12))
    elif t == 'bar': part.bar(p['a'], p['b'], p['w'])
    elif t == 'gable':
        (x0, y0, z0), (x1, y1, z1), r = p['lo'], p['hi'], p['ridge']
        if p.get('axis', 'x') == 'x':  # ridge runs along x at mid z
            zm = (z0 + z1) / 2
            v = [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1), (x0, r, zm), (x1, r, zm)]
            f = [(0, 3, 2, 1), (0, 1, 5, 4), (2, 3, 4, 5), (0, 4, 3), (1, 2, 5)]
        else:
            xm = (x0 + x1) / 2
            v = [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1), (xm, r, z0), (xm, r, z1)]
            f = [(0, 3, 2, 1), (0, 4, 5, 3), (1, 2, 5, 4), (0, 1, 4), (2, 3, 5)]
        part.add(v, f)
        if y1 > y0: part.box((x0, y0, z0), (x1, y1, z1))
    elif t == 'lean':  # single slope, high edge on side x0|x1|z0|z1 at y = ridge
        (x0, y0, z0), (x1, y1, z1), r, side = p['lo'], p['hi'], p['ridge'], p.get('side', 'z0')
        h = {'x0': (r, y1, y1, r), 'x1': (y1, r, r, y1), 'z0': (r, r, y1, y1), 'z1': (y1, y1, r, r)}[side]
        # corners (x0,z0) (x1,z0) (x1,z1) (x0,z1) on the base, then raised by h
        c = [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]
        v = [(x, y1, z) for x, z in c] + [(x, hh, z) for (x, z), hh in zip(c, h)]
        part.add(v, [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])
        if y1 > y0: part.box((x0, y0, z0), (x1, y1, z1))
    elif t == 'mesh':  # faces already expanded by shape.mjs
        for f in p['faces']: part.add([tuple(v) for v in f], [tuple(range(len(f)))])
    else: raise ValueError(t)
for part in objects.values(): part.link()
bpy.ops.wm.save_as_mainfile(filepath=out_blend)
print('BUILT', {n: len(p.faces) for n, p in objects.items()})
