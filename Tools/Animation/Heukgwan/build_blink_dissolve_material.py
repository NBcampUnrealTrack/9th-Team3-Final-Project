# 흑관 최후 궁극기 순간이동 때 몸이 불타 사라지고 불타며 맺히는 디졸브를 몸 재질에 넣는다. 여러 번 돌려도 같은 결과가 나온다.
#
# M_Heukgwan_EnrageBlend_PartBreak에 정적 스위치 BlinkDissolve(기본 꺼짐)를 넣는다.
# 꺼져 있으면 지금과 같은 셰이더라 평소 전투 비용은 그대로다.
# 켠 자식 MI(MI_Heukgwan_BlinkDissolve)는 순간이동 1~2초 동안만
# knightGameplayAbility_HeukgwanCrystalCollapse가 몸에 바꿔 끼운다.
#
# 보이는 조건: 가슴(BlinkDissolveCenter)에서의 거리 + 잡음 < BlinkDissolveRadius.
# 출발은 반지름을 줄여 날개 끝·꼬리부터 가슴 쪽으로 타 없어지고, 도착은 반지름을 키워 가슴에서 바깥으로 채워진다.
# 경계(BlinkDissolveEdge cm)는 보랏빛으로 타오른다.
import unreal

L = lambda s: unreal.log_warning('BD| ' + str(s))
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
BASE = '/Game/Knight/Creatures/Heukgwan/Materials/M_Heukgwan_EnrageBlend_PartBreak'
PARENT_MI = '/Game/Knight/Creatures/Heukgwan/Materials/MI_Heukgwan_EnrageBlend_PartBreak'
MI_PATH = '/Game/Knight/Creatures/Heukgwan/VFX/Blink/MI_Heukgwan_BlinkDissolve'
TAG = 'BlinkDissolve'

CODE = '''float3 D = P - C;
float3 q = D * 0.0035;
float3 i = floor(q);
float3 f = frac(q);
f = f * f * (3.0 - 2.0 * f);
float n = 0.0;
float amp = 0.65;
for (int o = 0; o < 2; ++o)
{
    float h000 = frac(sin(dot(i + float3(0, 0, 0), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h100 = frac(sin(dot(i + float3(1, 0, 0), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h010 = frac(sin(dot(i + float3(0, 1, 0), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h110 = frac(sin(dot(i + float3(1, 1, 0), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h001 = frac(sin(dot(i + float3(0, 0, 1), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h101 = frac(sin(dot(i + float3(1, 0, 1), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h011 = frac(sin(dot(i + float3(0, 1, 1), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float h111 = frac(sin(dot(i + float3(1, 1, 1), float3(127.1, 311.7, 74.7))) * 43758.5453);
    float v = lerp(lerp(lerp(h000, h100, f.x), lerp(h010, h110, f.x), f.y), lerp(lerp(h001, h101, f.x), lerp(h011, h111, f.x), f.y), f.z);
    n += v * amp;
    amp *= 0.55;
    q = q * 2.7 + 17.3;
    i = floor(q);
    f = frac(q);
    f = f * f * (3.0 - 2.0 * f);
}
float s = R - (length(D) + (n - 0.5) * 2.0 * A);
float Visible = s >= 0.0 ? 1.0 : 0.0;
float Burn = Visible * saturate(1.0 - s / max(E, 1.0));
return float2(Visible, Burn * Burn);'''


def expressions(m):
    try:
        return list(m.get_editor_property('expressions'))
    except Exception:
        pass
    try:
        return list(MEL.get_material_expressions(m))
    except Exception:
        return []


m = unreal.load_asset(BASE)
existing = [e for e in expressions(m) if isinstance(e, unreal.MaterialExpressionStaticSwitchParameter)
            and str(e.get_editor_property('parameter_name')) == TAG]
if existing:
    for e in expressions(m):
        if isinstance(e, unreal.MaterialExpressionCustom) and e.get_editor_property('desc') == TAG:
            e.set_editor_property('code', CODE)
            L('custom code updated')
