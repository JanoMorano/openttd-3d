# GPL-2.0-only. Blender -b <in.blend> --python edit_parts.py -- <edits.json> <out.blend>
# Edits are in catalog trace units (x, y up, z) per object of the "model" collection:
#   {"1-tower": {"scale": [1, 1.1, 1], "pivot": "bottom", "move": [0, 2, 0]}}
# Scale is about the object's bounds centre ("centre") or its base ("bottom").
# "*" applies to every object after its own edit; "floor" clamps y from below.
import bpy, json, sys
from mathutils import Vector
edits_file, out_blend = sys.argv[sys.argv.index('--') + 1:][:2]
edits = json.load(open(edits_file))
to_cat = lambda v: Vector((v.x, v.z, -v.y))
to_bl = lambda c: Vector((c.x, -c.z, c.y))
def apply(obj, edit):
    world = [obj.matrix_world @ v.co for v in obj.data.vertices]
    cat = [to_cat(v) for v in world]
    lo = Vector([min(c[k] for c in cat) for k in range(3)]); hi = Vector([max(c[k] for c in cat) for k in range(3)])
    pivot = (lo + hi) / 2
    if edit.get('pivot') == 'bottom': pivot.y = lo.y
    s, m = Vector(edit.get('scale', [1, 1, 1])), Vector(edit.get('move', [0, 0, 0]))
    inv = obj.matrix_world.inverted()
    for v, c in zip(obj.data.vertices, cat):
        d = c - pivot
        p = pivot + Vector((d.x * s.x, d.y * s.y, d.z * s.z)) + m
        if 'floor' in edit: p.y = max(p.y, edit['floor'])
        v.co = inv @ to_bl(p)
    obj.data.update()

for obj in bpy.data.collections['model'].all_objects:
    if obj.type != 'MESH': continue
    for edit in [e for e in (edits.get(obj.name), edits.get('*')) if e]:
        apply(obj, edit)
bpy.ops.wm.save_as_mainfile(filepath=out_blend)
print('EDITED', sorted(k for k in edits if k in bpy.data.objects or k == '*'))


