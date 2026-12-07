"""Creates /Game/Materials/M_VertexColor: a lit, rough material whose base colour is the mesh's
vertex colour. The generated runways use it for asphalt and paint.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_materials.py
"""
import unreal

PATH, NAME = '/Game/Materials', 'M_VertexColor'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
tools = unreal.AssetToolsHelpers.get_asset_tools()
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
lib = unreal.MaterialEditingLibrary
colour = lib.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -300, 0)
lib.connect_material_property(colour, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
rough = lib.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 200)
rough.set_editor_property('r', 0.85)
lib.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
