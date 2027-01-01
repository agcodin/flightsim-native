"""Creates /Game/Materials/M_RainDrop, a clear, glossy, translucent material for the rain drops
on the flight deck windows (instanced flattened spheres). Opacity is a parameter so the drops can
fade as they run off.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_rain_material.py
"""
import unreal

lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
PATH, NAME = '/Game/Materials', 'M_RainDrop'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
mat.set_editor_property('used_with_instanced_static_meshes', True)


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


colour = node(unreal.MaterialExpressionConstant3Vector, -400, 0, constant=unreal.LinearColor(0.06, 0.07, 0.08, 1))
opacity = node(unreal.MaterialExpressionScalarParameter, -400, 150, parameter_name='Opacity', default_value=0.28)
rough = node(unreal.MaterialExpressionConstant, -400, 300, r=0.04)
spec = node(unreal.MaterialExpressionConstant, -400, 400, r=1.0)
for n, p in ((colour, unreal.MaterialProperty.MP_BASE_COLOR), (opacity, unreal.MaterialProperty.MP_OPACITY),
             (rough, unreal.MaterialProperty.MP_ROUGHNESS), (spec, unreal.MaterialProperty.MP_SPECULAR)):
    if not lib.connect_material_property(n, '', p):
        raise RuntimeError(f'could not connect {p}')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
