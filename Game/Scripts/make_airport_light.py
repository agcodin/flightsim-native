"""Creates /Game/Materials/M_AirportLight on its own (make_materials.py runs it too).

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_airport_light.py
"""
import unreal

tools = unreal.AssetToolsHelpers.get_asset_tools()
lib = unreal.MaterialEditingLibrary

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
# Zoom is tan(fov / 2) for the current camera, which the game sets: a zoomed-in view (the tower
# camera) needs less growth for the same size on screen.
zoom = node(unreal.MaterialExpressionScalarParameter, -1000, 300, parameter_name='Zoom', default_value=1.0)
zoomed = node(unreal.MaterialExpressionMultiply, -760, 380)
link(ratio, zoomed, 'A')
link(zoom, zoomed, 'B')
grow = node(unreal.MaterialExpressionClamp, -700, 450, min_default=1.0, max_default=200.0)
link(zoomed, grow, '')  # the clamp's value pin has no name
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

