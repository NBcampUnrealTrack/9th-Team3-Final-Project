"""Apply the frame-only highlight to the five local Maintenance button styles."""
from copy import copy

import unreal

ROOT = '/Game/Knight/UI/Menu/Maintenance/Hologram'
LIB = unreal.EditorAssetLibrary
EDITOR = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()


def asset(name, cls, factory):
    path = ROOT + '/' + name
    return unreal.load_asset(path) if LIB.does_asset_exist(path) else TOOLS.create_asset(name, ROOT, cls, factory())


material = asset('M_UI_HoloFrameFocus', unreal.Material, unreal.MaterialFactoryNew)
assert material
control = unreal.load_asset(ROOT + '/T_Holo_Control')
slot = unreal.load_asset(ROOT + '/T_Holo_Slot')
assert control and slot

EDITOR.delete_all_material_expressions(material)
material.set_editor_property('material_domain', unreal.MaterialDomain.MD_UI)
material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)


def expression(cls, x, y, **fields):
    node = EDITOR.create_material_expression(material, cls, x, y)
    for key, value in fields.items():
        node.set_editor_property(key, value)
    return node


art = expression(unreal.MaterialExpressionTextureSampleParameter2D, -640, -160,
                 parameter_name='FrameArt', texture=control)
tint = expression(unreal.MaterialExpressionVectorParameter, -640, 40,
                  parameter_name='FrameTint', default_value=unreal.LinearColor(.23, .23, .23, .9))
strength = expression(unreal.MaterialExpressionScalarParameter, -640, 220,
                      parameter_name='FrameHighlight', default_value=0.0)

# Only lift the existing warm, bright pixels. The dark glass and the original alpha never change with focus.
inputs = []
for name in ('Artwork', 'Tint', 'Highlight'):
    entry = unreal.CustomInput()
    entry.set_editor_property('input_name', name)
    inputs.append(entry)
focus = expression(unreal.MaterialExpressionCustom, -300, -140,
                   description='Brighten the authored orange frame',
                   output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                   inputs=inputs,
                   code='''float edge = saturate((Artwork.r - Artwork.b - 0.065) * 3.0)
    * saturate((Artwork.r - 0.16) * 3.0);
return saturate(Artwork * Tint * (1.0 + Highlight * edge));''')
assert EDITOR.connect_material_expressions(art, '', focus, 'Artwork')
assert EDITOR.connect_material_expressions(tint, '', focus, 'Tint')
assert EDITOR.connect_material_expressions(strength, '', focus, 'Highlight')
assert EDITOR.connect_material_property(focus, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
opacity = expression(unreal.MaterialExpressionMultiply, -280, 200)
assert EDITOR.connect_material_expressions(art, 'A', opacity, 'A')
assert EDITOR.connect_material_expressions(tint, 'A', opacity, 'B')
assert EDITOR.connect_material_property(opacity, '', unreal.MaterialProperty.MP_OPACITY)
EDITOR.recompile_material(material)
assert LIB.save_loaded_asset(material, False)

slot_material = asset('MI_UI_HoloSlotFrameFocus', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew)
assert slot_material
EDITOR.set_material_instance_parent(slot_material, material)
EDITOR.set_material_instance_texture_parameter_value(slot_material, 'FrameArt', slot)
assert EDITOR.get_material_instance_texture_parameter_value(slot_material, 'FrameArt') == slot
assert LIB.save_loaded_asset(slot_material, False)

for suffix in ('Control', 'MainTab', 'Row', 'Action', 'Slot'):
    bp = unreal.load_asset(f'{ROOT}/BS_Holo_{suffix}')
    assert bp, suffix
    cdo = unreal.get_default_object(bp.generated_class())
    # Keep the box UVs and slice margins. Slate uses this size as the material's source texture extent.
    normal = cdo.get_editor_property('normal_base')
    texture = normal.resource_object
    assert texture in (control, slot), (suffix, texture)
    brush = copy(normal)
    width, height = texture.blueprint_get_size_x(), texture.blueprint_get_size_y()
    # NullRHI may report the source extent. These UI textures use NoMipmaps, and the
    # texture builder halves the source extent until it fits the authored maximum.
    maximum = texture.get_editor_property('max_texture_size')
    while maximum > 0 and max(width, height) > maximum:
        width, height = max(width // 2, 1), max(height // 2, 1)
    brush.import_text(f'(ImageSize=(X={width},Y={height}))')
    brush.resource_object = slot_material if texture == slot else material
    brush.tint_color = unreal.SlateColor(specified_color=unreal.LinearColor(1, 1, 1, 1))
    cdo.set_editor_property('single_material_brush', brush)
    cdo.set_editor_property('single_material', True)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert bp.get_editor_property('status') == unreal.BlueprintStatus.BS_UP_TO_DATE, suffix
    assert LIB.save_loaded_asset(bp, False)
    print('MAINTENANCE_FRAME_STYLE', suffix, width, height, brush.margin, brush.draw_as)
