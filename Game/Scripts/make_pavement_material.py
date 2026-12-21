"""Creates /Game/Materials/M_Pavement for the airports' runways, taxiways and aprons: the mesh's
vertex colour with detail drawn in world space so a big apron isn't one flat grey.

  everything   mottling at three scales (about 40 m, 7 m and 1 m), a few percent each way
  concrete     (vertex colour brighter than 0.09, the aprons) slabs 7.5 m square with a dark
               joint between them, each slab a little lighter or darker, and darker oil stains
               scattered over it
  asphalt      (the runways and taxiways) a faint darker band down every 7.5 m, the paving
               lanes, and the same mottling
Wet (0 to 1, set from the runway condition) darkens the surface and makes it glossy, with shinier
puddles in the low spots. Snow (0 to 1) covers it in patchy white, with drifts and bare patches.
The slab grid runs along GridYaw (radians, the airport's longest runway in world axes, set by
AAirportActor), so the joints line up with the airfield. Joints and lanes fade out where they
would be under a pixel wide, so the grid doesn't shimmer in the distance.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_pavement_material.py
"""
import unreal

PATH, NAME = '/Game/Materials', 'M_Pavement'
lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


BODY = """
struct FN
{
    float Hash(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
    float Noise(float2 p)
    {
        float2 i = floor(p), f = frac(p);
        float2 u = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), u.x), lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), u.x), u.y);
    }
};
FN N;
float3 c = C.rgb;
float cs = cos(Yaw), sn = sin(Yaw);
float2 w = Pos.xy / 100.0;
float2 p = float2(dot(w, float2(cs, sn)), dot(w, float2(-sn, cs)));
float px = max(length(ddx(p)), length(ddy(p)));
float mott = 1.0 + 0.10 * (N.Noise(p / 40.0) - 0.5) + 0.07 * (N.Noise(p / 7.0) - 0.5);
mott += 0.05 * (N.Noise(p) - 0.5) * (1.0 - saturate(px * 4.0));
float shade = mott;
float lum = (c.r + c.g + c.b) / 3.0;
float sharp = 1.0 - saturate((px / 7.5 - 0.004) / 0.012);
if (lum > 0.09)
{
    float2 g = p / 7.5;
    float2 f = frac(g);
    float2 e = min(f, 1.0 - f) * 7.5;
    float joint = 1.0 - step(0.025, min(e.x, e.y));
    float slab = N.Hash(floor(g));
    shade *= 0.93 + 0.14 * slab;
    shade *= lerp(1.0, 0.62, joint * sharp);
    float stain = smoothstep(0.84, 0.95, N.Noise(p / 1.2 + 17.0)) * smoothstep(0.65, 0.85, N.Noise(p / 19.0 + 5.0));
    shade *= 1.0 - 0.18 * stain;
}
else
{
    float f = frac(p.y / 7.5);
    float lane = 1.0 - step(0.012, min(f, 1.0 - f));
    shade *= lerp(1.0, 0.85, lane * sharp);
    // Aggregate: fine grain a few centimetres across, gone by the time it's under a pixel.
    shade *= 1.0 + 0.12 * (N.Noise(p * 9.0) - 0.5) * (1.0 - saturate(px * 25.0));
}
"""

OUTPUTS = {
    'Base': (unreal.CustomMaterialOutputType.CMOT_FLOAT3,
             'float puddle = smoothstep(0.55, 0.8, N.Noise(p / 6.0 + 3.0));\n'
             'float3 wet = c * shade * lerp(1.0, 0.55 - 0.1 * puddle, Wet);\n'
             # Three layers of noise at different sizes, each turned so their grids don't line up
             # (one layer alone showed its square cells as blocks), and a soft edge to the drifts.
             'float drift = 0.5 * N.Noise(p / 23.0 + 9.0) + 0.3 * N.Noise(float2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y) / 8.3 + 2.0)'
             ' + 0.2 * N.Noise(float2(0.6 * p.x + 0.8 * p.y, -0.8 * p.x + 0.6 * p.y) / 2.9 + 5.0);\n'
             'float cover = Snow * smoothstep(0.30, 0.58, drift + 0.12);\n'
             'float3 snow = float3(0.80, 0.82, 0.86) * (0.94 + 0.08 * N.Noise(p / 1.7 + 4.0));\n'
             'return lerp(wet, snow, saturate(cover));'),
    'Rough': (unreal.CustomMaterialOutputType.CMOT_FLOAT1,
              'float dry = lerp(0.92, 0.78, saturate((1.0 - shade) * 3.0));\n'
              'float puddle = smoothstep(0.55, 0.8, N.Noise(p / 6.0 + 3.0));\n'
              'float r = lerp(dry, lerp(0.32, 0.08, puddle), Wet);\n'
              'return lerp(r, 0.65, saturate(Snow));'),
}
PROPERTY = {'Base': unreal.MaterialProperty.MP_BASE_COLOR, 'Rough': unreal.MaterialProperty.MP_ROUGHNESS}

colour = node(unreal.MaterialExpressionVertexColor, -1100, 0)
pos = node(unreal.MaterialExpressionWorldPosition, -1100, 250)
yaw = node(unreal.MaterialExpressionScalarParameter, -1100, 450, parameter_name='GridYaw', default_value=0.0)
wetp = node(unreal.MaterialExpressionScalarParameter, -1100, 600, parameter_name='Wet', default_value=0.0)
snowp = node(unreal.MaterialExpressionScalarParameter, -1100, 750, parameter_name='Snow', default_value=0.0)
for row, (name, (kind, tail)) in enumerate(OUTPUTS.items()):
    custom = node(unreal.MaterialExpressionCustom, -500, row * 250)
    custom.set_editor_property('output_type', kind)
    custom.set_editor_property('description', name)
    inputs = []
    for n in ('C', 'Pos', 'Yaw', 'Wet', 'Snow'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', n)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    custom.set_editor_property('code', BODY + tail)
    link(colour, custom, 'C')
    link(pos, custom, 'Pos')
    link(yaw, custom, 'Yaw')
    link(wetp, custom, 'Wet')
    link(snowp, custom, 'Snow')
    if not lib.connect_material_property(custom, '', PROPERTY[name]):
        raise RuntimeError(f'could not connect {name}')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
