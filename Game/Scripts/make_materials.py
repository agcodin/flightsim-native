"""Creates /Game/Materials/M_VertexColor, a lit, rough material whose base colour is the mesh's
vertex colour, which the generated runways use for asphalt and paint. Also creates
/Game/Materials/M_AirportLight for the runway and taxiway lights, and /Game/Materials/M_Emissive
for the aircraft's cabin windows.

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

# /Game/Materials/M_AirportLight: an unlit light point for instanced spheres. Emissive is the
# Colour parameter times Brightness. Past 250 m from the camera the sphere grows with distance (up
# to 200 times), so a light keeps about the same size on screen, as real ones do at night.
PATH, NAME = '/Game/Materials', 'M_AirportLight'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('used_with_instanced_static_meshes', True)
E = unreal.MaterialExpression


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


colour = node(unreal.MaterialExpressionVectorParameter, -600, 0, parameter_name='Colour',
              default_value=unreal.LinearColor(1, 1, 1, 1))
bright = node(unreal.MaterialExpressionScalarParameter, -600, 150, parameter_name='Brightness', default_value=20.0)
glow = node(unreal.MaterialExpressionMultiply, -300, 50)
link(colour, glow, 'A')
link(bright, glow, 'B')
if not lib.connect_material_property(glow, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the emissive colour')

camera = node(unreal.MaterialExpressionCameraPositionWS, -1200, 400)
here = node(unreal.MaterialExpressionWorldPosition, -1200, 500)
dist = node(unreal.MaterialExpressionDistance, -1000, 450)
link(camera, dist, 'A')
link(here, dist, 'B')
ratio = node(unreal.MaterialExpressionDivide, -850, 450, const_b=25000.0)
link(dist, ratio, 'A')
grow = node(unreal.MaterialExpressionClamp, -700, 450, min_default=1.0, max_default=200.0)
link(ratio, grow, '')  # the clamp's value pin has no name
extra = node(unreal.MaterialExpressionSubtract, -550, 450, const_b=1.0)
link(grow, extra, 'A')
local = node(unreal.MaterialExpressionLocalPosition, -1000, 650)
to_world = node(unreal.MaterialExpressionTransform, -800, 650,
                transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
link(local, to_world, '')
offset = node(unreal.MaterialExpressionMultiply, -350, 550)
link(to_world, offset, 'A')
link(extra, offset, 'B')
if not lib.connect_material_property(offset, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET):
    raise RuntimeError('could not connect the world position offset')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')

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
