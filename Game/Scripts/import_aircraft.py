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
defaults = {k: import_texture(os.path.join(out_dir, f'T_Default_{n}.png'), COMMON, k)
            for k, n in (('BC', 'White'), ('ORM', 'ORM'), ('N', 'N'))}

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

    S = unreal.MaterialSamplerType
    bc = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, -300, parameter_name='BaseColorTex', texture=defaults['BC'], sampler_type=S.SAMPLERTYPE_COLOR)
    tint = node(unreal.MaterialExpressionVectorParameter, -900, -100, parameter_name='Tint', default_value=unreal.LinearColor(1, 1, 1, 1))
    col = node(unreal.MaterialExpressionMultiply, -500, -250)
    link(bc, col, 'A', 'RGB')
    link(tint, col, 'B')
    mel.connect_material_property(col, '', unreal.MaterialProperty.MP_BASE_COLOR)
    orm = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, 150, parameter_name='ORMTex', texture=defaults['ORM'], sampler_type=S.SAMPLERTYPE_MASKS)
    rs = node(unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name='RoughnessScale', default_value=1.0)
    ms = node(unreal.MaterialExpressionScalarParameter, -900, 500, parameter_name='MetallicScale', default_value=1.0)
    rough = node(unreal.MaterialExpressionMultiply, -500, 150)
    link(orm, rough, 'A', 'G')
    link(rs, rough, 'B')
    mel.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    metal = node(unreal.MaterialExpressionMultiply, -500, 300)
    link(orm, metal, 'A', 'B')
    link(ms, metal, 'B')
    mel.connect_material_property(metal, '', unreal.MaterialProperty.MP_METALLIC)
    mel.connect_material_property(orm, 'R', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    nrm = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, 650, parameter_name='NormalTex', texture=defaults['N'], sampler_type=S.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(nrm, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    glow = node(unreal.MaterialExpressionVectorParameter, -500, 500, parameter_name='Emissive', default_value=unreal.LinearColor(0, 0, 0, 1))
    mel.connect_material_property(glow, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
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
    if 'emit' in m:
        e = m['emit']
        mel.set_material_instance_vector_parameter_value(mic, 'Emissive', unreal.LinearColor(e[0] * 4, e[1] * 4, e[2] * 4, 1))
    lib.save_loaded_asset(mic)
    instances[mname] = mic

for path in lib.list_assets(dest, recursive=True):
    asset = lib.load_asset(path)
    if isinstance(asset, unreal.SkeletalMesh):
        slots = asset.get_editor_property('materials')
        for s in slots:
            slot = str(s.get_editor_property('material_slot_name'))
            if slot in instances:
                s.set_editor_property('material_interface', instances[slot])
            else:
                unreal.log_warning(f'no material instance for slot {slot}')
        asset.set_editor_property('materials', slots)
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
