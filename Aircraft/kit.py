"""Blender helpers for building aircraft from numbers: lofted surfaces with UVs, surfaces of revolution,
PBR material slots, and a rig with one bone per moving part, exported as FBX for Unreal and GLB for
previews.

Frame used by every builder: x aft from the nose tip, y right of the centreline, z up from the ground
(aircraft at its static weight), metres. `to_blender` turns that into Blender's frame on export.
"""
import math, pathlib
import bpy, bmesh
import numpy as np
from mathutils import Matrix, Vector
import livery


# ------------------------------------------------------------------ curves
def pchip(xs, ys):
    """Monotone cubic interpolation through (xs, ys): smooth, without the overshoot of a spline."""
    xs, ys = np.asarray(xs, float), np.asarray(ys, float)
    h = np.diff(xs); d = np.diff(ys) / h
    m = np.zeros_like(ys)
    for i in range(1, len(xs) - 1):
        if d[i - 1] * d[i] > 0:
            w1, w2 = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i])
    m[0], m[-1] = d[0], d[-1]

    def f(x):
        x = min(max(x, xs[0]), xs[-1])
        i = min(np.searchsorted(xs, x) - 1, len(xs) - 2)
        i = max(i, 0)
        t = (x - xs[i]) / h[i]
        h00, h10, h01, h11 = 2*t**3 - 3*t**2 + 1, t**3 - 2*t**2 + t, -2*t**3 + 3*t**2, t**3 - t**2
        return float(h00 * ys[i] + h10 * h[i] * m[i] + h01 * ys[i + 1] + h11 * h[i] * m[i + 1])
    return f


def cosine_space(a, b, n, ends=True):
    """n+1 values from a to b, packed towards both ends (leading/trailing edges, tips)."""
    return [a + (b - a) * 0.5 * (1 - math.cos(math.pi * i / n)) for i in range(n + 1)] if ends else \
        [a + (b - a) * i / n for i in range(n + 1)]


# ------------------------------------------------------------------ airfoils
def supercritical(t, n=24, camber=0.018):
    """
    A thick-trailing-edge-free supercritical-style section: flat upper surface, aft-loaded lower
    surface. Returns (upper, lower) as lists of (u, z) with u 0..1 from the leading edge, z in chords.
    Not a published Boeing section (those are proprietary), but the right family for a 777 wing.
    """
    us = cosine_space(0.0, 1.0, n)
    def thick(u):  # NACA-like thickness, scaled to t
        return t / 0.2 * (0.2969 * math.sqrt(u) - 0.126 * u - 0.3516 * u**2 + 0.2843 * u**3 - 0.1036 * u**4)
    def mean(u):   # aft-loaded camber line typical of supercritical sections
        return camber * (math.sin(math.pi * u) * 0.6 + math.sin(math.pi * u**0.6) * 0.0 + 2.2 * u**2 * (1 - u) ** 0.8 * 1.0)
    upper = [(u, mean(u) + thick(u) * (1.0 - 0.15 * u)) for u in us]
    lower = [(u, mean(u) - thick(u) * (1.0 + 0.1 * u) + 0.6 * camber * math.sin(math.pi * u) ** 3 * (u > 0.55)) for u in us]
    return upper, lower


def symmetric(t, n=20):
    us = cosine_space(0.0, 1.0, n)
    th = lambda u: t / 0.2 * (0.2969 * math.sqrt(u) - 0.126 * u - 0.3516 * u**2 + 0.2843 * u**3 - 0.1036 * u**4)
    return [(u, th(u)) for u in us], [(u, -th(u)) for u in us]


def section_loop(upper, lower, u0=0.0, u1=1.0, n=16):
    """Closed loop round an airfoil between chord fractions u0..u1 (a control surface, or the fixed
    part ahead of one): along the top from u0 to u1, then back along the bottom. The vertex count
    depends only on n, so sections with different u0/u1 still loft together. Returns [(u, z)]."""
    fu = pchip([p[0] for p in upper], [p[1] for p in upper])
    fl = pchip([p[0] for p in lower], [p[1] for p in lower])
    us = cosine_space(u0, u1, n) if u0 == 0.0 else [u0 + (u1 - u0) * (1 - math.cos(math.pi / 2 * i / n)) for i in range(n + 1)]
    top = [(u, fu(u)) for u in us]
    bot = [(u, fl(u)) for u in reversed(us)]
    # At the leading edge the two surfaces meet in one point.
    return top + (bot[:-1] if u0 == 0.0 else bot)


