"""Creates /Game/Materials/M_VertexColor, a lit, rough material whose base colour is the mesh's
vertex colour, which the generated runways use for asphalt and paint. Also creates
/Game/Materials/M_AirportLight for the runway and taxiway lights, and /Game/Materials/M_Emissive
for the aircraft's cabin windows, /Game/Materials/M_Building for the airport buildings (lit windows
at night) and /Game/Materials/M_LightPool for the glow on the ground under the airport lights.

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
# Light thrown back up by a floodlit apron, which the game sets on each moving ground vehicle (custom
# primitive data 0 to 2), as M_AircraftPBR has it for aircraft.
bounce = lib.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, 300)
bounce.set_editor_property('parameter_name', 'ApronBounce')
bounce.set_editor_property('default_value', unreal.LinearColor(0, 0, 0, 0))
bounce.set_editor_property('use_custom_primitive_data', True)
bounce.set_editor_property('primitive_data_index', 0)
thrown = lib.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 300)
lib.connect_material_expressions(colour, '', thrown, 'A')
lib.connect_material_expressions(bounce, '', thrown, 'B')
if not lib.connect_material_property(thrown, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the apron light')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
assert lib.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

# /Game/Materials/M_AirportLight: see make_airport_light.py.
import os
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_airport_light.py')).read())

# /Game/Materials/M_Emissive: plain unlit glow, Colour times Brightness, for the aircraft's
# cabin windows (instanced cubes). Unlike M_AirportLight it keeps its size at any distance.
PATH, NAME = '/Game/Materials', 'M_Emissive'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('used_with_instanced_static_meshes', True)
colour = node(unreal.MaterialExpressionVectorParameter, -600, 0, parameter_name='Colour',
              default_value=unreal.LinearColor(1, 1, 1, 1))
bright = node(unreal.MaterialExpressionScalarParameter, -600, 150, parameter_name='Brightness', default_value=1.0)
glow = node(unreal.MaterialExpressionMultiply, -300, 50)
link(colour, glow, 'A')
link(bright, glow, 'B')
if not lib.connect_material_property(glow, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the emissive colour')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

# /Game/Materials/M_Building: see make_building_material.py.
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_building_material.py')).read())

# /Game/Materials/M_LightPool: an additive, unlit disc for instanced quads lying on the ground
# under the airport lights: Colour times Brightness, fading from the middle to nothing at the edge.
PATH, NAME = '/Game/Materials', 'M_LightPool'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
mat.set_editor_property('used_with_instanced_static_meshes', True)
uv = node(unreal.MaterialExpressionTextureCoordinate, -900, 300)
fall = node(unreal.MaterialExpressionCustom, -600, 300)
fall.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
ci = unreal.CustomInput()
ci.set_editor_property('input_name', 'UV')
fall.set_editor_property('inputs', [ci])
fall.set_editor_property('code', 'float d = length(UV - 0.5) * 2.0; float k = saturate(1.0 - d); return k * k;')
link(uv, fall, 'UV')
colour = node(unreal.MaterialExpressionVectorParameter, -900, 0, parameter_name='Colour',
              default_value=unreal.LinearColor(1, 1, 1, 1))
bright = node(unreal.MaterialExpressionScalarParameter, -900, 150, parameter_name='Brightness', default_value=0.0)
glow = node(unreal.MaterialExpressionMultiply, -500, 50)
link(colour, glow, 'A')
link(bright, glow, 'B')
glow2 = node(unreal.MaterialExpressionMultiply, -300, 150)
link(glow, glow2, 'A')
link(fall, glow2, 'B')
if not lib.connect_material_property(glow2, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the pool glow')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

# /Game/Materials/M_Foliage: see make_foliage_material.py.
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_foliage_material.py')).read())

# /Game/Materials/M_SignLit: the taxiway sign boards, vertex colour, glowing by Glow (0 by day) as an
# internally lit sign does at night.
PATH, NAME = '/Game/Materials', 'M_SignLit'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
colour = node(unreal.MaterialExpressionVertexColor, -900, 0)
if not lib.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR):
    raise RuntimeError('could not connect the vertex colour to the base colour')
glow = node(unreal.MaterialExpressionScalarParameter, -900, 200, parameter_name='Glow', default_value=0.0)
lit = node(unreal.MaterialExpressionMultiply, -500, 150)
link(colour, lit, 'A')
link(glow, lit, 'B')
lib.connect_material_property(lit, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
rough = node(unreal.MaterialExpressionConstant, -300, 300, r=0.6)
lib.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

# /Game/Materials/M_SignText: the engine's text material (lit, masked by the distance-field font)
# with the legend's colour also glowing by Glow, for the sign legends at night.
PATH, NAME = '/Game/Materials', 'M_SignText'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = unreal.EditorAssetLibrary.duplicate_asset('/Engine/EngineMaterials/DefaultTextMaterialOpaque', f'{PATH}/{NAME}')
colour = lib.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
glow = node(unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name='Glow', default_value=0.0)
lit = node(unreal.MaterialExpressionMultiply, -500, 400)
link(colour, lit, 'A')
link(glow, lit, 'B')
if not lib.connect_material_property(lit, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the legend glow')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

# /Game/Materials/M_Display, the cockpit screens, is made by make_cockpit_material.py.

# /Game/Materials/M_Hidden: draws nothing. The light aircraft's own cabin parts (panel, seats,
# lining, glass) take it in the cockpit view, where the code-built cockpit stands in for them.
PATH, NAME = '/Game/Materials', 'M_Hidden'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
mat.set_editor_property('used_with_skeletal_mesh', True)
zero = node(unreal.MaterialExpressionConstant, -300, 0, r=0.0)
if not lib.connect_material_property(zero, '', unreal.MaterialProperty.MP_OPACITY_MASK):
    raise RuntimeError('could not connect the opacity mask')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

# /Game/Materials/M_NightSky: see make_nightsky_material.py.
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_nightsky_material.py')).read())
