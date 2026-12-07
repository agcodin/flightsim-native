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
# The vertex colour node's unnamed output is its RGBA; there is no 'RGB' pin, and naming one
# leaves the base colour unconnected (black).
if not lib.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR):
    raise RuntimeError('could not connect the vertex colour to the base colour')
rough = lib.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 200)
rough.set_editor_property('r', 0.85)
if not lib.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS):
    raise RuntimeError('could not connect the roughness')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
assert lib.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