# ------------------------------------------------------------------ mesh building
class Part:
    """One rigid piece: a bmesh plus the bone it rides on. Faces carry a material slot name."""

    def __init__(self, kit, name, bone='Root'):
        self.kit, self.name, self.bone = kit, name, bone
        self.bm = bmesh.new()
        self.uv = self.bm.loops.layers.uv.new('UVMap')
        self.slots = []

    def slot(self, mat):
        if mat not in self.slots:
            self.slots.append(mat)
        return self.slots.index(mat)

    def verts(self, pts):
        return [self.bm.verts.new(Vector(p)) for p in pts]

    def face(self, vs, mat, uvs=None, smooth=True):
        try:
            f = self.bm.faces.new(vs)
        except ValueError:
            return None
        f.material_index = self.slot(mat)
        f.smooth = smooth
        if uvs:
            for l, uv in zip(f.loops, uvs):
                l[self.uv].uv = uv
        return f

    def grid(self, rings, mat, closed=True, uv=None, smooth=True, mat_fn=None):
        """Quads between consecutive rings (lists of vertices of equal length). uv(i, k) gives the UV of
        ring i, vertex k (k may equal len(ring) for the seam). mat_fn(i, k) can override the slot."""
        n = len(rings[0])
        faces = []
        for i in range(len(rings) - 1):
            a, b = rings[i], rings[i + 1]
            for k in range(n if closed else n - 1):
                k2 = (k + 1) % n
                uvs = [uv(i, k), uv(i, k + 1), uv(i + 1, k + 1), uv(i + 1, k)] if uv else None
                f = self.face((a[k], a[k2], b[k2], b[k]), mat_fn(i, k) if mat_fn else mat, uvs, smooth)
                if f: faces.append(f)
        return faces

    def fan(self, ring, tip, mat, smooth=True, flip=False):
        t = self.bm.verts.new(Vector(tip))
        out = []
        for k in range(len(ring)):
            vs = (ring[k], ring[(k + 1) % len(ring)], t)
            out.append(self.face(tuple(reversed(vs)) if flip else vs, mat, smooth=smooth))
        return out

    def ngon(self, ring, mat, flip=False, smooth=False):
        return self.face(list(reversed(ring)) if flip else list(ring), mat, smooth=smooth)

    # Primitives -----------------------------------------------------------------
    def revolve(self, origin, axis, profile, mat, n=48, cap_start=None, cap_end=None, uv_scale=1.0, mat_fn=None, ref=None):
        """Surface of revolution: profile [(s, r)] with s along `axis` from `origin`. Faces point out
        when r grows outward. ref: a vector not parallel to the axis, sets where angle 0 is."""
        o, ax = Vector(origin), Vector(axis).normalized()
        ref = Vector(ref or ((0, 0, 1) if abs(ax.z) < 0.9 else (1, 0, 0)))
        e1 = (ref - ax * ref.dot(ax)).normalized(); e2 = ax.cross(e1)
        rings = []
        for s, r in profile:
            c = o + ax * s
            rings.append(self.verts([c + (e1 * math.cos(2 * math.pi * k / n) + e2 * math.sin(2 * math.pi * k / n)) * r for k in range(n)]))
        L = sum(abs(profile[i + 1][0] - profile[i][0]) + abs(profile[i + 1][1] - profile[i][1]) for i in range(len(profile) - 1)) or 1
        acc = [0.0]
        for i in range(len(profile) - 1):
            acc.append(acc[-1] + abs(profile[i + 1][0] - profile[i][0]) + abs(profile[i + 1][1] - profile[i][1]))
        faces = self.grid(rings, mat, uv=lambda i, k: (k / n, acc[i] / L * uv_scale), mat_fn=mat_fn)
        if cap_start: self.fan(rings[0], o + ax * profile[0][0], cap_start, flip=True)
        if cap_end: self.fan(rings[-1], o + ax * profile[-1][0], cap_end)
        return rings, faces

    def box(self, center, size, mat, rot=None, bevel=0.0):
        before = set(self.bm.faces)
        r = bmesh.ops.create_cube(self.bm, size=1.0)
        vs = r['verts']
        bmesh.ops.scale(self.bm, vec=Vector(size), verts=vs)
        if bevel:
            es = list({e for v in vs for e in v.link_edges})
            bmesh.ops.bevel(self.bm, geom=vs + es, offset=min(bevel, min(size) * 0.45), segments=2, affect='EDGES', profile=0.5)
        faces = [f for f in self.bm.faces if f not in before]
        vs = list({v for f in faces for v in f.verts})
        if rot is not None:
            bmesh.ops.rotate(self.bm, verts=vs, cent=Vector(), matrix=rot)
        bmesh.ops.translate(self.bm, vec=Vector(center), verts=vs)
        for f in faces:
            f.material_index = self.slot(mat); f.smooth = bool(bevel)
        return faces

    def tube(self, a, b, r, mat, n=16, r2=None, caps=True):
        """Cylinder (or cone) from point a to point b."""
        a, b = Vector(a), Vector(b)
        d = b - a
        return self.revolve(a, d, [(0, r), (d.length, r if r2 is None else r2)], mat, n=n,
                            cap_start=mat if caps else None, cap_end=mat if caps else None)

    def mirror_y(self):
        """Adds a copy mirrored across y = 0 (for parts built on one side only)."""
        geom = self.bm.verts[:] + self.bm.edges[:] + self.bm.faces[:]
        r = bmesh.ops.duplicate(self.bm, geom=geom)
        vs = [g for g in r['geom'] if isinstance(g, bmesh.types.BMVert)]
        bmesh.ops.scale(self.bm, vec=Vector((1, -1, 1)), verts=vs)
        bmesh.ops.reverse_faces(self.bm, faces=[g for g in r['geom'] if isinstance(g, bmesh.types.BMFace)])


