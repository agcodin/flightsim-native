"""Creates /Game/Materials/M_Lightning, a flat blue-white glow for lightning bolts (FlightWeather.cpp).
The Glow parameter is its brightness, set from the time of day so a bolt shows by day and night.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_lightning_material.py
"""
import unreal

lib = unreal.MaterialEditingLibrary
PATH, NAME = '/Game/Materials', 'M_Lightning'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('used_with_instanced_static_meshes', True)
colour = lib.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, 0)
colour.set_editor_property('constant', unreal.LinearColor(0.72, 0.8, 1.0, 1))
glow = lib.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -500, 150)
glow.set_editor_property('parameter_name', 'Glow')
glow.set_editor_property('default_value', 100.0)
out = lib.create_material_expression(mat, unreal.MaterialExpressionMultiply, -250, 50)
for a, pin in ((colour, 'A'), (glow, 'B')):
    if not lib.connect_material_expressions(a, '', out, pin):
        raise RuntimeError(f'could not connect {pin}')
if not lib.connect_material_property(out, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the glow')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
