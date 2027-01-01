"""Imports a built aircraft (skeletal mesh, materials, textures and animation clips) into the
project and prints what came in, for checking scale, axes and clips.

The FBX importer alone brings in only each material's base colour, so after it runs this script
gives every material slot an instance of /Game/Aircraft/M_AircraftPBR built from the builder's
materials.json: its base colour, occlusion/roughness/metal and normal textures (each imported with
the right colour space and compression), or its plain colour, roughness and metal.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script="Game/Scripts/import_aircraft.py <fbx> <dest>"
   e.g. ... -script="Game/Scripts/import_aircraft.py Aircraft/B777_300ER/out/B777_300ER.fbx /Game/Aircraft/B777_300ER"
"""
import json, os, sys
import unreal

fbx, dest = sys.argv[1], sys.argv[2]
lib = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
out_dir = os.path.dirname(os.path.abspath(fbx))
# A re-import over existing assets skips clips it hasn't seen before, so start from an empty folder.
if lib.does_directory_exist(dest):
    lib.delete_directory(dest)
task = unreal.AssetImportTask()
task.filename = fbx
task.destination_path = dest
task.automated = True
task.replace_existing = True
task.save = True
tools.import_asset_tasks([task])

name = fbx.rsplit('/', 1)[-1].rsplit('.', 1)[0]
for path in lib.list_assets(dest, recursive=True):
    asset = lib.load_asset(path)
    # The FBX importer names clips <file><armature>_<action>; keep just AS_<action>.
    if isinstance(asset, unreal.AnimSequence) and '_Rig_' in asset.get_name():
        new = f"{dest}/AS_{asset.get_name().rsplit('_Rig_', 1)[1]}"
        lib.rename_asset(path.split('.')[0], new)


def import_texture(png, folder, kind, address=None):
    """kind: 'BC' (colour), 'ORM' (linear masks) or 'N' (normal map, OpenGL green flipped)."""
    t = unreal.AssetImportTask()
    t.filename = png
    t.destination_path = folder
    t.automated = True
    t.replace_existing = True
    t.save = False
    tools.import_asset_tasks([t])
    tex = lib.load_asset(f"{folder}/{os.path.splitext(os.path.basename(png))[0]}")
    if kind == 'ORM':
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
    elif kind == 'N':
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property('flip_green_channel', True)
    if address:
        modes = {'clamp': unreal.TextureAddress.TA_CLAMP, 'wrap': unreal.TextureAddress.TA_WRAP}
        tex.set_editor_property('address_x', modes[address[0]])
        tex.set_editor_property('address_y', modes[address[1]])
    lib.save_loaded_asset(tex)
    return tex


COMMON = '/Game/Aircraft/Common'
RIPPLE = 0.02        # the skin ripple's steepest slope, about a degree
defaults = {k: import_texture(os.path.join(out_dir, f'T_Default_{n}.png'), COMMON, k)
            for k, n in (('BC', 'White'), ('ORM', 'ORM'), ('N', 'N'))}
ripple_tex = import_texture(os.path.join(out_dir, 'T_SkinRipple_N.png'), COMMON, 'N')

