"""Close-up and animation-pose renders of the A320 (render.py's perspective shots are framed for the
777's size). usage: blender -b Aircraft/A320_200/out/A320_200.blend -P Aircraft/A320_200/closeups.py -- <out_dir> [shots...]
Camera positions are given in the build frame (x aft, y right, z up) and converted to Blender's."""
import math, sys, pathlib
import bpy
from mathutils import Vector, Euler

args = sys.argv[sys.argv.index('--') + 1:]
out = pathlib.Path(args[0]); out.mkdir(parents=True, exist_ok=True)
want = args[1:]
sc = bpy.context.scene
sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
sc.view_settings.view_transform = 'AgX'
world = bpy.data.worlds.new('Sky'); sc.world = world; world.use_nodes = True
world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.55, 0.65, 0.8, 1)
world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.6
sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
sun.data.energy = 4.0
sun.rotation_euler = Euler((math.radians(50), math.radians(10), math.radians(140)))
sc.collection.objects.link(sun)
bpy.ops.mesh.primitive_plane_add(size=300, location=(-18, 0, 0))
gm = bpy.data.materials.new('Ground'); gm.use_nodes = True
gm.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.3, 0.31, 0.32, 1)
ground = bpy.context.object
ground.data.materials.append(gm)
cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); sc.collection.objects.link(cam); sc.camera = cam
arm = [o for o in sc.objects if o.type == 'ARMATURE'][0]
B = lambda p: Vector((-p[0], -p[1], p[2]))

def pose(action, frame):
    for pb in arm.pose.bones: pb.matrix_basis.identity()   # bones a clip does not key keep the last pose
    ad = arm.animation_data or arm.animation_data_create()
    ad.action = bpy.data.actions[action] if action else None
    if action and hasattr(ad, 'action_slot') and ad.action_slot is None and len(ad.action.slots):
        ad.action_slot = ad.action.slots[0]
    sc.frame_set(frame)
    if not action:
        for pb in arm.pose.bones: pb.matrix_basis.identity()

def shoot(name, loc, look, lens=35, res=(1600, 900), action=None, frame=0, ortho=None):
    if want and name not in want: return
    ground.hide_render = ortho is not None or loc[2] < 0
    cam.data.type = 'ORTHO' if ortho else 'PERSP'
    if ortho: cam.data.ortho_scale = ortho
    pose(action, frame)
    cam.location = B(loc)
    cam.rotation_euler = (B(look) - B(loc)).to_track_quat('-Z', 'Y').to_euler()
    cam.data.lens = lens; cam.data.clip_end = 1000
    sc.render.resolution_x, sc.render.resolution_y = res
    sc.render.filepath = str(out / f'{name}.png')
    bpy.ops.render.render(write_still=True)
    print('wrote', sc.render.filepath)

shoot('c_nose', (-14, -9, 5.5), (2.5, 0, 4.4), lens=50)
shoot('c_gear', (13, -11, 1.2), (17.5, -3.5, 1.4), lens=30)
shoot('c_nosegear', (2.5, -5, 0.9), (5.0, 0, 1.3), lens=30)
shoot('c_engine', (6.5, -11, 2.3), (12.5, -5.7, 1.9), lens=35)
shoot('c_tail', (44, -14, 7.5), (34, 0, 6.5), lens=40)
shoot('c_tip', (17.5, -21, 6.5), (21.3, -16.5, 4.3), lens=35)
shoot('c_belly', (17, -9, -0.2 + 0.6), (16, 0, 1.8), lens=24)
shoot('a_flaps_full', (30, -26, 14), (18, -8, 3.5), lens=35, action='Flaps', frame=100)
shoot('a_flaps_rear', (34, -10, 3.2), (18, -9, 3.2), lens=35, action='Flaps', frame=100)
shoot('a_flaps_rear0', (34, -10, 3.2), (18, -9, 3.2), lens=35, action='Flaps', frame=0)
shoot('a_flaps_low', (8, -16, 1.0), (17, -8, 3.2), lens=30, action='Flaps', frame=100)
shoot('a_spoilers', (30, -26, 14), (18, -8, 3.5), lens=35, action='Spoilers', frame=100)
shoot('a_gear_mid', (12, -14, 1.0), (14, 0, 2.0), lens=28, action='Gear', frame=50)
shoot('a_gear_up', (12, -14, 0.6), (14, 0, 2.0), lens=28, action='Gear', frame=100)
shoot('a_aileronL', (26, -20, 8), (19, -14.5, 4), lens=35, action='AileronL', frame=100)
shoot('a_aileronR_side', (26, -20, 8), (19, -14.5, 4), lens=35, action='AileronR', frame=100)
shoot('a_elevator', (44, -10, 9), (35, -2, 5), lens=35, action='Elevator', frame=100)
shoot('a_rudder', (44, -10, 9), (35, -2, 7), lens=35, action='Rudder', frame=100)
shoot('o_gear_up_side', (11, -60, 2.5), (11, 0, 2.5), ortho=20, action='Gear', frame=100)
shoot('o_gear_up_below', (11, 0.0, -60), (11, 0.01, 2), ortho=20, action='Gear', frame=100)
shoot('o_gear_down_below', (11, 0.0, -60), (11, 0.01, 2), ortho=20, action='Gear', frame=0)
shoot('o_gear_mid_front', (-60, 0, 2.5), (0, 0, 2.5), ortho=12, action='Gear', frame=50)
