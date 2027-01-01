"""Creates /Game/Materials/M_Building, the airport and city buildings' material: the mesh's vertex
colour with a facade drawn in world space on the walls, and windows that light up at night.

The walls' vertex alpha picks the facade (see AddBuilding in MeshBuild.h, AddTerminal in
TerminalBuild.cpp and WallColour in CityScenery.cpp). The first four are a terminal's, and are laid
out by the mesh's texture coordinates, so that panes start at corners and floors at the floor:
  below 0.36   the service level (0.34): u counts 1.5 m panels from 8 times the bay's kind (0 louvres,
               1 a roller door, 2 a door and a window strip, 3 offices), v is metres above the apron
  below 0.40   metal cladding (0.38): u counts panels, v is metres
  below 0.44   the glass hall (0.42): u counts panes, v is metres above its floor. Through the glass
               are the hall's ceiling lights, floor and back wall, in perspective
  below 0.48   solar panels and skylights (0.46): u counts panels, v runs 0 to 1 over two of them
  below 0.495  a jet bridge's window (0.488), which glows at night
  below 0.555  curtain wall: glass panes 1.6 m wide between aluminium mullions, an opaque
               spandrel band at each 3.6 m floor (terminals 0.5, tall city buildings 0.52)
  below 0.68   punched windows, 3.2 m by 3.6 m cells (offices and towers 0.6, houses 0.66)
  below 0.71   a car park's open decks, dark between 3 m slabs (0.7)
  below 0.725  ribbed cladding (0.72)
  below 0.735  a hangar's metal wall or roof (0.73): u and v in metres
  below 0.7435 a leaf of its sliding doors (0.74): u counts panels from 16 times the kind (0 plain,
               1 a row of windows, 2 pale panels at the top), v runs 0 to 1 up the leaf
  below 0.75   its inside through the open doors (0.747): u and v in metres, in perspective. The
               colour's red is its height over 40 m, and its green its depth over 100 m
  0.85         ground vehicles, which the floodlit apron lights from below
  0.75 and up  plain walls; roofs (alpha 1) get faint 8 m panels so they aren't one flat tone
Glass is dark and smooth with a stronger specular, so it picks up the sky. Past the distance where
a pane is a few pixels wide the pattern fades to its average, so it doesn't shimmer. A hash of each
pane decides whether it lights at night, more of them the lower the alpha, most warm and some cool
white, scaled by the Night parameter (0 to 1). Spill, set on airports only, adds the light their
lamps throw on walls and roofs.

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
float Mirror = 0.0;            // how much of the glass's colour is a mirror's
float3 Hall = float3(0, 0, 0); // light from the hall behind the glass
bool Terminal = A < 0.48;
if (Terminal)
{
    float u = UV.x, v = UV.y;
    float wu = max(abs(ddx(u)), abs(ddy(u))), wv = max(abs(ddx(v)), abs(ddy(v)));
    float fu = abs(frac(u + 0.5) - 0.5);      // panels to the nearest joint
    // A thin line of half width w at distance d, as wide as a pixel at least and fainter to match.
    #define THIN(d, w, px) ((1.0 - smoothstep(max(w, px) * 0.6, max(w, px) * 1.3, d)) * saturate((w) / max(w, px)))
    float streak = frac(sin(dot(floor(float2(u * 3.0, 1.0)), float2(41.3, 17.7))) * 9341.7);
    if (A < 0.36)
    {
        float kind = floor(u / 8.0 + 0.01), x = u - 8.0 * kind;
        float joint = max(THIN(fu, 0.012, wu), THIN(abs(frac(v / 1.15 + 0.5) - 0.5) * 1.15, 0.015, wv));
        Solid = Col * (1.0 - 0.35 * joint) * (0.92 + 0.10 * streak);
        Solid *= 1.0 - 0.45 * saturate(1.0 - v / 0.55);          // splash and grime along the bottom
        float inDoor = step(1.0, x) * step(x, 4.0) * step(v, 3.5);
        if (kind > 0.5 && kind < 1.5)
        {
            // A roller door: slats, a dark frame and a yellow bumper either side.
            float slat = 0.5 + 0.5 * sin(v * 52.0);
            float3 door = lerp(float3(0.34, 0.35, 0.35), float3(0.25, 0.26, 0.27), lerp(slat, 0.5, saturate(wv * 20.0)));
            float frame = step(0.92, x) * step(x, 4.08) * step(v, 3.62) * (1.0 - inDoor);
            Solid = lerp(Solid, door, inDoor);
            Solid = lerp(Solid, v < 1.1 ? float3(0.55, 0.36, 0.02) : float3(0.06, 0.06, 0.06), frame);
        }
        else if (kind > 1.5 && kind < 2.5)
        {
            float door = step(0.35, x) * step(x, 1.0) * step(v, 2.15);
            Solid = lerp(Solid, float3(0.10, 0.14, 0.20), door);
            Glass = step(1.6, x) * step(x, 5.6) * step(2.5, v) * step(v, 3.6) * step(0.04, fu);
        }
        else if (kind > 2.5)
        {
            Glass = step(0.5, x) * step(x, 5.5) * step(1.0, v) * step(v, 3.3) * step(0.04, fu);
        }
        else
        {
            float louvre = step(3.2, x) * step(x, 5.0) * step(1.6, v) * step(v, 3.2);
            Solid = lerp(Solid, Solid * (0.35 + 0.25 * frac(v * 9.0)), louvre * (1.0 - saturate(wv * 4.0)) + louvre * 0.6 * saturate(wv * 4.0));
        }
        H = frac(sin(dot(floor(Pos.xy / 900.0), float2(12.9898, 78.233))) * 43758.5453);
        Density = 1.0;
    }
    else if (A < 0.40)
    {
        float joint = max(THIN(fu, 0.010, wu), THIN(abs(frac(v / 1.25 + 0.5) - 0.5) * 1.25, 0.014, wv));
        float tone = frac(sin(dot(floor(float2(u, v / 1.25)), float2(27.6, 57.5))) * 43758.5);
        Solid = Col * (0.97 + 0.05 * tone) * (1.0 - 0.45 * joint) * (1.0 - 0.10 * streak * saturate(1.0 - frac(v / 11.0)));
    }
    else if (A < 0.44)
    {
        // Two storeys behind the glass, 5.4 m each, with a slab's edge between them.
        const float Storey = 5.4;
        float fv = frac(v / Storey) * Storey;
        float mull = THIN(fu, 0.022, wu);
        float rail = max(THIN(abs(fv - 2.7), 0.035, wv), THIN(abs(fv - 1.05), 0.02, wv));
        float slab = 1.0 - smoothstep(0.42, 0.42 + max(wv, 0.01), fv);
        Glass = saturate(1.0 - max(mull, rail)) * (1.0 - slab);
        Solid = lerp(float3(0.30, 0.31, 0.32), Col * 0.45, slab);
        Mirror = 0.55;
        // Where the line of sight meets the hall's ceiling, floor or back wall.
        float3 d = normalize(Pos - Eye);
        float3 t = normalize(float3(-n.y, n.x, 0.0));
        float into = max(-dot(d, n), 0.02), side = dot(d, t);
        float back = 14.0 / into;
        float flat_ = abs(d.z) < 1e-4 ? 1e5 : (d.z > 0.0 ? (Storey - 0.3 - fv) : (0.45 - fv)) / d.z;
        flat_ = max(flat_, 0.0);
        float far = min(back, flat_);
        float along = dot(Pos, t) / 100.0 + side * far, deep = into * far;
        float soft = saturate(max(0.02 * far, max(wu, wv) * 5.0));
        if (back < flat_)
        {
            float shop = frac(sin(floor(along / 7.0) * 91.7) * 4375.5);
            Hall = lerp(float3(0.20, 0.18, 0.15), float3(0.16, 0.19, 0.23), shop) * (0.6 + 0.8 * step(0.55, shop));
        }
        else if (d.z > 0.0)
        {
            float strip = smoothstep(0.38, 0.46, abs(frac(along / 3.0) - 0.5)) * step(0.15, frac(deep / 4.0));
            Hall = float3(0.16, 0.16, 0.15) + float3(1.0, 0.93, 0.80) * lerp(strip * 0.9, 0.16, soft);
        }
        else
        {
            // Seats and people near the window, as dark shapes on the pale floor.
            float seat = step(0.45, frac(sin(dot(floor(float2(along / 0.8, deep / 1.4)), float2(12.99, 78.23))) * 43758.5)) * step(frac(deep / 4.2), 0.5);
            Hall = lerp(float3(0.17, 0.165, 0.155), float3(0.05, 0.05, 0.06), lerp(seat, 0.3, soft));
        }
        Hall *= 1.0 / (1.0 + 0.05 * deep);
        H = frac(sin(dot(floor(float2(u, v / Storey)) + floor(Pos.xy / 900.0), float2(12.9898, 78.233))) * 43758.5453);
    }
    else
    {
        float line_ = max(THIN(fu, 0.025, wu), THIN(min(abs(v - 0.5), min(v, 1.0 - v)), 0.02, wv));
        float cellu = THIN(abs(frac(u * 6.0 + 0.5) - 0.5), 0.03, wu * 6.0);
        Glass = 1.0 - line_;
        Solid = float3(0.35, 0.36, 0.37);
        Mirror = 0.15;
        Hall = Col * (1.0 + 0.5 * cellu);
    }
}
else if (A < 0.495)
{
    Glass = 1.0;   // a jet bridge's window
}
else if (abs(n.z) > 0.5)
{
    // Roofs: faint panels 8 m square, a little lighter or darker each.
    float2 cell = floor(Pos.xy / 800.0);
    float r = frac(sin(dot(cell, float2(27.619, 57.583))) * 43758.5453);
    Solid = Col * (0.95 + 0.1 * r);
    if (A > 0.725 && A < 0.735)
    {
        // A metal roof: standing seams, and sheets that have weathered differently.
        float px = max(abs(ddx(UV.x)), abs(ddy(UV.x)));
        float seam = 1.0 - smoothstep(0.03, 0.03 + max(px, 0.01), abs(frac(UV.x / 0.6 + 0.5) - 0.5) * 0.6);
        float sheet = frac(sin(floor(UV.x / 4.2) * 78.23) * 43758.5);
        Solid = Col * (0.88 + 0.16 * sheet) * (1.0 - 0.3 * seam * saturate(0.12 / max(px, 0.01)));
    }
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
    else if (A > 0.725)
    {
        u = UV.x;
        v = UV.y;
        wu = max(abs(ddx(u)), abs(ddy(u)));
        wv = max(abs(ddx(v)), abs(ddy(v)));
        if (A < 0.735)
        {
            // Trapezoid ribs 30 cm apart, a lap every 5 m up, a block plinth, and streaks of dirt.
            float fade = saturate((wu / 0.3 - 0.15) / 0.35);
            float rib = lerp(smoothstep(0.15, 0.3, abs(frac(u / 0.3) - 0.5)), 0.55, fade);
            float streak = frac(sin(floor(u / 0.9) * 41.3) * 9341.7);
            float lap = 1.0 - smoothstep(0.02, 0.02 + max(wv, 0.02), abs(frac(v / 5.0 + 0.5) - 0.5) * 5.0);
            Solid = Col * (0.84 + 0.18 * rib) * (0.95 + 0.07 * streak) * (1.0 - 0.25 * lap * saturate(0.06 / max(wv, 0.01)));
            Solid = lerp(Solid, float3(0.20, 0.195, 0.185), step(v, 1.1));
            Solid *= 1.0 - 0.3 * saturate(1.0 - v / 0.5);
        }
        else if (A < 0.7435)
        {
            // Framed panels, and a black rubber foot.
            float kind = floor(u / 16.0 + 0.01), x = u - 16.0 * kind;
            float fu = abs(frac(x + 0.5) - 0.5);
            float joint = max(1.0 - smoothstep(0.03, 0.03 + max(wu, 0.01), fu), 1.0 - smoothstep(0.006, 0.006 + max(wv, 0.003), abs(frac(v * 4.0 + 0.5) - 0.5) / 4.0));
            float tone = frac(sin(dot(floor(float2(x, v * 4.0)), float2(27.6, 57.5))) * 43758.5);
            Solid = Col * (0.94 + 0.08 * tone) * (1.0 - 0.35 * joint);
            Solid = lerp(Solid, float3(0.03, 0.03, 0.03), step(v, 0.02));
            float frame_ = step(0.09, fu);
            if (kind > 0.5 && kind < 1.5) Glass = step(0.27, v) * step(v, 0.40) * frame_;
            if (kind > 1.5) Solid = lerp(Solid, float3(0.50, 0.53, 0.52), step(0.77, v) * step(v, 0.98) * frame_);
            H = frac(sin(dot(floor(Pos.xy / 3000.0), float2(12.9898, 78.233))) * 43758.5453);
            Density = 0.9;
            Open = 0.0;
        }
        else
        {
            // Where the line of sight meets the roof, the floor or the back wall of the hangar.
            float High = Col.r * 40.0, Deep = Col.g * 100.0;
            float3 d = normalize(Pos - Eye);
            float into = max(-dot(d, n), 0.02), side = dot(d, t);
            float back = Deep / into, flat_ = abs(d.z) < 1e-4 ? 1e5 : max((d.z > 0.0 ? High - v : -v) / d.z, 0.0);
            float far = min(back, flat_), along = u + side * far, deep = into * far, up = v + d.z * far;
            float soft = saturate(max(wu, wv) * 4.0);
            if (back < flat_)
            {
                float rib = lerp(step(0.5, frac(along / 1.2)), 0.5, soft);
                Hall = float3(0.30, 0.30, 0.28) * (0.8 + 0.2 * rib) * (up < 2.6 ? 0.55 : 1.0);
                // Shelves and carts along the wall.
                float bay = frac(sin(floor(along / 4.0) * 91.7) * 4375.5);
                if (bay > 0.5 && up < 1.0 + 2.0 * bay) Hall = lerp(float3(0.20, 0.05, 0.03), float3(0.04, 0.08, 0.16), step(0.75, bay));
            }
            else if (d.z > 0.0)
            {
                float truss = 1.0 - smoothstep(0.02, 0.05, abs(frac(deep / 7.0) - 0.5));
                float lamp = step(abs(frac(along / 7.0) - 0.5), 0.10) * step(abs(frac(deep / 7.0) - 0.15), 0.06);
                Hall = float3(0.11, 0.11, 0.11) * (1.0 - 0.5 * truss) + float3(3.0, 2.9, 2.6) * lerp(lamp, 0.03, soft);
            }
            else
            {
                float line_ = step(abs(frac(along / 12.0) - 0.5), 0.008 + 0.2 * soft * 0.04);
                Hall = lerp(float3(0.30, 0.30, 0.29), float3(0.50, 0.36, 0.03), line_) * (0.9 + 0.2 * frac(sin(dot(floor(float2(along, deep) / 6.0), float2(12.99, 78.23))) * 43758.5));
            }
            Hall *= 1.0 / (1.0 + 0.012 * deep);
            Solid = Hall * 0.30;   // by day it is a dim hole in a bright wall
        }
    }
    else
    {
        float fade = saturate((wu / 0.6 - 0.1) / 0.3);
        float rib = lerp(step(0.5, frac(u / 0.6)), 0.5, fade);
        Solid = Col * (0.86 + 0.14 * rib);
    }
}
float3 GlassCol = Col * 0.3 + float3(0.012, 0.018, 0.026) * (0.8 + 0.4 * H);
if (Terminal && A >= 0.40)
{
    // The glass shows the hall faintly by day, under a mirror image of the sky and the apron.
    GlassCol = A < 0.44 ? Hall * 0.55 + float3(0.05, 0.065, 0.075) * (0.9 + 0.2 * H) : Hall;
}
"""

