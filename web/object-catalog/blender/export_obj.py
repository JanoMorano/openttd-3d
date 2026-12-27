# GPL-2.0-only. Blender -b <scene.blend> --python export_obj.py -- <out.obj> [mask.png]
# Exports the "model" collection as y-up OBJ in trace units. With a second
# argument it also renders the camera view's silhouette for the alignment check.
import bpy, sys
args = sys.argv[sys.argv.index('--') + 1:]
for obj in bpy.data.objects: obj.select_set(obj.name in bpy.data.collections['model'].all_objects)
bpy.ops.wm.obj_export(filepath=args[0], export_selected_objects=True, forward_axis='NEGATIVE_Z', up_axis='Y',
    export_materials=False, export_uv=False, export_normals=False, apply_modifiers=True)
if len(args) > 1:
    shading = bpy.context.scene.display.shading
    shading.light, shading.color_type, shading.single_color = 'FLAT', 'SINGLE', (1, 1, 1)
    bpy.context.scene.render.filepath = args[1]
    bpy.ops.render.render(write_still=True)
