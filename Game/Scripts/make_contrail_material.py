"""Creates /Game/Materials/M_Contrail, a soft, lit, translucent white for the contrails behind the
cruise traffic (instanced, stretched spheres). Each instance's first custom data float is its
opacity, so a trail can thicken behind the engines and fade as it spreads.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_contrail_material.py
"""
import unreal

lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
PATH, NAME = '/Game/Materials', 'M_Contrail'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property('used_with_instanced_static_meshes', True)


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


colour = node(unreal.MaterialExpressionConstant3Vector, -500, 0, constant=unreal.LinearColor(0.92, 0.93, 0.95, 1))
data = node(unreal.MaterialExpressionPerInstanceCustomData, -700, 200, data_index=0, const_default_value=0.5)
# Softer towards the edge of each puff: the facing ratio of the surface to the camera.
fres = node(unreal.MaterialExpressionFresnel, -700, 350, exponent=1.5)
soft = node(unreal.MaterialExpressionOneMinus, -500, 350)
link(fres, soft, '')
alpha = node(unreal.MaterialExpressionMultiply, -300, 250)
link(data, alpha, 'A')
link(soft, alpha, 'B')
rough = node(unreal.MaterialExpressionConstant, -500, 500, r=1.0)
for n, p in ((colour, unreal.MaterialProperty.MP_BASE_COLOR), (alpha, unreal.MaterialProperty.MP_OPACITY), (rough, unreal.MaterialProperty.MP_ROUGHNESS)):
    if not lib.connect_material_property(n, '', p):
        raise RuntimeError(f'could not connect {p}')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
