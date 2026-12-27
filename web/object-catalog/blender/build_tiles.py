# GPL-2.0-only. Build many shapes in one Blender run.
#   Blender -b <empty scene.blend> --python build_tiles.py -- <jobs.json>
# jobs.json: [{"parts": <expanded.json>, "blend": <out.blend>, "obj": <out.obj>}] (absolute paths)
import json, os, sys
sys.path.insert(0, os.path.dirname(__file__))
import bpy
from blender_parts import Part
for job in json.load(open(sys.argv[sys.argv.index('--') + 1])):
    model = bpy.data.collections['model']
    for obj in list(model.all_objects): bpy.data.objects.remove(obj, do_unlink=True)
    for mesh in [m for m in bpy.data.meshes if not m.users]: bpy.data.meshes.remove(mesh)
    parts = {}
    for p in json.load(open(job['parts']))['parts']:
        part = parts.setdefault(p['name'], Part(p['name']))
        for f in p['faces']: part.add([tuple(v) for v in f], [tuple(range(len(f)))])
    for name, part in parts.items():
        # shape.mjs orients the faces; keep them (link() would recalculate per loose face).
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([(x, -z, y) for x, y, z in part.verts], [], part.faces)
        obj = bpy.data.objects.new(name, mesh); model.objects.link(obj)
        if obj.name != name: raise SystemExit(f'name clash: {name} became {obj.name}')
    bpy.ops.wm.save_as_mainfile(filepath=job['blend'], copy=True)
    for obj in bpy.data.objects: obj.select_set(obj.name in model.all_objects)
    bpy.ops.wm.obj_export(filepath=job['obj'], export_selected_objects=True, forward_axis='NEGATIVE_Z', up_axis='Y',
        export_materials=False, export_uv=False, export_normals=False, apply_modifiers=True)
    print('BUILT', job['obj'], {n: len(p.faces) for n, p in parts.items()})
