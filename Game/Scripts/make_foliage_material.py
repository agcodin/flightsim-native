"""Creates /Game/Materials/M_Foliage for the city scenery's trees (instanced cones and spheres) and
their trunks (instanced cylinders). The shapes stay a few triangles each and the material does the
rest: it cuts the surface away so that leaves have ragged
edges, conifers hang in tiers (Tiers) and bare trees are open twigs (Bare). Cut 0 leaves a shape
whole, for the trunks. Past the distance where the gaps are smaller than a pixel, a coarser
grain keeps the same share of it. Nothing here moves the surface: that cost a quarter of the frame rate over
woods, so the lumps are in SM_Crown instead. The inside shows through the gaps, darker. Colour is darkened by up to 45% per instance so a wood isn't one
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
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
mat.set_editor_property('two_sided', True)


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


NOISE = """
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
"""

colour = node(unreal.MaterialExpressionVectorParameter, -900, 0, parameter_name='Colour',
              default_value=unreal.LinearColor(0.04, 0.08, 0.03, 1))
rand = node(unreal.MaterialExpressionPerInstanceRandom, -900, 200)
pos = node(unreal.MaterialExpressionWorldPosition, -900, 350)
nrm = node(unreal.MaterialExpressionVertexNormalWS, -900, 500)
shade = node(unreal.MaterialExpressionCustom, -500, 100)
shade.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
inputs = []
for n in ('C', 'R', 'Pos', 'Nrm', 'Front', 'Tiers'):
    ci = unreal.CustomInput()
    ci.set_editor_property('input_name', n)
    inputs.append(ci)
shade.set_editor_property('inputs', inputs)
shade.set_editor_property('code', NOISE + """
FN N;
float3 p = Pos / 100.0;
float px = max(length(ddx(p)), length(ddy(p)));
float clumps = 0.9 * (N.Noise(p / 0.8) - 0.5) * (1.0 - saturate(px * 3.0)) + 0.6 * (N.Noise(p / 2.5) - 0.5);
float under = 0.6 + 0.4 * saturate(normalize(Nrm).z * 0.6 + 0.5);
float3 base = C.rgb * (0.55 + 0.45 * R) * float3(1.0 + 0.3 * frac(R * 7.1), 1.0, 1.0);
float fine = saturate(1.0 - px * 5.0);
float gaps = lerp(1.0, 0.35 + 1.1 * smoothstep(0.25, 0.65, N.Noise(p / 0.45 + R * 23.0)), fine);
return base * under * gaps * (1.0 + clumps) * (Front > 0.0 ? 1.0 : 0.45) * (1.0 - 0.45 * Tiers * frac(p.z / 1.5 + R));
""")
link(colour, shade, 'C')
link(rand, shade, 'R')
link(pos, shade, 'Pos')
link(nrm, shade, 'Nrm')
front = node(unreal.MaterialExpressionTwoSidedSign, -900, 620)
link(front, shade, 'Front')


def custom(code, out_type, x, y, pins):
    c = node(unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property('output_type', out_type)
    made = []
    for n in pins:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', n)
        made.append(ci)
    c.set_editor_property('inputs', made)
    c.set_editor_property('code', NOISE + code)
    for n, src in pins.items():
        link(src, c, n)
    return c


def scalar(name, value, y):
    return node(unreal.MaterialExpressionScalarParameter, -900, y, parameter_name=name, default_value=value)


cut, bare, tiers = scalar('Cut', 1.0, 750), scalar('Bare', 0.0, 850), scalar('Tiers', 0.0, 950)
link(tiers, shade, 'Tiers')
view = node(unreal.MaterialExpressionCameraVectorWS, -900, 1150)
mask = custom("""
if (Cut <= 0.0) { return 1.0; }
FN N;
float3 p = Pos / 100.0;
float px = max(length(ddx(p)), length(ddy(p)));
float facing = abs(dot(normalize(Nrm), Eye));
// Grain no finer than the pixels, in steps of two so that it stays put on the tree as it nears.
float size = exp2(ceil(log2(max(px * 2.2, 0.12))));
float grain = N.Noise(p / size + R * 31.0);
float keep;
if (Bare > 0.5)
{
    // Twigs are the lines where a noise crosses its middle, in three sizes.
    float near = saturate(px * 9.0 - 0.5);
    float a = abs(N.Noise(p / 0.9 + R * 17.0) - 0.5), b = abs(N.Noise(p / 0.4 + R * 31.0) - 0.5), c = abs(N.Noise(p / 0.17 + R * 47.0) - 0.5);
    float lines = max(max(step(a, 0.028), step(b, 0.04)), step(c, 0.075));
    float edge = step(0.25, facing + 0.5 * N.Noise(p / 0.5));
    keep = lerp(lines, step(grain, 0.34 + 0.12 * facing), near) * edge;
}
else
{
    float n = 0.5 * N.Noise(p / 0.8 + R * 17.0) + 0.5 * grain;
    float tier = Tiers * frac(p.z / 1.5 + R);
    keep = step(0.62, facing * 0.85 + n * 0.85 - 0.75 * tier + 0.1 * Tiers) * step(0.24, n + 0.3 * Tiers);
}
return keep;
""",
              unreal.CustomMaterialOutputType.CMOT_FLOAT1, -500, 800,
              {'Cut': cut, 'Bare': bare, 'Tiers': tiers, 'Pos': pos, 'Nrm': nrm, 'R': rand, 'Eye': view})
if not lib.connect_material_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK):
    raise RuntimeError('could not connect the mask')
if not lib.connect_material_property(shade, '', unreal.MaterialProperty.MP_BASE_COLOR):
    raise RuntimeError('could not connect the foliage colour')
rough = node(unreal.MaterialExpressionConstant, -300, 250, r=0.9)
lib.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
