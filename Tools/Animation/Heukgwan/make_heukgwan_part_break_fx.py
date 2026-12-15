"""흑관 부위 파괴 연출: 꼬리 절단(조각 메시, 조각 재질, 단면 마개, 단면 연기)과 네 부위 파괴 순간 이펙트를 만들어 부위 정의에 넣는다.

다시 실행해도 같은 결과가 나온다(있는 에셋은 다시 만든다). 에디터를 닫고 커맨드렛으로 실행한다.

- 잘리는 뼈: tail_04 (잔열·잔향과 같은 위치). 조각 피벗은 tail_04 관절, 축은 메시 축 그대로.
- 조각 재질: 흑관 평소 몸(흰) 텍스처 + 잘린 면(정점 색 R) 검붉은 보라 발광(Heat) + 디더 사라짐(Fade).
- 마개: 공용 M_Monster_StumpCap 인스턴스. 크기와 위치는 숨긴 뼈의 남는 끝 고리(가중치가 처음 0보다 커지는 정점)로 잰다.
- 파괴 순간 이펙트: 분노 분출(NS_Heukgwan_EnrageErupt)을 복제한 NS_Heukgwan_PartBreak. 검은 연기 + 보라 불티. 머리·앞다리·꼬리에 같은 이펙트.
- DA_Heukgwan_Parts와 DA_Recipe_Heukgwan의 부위 정의를 같이 고친다(레시피 Build가 DA를 덮어쓰므로).
"""
import csv
import os
import tempfile

import unreal

L = lambda s: unreal.log_warning('PARTFX| ' + str(s))
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()

ROOT = '/Game/Knight/Creatures/Heukgwan'
CUT_BONE = 'tail_04'
MESH = ROOT + '/Mesh/SK_Heukgwan'
# 평소 몸과 같은 흰 텍스처(분노 중에는 비늘이 검게 뒤집히지만 조각은 평소 색으로 둔다).
TEX = ROOT + '/Textures/White/T_Heukgwan_White_'
PIECE_MAT = ROOT + '/Materials/M_Heukgwan_TailPiece'
PIECE_MESH = ROOT + '/Mesh/SM_Heukgwan_TailPiece'
CAP_PARENT = '/Game/Knight/Creatures/Shared/VFX/Materials/M_Monster_StumpCap'
CAP_MI = ROOT + '/Materials/MI_Heukgwan_StumpCap'
SMOKE_SRC = '/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_StumpDark'
SMOKE = ROOT + '/VFX/Systems/NS_Heukgwan_StumpSmoke'
CYLINDER = '/Engine/BasicShapes/Cylinder'
DITHER = '/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA'
PARTS = ROOT + '/Data/DA_Heukgwan_Parts'
RECIPE = ROOT + '/DA_Recipe_Heukgwan'
TAIL_TAG = 'Monster.Part.Heukgwan.Tail'
BREAK_SRC = ROOT + '/VFX/Systems/NS_Heukgwan_EnrageErupt'
BREAK_FX = ROOT + '/VFX/Systems/NS_Heukgwan_PartBreak'
# 부위 → 파괴 이펙트 배율. 원본은 분노 분출용이라 부위 크기에 맞춰 키운다.
BREAK_SCALE = {
    'Monster.Part.Heukgwan.Head': 2.0,
    'Monster.Part.Heukgwan.ForelegL': 1.8,
    'Monster.Part.Heukgwan.ForelegR': 1.8,
    TAIL_TAG: 2.0,
}

# 잘린 면 색: 흑관 검은 불꽃의 보라.
GLOW = unreal.LinearColor(0.55, 0.12, 1.0, 1.0)
CAP_COLORS = {
    'InnerColor': unreal.LinearColor(0.004, 0.002, 0.006, 1.0),
    'MidColor': unreal.LinearColor(0.03, 0.012, 0.05, 1.0),
    'RimColor': unreal.LinearColor(0.32, 0.3, 0.3, 1.0),
    'GlowColor': unreal.LinearColor(0.5, 0.1, 1.0, 1.0),
    'SpeckColor': unreal.LinearColor(0.8, 0.35, 1.0, 1.0),
}


