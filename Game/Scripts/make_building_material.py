"""Creates /Game/Materials/M_Building, the airport and city buildings' material: the mesh's vertex
colour with a facade drawn in world space on the walls, and windows that light up at night.

The walls' vertex alpha picks the facade (see AddBuilding in MeshBuild.h and WallColour in
CityScenery.cpp):
  below 0.555  curtain wall: glass panes 1.6 m wide between aluminium mullions, an opaque
               spandrel band at each 3.6 m floor (terminals 0.5, tall city buildings 0.52)
  below 0.68   punched windows, 3.2 m by 3.6 m cells (offices and towers 0.6, houses 0.66)
  below 0.71   a car park's open decks, dark between 3 m slabs (0.7)
  below 0.75   a hangar's ribbed cladding (0.72)
  0.75 and up  plain walls; roofs (alpha 1) get faint 8 m panels so they aren't one flat tone
Glass is dark and smooth with a stronger specular, so it picks up the sky. Past the distance where
a pane is a few pixels wide the pattern fades to its average, so it doesn't shimmer. A hash of each
pane decides whether it lights at night, more of them the lower the alpha, most warm and some cool
white, scaled by the Night parameter (0 to 1).

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_building_material.py
"""
import unreal

PATH, NAME = '/Game/Materials', 'M_Building'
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


# Shared by every output: works out, for this pixel, how much of it is glass (Glass), an open car
# park deck (Open), the colour of the solid wall round them (Solid) and the pane's hash (H).
BODY = """
float3 n = normalize(Nrm);
float3 Col = C.rgb;
float Glass = 0.0, Open = 0.0, H = 0.0, Density = 0.0;
float3 Solid = Col;
if (abs(n.z) > 0.5)
{
    // Roofs: faint panels 8 m square, a little lighter or darker each.
    float2 cell = floor(Pos.xy / 800.0);
    float r = frac(sin(dot(cell, float2(27.619, 57.583))) * 43758.5453);
    Solid = Col * (0.95 + 0.1 * r);
}
else if (A < 0.75)
{
    float3 t = normalize(float3(-n.y, n.x, 0.0));
    float u = dot(Pos, t) / 100.0;
    float v = Pos.z / 100.0;
    float wu = max(abs(ddx(u)), abs(ddy(u)));
    float wv = max(abs(ddx(v)), abs(ddy(v)));
    if (A < 0.555)
    {
        float2 g = float2(u / 1.6, v / 3.6);
        float2 f = frac(g);
        float mull = step(0.045, f.x) * step(f.x, 0.955);
        float band = step(0.24, f.y);
        float fade = saturate((max(wu / 1.6, wv / 3.6) - 0.12) / 0.3);
        Glass = lerp(mull * band, 0.69, fade);
        H = frac(sin(dot(floor(g), float2(12.9898, 78.233))) * 43758.5453);
        float3 alu = float3(0.30, 0.31, 0.32);
        Solid = lerp(alu, Col * 0.7 + 0.05, (1.0 - band) * (1.0 - fade));
        Density = 2.0;   // a terminal's glass glows all over from the hall behind it
    }
    else if (A < 0.68)
    {
        float2 g = float2(u / 3.2, v / 3.6);
        float2 f = frac(g);
        float win = step(0.2, f.x) * step(f.x, 0.8) * step(0.35, f.y) * step(f.y, 0.75);
        float fade = saturate((max(wu / 3.2, wv / 3.6) - 0.1) / 0.3);
        Glass = lerp(win, 0.24, fade);
        H = frac(sin(dot(floor(g), float2(12.9898, 78.233))) * 43758.5453);
        // A slightly darker reveal round each window.
        float rev = step(0.17, f.x) * step(f.x, 0.83) * step(0.31, f.y) * step(f.y, 0.79);
        Solid = Col * lerp(1.0, 0.75, rev * (1.0 - win) * (1.0 - fade));
        Density = saturate((0.75 - A) * 4.0);
    }
    else if (A < 0.71)
    {
        float f = frac(v / 3.0);
        float fade = saturate((wv / 3.0 - 0.1) / 0.3);
        Open = lerp(step(0.3, f) * step(f, 0.86), 0.56, fade);
        H = frac(sin(dot(float2(floor(u / 8.0), floor(v / 3.0)), float2(12.9898, 78.233))) * 43758.5453);
        Density = 0.4;
    }
    else
    {
        float fade = saturate((wu / 0.6 - 0.1) / 0.3);
        float rib = lerp(step(0.5, frac(u / 0.6)), 0.5, fade);
        Solid = Col * (0.86 + 0.14 * rib);
    }
}
float3 GlassCol = Col * 0.3 + float3(0.012, 0.018, 0.026) * (0.8 + 0.4 * H);
"""

OUTPUTS = {
    'Base': (unreal.CustomMaterialOutputType.CMOT_FLOAT3,
             'return lerp(lerp(Solid, float3(0.025, 0.025, 0.025), Open), GlassCol, Glass);'),
    'Rough': (unreal.CustomMaterialOutputType.CMOT_FLOAT1,
              'return lerp(lerp(0.8, 0.95, Open), 0.06, Glass);'),
    'Spec': (unreal.CustomMaterialOutputType.CMOT_FLOAT1,
             'return lerp(0.5, 1.0, Glass);'),
    'Glow': (unreal.CustomMaterialOutputType.CMOT_FLOAT3, """
if (Night <= 0.001) return float3(0, 0, 0);
float lit = Density > 1.5 ? 0.55 + 0.25 * H : step(1.0 - 0.55 * Density, H);
float3 warm = lerp(float3(1.0, 0.68, 0.38), float3(0.8, 0.88, 1.0), step(0.75, frac(H * 7.13)));
if (Density > 1.5) warm = float3(0.95, 0.74, 0.48) * 0.28;
float3 sodium = float3(1.0, 0.62, 0.25);
return (warm * Glass + sodium * Open * 0.5) * lit * Night * (0.25 + 0.35 * frac(H * 3.7));
"""),
}
PROPERTY = {
    'Base': unreal.MaterialProperty.MP_BASE_COLOR,
    'Rough': unreal.MaterialProperty.MP_ROUGHNESS,
    'Spec': unreal.MaterialProperty.MP_SPECULAR,
    'Glow': unreal.MaterialProperty.MP_EMISSIVE_COLOR,
}

colour = node(unreal.MaterialExpressionVertexColor, -1100, 0)
pos = node(unreal.MaterialExpressionWorldPosition, -1100, 250)
nrm = node(unreal.MaterialExpressionVertexNormalWS, -1100, 400)
night = node(unreal.MaterialExpressionScalarParameter, -1100, 550, parameter_name='Night', default_value=0.0)
for row, (name, (kind, tail)) in enumerate(OUTPUTS.items()):
    custom = node(unreal.MaterialExpressionCustom, -500, row * 200)
    custom.set_editor_property('output_type', kind)
    custom.set_editor_property('description', name)
    inputs = []
    for n in ('C', 'A', 'Pos', 'Nrm', 'Night'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', n)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    custom.set_editor_property('code', BODY + tail)
    link(colour, custom, 'C')
    link(colour, custom, 'A', 'A')
    link(pos, custom, 'Pos')
    link(nrm, custom, 'Nrm')
    link(night, custom, 'Night')
    if not lib.connect_material_property(custom, '', PROPERTY[name]):
        raise RuntimeError(f'could not connect {name}')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
