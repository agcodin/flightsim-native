"""Preview renders of the C172S: orthographic side, top and front views at a fixed 200 px per metre
(for checking against the POH three-view) and perspective close-ups, a view from the pilot's eye
point and stills of the animation clips. Aircraft/render.py frames airliners; this one frames an
8 m aeroplane.

usage: blender -b Aircraft/C172S/out/C172S.blend -P Aircraft/C172S/render.py -- <out_dir> [views...]
views: side top front quarter rear low gear tail cabin cockpit flaps controls (default all)
"""
import json, math, sys, pathlib
import bpy
from mathutils import Vector, Euler

args = sys.argv[sys.argv.index('--') + 1:]
out = pathlib.Path(args[0]); out.mkdir(parents=True, exist_ok=True)
ALL = ['side', 'top', 'front', 'quarter', 'rear', 'low', 'gear', 'tail', 'cabin', 'cockpit', 'flaps', 'controls']
views = args[1:] or ALL
PX_PER_M = 200

sc = bpy.context.scene
engines = [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items]
sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in engines else 'BLENDER_EEVEE_NEXT'
sc.view_settings.view_transform = 'AgX' if 'AgX' in [v.identifier for v in sc.view_settings.bl_rna.properties['view_transform'].enum_items] else 'Filmic'
arm = next(o for o in sc.objects if o.type == 'ARMATURE')
ad = arm.animation_data or arm.animation_data_create()
pts = json.loads((pathlib.Path(bpy.data.filepath).parent / 'C172S_points.json').read_text())

world = bpy.data.worlds.new('Sky'); sc.world = world; world.use_nodes = True
bg = world.node_tree.nodes['Background']
sky = world.node_tree.nodes.new('ShaderNodeTexSky')
try:
    sky.sky_type = 'NISHITA'; sky.sun_elevation = math.radians(35); sky.sun_rotation = math.radians(140)
except Exception:
    pass
world.node_tree.links.new(sky.outputs['Color'], bg.inputs['Color'])
bg.inputs['Strength'].default_value = 0.35
sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
sun.data.energy = 4.0; sun.data.angle = math.radians(1.5)
sun.rotation_euler = Euler((math.radians(50), math.radians(10), math.radians(140)))
sc.collection.objects.link(sun)

bpy.ops.mesh.primitive_plane_add(size=200, location=(-4, 0, 0))
ground = bpy.context.object
gm = bpy.data.materials.new('Ground'); gm.use_nodes = True
p = gm.node_tree.nodes['Principled BSDF']
p.inputs['Base Color'].default_value = (0.32, 0.33, 0.34, 1); p.inputs['Roughness'].default_value = 0.9
ground.data.materials.append(gm)
cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); sc.collection.objects.link(cam); sc.camera = cam


def B(x, y, z):
    """Build frame (x aft, y right, z up) -> Blender (x forward, y left, z up)."""
    return Vector((-x, -y, z))


def shoot(name, loc, look, ortho=None, lens=50, res=(1800, 900), hide_ground=False):
    cam.location = loc
    cam.rotation_euler = (look - loc).to_track_quat('-Z', 'Y').to_euler()
    cam.data.type = 'ORTHO' if ortho else 'PERSP'
    if ortho: cam.data.ortho_scale = ortho
    else: cam.data.lens = lens
    cam.data.clip_start, cam.data.clip_end = 0.02, 500
    ground.hide_render = hide_ground
    sc.render.resolution_x, sc.render.resolution_y = res
    sc.render.filepath = str(out / f'{name}.png')
    bpy.ops.render.render(write_still=True)
    print('wrote', sc.render.filepath)


def use(clip, frame):
    ad.action = None
    for pb in arm.pose.bones:
        pb.matrix_basis.identity()
    if clip:
        act = bpy.data.actions[clip]
        ad.action = act
        if hasattr(ad, 'action_slot') and act.slots and ad.action_slot is None:
            ad.action_slot = act.slots[0]
        sc.frame_set(frame)
    else:
        sc.frame_set(0)


use(None, 0)
for v in views:
    if v == 'side':      # from the left, nose to the left, 200 px/m: x -0.25..8.75, z -0.3..3.0
        shoot('side', B(4.25, -30, 1.35), B(4.25, 0, 1.35), ortho=9.0, res=(9 * PX_PER_M, int(3.3 * PX_PER_M)), hide_ground=True)
    elif v == 'top':     # from above, nose down the image like the POH plan view
        cam.data.type = 'ORTHO'
        cam.location = B(4.0, 0, 30)
        cam.rotation_euler = Euler((0, 0, math.radians(-90)))
        cam.data.ortho_scale = 11.6
        ground.hide_render = True
        sc.render.resolution_x, sc.render.resolution_y = int(11.6 * PX_PER_M), int(9.0 * PX_PER_M)
        sc.render.filepath = str(out / 'top.png'); bpy.ops.render.render(write_still=True)
    elif v == 'front':
        shoot('front', B(-30, 0, 1.35), B(0, 0, 1.35), ortho=11.6, res=(int(11.6 * PX_PER_M), int(3.3 * PX_PER_M)), hide_ground=True)
    elif v == 'quarter':
        shoot('quarter', B(-6.5, -8.5, 3.2), B(3.6, 0, 1.0), lens=40)
    elif v == 'rear':
        shoot('rear', B(12.5, 7.5, 3.0), B(4.0, 0, 1.1), lens=40)
    elif v == 'low':
        shoot('low', B(-3.5, 6.0, 0.6), B(2.4, 0, 1.2), lens=32)
    elif v == 'gear':
        shoot('gear', B(0.2, -3.4, 0.55), B(2.2, 0, 0.4), lens=35)
    elif v == 'tail':
        shoot('tail', B(9.8, -3.8, 2.6), B(7.0, 0, 1.4), lens=40)
    elif v == 'cabin':
        shoot('cabin', B(2.3, -5.0, 1.7), B(2.6, 0, 1.4), lens=45)
    elif v == 'cockpit':
        e = pts['eye_left_seat']
        shoot('cockpit', B(*e), B(e[0] - 5, e[1] + 0.25, e[2] - 0.35), lens=18, res=(1600, 1000))
    elif v == 'flaps':
        for fr in (0, 100):
            use('Flaps', fr)
            shoot(f'flaps_{fr}', B(5.5, 4.6, 1.0), B(3.0, 1.8, 1.6), lens=35)
        use(None, 0)
    elif v == 'controls':
        use('AileronR', 100); shoot('aileronR_100', B(5.0, 6.5, 1.3), B(3.2, 3.8, 1.9), lens=35)
        use('AileronL', 0); shoot('aileronL_0', B(5.0, -6.5, 1.3), B(3.2, -3.8, 1.9), lens=35)
        use('Elevator', 0); shoot('elevator_0', B(9.5, 3.0, 2.2), B(7.2, 0.6, 1.2), lens=35)
        use('Rudder', 100); shoot('rudder_100', B(10.5, 0.6, 3.6), B(7.6, 0, 1.6), lens=35)
        use('Fans', 25); shoot('fans_25', B(-3.5, 1.5, 1.4), B(0, 0, 1.25), lens=40)
        use(None, 0)
