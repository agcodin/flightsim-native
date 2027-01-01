"""Adds the ApronBounce light to /Game/Aircraft/M_AircraftPBR in place, without importing an aircraft
again. import_aircraft.py builds the same nodes when it makes the material from scratch.
"""
import unreal

mel = unreal.MaterialEditingLibrary
MASTER = '/Game/Aircraft/M_AircraftPBR'
mat = unreal.load_asset(MASTER)
if 'ApronBounce' in [str(n) for n in mel.get_vector_parameter_names(mat)]:
    raise RuntimeError('ApronBounce is there already')


def node(cls, x, y, **props):
    n = mel.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin_in, pin_out=''):
    if not mel.connect_material_expressions(a, pin_out, b, pin_in):
        raise RuntimeError(f'could not link {pin_out} to {pin_in}')


attrs = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
fed = dict(zip([str(n) for n in mel.get_material_expression_input_names(attrs)], mel.get_inputs_for_material_expression(mat, attrs)))
print('MATERIAL inputs', {k: v.get_name() for k, v in fed.items() if v})
col, glow = fed['BaseColor'], fed['EmissiveColor']
# Light thrown back up by a floodlit apron, which the game sets on each aircraft (custom primitive
# data 0 to 2, the lamps' colour, black by day and away from the lamps). Most of it on the belly
# and sides, and a little on top.
bounce = node(unreal.MaterialExpressionVectorParameter, -900, 1350, parameter_name='ApronBounce', default_value=unreal.LinearColor(0, 0, 0, 0))
bounce.set_editor_property('use_custom_primitive_data', True)
bounce.set_editor_property('primitive_data_index', 0)
up = node(unreal.MaterialExpressionVertexNormalWS, -900, 1550)
upz = node(unreal.MaterialExpressionComponentMask, -750, 1550, r=False, g=False, b=True, a=False)
link(up, upz, '')
fade = node(unreal.MaterialExpressionMultiply, -600, 1550, const_b=-0.4)
link(upz, fade, 'A')
side = node(unreal.MaterialExpressionAdd, -450, 1550, const_b=0.6)
link(fade, side, 'A')
b1 = node(unreal.MaterialExpressionMultiply, -450, 1350)
link(bounce, b1, 'A')
link(side, b1, 'B')
b2 = node(unreal.MaterialExpressionMultiply, -300, 1350)
link(b1, b2, 'A')
link(col, b2, 'B')
shine2 = node(unreal.MaterialExpressionAdd, -150, 1350)
link(glow, shine2, 'A')
link(b2, shine2, 'B')
link(shine2, attrs, 'EmissiveColor')
mel.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(MASTER)
print('MATERIAL ApronBounce added')
