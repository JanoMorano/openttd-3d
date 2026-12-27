# GPL-2.0-only. Blender scene whose camera sees exactly what OpenTTD draws.
#
#   Blender -b --python openttd_scene.py -- <reference dir> <start.obj> <out.blend>
#
# Units are catalog trace units: a tile is 16 x 16, one height level is 8.
# OBJ is y-up; Blender imports it as X = x, Y = -z, Z = y, so the tile spans
# X 0..16 and Y -16..0. OpenTTD's projection is screen = (2x - 2z, x + z - y):
# an orthographic view along catalog (1, 2, 1) with screen x stretched by
# 2*sqrt(2) and screen y by sqrt(3) per unit. The camera frame is the reference
# frame and its pixels are 1 : 1.633 tall, so a 4x render matches the sprite.
import bpy, json, math, os, sys
from mathutils import Matrix, Vector

ref_dir, start_obj, out_blend = sys.argv[sys.argv.index('--') + 1:][:3]
frame = json.load(open(os.path.join(ref_dir, 'reference.json')))
SX, SY = 2 * math.sqrt(2), math.sqrt(3)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
model = bpy.data.collections.new('model'); scene.collection.children.link(model)
guides = bpy.data.collections.new('reference'); scene.collection.children.link(guides)

def blender(v):  # catalog (x, y, z) -> Blender (X, Y, Z)
    return Vector((v[0], -v[2], v[1]))

# Start shape: every OBJ object goes into the "model" collection.
if start_obj != '-':
    before = set(bpy.data.objects)
    bpy.ops.wm.obj_import(filepath=start_obj, forward_axis='NEGATIVE_Z', up_axis='Y')
    for obj in set(bpy.data.objects) - before:
        for c in obj.users_collection: c.objects.unlink(obj)
        model.objects.link(obj)

# Tile outline and height levels as non-exported guides.
mesh = bpy.data.meshes.new('tile')
corners = [(0, 0, 0), (16, 0, 0), (16, 0, 16), (0, 0, 16)]
mesh.from_pydata([blender(c) for c in corners], [(0, 1), (1, 2), (2, 3), (3, 0)], [])
tile = bpy.data.objects.new('tile-16x16', mesh); guides.objects.link(tile)
tile.hide_render = True

# Camera: right = catalog (1,0,-1), down = (1,-1,1), toward viewer = (1,2,1).
right, down, back = Vector((1, 0, -1)).normalized(), Vector((1, -1, 1)).normalized(), Vector((1, 2, 1)).normalized()
w, h = frame['width'] / SX, frame['height'] / SY
cu = (frame['left'] + frame['width'] / 2) / SX
cv = (frame['top'] + frame['height'] / 2) / SY
centre = right * cu + down * cv
cam_data = bpy.data.cameras.new('openttd'); cam_data.type = 'ORTHO'
cam_data.ortho_scale = max(w, h); cam_data.clip_end = 1000
cam = bpy.data.objects.new('openttd-camera', cam_data); guides.objects.link(cam)
basis = [blender(right), blender(-down), blender(back)]
cam.matrix_world = Matrix((
    (basis[0].x, basis[1].x, basis[2].x, 0), (basis[0].y, basis[1].y, basis[2].y, 0),
    (basis[0].z, basis[1].z, basis[2].z, 0), (0, 0, 0, 1))) @ Matrix.Identity(4)
cam.location = blender(centre + back * 200)
scene.camera = cam
render = scene.render
render.resolution_x, render.resolution_y = frame['width'] * 4, frame['height'] * 4
render.pixel_aspect_x, render.pixel_aspect_y = 1, (SX / SY)
render.film_transparent = True
scene.render.engine = 'BLENDER_WORKBENCH'

# The native drawing behind the model, stretched over the camera frame.
image = bpy.data.images.load(os.path.join(ref_dir, 'reference.png'))
bg = cam_data.background_images.new(); bg.image = image
bg.frame_method = 'STRETCH'; bg.alpha = 0.6; bg.display_depth = 'FRONT'
cam_data.show_background_images = True

bpy.ops.wm.save_as_mainfile(filepath=out_blend)
print('SCENE', json.dumps({'camera_frame': [w, h], 'objects': len(model.objects)}))
