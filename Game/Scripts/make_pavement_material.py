"""Creates the airports' two ground materials.

/Game/Materials/M_Pavement: runways, taxiways and aprons, the mesh's vertex colour with wear drawn
in world space. The vertex alpha says what the surface is:
  below 0.25   grass or gravel: blotches only
  below 0.45   a runway: paving lanes, blotches and a few cracks
  below 0.80   a taxiway or its shoulder: weathered asphalt with paving lanes of slightly different
               ages, rectangular repair patches with sealed edges, and wandering sealed cracks
  0.80 and up  concrete: slabs 7.5 m square, each its own tone (one in fifteen newer and paler, one in
               twenty older and darker), dirty joints, a crack across some, oil spots and spills
Everything has blotches from 45 m down to grain a couple of centimetres across, and a bumpy surface
(a world space normal from the same noise), so a low sun and wet pavement show it isn't flat.
Lines thinner than a pixel are widened to a pixel and faded to match, so they don't shimmer.

Wet (0 to 1, set from the runway condition) darkens the surface and makes it glossy, with shinier
puddles in the low spots. Snow (0 to 1) covers it in patchy white, with drifts and bare patches.
The slab grid runs along GridYaw (radians, the airport's longest runway in world axes, set by
AAirportActor), so the joints line up with the airfield.

/Game/Materials/M_PavementStain: multiplies what is under it, for tyre marks along the taxiway
centrelines and the oil and rubber on the stands. The vertex colour's red is how dark.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_pavement_material.py
"""
import unreal

PATH = '/Game/Materials'
lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mat = None


def create(name):
    global mat
    if unreal.EditorAssetLibrary.does_asset_exist(f'{PATH}/{name}'):
        unreal.EditorAssetLibrary.delete_asset(f'{PATH}/{name}')
    mat = tools.create_asset(name, PATH, unreal.Material, unreal.MaterialFactoryNew())


def node(cls, x, y, **props):
    n = lib.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin, out=''):
    if not lib.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'could not connect {a.get_name()} to {b.get_name()}.{pin}')


def finish(name):
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(f'{PATH}/{name}')
    unreal.log(f'MATERIAL {PATH}/{name} saved')


# The hash wraps every 1024 cells, because far from the world's origin big numbers lose the digits
# a hash depends on and the noise turns to stripes.
NOISE = """
struct FN
{
    float Hash(float2 p)
    {
        p -= 1024.0 * floor(p / 1024.0);
        float3 q = frac(p.xyx * 0.1031);
        q += dot(q, q.yzx + 33.33);
        return frac((q.x + q.y) * q.z);
    }
    float Noise(float2 p)
    {
        float2 i = floor(p), f = frac(p);
        float2 u = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), u.x), lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), u.x), u.y);
    }
    float Fbm(float2 p)
    {
        float2 a = float2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y) * 2.1 + 7.3;
        float2 b = float2(0.6 * p.x + 0.8 * p.y, -0.8 * p.x + 0.6 * p.y) * 4.3 + 3.1;
        return 0.52 * Noise(p) + 0.30 * Noise(a) + 0.18 * Noise(b);
    }
    // A line w metres either side of distance d, never under a pixel wide but fainter instead.
    float Line(float d, float w, float px)
    {
        float W = max(w, px * 0.7);
        return (1.0 - smoothstep(W * 0.6, W * 1.3, d)) * saturate(w / W);
    }
    // The surface's height in metres, for its bumps.
    float Height(float2 p, float fine, float grain)
    {
        float h = 0.030 * Noise(p / 3.1 + 5.0) + 0.010 * fine * Noise(p / 0.6);
        return grain > 0.0 ? h + 0.0035 * grain * Noise(p * 30.0) : h;
    }
};
FN N;
float cs = cos(Yaw), sn = sin(Yaw);
float2 w = Pos.xy / 100.0;
float2 p = float2(dot(w, float2(cs, sn)), dot(w, float2(-sn, cs)));
float px = max(length(ddx(p)), length(ddy(p)));
"""

