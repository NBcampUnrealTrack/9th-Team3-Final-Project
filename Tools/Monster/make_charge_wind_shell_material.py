"""돌진 바람막 머티리얼 M_Monster_ChargeWindShell을 만든다(있으면 다시 만든다).

돌진하는 몬스터 몸을 감싸는 타원 구(엔진 기본 구 메쉬)에 씌운다. 컴포넌트가 돌진 방향(+X)을 보게 놓이므로
메쉬의 로컬 위치로 앞뒤를 가른다(엔진 구는 반지름 50).
- 앞쪽 충격파: 머리 앞 코끝 부분에만 얇게 빛나는 가장자리(프레넬). 몸 전체를 감싸지 않는다.
- 바람줄: 돌진 방향을 따라 몸 옆을 스치는 가느다란 선이 끊어진 조각으로 뒤로 흐른다. 선이 굵어 보이지 않게
  사인을 높은 거듭제곱으로 좁히고, 스쳐 보이는 가장자리에서만 보이게 한다.
Intensity(스칼라)와 Color(벡터)는 UknightGameplayAbility_MonsterChargeRam이 바꾼다.
잡음 노드는 게임에서 반투명 셰이더가 그려지지 않아 쓰지 않는다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import unreal

PATH = '/Game/Knight/Creatures/Shared/Effects'
NAME = 'M_Monster_ChargeWindShell'
MEL = unreal.MaterialEditingLibrary
L = lambda s: unreal.log_warning('WS| ' + str(s))

full = '%s/%s' % (PATH, NAME)
if unreal.EditorAssetLibrary.does_asset_exist(full):
    mat = unreal.load_asset(full)
    MEL.delete_all_material_expressions(mat)
else:
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('two_sided', True)

y = [0]


def node(cls, **props):
    y[0] += 90
    n = MEL.create_material_expression(mat, cls, -600 - (y[0] // 900) * 300, y[0] % 900)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, b, pin=''):
    if not MEL.connect_material_expressions(a, '', b, pin):
        L('link failed %s -> %s.%s' % (a.get_class().get_name(), b.get_class().get_name(), pin))
    return b


def mul(a, b=None, k=None):
    n = node(unreal.MaterialExpressionMultiply, **({'const_b': k} if k is not None else {}))
    link(a, n, 'A')
    if b is not None:
        link(b, n, 'B')
    return n


def add(a, b):
    n = node(unreal.MaterialExpressionAdd)
    link(a, n, 'A'); link(b, n, 'B')
    return n


def sub(a, b):
    n = node(unreal.MaterialExpressionSubtract)
    link(a, n, 'A'); link(b, n, 'B')
    return n


def const(v):
    return node(unreal.MaterialExpressionConstant, r=v)


def sat(a):
    return link(a, node(unreal.MaterialExpressionSaturate))


def mask(a, ch):
    n = node(unreal.MaterialExpressionComponentMask, r=ch == 'r', g=ch == 'g', b=ch == 'b', a=False)
    return link(a, n)


def power(a, e):
    n = node(unreal.MaterialExpressionPower, const_exponent=e)
    link(a, n, 'Base')
    return n


# 메쉬 로컬 위치(-1~1). x = 돌진 방향.
world = node(unreal.MaterialExpressionWorldPosition)
to_local = node(unreal.MaterialExpressionTransformPosition)
to_local.set_editor_property('transform_source_type', unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
to_local.set_editor_property('transform_type', unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
link(world, to_local)
local = mul(to_local, k=1.0 / 50.0)
lx, ly, lz = mask(local, 'r'), mask(local, 'g'), mask(local, 'b')
rim = node(unreal.MaterialExpressionFresnel, exponent=4.0, base_reflect_fraction=0.0)

# 앞쪽 충격파: 머리 앞 코끝 부분(x 0.55 위)에만 켠다. 몸 전체를 감싸면 비눗방울처럼 보인다.
front = sat(mul(sub(lx, const(0.55)), k=1.0 / 0.35))
# 충격파 테두리는 바람줄보다 더 좁은 프레넬로 얇게.
bow_rim = node(unreal.MaterialExpressionFresnel, exponent=6.0, base_reflect_fraction=0.0)
bow = mul(mul(bow_rim, mul(front, front)), k=2.8)

# 바람줄: 돌진 축 둘레 각도로 가는 선을 만들고(두 벌, 서로 다른 개수·굵기), x를 따라 끊어진 조각을 뒤로 흘린다.
angle = node(unreal.MaterialExpressionArctangent2)
link(lz, angle, 'Y'); link(ly, angle, 'X')
time = node(unreal.MaterialExpressionTime)


def lines(count, sharp, speed, offset):
    wave = link(add(mul(angle, k=count), const(offset)), node(unreal.MaterialExpressionSine, period=6.2831853))
    thin = power(add(mul(wave, k=0.5), const(0.5)), sharp)
    dash = link(add(add(mul(lx, k=1.4), mul(time, k=speed)), const(offset)), node(unreal.MaterialExpressionFrac))
    return mul(thin, power(dash, 4.0))


bow_weight = node(unreal.MaterialExpressionScalarParameter, parameter_name='BowWeight', default_value=1.0)
streak_weight = node(unreal.MaterialExpressionScalarParameter, parameter_name='StreakWeight', default_value=1.0)
extra_streak_weight = node(unreal.MaterialExpressionScalarParameter, parameter_name='ExtraStreakWeight', default_value=1.0)

bow_term = mul(bow, bow_weight)
primary_lines = mul(lines(13.0, 160.0, 1.7, 0.0), streak_weight)
extra_lines = mul(mul(lines(21.0, 240.0, 2.3, 0.37), k=0.6), extra_streak_weight)
# 선은 몸 옆면에서만: 앞 끝(선이 한 점으로 모여 깨진 유리처럼 보인다)과 뒤 끝은 끄고,
# 정면에서 보이는 면이 아니라 스쳐 지나가는 가장자리에서만 보이게 한다.
fade = mul(sat(mul(add(lx, const(0.9)), k=1.0 / 0.8)), sat(mul(sub(const(0.6), lx), k=1.0 / 0.35)))
streak = mul(mul(add(primary_lines, extra_lines), fade), power(rim, 1.5))

shape = add(bow_term, streak)
color = node(unreal.MaterialExpressionVectorParameter, parameter_name='Color', default_value=unreal.LinearColor(0.75, 0.88, 1.0, 1.0))
inten = node(unreal.MaterialExpressionScalarParameter, parameter_name='Intensity', default_value=1.0)
out = mul(mul(color, shape), inten)
MEL.connect_material_property(out, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
MEL.recompile_material(mat)
L('saved %s' % unreal.EditorAssetLibrary.save_loaded_asset(mat, False))
