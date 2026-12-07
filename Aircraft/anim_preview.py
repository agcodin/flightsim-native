"""Renders stills of an aircraft's animation clips, for checking them.

usage: blender -b <file.blend> -P Aircraft/anim_preview.py -- <out_dir> [video]
Writes <clip>_<frame>.png for a few positions of each clip; with 'video', also clips.mp4 that
runs every clip forward and back.
"""
import math, sys, pathlib
import bpy
from mathutils import Vector, Euler

args = sys.argv[sys.argv.index('--') + 1:]
out = pathlib.Path(args[0]); out.mkdir(parents=True, exist_ok=True)
video = 'video' in args[1:]
sc = bpy.context.scene
sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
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
bpy.ops.mesh.primitive_plane_add(size=600, location=(-37, 0, 0))
gm = bpy.data.materials.new('Ground'); gm.use_nodes = True
gm.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.32, 0.33, 0.34, 1)
bpy.context.object.data.materials.append(gm)
cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); sc.collection.objects.link(cam); sc.camera = cam
sc.render.resolution_x, sc.render.resolution_y = 1600, 900

# Blender frame: x forward (nose at 0, tail at -74), y left, z up. Right wing is -y.
VIEWS = {
    'Flaps': ((-62, -34, 6.5), (-38, -14, 4.5), 45),      # behind and outboard of the right wing
    'Spoilers': ((-50, -30, 16), (-36, -14, 5.5), 40),    # above and behind the right wing
    'Gear': ((-2, -24, 1.0), (-24, 0, 2.6), 30),          # low, ahead of the right wing, both gears in view
}


def use(clip):
    # Bones the clip doesn't key keep their last pose, so start every clip from rest.
    ad.action = None
    for pb in arm.pose.bones:
        pb.matrix_basis.identity()
    act = bpy.data.actions[clip]
    ad.action = act
    if hasattr(ad, 'action_slot') and act.slots and ad.action_slot is None:
        ad.action_slot = act.slots[0]
    loc, look, lens = VIEWS.get(clip, VIEWS['Gear'])
    cam.location = Vector(loc)
    cam.rotation_euler = (Vector(look) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    cam.data.lens = lens


clips = [a.name for a in bpy.data.actions if a.name in VIEWS]
for clip in clips:
    use(clip)
    for f in (0, 50, 100) if clip != 'Gear' else (0, 10, 35, 60, 100):
        sc.frame_set(f)
        sc.render.filepath = str(out / f'{clip}_{f:03d}.png')
        bpy.ops.render.render(write_still=True)
        print('wrote', sc.render.filepath)

if video:
    # Each clip forward then back, rendered into numbered frames and joined with ffmpeg.
    sc.render.resolution_x, sc.render.resolution_y = 1280, 720
    frames = out / 'frames'; frames.mkdir(exist_ok=True)
    n = 0
    for clip in clips:
        use(clip)
        seq = list(range(0, 101, 2)) + [100] * 12 + list(range(100, -1, -2)) + [0] * 12
        for f in seq:
            sc.frame_set(f)
            sc.render.filepath = str(frames / f'{n:05d}.png')
            bpy.ops.render.render(write_still=True)
            n += 1
    print('frames', n)
