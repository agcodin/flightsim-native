"""Creates /Game/Materials/M_Foliage for the city scenery's trees (instanced cones and spheres) and
their trunks (instanced cylinders): Colour, darkened by up to 45% per instance so a wood isn't one
flat green, broken into leaf clumps by world-space noise at about 0.8 m and 3 m, and darker
underneath, where the crown shades itself. The clumps fade out with distance so they don't
shimmer.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_foliage_material.py
"""
import unreal

PATH, NAME = '/Game/Materials', 'M_Foliage'
lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{NAME}'):
    unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{NAME}')
mat = tools.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('used_with_instanced_static_meshes', True)


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


colour = node(unreal.MaterialExpressionVectorParameter, -900, 0, parameter_name='Colour',
              default_value=unreal.LinearColor(0.04, 0.08, 0.03, 1))
rand = node(unreal.MaterialExpressionPerInstanceRandom, -900, 200)
pos = node(unreal.MaterialExpressionWorldPosition, -900, 350)
nrm = node(unreal.MaterialExpressionVertexNormalWS, -900, 500)
shade = node(unreal.MaterialExpressionCustom, -500, 100)
shade.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
inputs = []
for n in ('C', 'R', 'Pos', 'Nrm'):
    ci = unreal.CustomInput()
    ci.set_editor_property('input_name', n)
    inputs.append(ci)
shade.set_editor_property('inputs', inputs)
shade.set_editor_property('code', """
struct FN
{
    float Hash(float3 p) { return frac(sin(dot(p, float3(127.1, 311.7, 74.7))) * 43758.5453); }
    float Noise(float3 p)
    {
        float3 i = floor(p), f = frac(p);
        float3 u = f * f * (3.0 - 2.0 * f);
        float a = lerp(lerp(Hash(i), Hash(i + float3(1, 0, 0)), u.x), lerp(Hash(i + float3(0, 1, 0)), Hash(i + float3(1, 1, 0)), u.x), u.y);
        float b = lerp(lerp(Hash(i + float3(0, 0, 1)), Hash(i + float3(1, 0, 1)), u.x), lerp(Hash(i + float3(0, 1, 1)), Hash(i + float3(1, 1, 1)), u.x), u.y);
        return lerp(a, b, u.z);
    }
};
FN N;
float3 p = Pos / 100.0;
float px = max(length(ddx(p)), length(ddy(p)));
float clumps = 0.9 * (N.Noise(p / 0.8) - 0.5) * (1.0 - saturate(px * 3.0)) + 0.6 * (N.Noise(p / 2.5) - 0.5);
float under = 0.6 + 0.4 * saturate(normalize(Nrm).z * 0.6 + 0.5);
float3 base = C.rgb * (0.55 + 0.45 * R) * float3(1.0 + 0.3 * frac(R * 7.1), 1.0, 1.0);
return base * under * (1.0 + clumps);
""")
link(colour, shade, 'C')
link(rand, shade, 'R')
link(pos, shade, 'Pos')
link(nrm, shade, 'Nrm')
if not lib.connect_material_property(shade, '', unreal.MaterialProperty.MP_BASE_COLOR):
    raise RuntimeError('could not connect the foliage colour')
rough = node(unreal.MaterialExpressionConstant, -300, 250, r=0.9)
lib.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