# ------------------------------------------------------------------ materials
# The slots painted in body colours. The wings have their own greys, painted with some metal in them.
GLOSSY = ('Paint', 'TailPaint', 'EnginePaint', 'BellyPaint', 'Nacelle', 'WingSkin', 'StabSkin', 'FinSkin', 'Accent')


def make_material(name, base=(0.8, 0.8, 0.8), rough=0.5, metal=0.0, tex=None, orm=None, emit=None, alpha=None, normal=None, address=None, coat=None, ripple=None, gloss=None):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    p = nt.nodes.get('Principled BSDF')
    p.inputs['Base Color'].default_value = (*base, 1.0)
    p.inputs['Roughness'].default_value = rough
    p.inputs['Metallic'].default_value = metal
    if tex:
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(str(tex), check_existing=True)
        nt.links.new(t.outputs['Color'], p.inputs['Base Color'])
    if orm:
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(str(orm), check_existing=True)
        t.image.colorspace_settings.name = 'Non-Color'
        sep = nt.nodes.new('ShaderNodeSeparateColor')
        nt.links.new(t.outputs['Color'], sep.inputs['Color'])
        nt.links.new(sep.outputs['Green'], p.inputs['Roughness'])
        nt.links.new(sep.outputs['Blue'], p.inputs['Metallic'])
    if normal:
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(str(normal), check_existing=True)
        t.image.colorspace_settings.name = 'Non-Color'
        nm = nt.nodes.new('ShaderNodeNormalMap')
        nt.links.new(t.outputs['Color'], nm.inputs['Color'])
        nt.links.new(nm.outputs['Normal'], p.inputs['Normal'])
    if address and 'clamp' in address:
        for n in nt.nodes:
            if n.type == 'TEX_IMAGE':
                n.extension = 'EXTEND'
    if emit:
        p.inputs['Emission Color'].default_value = (*emit, 1.0)
        p.inputs['Emission Strength'].default_value = 4.0
    if alpha is not None:
        p.inputs['Alpha'].default_value = alpha
    return m


# ------------------------------------------------------------------ motion
MIRROR_Y = Matrix.Diagonal((1, -1, 1, 1))