OUTPUTS = {
    'Base': (unreal.CustomMaterialOutputType.CMOT_FLOAT3,
             'return lerp(lerp(Solid, float3(0.025, 0.025, 0.025), Open), GlassCol, Glass);'),
    'Rough': (unreal.CustomMaterialOutputType.CMOT_FLOAT1,
              'return lerp(lerp(0.8, 0.95, Open), 0.06, Glass);'),
    'Spec': (unreal.CustomMaterialOutputType.CMOT_FLOAT1,
             'return lerp(0.5, 1.0, Glass);'),
    'Metal': (unreal.CustomMaterialOutputType.CMOT_FLOAT1,
              'return Glass * Mirror;'),
    'Glow': (unreal.CustomMaterialOutputType.CMOT_FLOAT3, """
if (Night <= 0.001) return float3(0, 0, 0);
// Light spilled on an airport's own walls and roofs by all its lamps, a little everywhere.
float3 spill = Solid * (1.0 - Glass) * float3(1.0, 0.88, 0.70) * Spill * Night;
if (A > 0.83 && A < 0.87) return spill * (0.11 - 0.07 * n.z);
if (A >= 0.48 && A < 0.495) return float3(1.0, 0.84, 0.62) * 0.22 * Night;
if (A < 0.36)
{
    // A lamp under the ledge in the middle of each bay, throwing a scallop down the wall.
    float x = UV.x - 8.0 * floor(UV.x / 8.0 + 0.01), drop = max(4.5 - UV.y, 0.0), across = (x - 3.0) * 1.5 / (0.6 + 0.55 * drop);
    spill *= 0.10 + 1.1 * exp(-across * across) / (1.0 + 0.30 * drop);
}
else spill *= A < 0.40 ? 0.14 * exp(-max(UV.y - 8.0, 0.0) / 16.0) : A < 0.44 ? 0.10 : (A > 0.735 && A < 0.7435 && abs(n.z) < 0.5) ? 0.05 + 0.45 * exp(3.0 * (min(UV.y, 1.0) - 1.0)) : (A > 0.71 && A < 0.75) ? 0.045 : (A < 0.75 && abs(n.z) < 0.5) ? 0.06 : 0.018;
if (A >= 0.44 && A < 0.48) return Col.g > 0.05 ? float3(1.0, 0.86, 0.66) * Glass * Night * 0.10 : spill;
if (Terminal && A >= 0.40) return spill + (A < 0.44) *  Hall * float3(1.0, 0.86, 0.66) * Glass * Night * 0.30;
if (A > 0.7435 && A < 0.75 && abs(n.z) < 0.5) return Hall * float3(1.0, 0.95, 0.86) * Night * 0.55;
float lit = Density > 1.5 ? 0.55 + 0.25 * H : step(1.0 - 0.55 * Density, H);
float3 warm = lerp(float3(1.0, 0.68, 0.38), float3(0.8, 0.88, 1.0), step(0.75, frac(H * 7.13)));
if (Density > 1.5) warm = float3(0.95, 0.74, 0.48) * 0.28;
float3 sodium = float3(1.0, 0.62, 0.25);
return spill + (warm * Glass + sodium * Open * 0.5) * lit * Night * (0.25 + 0.35 * frac(H * 3.7));
"""),
}
PROPERTY = {
    'Base': unreal.MaterialProperty.MP_BASE_COLOR,
    'Rough': unreal.MaterialProperty.MP_ROUGHNESS,
    'Spec': unreal.MaterialProperty.MP_SPECULAR,
    'Metal': unreal.MaterialProperty.MP_METALLIC,
    'Glow': unreal.MaterialProperty.MP_EMISSIVE_COLOR,
}