MASTER = '/Game/Aircraft/M_AircraftPBR'
if not lib.does_asset_exist(MASTER) or '--rebuild-master' in sys.argv:
    if lib.does_asset_exist(MASTER):
        lib.delete_asset(MASTER)
    mat = tools.create_asset('M_AircraftPBR', '/Game/Aircraft', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('used_with_skeletal_mesh', True)

    def node(cls, x, y, **props):
        n = mel.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            n.set_editor_property(k, v)
        return n

    def link(a, b, pin_in, pin_out=''):
        if not mel.connect_material_expressions(a, pin_out, b, pin_in):
            raise RuntimeError(f'could not link {pin_out} to {pin_in}')

    # The clear coat inputs aren't among the material's scriptable pins, so everything goes through
    # one attributes node.
    mat.set_editor_property('use_material_attributes', True)
    attrs = node(unreal.MaterialExpressionMakeMaterialAttributes, 400, 200)
    mel.connect_material_property(attrs, '', unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
    S = unreal.MaterialSamplerType
    bc = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, -300, parameter_name='BaseColorTex', texture=defaults['BC'], sampler_type=S.SAMPLERTYPE_COLOR)
    tint = node(unreal.MaterialExpressionVectorParameter, -900, -100, parameter_name='Tint', default_value=unreal.LinearColor(1, 1, 1, 1))
    col = node(unreal.MaterialExpressionMultiply, -500, -250)
    link(bc, col, 'A', 'RGB')
    link(tint, col, 'B')
    link(col, attrs, 'BaseColor')
    orm = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, 150, parameter_name='ORMTex', texture=defaults['ORM'], sampler_type=S.SAMPLERTYPE_MASKS)
    rs = node(unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name='RoughnessScale', default_value=1.0)
    ms = node(unreal.MaterialExpressionScalarParameter, -900, 500, parameter_name='MetallicScale', default_value=1.0)
    rough = node(unreal.MaterialExpressionMultiply, -500, 150)
    link(orm, rough, 'A', 'G')
    link(rs, rough, 'B')
    link(rough, attrs, 'Roughness')
    metal = node(unreal.MaterialExpressionMultiply, -500, 300)
    link(orm, metal, 'A', 'B')
    link(ms, metal, 'B')
    # Body paint mirrors its surroundings more than plain plastic does: Gloss is the least metal the
    # paint has, which trades some of its flat white for reflection. The coat's mask below still
    # goes by the texture's own metal.
    gloss = node(unreal.MaterialExpressionScalarParameter, -500, 420, parameter_name='Gloss', default_value=0.0)
    shine = node(unreal.MaterialExpressionMax, -300, 320)
    link(metal, shine, 'A')
    link(gloss, shine, 'B')
    link(shine, attrs, 'Metallic')
    link(orm, attrs, 'AmbientOcclusion', 'R')
    nrm = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, 650, parameter_name='NormalTex', texture=defaults['N'], sampler_type=S.SAMPLERTYPE_NORMAL)
    # Thin skin ripples a little between its frames, which is what breaks up a reflection on a
    # real aircraft. RippleTile is how often the ripple repeats over the part's UVs.
    uv = node(unreal.MaterialExpressionTextureCoordinate, -1500, 900)
    tile = node(unreal.MaterialExpressionVectorParameter, -1700, 1000, parameter_name='RippleTile', default_value=unreal.LinearColor(1, 1, 0, 0))
    tile2 = node(unreal.MaterialExpressionComponentMask, -1500, 1000, r=True, g=True, b=False, a=False)
    link(tile, tile2, '')
    ruv = node(unreal.MaterialExpressionMultiply, -1300, 900)
    link(uv, ruv, 'A')
    link(tile2, ruv, 'B')
    rip = node(unreal.MaterialExpressionTextureSample, -1100, 900, texture=ripple_tex, sampler_type=S.SAMPLERTYPE_NORMAL)
    link(ruv, rip, 'UVs')
    amount = node(unreal.MaterialExpressionScalarParameter, -1300, 1100, parameter_name='Ripple', default_value=0.0)
    flat = node(unreal.MaterialExpressionConstant3Vector, -1100, 1150, constant=unreal.LinearColor(1, 1, 0, 0))
    r1 = node(unreal.MaterialExpressionMultiply, -800, 900)
    link(rip, r1, 'A', 'RGB')
    link(flat, r1, 'B')
    r2 = node(unreal.MaterialExpressionMultiply, -650, 900)
    link(r1, r2, 'A')
    link(amount, r2, 'B')
    bumpy = node(unreal.MaterialExpressionAdd, -500, 750)
    link(nrm, bumpy, 'A', 'RGB')
    link(r2, bumpy, 'B')
    link(bumpy, attrs, 'Normal')
    # Clear coat: a smooth layer over the paint that mirrors the sky and the sun. Bare metal has
    # none, and it wears away where the texture is rough (walkways, soot, grime).
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_CLEAR_COAT)
    worn = node(unreal.MaterialExpressionSubtract, -300, 900, const_a=0.6)
    link(rough, worn, 'B')
    worn8 = node(unreal.MaterialExpressionMultiply, -200, 900, const_b=8.0)
    link(worn, worn8, 'A')
    worn1 = node(unreal.MaterialExpressionSaturate, -100, 900)
    link(worn8, worn1, '')
    paint = node(unreal.MaterialExpressionOneMinus, -300, 1050)
    link(metal, paint, '')
    c1 = node(unreal.MaterialExpressionMultiply, 0, 950)
    link(worn1, c1, 'A')
    link(paint, c1, 'B')
    coat = node(unreal.MaterialExpressionScalarParameter, -100, 1150, parameter_name='Coat', default_value=0.0)
    c2 = node(unreal.MaterialExpressionMultiply, 100, 1000)
    link(c1, c2, 'A')
    link(coat, c2, 'B')
    link(c2, attrs, 'ClearCoat')
    crough = node(unreal.MaterialExpressionMultiply, 100, 1200, const_b=0.35)
    link(rough, crough, 'A')
    link(crough, attrs, 'ClearCoatRoughness')
    glow = node(unreal.MaterialExpressionVectorParameter, -500, 500, parameter_name='Emissive', default_value=unreal.LinearColor(0, 0, 0, 1))
    # Light thrown back up by a floodlit apron, which the game sets on each aircraft (custom primitive
    # data 0 to 2, the lamps' colour, black by day and away from the lamps). Most of it on the belly
    # and sides, and a little on top.
    bounce = node(unreal.MaterialExpressionVectorParameter, -900, 1350, parameter_name='ApronBounce', default_value=unreal.LinearColor(0, 0, 0, 0))
    bounce.set_editor_property('use_custom_primitive_data', True)
    bounce.set_editor_property('primitive_data_index', 0)
    up = node(unreal.MaterialExpressionVertexNormalWS, -900, 1550)
    upz = node(unreal.MaterialExpressionComponentMask, -750, 1550, r=False, g=False, b=True, a=False)
    link(up, upz, '')
    fade = node(unreal.MaterialExpressionMultiply, -600, 1550, const_b=-0.4)
    link(upz, fade, 'A')
    side = node(unreal.MaterialExpressionAdd, -450, 1550, const_b=0.6)
    link(fade, side, 'A')
    b1 = node(unreal.MaterialExpressionMultiply, -450, 1350)
    link(bounce, b1, 'A')
    link(side, b1, 'B')
    b2 = node(unreal.MaterialExpressionMultiply, -300, 1350)
    link(b1, b2, 'A')
    link(col, b2, 'B')
    shine2 = node(unreal.MaterialExpressionAdd, -150, 1350)
    link(glow, shine2, 'A')
    link(b2, shine2, 'B')
    link(shine2, attrs, 'EmissiveColor')
    mel.recompile_material(mat)
    lib.save_asset(MASTER)