def node(material, cls, x, y):
    return MEL.create_material_expression(material, cls, x, y)


def param_scalar(material, name, value, x, y):
    n = node(material, unreal.MaterialExpressionScalarParameter, x, y)
    n.set_editor_property('parameter_name', name)
    n.set_editor_property('default_value', value)
    return n


def param_vector(material, name, color, x, y):
    n = node(material, unreal.MaterialExpressionVectorParameter, x, y)
    n.set_editor_property('parameter_name', name)
    n.set_editor_property('default_value', color)
    return n


def param_texture(material, name, texture, x, y, normal=False):
    n = node(material, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    n.set_editor_property('parameter_name', name)
    n.set_editor_property('texture', unreal.load_asset(texture))
    if normal:
        n.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    return n


def link(a, a_out, b, b_in):
    if not MEL.connect_material_expressions(a, a_out, b, b_in):
        raise RuntimeError('connect failed %s.%s -> %s.%s' % (a.get_name(), a_out, b.get_name(), b_in))


def make_piece_material():
    if EAL.does_asset_exist(PIECE_MAT):
        m = unreal.load_asset(PIECE_MAT)
        MEL.delete_all_material_expressions(m)
    else:
        m = TOOLS.create_asset('M_Heukgwan_TailPiece', ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('opacity_mask_clip_value', 0.5)

    base = param_texture(m, 'BaseColor', TEX + 'BaseColor', -1100, -400)
    mr = param_texture(m, 'MR', TEX + 'MR', -1100, -100)
    normal = param_texture(m, 'NormalGL', TEX + 'NormalGL', -1100, 200, normal=True)
    cap = node(m, unreal.MaterialExpressionVertexColor, -1100, 500)

    # 기본색: 잘린 면(정점 색 R = 1)은 거의 검은 보라.
    cap_color = param_vector(m, 'CapColor', unreal.LinearColor(0.015, 0.008, 0.02, 1.0), -800, -300)
    base_lerp = node(m, unreal.MaterialExpressionLinearInterpolate, -500, -400)
    link(base, 'RGB', base_lerp, 'A')
    link(cap_color, '', base_lerp, 'B')
    link(cap, 'R', base_lerp, 'Alpha')
    MEL.connect_material_property(base_lerp, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # 거칠기·금속: 본체와 같은 MR(G = 거칠기, B = 금속). 잘린 면은 거칠게.
    rough_cap = node(m, unreal.MaterialExpressionConstant, -800, -50)
    rough_cap.set_editor_property('r', 0.85)
    rough_lerp = node(m, unreal.MaterialExpressionLinearInterpolate, -500, -100)
    link(mr, 'G', rough_lerp, 'A')
    link(rough_cap, '', rough_lerp, 'B')
    link(cap, 'R', rough_lerp, 'Alpha')
    MEL.connect_material_property(rough_lerp, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(mr, 'B', unreal.MaterialProperty.MP_METALLIC)

    # 법선: 잘린 면은 평평하게.
    flat = node(m, unreal.MaterialExpressionConstant3Vector, -800, 250)
    flat.set_editor_property('constant', unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
    normal_lerp = node(m, unreal.MaterialExpressionLinearInterpolate, -500, 200)
    link(normal, 'RGB', normal_lerp, 'A')
    link(flat, '', normal_lerp, 'B')
    link(cap, 'R', normal_lerp, 'Alpha')
    MEL.connect_material_property(normal_lerp, '', unreal.MaterialProperty.MP_NORMAL)

    # 발광: Heat(1 = 막 잘림 → 0 = 식음) x 잘린 면 x 색 x 세기.
    heat = param_scalar(m, 'Heat', 0.0, -800, 450)
    glow = param_vector(m, 'GlowColor', GLOW, -800, 600)
    strength = param_scalar(m, 'GlowStrength', 12.0, -800, 800)
    heat_cap = node(m, unreal.MaterialExpressionMultiply, -500, 500)
    link(heat, '', heat_cap, 'A')
    link(cap, 'R', heat_cap, 'B')
    heat_color = node(m, unreal.MaterialExpressionMultiply, -300, 550)
    link(heat_cap, '', heat_color, 'A')
    link(glow, '', heat_color, 'B')
    emissive = node(m, unreal.MaterialExpressionMultiply, -100, 600)
    link(heat_color, '', emissive, 'A')
    link(strength, '', emissive, 'B')
    MEL.connect_material_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # 사라짐: Fade 0 = 보임, 1 = 사라짐(디더).
    fade = param_scalar(m, 'Fade', 0.0, -800, 1000)
    visible = node(m, unreal.MaterialExpressionOneMinus, -500, 1000)
    link(fade, '', visible, '')
    dither = node(m, unreal.MaterialExpressionMaterialFunctionCall, -300, 1000)
    dither.set_editor_property('material_function', unreal.load_asset(DITHER))
    for input_name in ('Alpha Threshold', 'Alpha', 'Opacity'):
        if MEL.connect_material_expressions(visible, '', dither, input_name):
            break
    else:
        raise RuntimeError('dither input not found')
    MEL.connect_material_property(dither, '', unreal.MaterialProperty.MP_OPACITY_MASK)

    MEL.recompile_material(m)
    EAL.save_loaded_asset(m, False)
    L('material %s' % PIECE_MAT)
    return m


def make_cap_material():
    parent = unreal.load_asset(CAP_PARENT)
    if EAL.does_asset_exist(CAP_MI):
        mi = unreal.load_asset(CAP_MI)
    else:
        mi = TOOLS.create_asset('MI_Heukgwan_StumpCap', ROOT + '/Materials', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(mi, parent)
    for name, color in CAP_COLORS.items():
        MEL.set_material_instance_vector_parameter_value(mi, name, color)
    MEL.update_material_instance(mi)
    EAL.save_loaded_asset(mi, False)
    L('cap material %s' % CAP_MI)
    return mi


def make_smoke():
    if not EAL.does_asset_exist(SMOKE):
        EAL.duplicate_asset(SMOKE_SRC, SMOKE)
        EAL.save_asset(SMOKE, False)
    L('smoke %s' % SMOKE)
    return unreal.load_asset(SMOKE)


def measure_stump(mesh):
    """남는 끝 고리(숨긴 뼈 가중치 0 < w < 0.3)의 크기와 위치. 단면 틀: X = 잘려 나간 쪽, Y = 옆, Z = 위."""
    path = os.path.join(tempfile.gettempdir(), 'heukgwan_tail_stump.csv')
    unreal.knightMonsterRecipeLibrary.export_hidden_bone_stump_vertices(mesh, CUT_BONE, path)
    with open(path) as f:
        rows = [tuple(map(float, r)) for r in list(csv.reader(f))[1:]]
    ring = [r for r in rows if 0.0 < r[3] < 0.3 and abs(r[0]) < 8.0]

    def pct(values, p):
        values = sorted(values)
        return values[int(p * (len(values) - 1))]

    x = pct([r[0] for r in ring], 0.5)
    y_center = (pct([r[1] for r in ring], 0.9) + pct([r[1] for r in ring], 0.1)) * 0.5
    z_center = (pct([r[2] for r in ring], 0.9) + pct([r[2] for r in ring], 0.1)) * 0.5
    radius_y = (pct([r[1] for r in ring], 0.9) - pct([r[1] for r in ring], 0.1)) * 0.5
    radius_z = (pct([r[2] for r in ring], 0.9) - pct([r[2] for r in ring], 0.1)) * 0.5
    L('stump ring n=%d x=%.2f center y=%.2f z=%.2f radius y=%.2f z=%.2f' % (len(ring), x, y_center, z_center, radius_y, radius_z))
    # 마개 반지름: X = 옆(Y), Y = 위(Z). 부위 컴포넌트가 원통을 눕힐 때 이 순서로 쓴다.
    return unreal.Vector(x, y_center, z_center), unreal.Vector2D(radius_y, radius_z)


def obj_text(asset, cls):
    return "\"/Script/%s'%s'\"" % (cls, asset.get_path_name())


def replace_field(text, name, value):
    """구조체 내보내기 글에서 name=값 하나를 바꾼다. 값은 괄호를 짝 맞춰 읽는다."""
    key = ',%s=' % name
    start = text.find(key)
    if start < 0:
        raise RuntimeError('field %s not found' % name)
    i = start + len(key)
    depth = 0
    quoted = False
    while i < len(text):
        c = text[i]
        if c == '"':
            quoted = not quoted
        elif not quoted and c == '(':
            depth += 1
        elif not quoted and c == ')':
            if depth == 0:
                break
            depth -= 1
        elif not quoted and c == ',' and depth == 0:
            break
        i += 1
    return text[:start + len(key)] + value + text[i:]


def make_break_fx():
    if not EAL.does_asset_exist(BREAK_FX):
        EAL.duplicate_asset(BREAK_SRC, BREAK_FX)
        EAL.save_asset(BREAK_FX, False)
    L('break fx %s' % BREAK_FX)
    return unreal.load_asset(BREAK_FX)


def set_parts(asset, piece, cap_mi, smoke, offset, radius, break_fx):
    """부위 정의는 에셋 인스턴스에서 편집할 수 없는 속성이라 글 형식으로 바꿔 넣는다."""
    texts = []
    found = False
    for part in asset.get_editor_property('parts'):
        text = part.export_text()
        for tag, scale in BREAK_SCALE.items():
            if 'TagName="%s"' % tag in text:
                text = replace_field(text, 'BreakVisual', obj_text(break_fx, 'Niagara.NiagaraSystem'))
                text = replace_field(text, 'BreakVisualScale', '%.6f' % scale)
        if 'TagName="%s"' % TAIL_TAG in text:
            found = True
            text = replace_field(text, 'HideBoneOnBreak', '"%s"' % CUT_BONE)
            text = replace_field(text, 'BreakPieceMesh', obj_text(piece, 'Engine.StaticMesh'))
            text = replace_field(text, 'StumpCapMesh', obj_text(unreal.load_asset(CYLINDER), 'Engine.StaticMesh'))
            text = replace_field(text, 'StumpCapMaterial', obj_text(cap_mi, 'Engine.MaterialInstanceConstant'))
            text = replace_field(text, 'StumpCapRadius', '(X=%.3f,Y=%.3f)' % (radius.x, radius.y))
            text = replace_field(text, 'StumpCapOffset', '(X=%.3f,Y=%.3f,Z=%.3f)' % (offset.x, offset.y, offset.z))
            text = replace_field(text, 'StumpCapThickness', '0.300000')
            text = replace_field(text, 'StumpEffect', obj_text(smoke, 'Niagara.NiagaraSystem'))
        texts.append(text)
    if not found:
        return False
    if not unreal.knightMonsterRecipeLibrary.set_property_text(asset, 'Parts', '(%s)' % ','.join(texts)):
        raise RuntimeError('set Parts failed on %s' % asset.get_path_name())
    return True


def main():
    mesh = unreal.load_asset(MESH)
    material = make_piece_material()
    cap_mi = make_cap_material()
    smoke = make_smoke()
    break_fx = make_break_fx()
    piece, summary = unreal.knightBreakPieceLibrary.create_break_piece_mesh(mesh, CUT_BONE, PIECE_MESH, material)
    if not piece:
        raise RuntimeError('piece mesh failed: %s' % summary)
    EAL.save_loaded_asset(piece, False)
    L('piece %s: %s' % (PIECE_MESH, summary))
    offset, radius = measure_stump(mesh)

    for path in (PARTS, RECIPE):
        asset = unreal.load_asset(path)
        if not set_parts(asset, piece, cap_mi, smoke, offset, radius, break_fx):
            raise RuntimeError('no tail part in %s' % path)
        EAL.save_loaded_asset(asset, False)
        for part in asset.get_editor_property('parts'):
            text = part.export_text()
            if 'bBreakable=True' in text:
                L('  %s visual=%s' % (text[:60], text[text.find(',BreakVisual='):text.find(',BreakScreenShockwave')]))
        L('parts set in %s' % path)
    L('DONE')


main()
