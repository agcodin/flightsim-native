"""Creates /Game/Materials/M_NightSky, the night sky drawn on a sphere a thousand kilometres across
round the camera: unlit and additive, so by day (when the game hides it) and against the dusk sky
it adds nothing that matters. Dark navy overhead, warming and brightening towards the horizon where
the lights of towns glow on the haze, and small stars that fade out low in the sky.

Parameters: Up (the local vertical at the camera, world space), Zenith and Glow (colours, already
scaled for the night exposure), Stars (the stars' brightness, 0 under overcast).

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_nightsky_material.py
"""
import unreal

lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
PATH, NAME = '/Game/Materials', 'M_NightSky'
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
mat.set_editor_property('two_sided', True)   # seen from inside the sphere


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


view = node(unreal.MaterialExpressionCameraVectorWS, -900, 0)
up = node(unreal.MaterialExpressionVectorParameter, -900, 150, parameter_name='Up',
          default_value=unreal.LinearColor(0, 0, 1, 0))
zenith = node(unreal.MaterialExpressionVectorParameter, -900, 300, parameter_name='Zenith',
              default_value=unreal.LinearColor(0.0015, 0.002, 0.004, 0))
glow = node(unreal.MaterialExpressionVectorParameter, -900, 450, parameter_name='Glow',
            default_value=unreal.LinearColor(0.02, 0.012, 0.006, 0))
stars = node(unreal.MaterialExpressionScalarParameter, -900, 600, parameter_name='Stars', default_value=1.0)

sky = node(unreal.MaterialExpressionCustom, -500, 200)
sky.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
inputs = []
for name in ('V', 'Up', 'Zenith', 'Glow', 'Stars'):
    ci = unreal.CustomInput()
    ci.set_editor_property('input_name', name)
    inputs.append(ci)
sky.set_editor_property('inputs', inputs)
# The camera vector points from the pixel to the camera, so the view direction is its negative.
# Stars: the directions are cut into cells 1/350 of a radian across (about 2.5 pixels at a 90
# degree field of view); one cell in 70 holds a star, a soft dot under a pixel wide at a random
# place in it, most faint and a few bright. They dim towards the horizon, where the air is
# thickest, and are gone below it.
sky.set_editor_property('code', '''
float3 d = -normalize(V);
float e = dot(d, normalize(Up.xyz));
float above = saturate(e);
float3 col = Zenith.rgb * (1.0 + 0.6 * (1.0 - above)) + Glow.rgb * pow(1.0 - above, 7.0);
float3 p = d * 350.0;
float3 c = floor(p);
float3 f = frac(p) - 0.5;
float h1 = frac(sin(dot(c, float3(127.1, 311.7, 74.7))) * 43758.5453);
float h2 = frac(sin(dot(c, float3(269.5, 183.3, 246.1))) * 43758.5453);
float h3 = frac(sin(dot(c, float3(113.5, 271.9, 124.6))) * 43758.5453);
float r = length(f - (float3(h1, h2, h3) - 0.5) * 0.5);
float star = h1 > 0.986 ? saturate(1.0 - r / 0.3) : 0.0;
star = star * star * (0.25 + 4.0 * pow(h2, 8.0)) * saturate(e * 6.0);
float3 tint = lerp(float3(1.0, 0.85, 0.7), float3(0.8, 0.9, 1.0), h3);
return col + star * tint * Stars;
''')
link(view, sky, 'V')
link(up, sky, 'Up')
link(zenith, sky, 'Zenith')
link(glow, sky, 'Glow')
link(stars, sky, 'Stars')
if not lib.connect_material_property(sky, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError('could not connect the night sky')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