BODY = NOISE + """
float3 c = C.rgb;
float big = N.Fbm(p / 45.0), mid = N.Fbm(p / 8.0 + 13.0);
float fade1 = 1.0 - saturate(px * 1.5), fadeG = 1.0 - saturate(px * 30.0);
float shade = 1.0 + 0.42 * (big - 0.5) + 0.34 * (mid - 0.5);
if (fade1 > 0.0) shade += 0.22 * (N.Fbm(p / 1.1 + 3.0) - 0.5) * fade1;
if (fadeG > 0.0) shade += 0.34 * (N.Noise(p * 42.0) - 0.5) * fadeG;
float gloss = 0.0;   // sealant and oil are smoother than the pavement
if (A >= 0.25)
{
    float2 warp = p + 1.6 * (float2(N.Noise(p / 4.0 + 11.0), N.Noise(p / 4.0 + 37.0)) - 0.5)
                    + 0.35 * (float2(N.Noise(p / 0.7 + 21.0), N.Noise(p / 0.7 + 57.0)) - 0.5);
    if (A < 0.8)
    {
        bool taxi = A >= 0.45;
        // Paving lanes, each laid on a different day.
        float lane = floor(p.y / 7.5);
        shade *= 0.93 + 0.14 * N.Hash(float2(lane, floor(p.x / 160.0 + 0.37 * lane)));
        float ly = abs(frac(p.y / 7.5 + 0.5) - 0.5) * 7.5;
        shade *= 1.0 - 0.30 * N.Line(ly + 0.10 * N.Noise(p / 1.5), 0.05, px);
        // Long faint streaks the way the traffic runs.
        shade *= 1.0 + 0.10 * (N.Noise(float2(p.x / 22.0, p.y / 0.6)) - 0.5) * fade1;
        if (taxi)
        {
            // Repairs: one rectangle in about a third of the 36 by 15 m cells.
            float2 cell = floor(p / float2(36.0, 15.0));
            float r = N.Hash(cell + 91.0);
            if (r < 0.36)
            {
                float2 hs = float2(3.0 + 11.0 * N.Hash(cell + 5.0), 1.6 + 3.6 * N.Hash(cell + 17.0));
                float2 mid2 = (cell + 0.5) * float2(36.0, 15.0) + (float2(N.Hash(cell + 29.0), N.Hash(cell + 43.0)) - 0.5) * (float2(36.0, 15.0) - 2.0 * hs);
                float2 d = abs(p - mid2) - hs;
                float e = max(d.x, d.y);
                float tone = r < 0.20 ? 0.55 + 0.9 * r : 1.14 + 0.9 * (r - 0.20);
                shade *= lerp(1.0, tone, saturate(0.5 - e / max(px, 0.02)));
                float seal = N.Line(abs(e), 0.05, px);
                shade *= 1.0 - 0.45 * seal;
                gloss = max(gloss, seal);
            }
        }
        // Cracks: the borders between warped cells 9 to 13 m across, sealed with tar, in the worn areas.
        float worn = smoothstep(taxi ? 0.40 : 0.62, taxi ? 0.55 : 0.75, N.Noise(p / 33.0 + 71.0));
        if (worn > 0.0)
        {
            float2 q = warp / float2(13.0, 9.0), iq = floor(q), fq = q - iq;
            float f1 = 9.0, f2 = 9.0;
            for (int y = -1; y <= 1; ++y)
            {
                for (int x = -1; x <= 1; ++x)
                {
                    float2 o = float2(x, y);
                    float2 s = o + 0.15 + 0.7 * float2(N.Hash(iq + o + 7.0), N.Hash(iq + o + 131.0)) - fq;
                    float dd = length(s);
                    if (dd < f1) { f2 = f1; f1 = dd; }
                    else if (dd < f2) { f2 = dd; }
                }
            }
            float crack = N.Line((f2 - f1) * 5.0, 0.055, px) * worn * step(0.25, N.Noise(p / 9.0 + 19.0));
            shade *= 1.0 - 0.60 * crack;
            gloss = max(gloss, crack);
        }
    }
    else
    {
        float2 g = p / 7.5, cell = floor(g);
        float2 f = frac(g), e2 = min(f, 1.0 - f) * 7.5;
        float e = min(e2.x, e2.y);
        float h = N.Hash(cell), h2 = N.Hash(cell + 311.0), h3 = N.Hash(cell + 67.0);
        float tone = 0.95 + 0.10 * h;
        if (h2 > 0.935) tone = 1.20;
        else if (h2 < 0.05) tone = 0.80;
        shade *= tone;
        // Dirt gathers along the joints, and the sealant in them is nearly black.
        shade *= 1.0 - 0.13 * exp(-e / 0.30) * fade1 * (0.5 + N.Noise(p / 2.0));
        float joint = N.Line(e, 0.022, px);
        shade *= 1.0 - 0.60 * joint;
        gloss = max(gloss, 0.1 * joint);
        if (h3 > 0.80)
        {
            // A crack right across this slab, one way or the other.
            float2 q = h3 > 0.9 ? f : f.yx;
            float at = 0.25 + 0.5 * frac(h3 * 57.0) + 0.5 * (frac(h3 * 131.0) - 0.5) * (q.x - 0.5);
            float2 wob = warp - p;
            shade *= 1.0 - 0.45 * N.Line(abs(q.y - at) * 7.5 + 0.22 * abs(wob.x + wob.y) - 0.05, 0.018, px);
        }
        // Spills where equipment stands, and single drips.
        float spill = smoothstep(0.54, 0.72, N.Fbm(p / 2.4 + 17.0)) * smoothstep(0.42, 0.70, N.Noise(p / 16.0 + 5.0));
        shade *= 1.0 - 0.22 * spill;
        float2 dc = floor(p / 2.2);
        float dr = N.Hash(dc + 401.0);
        if (dr < 0.16)
        {
            float2 at = (dc + 0.25 + 0.5 * float2(N.Hash(dc + 3.0), N.Hash(dc + 9.0))) * 2.2;
            float rad = 0.08 + 1.9 * dr;
            float drip = 1.0 - smoothstep(rad * 0.3, rad, length(p - at) + 0.12 * (N.Noise(p * 6.0) - 0.5));
            shade *= 1.0 - 0.30 * drip * fade1;
            spill = max(spill, drip);
        }
        gloss = max(gloss, 0.08 * spill);
    }
    c *= lerp(float3(1.03, 1.0, 0.95), float3(0.97, 1.0, 1.03), saturate(mid * 1.6 - 0.3));
}
shade = max(shade, 0.15);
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
              'float dry = lerp(0.93, 0.72, gloss) - 0.03 * saturate((1.0 - shade) * 2.0);\n'
              'float puddle = smoothstep(0.55, 0.8, N.Noise(p / 6.0 + 3.0));\n'
              'float r = lerp(dry, lerp(0.32, 0.08, puddle), Wet);\n'
              'return lerp(r, 0.65, saturate(Snow));'),
}
# Slopes from the height a few millimetres to a few centimetres away, more as the pixels get bigger.
NORMAL = NOISE + """
float fine = 1.0 - saturate(px * 3.0), grain = 1.0 - saturate(px * 35.0);
float d = max(0.008, px);
float h0 = N.Height(p, fine, grain);
float2 s = float2(N.Height(p + float2(d, 0), fine, grain) - h0, N.Height(p + float2(0, d), fine, grain) - h0) / d;
s *= (1.0 - saturate(px * 0.8)) * (1.0 - 0.7 * Wet) * (1.0 - 0.5 * saturate(Snow));
return normalize(normalize(Up) - float3(s.x * cs - s.y * sn, s.x * sn + s.y * cs, 0.0));
"""


def custom_node(kind, name, inputs, code, x, y):
    custom = node(unreal.MaterialExpressionCustom, x, y)
    custom.set_editor_property('output_type', kind)
    custom.set_editor_property('description', name)
    pins = []
    for n in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', n)
        pins.append(ci)
    custom.set_editor_property('inputs', pins)
    custom.set_editor_property('code', code)
    for n, (src, out) in inputs.items():
        link(src, custom, n, out)
    return custom


def to_property(custom, prop):
    if not lib.connect_material_property(custom, '', prop):
        raise RuntimeError(f'could not connect {custom.get_name()}')


create('M_Pavement')
mat.set_editor_property('tangent_space_normal', False)
colour = node(unreal.MaterialExpressionVertexColor, -1100, 0)
pos = node(unreal.MaterialExpressionWorldPosition, -1100, 250)
up = node(unreal.MaterialExpressionVertexNormalWS, -1100, 350)
yaw = node(unreal.MaterialExpressionScalarParameter, -1100, 450, parameter_name='GridYaw', default_value=0.0)
wetp = node(unreal.MaterialExpressionScalarParameter, -1100, 600, parameter_name='Wet', default_value=0.0)
snowp = node(unreal.MaterialExpressionScalarParameter, -1100, 750, parameter_name='Snow', default_value=0.0)
common = {'Pos': (pos, ''), 'Yaw': (yaw, ''), 'Wet': (wetp, ''), 'Snow': (snowp, '')}
PROPERTY = {'Base': unreal.MaterialProperty.MP_BASE_COLOR, 'Rough': unreal.MaterialProperty.MP_ROUGHNESS}
for row, (name, (kind, tail)) in enumerate(OUTPUTS.items()):
    to_property(custom_node(kind, name, {'C': (colour, ''), 'A': (colour, 'A'), **common}, BODY + tail, -500, row * 250), PROPERTY[name])
to_property(custom_node(unreal.CustomMaterialOutputType.CMOT_FLOAT3, 'Bumps', {'Up': (up, ''), **common}, NORMAL, -500, 500), unreal.MaterialProperty.MP_NORMAL)
finish('M_Pavement')

create('M_PavementStain')
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MODULATE)
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('translucency_pass', unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)
colour = node(unreal.MaterialExpressionVertexColor, -1100, 0)
pos = node(unreal.MaterialExpressionWorldPosition, -1100, 250)
yaw = node(unreal.MaterialExpressionScalarParameter, -1100, 450, parameter_name='GridYaw', default_value=0.0)
to_property(custom_node(unreal.CustomMaterialOutputType.CMOT_FLOAT3, 'Stain', {'S': (colour, 'R'), 'Pos': (pos, ''), 'Yaw': (yaw, '')}, NOISE + """
float n = 0.35 + 0.9 * N.Fbm(p / 2.6 + 9.0) + 0.35 * (N.Noise(p / 0.35) - 0.5) * (1.0 - saturate(px * 4.0));
return lerp(float3(1, 1, 1), float3(0.20, 0.19, 0.18), saturate(S * n));
""", -500, 0), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish('M_PavementStain')
