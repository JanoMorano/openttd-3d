# GPL-2.0-only. Power-station transformer yard (industry tile 10) built from scratch.
#   Blender -b <empty scene.blend> --python build_substation.py -- <params.json> <out.blend>
import json, math, os, sys
sys.path.insert(0, os.path.dirname(__file__))
from blender_parts import Part
import bpy

params_file, out_blend = sys.argv[sys.argv.index('--') + 1:][:2]
P = json.load(open(params_file))
I, G, T = P['insulators'], P['gantry'], P['transformers']
ceramic, caps, steel, lattice, wire, body = (Part(n) for n in ('ceramic', 'cap', 'steel', 'lattice', 'conductor', 'transformer'))

# Insulator stacks: a thin core with a disc every pitch, a ball cap on top.
for u in I['x']:
    for v in I['z']:
        ceramic.cylinder((u, 0, v), (u, I['height'], v), I['core'], 8)
        y = I['pitch'] / 2
        while y < I['height']:
            ceramic.cylinder((u, y - I['disc_t'], v), (u, y + I['disc_t'], v), I['disc'], 10)
            y += I['pitch']
        caps.sphere((u, I['height'] + I['cap'] * .7, v), I['cap'])
        steel.bar((u, I['height'], v), (u, G['top'], v), G['post'])

# Lattice gantry: beams along x on each row, cross beams along z, X-bracing in every bay.
xs, zs, levels = I['x'], I['z'], G['levels'] + [G['top']]
for v in zs:
    for y in levels: steel.bar((xs[0], y, v), (xs[-1], y, v), G['beam'])
    for a, b in zip(xs, xs[1:]):
        for lo, hi in zip([I['height']] + levels, levels):
            lattice.bar((a, lo, v), (b, hi, v), G['brace']); lattice.bar((b, lo, v), (a, hi, v), G['brace'])
for u in xs:
    for y in levels: steel.bar((u, y, zs[0]), (u, y, zs[-1]), G['beam'])
    for lo, hi in zip(levels, levels[1:]):
        lattice.bar((u, lo, zs[0]), (u, hi, zs[-1]), G['brace']); lattice.bar((u, hi, zs[0]), (u, lo, zs[-1]), G['brace'])
# Conductors hang from the top beams down to the transformer bushings.
for u in xs[1:-1]:
    for v in zs:
        wire.bar((u, G['top'], v), (T['x'] + T['size'][0] / 2, T['height'] + 2, (zs[0] + zs[-1]) / 2), G['wire'])

# Optional conductor loops above the top beams: [x0, x1, z, rise] each, a
# half-ellipse in the x-y plane from the top beam up and back down.
for x0, x1, z, rise in G.get('loops', []):
    pts = [((x0 + x1) / 2 - (x1 - x0) / 2 * math.cos(math.pi * i / 8), G['top'] + rise * math.sin(math.pi * i / 8), z) for i in range(9)]
    for a, b in zip(pts, pts[1:]): wire.bar(a, b, G['wire'])

# Transformer tanks with a domed top.
for k, z in enumerate(T['z']):
    x0, z0 = T['x'], z; x1, z1 = x0 + T['size'][0], z0 + T['size'][1]
    body.box((x0, 0, z0), (x1, T['height'], z1))
    body.cylinder(((x0 + x1) / 2, T['height'], (z0 + z1) / 2), ((x0 + x1) / 2, T['height'] + T['dome'], (z0 + z1) / 2), min(T['size']) / 2, 12)

parts = (ceramic, caps, steel, lattice, wire, body)
for part in parts: part.link()
bpy.ops.wm.save_as_mainfile(filepath=out_blend)
print('BUILT', {p.name: len(p.faces) for p in parts})
