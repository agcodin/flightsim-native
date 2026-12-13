"""Creates /Game/Cockpit/M_CockpitPBR, the material of the code-built flight decks' structure and
moving parts (Game/Source/FlightSim/Cockpit.cpp), and imports its detail textures from
Aircraft/Cockpit/textures (made by Aircraft/cockpit_textures.py).

The base colour is the mesh's vertex colour; the vertex alpha picks one of eight surface classes
(CockpitDeck::ECockpitMat), whose roughness, metalness and grain strengths come from an 8 x 1
lookup texture. UV0 is a box projection in metres made by the mesh builder, so the grain keeps its
real size on every face. Glow (0 by day) lights the surfaces by their own colour, for the flood
lights' spill at night, as M_SignLit did.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script="<abs path>/make_cockpit_material.py <abs path to textures>"
"""
import os, sys
import unreal

tex_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Aircraft', 'Cockpit', 'textures')
lib = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
FOLDER = '/Game/Cockpit'


def import_texture(name, kind):
    t = unreal.AssetImportTask()
    t.filename = os.path.join(tex_dir, f'{name}.png')
    t.destination_path = FOLDER
    t.automated = True
    t.replace_existing = True
    t.save = False
    tools.import_asset_tasks([t])
    tex = lib.load_asset(f'{FOLDER}/{name}')
    tex.set_editor_property('srgb', False)
    if kind == 'N':
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property('flip_green_channel', True)
    elif kind == 'LUT':
        # Exact texels: no compression, no filtering between classes, no mips.
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
        tex.set_editor_property('filter', unreal.TextureFilter.TF_NEAREST)
        tex.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    else:
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
    lib.save_loaded_asset(tex)
    return tex


fine = import_texture('T_CockpitFine_N', 'N')
cloth = import_texture('T_CockpitCloth_N', 'N')
mask = import_texture('T_CockpitMask', 'M')
lut = import_texture('T_CockpitMatLUT', 'LUT')

PATH = f'{FOLDER}/M_CockpitPBR'
if lib.does_asset_exist(PATH):
    lib.delete_asset(PATH)
mat = tools.create_asset('M_CockpitPBR', FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def node(cls, x, y, **props):
    n = mel.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin_in, pin_out=''):
    if not mel.connect_material_expressions(a, pin_out, b, pin_in):
        raise RuntimeError(f'could not link {pin_out} to {pin_in}')


def out(a, prop, pin_out=''):
    if not mel.connect_material_property(a, pin_out, prop):
        raise RuntimeError(f'could not connect {prop}')


S = unreal.MaterialSamplerType
M = unreal.MaterialProperty
vc = node(unreal.MaterialExpressionVertexColor, -1600, 0)
# The vertex colour node has no RGB pin (its unnamed output is RGBA), so mask it.
rgb = node(unreal.MaterialExpressionComponentMask, -1400, 0, r=True, g=True, b=True)
link(vc, rgb, '')

# The class's row in the lookup texture: alpha k/7 to the middle of texel k.
la = node(unreal.MaterialExpressionMultiply, -1400, 400, const_b=0.875)
link(vc, la, 'A', 'A')
lb = node(unreal.MaterialExpressionAdd, -1250, 400, const_b=0.0625)
link(la, lb, 'A')
half = node(unreal.MaterialExpressionConstant, -1250, 500, r=0.5)
luv = node(unreal.MaterialExpressionAppendVector, -1100, 420)
link(lb, luv, 'A')
link(half, luv, 'B')
lt = node(unreal.MaterialExpressionTextureSample, -900, 400, texture=lut, sampler_type=S.SAMPLERTYPE_LINEAR_COLOR)
link(luv, lt, 'UVs')

uv_fine = node(unreal.MaterialExpressionTextureCoordinate, -1400, 700, u_tiling=5.0, v_tiling=5.0)
uv_cloth = node(unreal.MaterialExpressionTextureCoordinate, -1400, 850, u_tiling=10.0, v_tiling=10.0)
uv_mask = node(unreal.MaterialExpressionTextureCoordinate, -1400, -300, u_tiling=2.0, v_tiling=2.0)
fn = node(unreal.MaterialExpressionTextureSample, -1150, 700, texture=fine, sampler_type=S.SAMPLERTYPE_NORMAL)
link(uv_fine, fn, 'UVs')
cn = node(unreal.MaterialExpressionTextureSample, -1150, 900, texture=cloth, sampler_type=S.SAMPLERTYPE_NORMAL)
link(uv_cloth, cn, 'UVs')
mk = node(unreal.MaterialExpressionTextureSample, -1150, -300, texture=mask, sampler_type=S.SAMPLERTYPE_MASKS)
link(uv_mask, mk, 'UVs')