master = lib.load_asset(MASTER)

mats = json.load(open(os.path.join(out_dir, 'materials.json')))
instances = {}
for mname, m in mats.items():
    mic = tools.create_asset(f'MI_{mname}', dest, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mic, master)
    textured = 'BC' in m
    for kind, param in (('BC', 'BaseColorTex'), ('ORM', 'ORMTex'), ('N', 'NormalTex')):
        if kind in m:
            mel.set_material_instance_texture_parameter_value(mic, param, import_texture(os.path.join(out_dir, m[kind]), f'{dest}/Textures', kind, m.get('address')))
    b = m['base']
    mel.set_material_instance_vector_parameter_value(mic, 'Tint', unreal.LinearColor(b[0], b[1], b[2], 1))
    mel.set_material_instance_scalar_parameter_value(mic, 'RoughnessScale', 1.0 if 'ORM' in m else m['rough'])
    mel.set_material_instance_scalar_parameter_value(mic, 'MetallicScale', 1.0 if 'ORM' in m else m['metal'])
    mel.set_material_instance_scalar_parameter_value(mic, 'Coat', m.get('coat', 0.0))
    mel.set_material_instance_scalar_parameter_value(mic, 'Gloss', m.get('gloss', 0.0))
    if 'ripple' in m:
        mel.set_material_instance_scalar_parameter_value(mic, 'Ripple', RIPPLE)
        mel.set_material_instance_vector_parameter_value(mic, 'RippleTile', unreal.LinearColor(m['ripple'][0], m['ripple'][1], 0, 0))
    if 'emit' in m:
        e = m['emit']
        mel.set_material_instance_vector_parameter_value(mic, 'Emissive', unreal.LinearColor(e[0] * 4, e[1] * 4, e[2] * 4, 1))
    lib.save_loaded_asset(mic)
    instances[mname] = mic

for path in lib.list_assets(dest, recursive=True):
    asset = lib.load_asset(path)
    if isinstance(asset, unreal.SkeletalMesh):
        # The slots come back as copies, so changing one in the list changes nothing: build a new
        # list, then read it back to be sure the mesh took it.
        slots = []
        for s in asset.get_editor_property('materials'):
            s = s.copy()
            slot = str(s.get_editor_property('material_slot_name'))
            if slot in instances:
                s.set_editor_property('material_interface', instances[slot])
            else:
                unreal.log_warning(f'no material instance for slot {slot}')
            slots.append(s)
        asset.set_editor_property('materials', slots)
        for s in asset.get_editor_property('materials'):
            slot = str(s.get_editor_property('material_slot_name'))
            if slot in instances and s.get_editor_property('material_interface') != instances[slot]:
                raise RuntimeError(f'slot {slot} kept the plain imported material')
        lib.save_loaded_asset(asset)

for path in lib.list_assets(dest, recursive=True):
    asset = lib.load_asset(path)
    unreal.log(f'IMPORTED {asset.get_class().get_name()} {path}')
    if isinstance(asset, unreal.SkeletalMesh):
        b = asset.get_bounds()
        unreal.log(f'BOUNDS origin {b.origin} extent {b.box_extent} (cm)')
    if isinstance(asset, unreal.AnimSequence):
        unreal.log(f'ANIM {asset.get_name()} {asset.get_play_length():.2f}s')
lib.save_directory(dest)