def rigid(axis, angle_deg, pivot, move=(0, 0, 0)):
    """4x4 transform in the build frame: turn angle_deg about an axis through pivot, then move."""
    pv = Vector(pivot)
    R = Matrix.Rotation(math.radians(angle_deg), 4, Vector(axis).normalized())
    return Matrix.Translation(Vector(move)) @ Matrix.Translation(pv) @ R @ Matrix.Translation(-pv)


def mirror(T):
    """The left-side twin of a right-side transform."""
    return MIRROR_Y @ T @ MIRROR_Y


def smoothstep(a, b, x):
    t = min(1.0, max(0.0, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


# ------------------------------------------------------------------ assembly and export
class Kit:
    def __init__(self, name):
        self.name = name
        self.parts = []
        self.bones = {'Root': (None, (0, 0, 0), (0, 0, 1))}   # name -> (parent, head, axis)
        self.materials = {}

    def part(self, name, bone='Root'):
        p = Part(self, name, bone)
        self.parts.append(p)
        return p

    def bone(self, name, parent, head, axis=(0, 0, 1)):
        """A bone whose head is the hinge point and whose direction is the hinge axis, so rotating it
        about its own Y axis (Blender bones point along +Y) turns the part about the hinge."""
        self.bones[name] = (parent, tuple(head), tuple(axis))
        return name

    def material(self, name, **kw):
        self.materials[name] = kw

    def build(self, to_blender):
        """Creates the objects in the current scene. to_blender maps a frame point to Blender."""
        for m in list(bpy.data.objects):
            bpy.data.objects.remove(m)
        mats = {n: make_material(n, **kw) for n, kw in self.materials.items()}
        arm_data = bpy.data.armatures.new(self.name + '_Rig')
        arm = bpy.data.objects.new(self.name + '_Rig', arm_data)
        bpy.context.scene.collection.objects.link(arm)
        bpy.context.view_layer.objects.active = arm
        bpy.ops.object.mode_set(mode='EDIT')
        eb = {}
        for n, (parent, head, axis) in self.bones.items():
            b = arm_data.edit_bones.new(n)
            h = to_blender(Vector(head))
            a = (to_blender(Vector(head) + Vector(axis).normalized()) - h).normalized()
            b.head, b.tail = h, h + a * 0.5
            eb[n] = b
        for n, (parent, _, _) in self.bones.items():
            if parent: eb[n].parent = eb[parent]
        bpy.ops.object.mode_set(mode='OBJECT')
        objs = []
        for p in self.parts:
            for v in p.bm.verts:
                v.co = to_blender(v.co)
            me = bpy.data.meshes.new(p.name)
            # Caps are n-gons; Unreal needs triangles or quads to build tangents.
            bmesh.ops.triangulate(p.bm, faces=[f for f in p.bm.faces if len(f.verts) > 4], ngon_method='BEAUTY')
            p.bm.normal_update()
            # Hard edges where faces meet at more than ~35 degrees (trailing edges, caps, lips).
            for e in p.bm.edges:
                if len(e.link_faces) == 2 and e.calc_face_angle(0) > 0.6:
                    e.smooth = False
            p.bm.to_mesh(me); p.bm.free()
            for s in p.slots:
                me.materials.append(mats[s])
            ob = bpy.data.objects.new(p.name, me)
            bpy.context.scene.collection.objects.link(ob)
            # Rigid skin: every vertex fully on its part's bone.
            vg = ob.vertex_groups.new(name=p.bone)
            vg.add(list(range(len(me.vertices))), 1.0, 'REPLACE')
            ob.parent = arm
            mod = ob.modifiers.new('Rig', 'ARMATURE'); mod.object = arm
            objs.append(ob)
        self.arm, self.objs = arm, objs
        return arm, objs

    def action(self, name, pose_fn, samples=20, frame_end=100, to_blender_matrix=Matrix.Diagonal((-1, -1, 1, 1))):
        """An animation clip: pose_fn(p) for p in 0..1 gives {bone: 4x4 build-frame transform}; the
        clip runs from frame 0 (p = 0) to frame_end (p = 1) with linear keys, so a game can scrub it
        by position (flap lever, gear travel) instead of playing it in time."""
        arm, C = self.arm, to_blender_matrix
        ad = arm.animation_data or arm.animation_data_create()
        act = bpy.data.actions.new(name); act.use_fake_user = True
        ad.action = act
        prefs = bpy.context.preferences.edit
        old = prefs.keyframe_new_interpolation_type
        prefs.keyframe_new_interpolation_type = 'LINEAR'
        for pb in arm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
        for i in range(samples + 1):
            p = i / samples
            frame = round(p * frame_end)
            poses = pose_fn(p)
            for n, T in poses.items():
                pb = arm.pose.bones[n]
                pb.matrix = C @ T @ C @ arm.data.bones[n].matrix_local
                bpy.context.view_layer.update()
            for n in poses:
                pb = arm.pose.bones[n]
                pb.keyframe_insert('location', frame=frame)
                pb.keyframe_insert('rotation_quaternion', frame=frame)
        prefs.keyframe_new_interpolation_type = old
        act.use_frame_range = True
        act.frame_start, act.frame_end = 0, frame_end
        ad.action = None
        for pb in arm.pose.bones:
            pb.matrix_basis = Matrix.Identity(4)
        return act

    def export(self, out_dir):
        out_dir = pathlib.Path(out_dir); out_dir.mkdir(parents=True, exist_ok=True)
        # The materials for Unreal's importer (Game/Scripts/import_aircraft.py), which builds a
        # material instance per slot from them: the FBX importer alone brings in only base colour.
        import json
        mats = {}
        for n, kw in self.materials.items():
            m = {'base': list(kw.get('base', (0.8, 0.8, 0.8))), 'rough': kw.get('rough', 0.5), 'metal': kw.get('metal', 0.0)}
            for key, tag in (('tex', 'BC'), ('orm', 'ORM'), ('normal', 'N')):
                if kw.get(key):
                    m[tag] = pathlib.Path(kw[key]).name
            if kw.get('emit'):
                m['emit'] = list(kw['emit'])
            # Clear coat over the paint, and how many times the skin ripple repeats over the UVs.
            m['coat'] = kw.get('coat', 1.0 if 'Paint' in n else 0.0)
            # How strongly the body paint mirrors its surroundings (see Gloss in import_aircraft.py).
            m['gloss'] = kw.get('gloss', 0.3 if n in GLOSSY else 0.0)
            if kw.get('ripple'):
                m['ripple'] = list(kw['ripple'])
            if kw.get('address'):
                m['address'] = list(kw['address'])
            mats[n] = m
        (out_dir / 'materials.json').write_text(json.dumps(mats, indent=1))
        # Flat defaults for the master material's texture slots (white, ORM 1/1/1, a flat normal).
        for nm, rgb, linear in (('T_Default_White', (1, 1, 1), False), ('T_Default_ORM', (1, 1, 1), True), ('T_Default_N', (0.5, 0.5, 1.0), True)):
            img = bpy.data.images.new(nm, 4, 4, alpha=False)
            if linear:
                img.colorspace_settings.name = 'Non-Color'
            img.pixels.foreach_set([c for _ in range(16) for c in (*rgb, 1.0)])
            img.filepath_raw = str(out_dir / f'{nm}.png'); img.file_format = 'PNG'
            img.save()
        livery.skin_ripple(out_dir)
        bpy.ops.object.select_all(action='DESELECT')
        self.arm.select_set(True)
        for o in self.objs: o.select_set(True)
        bpy.context.view_layer.objects.active = self.arm
        bpy.ops.export_scene.fbx(filepath=str(out_dir / f'{self.name}.fbx'), use_selection=True, object_types={'ARMATURE', 'MESH'},
                                 add_leaf_bones=False, bake_anim=bool(bpy.data.actions), bake_anim_use_all_actions=True,
                                 bake_anim_use_nla_strips=False, bake_anim_force_startend_keying=True, bake_anim_simplify_factor=0.0, mesh_smooth_type='EDGE', apply_scale_options='FBX_SCALE_UNITS',
                                 axis_forward='-Z', axis_up='Y', path_mode='COPY', embed_textures=False, use_tspace=True)
        bpy.ops.export_scene.gltf(filepath=str(out_dir / f'{self.name}.glb'), export_format='GLB', use_selection=True,
                                  export_yup=True, export_apply=False, export_animations=True,
                                  export_animation_mode='ACTIONS')