# Normal: the two grains' slopes, each scaled by the class's strength, over a flat z.
fxy = node(unreal.MaterialExpressionComponentMask, -900, 700, r=True, g=True)
link(fn, fxy, '', 'RGB')
cxy = node(unreal.MaterialExpressionComponentMask, -900, 900, r=True, g=True)
link(cn, cxy, '', 'RGB')
fs = node(unreal.MaterialExpressionMultiply, -700, 700)
link(fxy, fs, 'A')
link(lt, fs, 'B', 'B')
cs = node(unreal.MaterialExpressionMultiply, -700, 900)
link(cxy, cs, 'A')
link(lt, cs, 'B', 'A')
sxy = node(unreal.MaterialExpressionAdd, -550, 800)
link(fs, sxy, 'A')
link(cs, sxy, 'B')
one = node(unreal.MaterialExpressionConstant, -550, 950, r=1.0)
n3 = node(unreal.MaterialExpressionAppendVector, -400, 820)
link(sxy, n3, 'A')
link(one, n3, 'B')
nn = node(unreal.MaterialExpressionNormalize, -250, 820)
link(n3, nn, '')
out(nn, M.MP_NORMAL)

# Base colour: the vertex colour with a gentle mottle, a little darker where smudged.
mot = node(unreal.MaterialExpressionLinearInterpolate, -900, -300, const_a=0.965, const_b=1.035)
link(mk, mot, 'Alpha', 'R')
sm = node(unreal.MaterialExpressionLinearInterpolate, -900, -150, const_a=1.0, const_b=0.95)
link(mk, sm, 'Alpha', 'B')
k = node(unreal.MaterialExpressionMultiply, -700, -250)
link(mot, k, 'A')
link(sm, k, 'B')
base = node(unreal.MaterialExpressionMultiply, -500, -100)
link(rgb, base, 'A')
link(k, base, 'B')
out(base, M.MP_BASE_COLOR)

# Roughness: the class's, varied in patches, and glossier where hands have polished it.
rv = node(unreal.MaterialExpressionLinearInterpolate, -900, 250, const_a=0.94, const_b=1.06)
link(mk, rv, 'Alpha', 'G')
r1 = node(unreal.MaterialExpressionMultiply, -700, 300)
link(lt, r1, 'A', 'R')
link(rv, r1, 'B')
pol = node(unreal.MaterialExpressionMultiply, -700, 450, const_b=-0.04)
link(mk, pol, 'A', 'B')
r2 = node(unreal.MaterialExpressionAdd, -550, 350)
link(r1, r2, 'A')
link(pol, r2, 'B')
r3 = node(unreal.MaterialExpressionSaturate, -400, 350)
link(r2, r3, '')
out(r3, M.MP_ROUGHNESS)
out(lt, M.MP_METALLIC, 'G')

glow = node(unreal.MaterialExpressionScalarParameter, -700, 100, parameter_name='Glow', default_value=0.0)
em = node(unreal.MaterialExpressionMultiply, -500, 100)
link(rgb, em, 'A')
link(glow, em, 'B')
out(em, M.MP_EMISSIVE_COLOR)

mel.recompile_material(mat)
lib.save_asset(PATH)
for name in ('T_CockpitFine_N', 'T_CockpitCloth_N', 'T_CockpitMask', 'T_CockpitMatLUT'):
    lib.save_asset(f'{FOLDER}/{name}')
unreal.log(f'MATERIAL {PATH} saved')

# /Game/Materials/M_Display: the cockpit's screens. The Screen texture (a canvas render target the
# game draws the displays into) glows by Brightness behind dark glass. The glass is matte, as the
# anti-glare coating on real flight deck displays is: with a glossy finish the displays facing the
# windshield mirrored the bright runway and sky and read as white panels by day.
PATH = '/Game/Materials/M_Display'
if lib.does_asset_exist(PATH):
    lib.delete_asset(PATH)
mat = tools.create_asset('M_Display', '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
screen = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, 0, parameter_name='Screen',
              texture=unreal.load_asset('/Engine/EngineResources/Black'))
bright = node(unreal.MaterialExpressionScalarParameter, -900, 250, parameter_name='Brightness', default_value=3.0)
lit = node(unreal.MaterialExpressionMultiply, -500, 100)
link(screen, lit, 'A', 'RGB')
link(bright, lit, 'B')
out(lit, M.MP_EMISSIVE_COLOR)
out(node(unreal.MaterialExpressionConstant3Vector, -300, 250, constant=unreal.LinearColor(0.006, 0.007, 0.008, 1)), M.MP_BASE_COLOR)
out(node(unreal.MaterialExpressionConstant, -300, 350, r=0.45), M.MP_ROUGHNESS)
out(node(unreal.MaterialExpressionConstant, -300, 450, r=0.12), M.MP_SPECULAR)
mel.recompile_material(mat)
lib.save_asset(PATH)
unreal.log(f'MATERIAL {PATH} saved')