colour = node(unreal.MaterialExpressionVertexColor, -1100, 0)
pos = node(unreal.MaterialExpressionWorldPosition, -1100, 250)
nrm = node(unreal.MaterialExpressionVertexNormalWS, -1100, 400)
night = node(unreal.MaterialExpressionScalarParameter, -1100, 550, parameter_name='Night', default_value=0.0)
uv = node(unreal.MaterialExpressionTextureCoordinate, -1100, 700)
spill = node(unreal.MaterialExpressionScalarParameter, -1100, 950, parameter_name='Spill', default_value=0.0)
eye = node(unreal.MaterialExpressionCameraPositionWS, -1100, 850)
for row, (name, (kind, tail)) in enumerate(OUTPUTS.items()):
    custom = node(unreal.MaterialExpressionCustom, -500, row * 200)
    custom.set_editor_property('output_type', kind)
    custom.set_editor_property('description', name)
    inputs = []
    for n in ('C', 'A', 'Pos', 'Nrm', 'Night', 'UV', 'Eye', 'Spill'):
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
    link(uv, custom, 'UV')
    link(eye, custom, 'Eye')
    link(spill, custom, 'Spill')
    if not lib.connect_material_property(custom, '', PROPERTY[name]):
        raise RuntimeError(f'could not connect {name}')
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(f'{PATH}/{NAME}')
unreal.log(f'MATERIAL {PATH}/{NAME} saved')
