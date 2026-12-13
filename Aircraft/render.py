"""Preview renders of a built aircraft: orthographic side, top and front views framed to its bounds
(for checking against three-view drawings) and perspective close-ups.

usage: blender -b <file.blend> -P Aircraft/render.py -- <out_dir> [views...]
views: side top front quarter rear gear engine nose noseside nosetop (default all)
"""
import math, sys, pathlib
import bpy
from mathutils import Vector, Euler

args = sys.argv[sys.argv.index('--') + 1:]
out = pathlib.Path(args[0]); out.mkdir(parents=True, exist_ok=True)
views = args[1:] or ['side', 'top', 'front', 'quarter', 'rear', 'gear', 'engine', 'nose', 'noseside', 'nosetop', 'pylon', 'pylonlow']

sc = bpy.context.scene
sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
sc.render.film_transparent = False
sc.view_settings.view_transform = 'AgX' if 'AgX' in [v.identifier for v in sc.view_settings.bl_rna.properties['view_transform'].enum_items] else 'Filmic'
sc.view_settings.exposure = -0.8
try:
    sc.view_settings.look = 'AgX - Medium High Contrast'
except TypeError:
    pass
sc.eevee.use_shadows = True if hasattr(sc.eevee, 'use_shadows') else None

# Bounds of everything rendered (Blender frame: x forward, y left, z up).
meshes = [o for o in sc.objects if o.type == 'MESH']
pts = [o.matrix_world @ Vector(c) for o in meshes for c in o.bound_box]
lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
mid = (lo + hi) / 2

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

# Ground plane for the perspective views (hidden in the orthographic ones).
bpy.ops.mesh.primitive_plane_add(size=400, location=(mid.x, mid.y, 0))
ground = bpy.context.object
gm = bpy.data.materials.new('Ground'); gm.use_nodes = True
nt = gm.node_tree; p = nt.nodes['Principled BSDF']
p.inputs['Base Color'].default_value = (0.32, 0.33, 0.34, 1); p.inputs['Roughness'].default_value = 0.9
ground.data.materials.append(gm)

cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); sc.collection.objects.link(cam); sc.camera = cam


def shoot(name, loc, look, ortho=None, lens=50, res=(2400, 1200)):
    cam.location = Vector(loc)
    d = Vector(look) - Vector(loc)
    cam.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()
    cam.data.type = 'ORTHO' if ortho else 'PERSP'
    if ortho: cam.data.ortho_scale = ortho
    else: cam.data.lens = lens
    cam.data.clip_end = 2000
    sc.render.resolution_x, sc.render.resolution_y = res
    sc.render.filepath = str(out / f'{name}.png')
    bpy.ops.render.render(write_still=True)
    print('wrote', sc.render.filepath)


size = hi - lo
for v in views:
    if v == 'side':      # from the left, so the nose points left... seen from +y (left side)
        ground.hide_render = True
        shoot('side', (mid.x, 200, mid.z), (mid.x, 0, mid.z), ortho=size.x * 1.04, res=(2600, int(2600 * (size.z * 1.15) / (size.x * 1.04)) + 1))
        ground.hide_render = False
    elif v == 'top':
        ground.hide_render = True
        shoot('top', (mid.x, mid.y, 200), (mid.x, mid.y + 0.0001, 0), ortho=max(size.x, size.y) * 1.04, res=(2400, 2400))
        ground.hide_render = False
    elif v == 'front':
        ground.hide_render = True
        shoot('front', (300, mid.y, mid.z), (0, mid.y, mid.z), ortho=size.y * 1.04, res=(2600, int(2600 * size.z * 1.15 / (size.y * 1.04)) + 1))
        ground.hide_render = False
    elif v == 'rear':
        shoot('rear', (lo.x - 45, -38, 9), (mid.x, 0, 4), lens=40)
    elif v == 'quarter':
        shoot('quarter', (hi.x + 42, 52, 14), (mid.x + 6, 0, 4), lens=40)
    elif v == 'gear':
        shoot('gear', (hi.x - 22, 16, 2.0), (hi.x - 34, 4, 2.2), lens=28)
    elif v == 'pylon':      # side-on to the left engine and its pylon, from outboard
        shoot('pylon', (hi.x - 30, 30, 3.6), (hi.x - 30, 9.6, 3.9), lens=50)
    elif v == 'pylonlow':   # the engine from below and behind, for the pylon's aft fairing
        shoot('pylonlow', (hi.x - 46, 20, 1.2), (hi.x - 31, 9.6, 3.6), lens=40)
    elif v == 'engine':
        shoot('engine', (hi.x - 14, 22, 3.5), (hi.x - 27, 9.5, 3.0), lens=35)
    elif v == 'noseside':   # orthographic close-up of the first 16 m, from the left
        ground.hide_render = True
        shoot('noseside', (hi.x - 8, 200, 5.6), (hi.x - 8, 0, 5.6), ortho=17, res=(1700, 900))
        ground.hide_render = False
    elif v == 'nosetop':
        ground.hide_render = True
        shoot('nosetop', (hi.x - 8, 0, 200), (hi.x - 8, 0.0001, 0), ortho=17, res=(1700, 900))
        ground.hide_render = False
    elif v == 'nose':
        shoot('nose', (hi.x + 20, 22, 6.5), (hi.x - 7, 0, 5.2), lens=85)
