"""Close-up and animation stills of the 737-800 for checking (cameras placed for its size).

usage: blender -b Aircraft/B737_800/out/B737_800.blend -P Aircraft/B737_800/closeups.py -- <out_dir> [names...]
Blender frame: x forward (nose at 0, tail at -38), y left, z up; the right wing is -y.
"""
import math, sys, pathlib
import bpy
from mathutils import Vector, Euler

args = sys.argv[sys.argv.index('--') + 1:]
out = pathlib.Path(args[0]); out.mkdir(parents=True, exist_ok=True)
only = args[1:]
sc = bpy.context.scene
sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
sc.view_settings.view_transform = 'AgX'
arm = next(o for o in sc.objects if o.type == 'ARMATURE')
ad = arm.animation_data or arm.animation_data_create()
world = bpy.data.worlds.new('Sky'); sc.world = world; world.use_nodes = True
sky = world.node_tree.nodes.new('ShaderNodeTexSky')
try:
    sky.sky_type = 'NISHITA'; sky.sun_elevation = math.radians(35); sky.sun_rotation = math.radians(140)
except Exception:
    pass
world.node_tree.links.new(sky.outputs['Color'], world.node_tree.nodes['Background'].inputs['Color'])
world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.35
sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
sun.data.energy = 4.0
sun.rotation_euler = Euler((math.radians(50), math.radians(10), math.radians(140)))
sc.collection.objects.link(sun)
bpy.ops.mesh.primitive_plane_add(size=300, location=(-19, 0, 0))
ground = bpy.context.object
gm = bpy.data.materials.new('Ground'); gm.use_nodes = True
gm.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.32, 0.33, 0.34, 1)
ground.data.materials.append(gm)
cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); sc.collection.objects.link(cam); sc.camera = cam
sc.render.resolution_x, sc.render.resolution_y = 1600, 900


def pose(clip, p):
    ad.action = None
    for pb in arm.pose.bones:
        pb.matrix_basis.identity()
    if clip:
        act = bpy.data.actions[clip]
        ad.action = act
        if hasattr(ad, 'action_slot') and act.slots and ad.action_slot is None:
            ad.action_slot = act.slots[0]
        sc.frame_set(round(p * 100))
    else:
        sc.frame_set(0)


def shoot(name, loc, look, lens=35, clip=None, p=0.0, ortho=None, hide_ground=False):
    if only and not any(name.startswith(o) for o in only):
        return
    pose(clip, p)
    ground.hide_render = hide_ground
    cam.location = Vector(loc)
    cam.rotation_euler = (Vector(look) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    cam.data.type = 'ORTHO' if ortho else 'PERSP'
    if ortho: cam.data.ortho_scale = ortho
    cam.data.lens = lens
    sc.render.filepath = str(out / f'{name}.png')
    bpy.ops.render.render(write_still=True)
    print('wrote', sc.render.filepath)


shoot('c_gear', (-12, -9, 1.4), (-18, -1.5, 1.4), lens=24)
shoot('c_engine', (-8, -9, 2.2), (-14.5, -4.8, 1.6), lens=30)
shoot('c_nose', (6, -7, 3.6), (-3, 0, 3.0), lens=35)
shoot('c_tail', (-45, -12, 7), (-36, 0, 5), lens=30)
shoot('c_wingtip', (-30, -24, 6.5), (-24, -16.5, 4.5), lens=30)
shoot('c_below', (-17, -6, -0.0), (-17, 0, 3), lens=18, hide_ground=True)
shoot('c_rear', (-50, -16, 4), (-30, 0, 3), lens=35)
for p in (0.0, 0.375, 1.0):
    shoot(f'a_flaps_{int(p*100):03d}', (-32, -20, 5.5), (-21, -9, 2.6), lens=32, clip='Flaps', p=p)
for p in (0.0, 1.0):
    shoot(f'a_spoilers_{int(p*100):03d}', (-30, -16, 10), (-21, -8, 2.5), lens=32, clip='Spoilers', p=p)
for p in (0.0, 0.3, 0.6, 1.0):
    shoot(f'a_gear_{int(p*100):03d}', (2, -14, 0.8), (-12, 0, 1.6), lens=26, clip='Gear', p=p)
for p in (0.0, 1.0):
    shoot(f'a_ctl_{int(p*100):03d}', (-48, -14, 9), (-32, -4, 4.5), lens=30, clip='Elevator', p=p)
    shoot(f'a_rud_{int(p*100):03d}', (-48, -14, 9), (-32, -4, 4.5), lens=30, clip='Rudder', p=p)
    shoot(f'a_ailR_{int(p*100):03d}', (-30, -22, 4.5), (-23, -13, 3.0), lens=35, clip='AileronR', p=p)
for p in (0.0, 1.0):
    shoot(f'b_belly_{int(p*100):03d}', (-17, -3.5, -6), (-17.5, -0.5, 1.5), lens=24, clip='Gear', p=p, hide_ground=True)