else:
    mask_src = MEL.get_material_property_input_node(m, unreal.MaterialProperty.MP_OPACITY_MASK)
    mask_out = MEL.get_material_property_input_node_output_name(m, unreal.MaterialProperty.MP_OPACITY_MASK)
    emis_src = MEL.get_material_property_input_node(m, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    emis_out = MEL.get_material_property_input_node_output_name(m, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if not mask_src or not emis_src:
        raise RuntimeError('opacity mask or emissive input missing')
    X, Y = -900, 1400
    new = lambda cls, dx, dy: MEL.create_material_expression(m, cls, X + dx, Y + dy)

    wp = new(unreal.MaterialExpressionWorldPosition, -900, 0)
    center = new(unreal.MaterialExpressionVectorParameter, -900, 120)
    center.set_editor_property('parameter_name', 'BlinkDissolveCenter')
    center.set_editor_property('default_value', unreal.LinearColor(0, 0, 0, 0))
    def scalar(name, value, dy):
        s = new(unreal.MaterialExpressionScalarParameter, -900, dy)
        s.set_editor_property('parameter_name', name)
        s.set_editor_property('default_value', value)
        return s
    radius = scalar('BlinkDissolveRadius', 100000.0, 300)
    noise = scalar('BlinkDissolveNoise', 260.0, 400)
    edge = scalar('BlinkDissolveEdge', 140.0, 500)
    glow = new(unreal.MaterialExpressionVectorParameter, -900, 620)
    glow.set_editor_property('parameter_name', 'BlinkDissolveGlow')
    glow.set_editor_property('default_value', unreal.LinearColor(0.55, 0.18, 1.0, 1.0))
    glow_i = scalar('BlinkDissolveGlowIntensity', 40.0, 760)

    custom = new(unreal.MaterialExpressionCustom, -500, 200)
    custom.set_editor_property('desc', TAG)
    custom.set_editor_property('code', CODE)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    ins = []
    for n in ('P', 'C', 'R', 'A', 'E'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', n)
        ins.append(ci)
    custom.set_editor_property('inputs', ins)
    MEL.connect_material_expressions(wp, '', custom, 'P')
    MEL.connect_material_expressions(center, 'RGB', custom, 'C')
    MEL.connect_material_expressions(radius, '', custom, 'R')
    MEL.connect_material_expressions(noise, '', custom, 'A')
    MEL.connect_material_expressions(edge, '', custom, 'E')

    vis = new(unreal.MaterialExpressionComponentMask, -250, 150)
    vis.set_editor_property('r', True); vis.set_editor_property('g', False)
    vis.set_editor_property('b', False); vis.set_editor_property('a', False)
    burn = new(unreal.MaterialExpressionComponentMask, -250, 300)
    burn.set_editor_property('r', False); burn.set_editor_property('g', True)
    burn.set_editor_property('b', False); burn.set_editor_property('a', False)
    MEL.connect_material_expressions(custom, '', vis, '')
    MEL.connect_material_expressions(custom, '', burn, '')

    mask_mul = new(unreal.MaterialExpressionMultiply, 0, 0)
    MEL.connect_material_expressions(mask_src, mask_out, mask_mul, 'A')
    MEL.connect_material_expressions(vis, '', mask_mul, 'B')
    mask_sw = new(unreal.MaterialExpressionStaticSwitchParameter, 250, 0)
    mask_sw.set_editor_property('parameter_name', TAG)
    mask_sw.set_editor_property('default_value', False)
    MEL.connect_material_expressions(mask_mul, '', mask_sw, 'True')
    MEL.connect_material_expressions(mask_src, mask_out, mask_sw, 'False')
    MEL.connect_material_property(mask_sw, '', unreal.MaterialProperty.MP_OPACITY_MASK)

    glow_mul = new(unreal.MaterialExpressionMultiply, -250, 600)
    MEL.connect_material_expressions(glow, 'RGB', glow_mul, 'A')
    MEL.connect_material_expressions(glow_i, '', glow_mul, 'B')
    burn_mul = new(unreal.MaterialExpressionMultiply, 0, 450)
    MEL.connect_material_expressions(glow_mul, '', burn_mul, 'A')
    MEL.connect_material_expressions(burn, '', burn_mul, 'B')
    emis_add = new(unreal.MaterialExpressionAdd, 0, 300)
    MEL.connect_material_expressions(emis_src, emis_out, emis_add, 'A')
    MEL.connect_material_expressions(burn_mul, '', emis_add, 'B')
    # 같은 이름의 정적 스위치는 한 값으로 묶인다.
    emis_sw = new(unreal.MaterialExpressionStaticSwitchParameter, 250, 300)
    emis_sw.set_editor_property('parameter_name', TAG)
    emis_sw.set_editor_property('default_value', False)
    MEL.connect_material_expressions(emis_add, '', emis_sw, 'True')
    MEL.connect_material_expressions(emis_src, emis_out, emis_sw, 'False')
    MEL.connect_material_property(emis_sw, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    L('graph inserted')

MEL.recompile_material(m)
EAL.save_loaded_asset(m)

parent = unreal.load_asset(PARENT_MI)
mi = unreal.load_asset(MI_PATH) if EAL.does_asset_exist(MI_PATH) else None
if not mi:
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    mi = tools.create_asset('MI_Heukgwan_BlinkDissolve', '/Game/Knight/Creatures/Heukgwan/VFX/Blink',
                            unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
MEL.set_material_instance_parent(mi, parent)
MEL.set_material_instance_static_switch_parameter_value(mi, TAG, True)
# 경계 빛이 40에서는 하얗게 날아가 덩어리로 보였다. 얇고 짙은 보랏빛 테두리로 둔다.
MEL.set_material_instance_scalar_parameter_value(mi, 'BlinkDissolveGlowIntensity', 10.0)
MEL.set_material_instance_scalar_parameter_value(mi, 'BlinkDissolveEdge', 80.0)
MEL.set_material_instance_vector_parameter_value(mi, 'BlinkDissolveGlow', unreal.LinearColor(0.5, 0.12, 1.0, 1.0))
MEL.update_material_instance(mi)
EAL.save_loaded_asset(mi)
L('mi %s parent %s switch %s' % (mi.get_path_name(), parent.get_name(),
                                 MEL.get_material_instance_static_switch_parameter_value(mi, TAG)))
L('DONE')
