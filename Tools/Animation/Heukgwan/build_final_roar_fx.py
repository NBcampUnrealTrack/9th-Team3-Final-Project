# 흑관 최후 궁극기 도입부 포효 이펙트를 만들고 AM_Heukgwan_FinalRoar 노티파이를 다시 깐다. 여러 번 돌려도 같은 결과가 나온다.
#
# 도입부는 몽타주 1.42 -> 4.76초만 재생하고 흡수 몽타주로 넘어간다(knightGameplayAbility_HeukgwanCrystalCollapse RoarStartAt,
# 카메라 IntroSeconds 2.6). 그래서 모든 노티파이를 이 구간 안에 둔다. 애니(AN_Heukgwan_Equip_RM)는 몽타주 0초 = 애니 4초이고,
# 턱이 열리는 것은 몽타주 2.0초, 머리를 들고 포효하는 정점은 3.0~4.5초다.
#
# 굴절(화면 파동, 굴절 고리)은 쓰지 않는다. 입에서는 검보라 연기와 불티가 오르고(흑염 숨결),
# 발밑에서는 보라빛이 새는 균열이 세 번에 걸쳐 넓게 뻗고 흙먼지가 밀려 나간다(지면 균열).
import unreal

ROAR = '/Game/Knight/Creatures/Heukgwan/VFX/Roar'
MONTAGE = '/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_FinalRoar'
HK_MAT = '/Game/Knight/Creatures/Heukgwan/VFX/Materials/'
JY_MAT = '/Game/Knight/Creatures/Janyeol/VFX/Materials/'
OWNER_SCALE = 10.8  # BP_Heukgwan 루트 0.9 x 메시 12
L = lambda s: unreal.log_warning('FR| ' + str(s))
MEL = unreal.MaterialEditingLibrary
ATL = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary
B = unreal.knightMonsterFXBuilder


def fresh(name, cls, factory):
    path = ROAR + '/' + name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    return ATL.create_asset(name, ROAR, cls, factory)


def crack_decal():
    m = fresh('M_Heukgwan_FinalRoarCrack', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('material_domain', unreal.MaterialDomain.MD_DEFERRED_DECAL)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)

    uv = MEL.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -1000, 0)
    tm = MEL.create_material_expression(m, unreal.MaterialExpressionTime, -1000, 120)
    # 가운데에서 바깥으로 뻗는 갈라진 금. 금마다 길이와 꺾임이 다르고, 굵기는 안쪽이 굵다.
    # 출력 x = 금(0~1), y = 금 둘레의 옅은 그을음.
    width = MEL.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -1000, 220)
    width.set_editor_property('parameter_name', 'Width')
    width.set_editor_property('default_value', 0.006)
    custom = MEL.create_material_expression(m, unreal.MaterialExpressionCustom, -700, 0)
    # W = 금 반폭(데칼 반지름 1 기준). 데칼 크기가 달라도 실제 cm 굵기가 같도록 인스턴스마다 반지름으로 나눈 값을 넣는다.
    # 큰 줄기 9개가 잘게 꺾이며 뻗고, 줄기마다 바깥쪽에서 갈라지는 잔가지 2개가 붙는다.
    custom.set_editor_property('code', '''
float2 p = UV * 2 - 1; float d = length(p); float a = atan2(p.y, p.x);

float c = 0; float h = 0;

for (int i = 0; i < 9; i++) {

  float fi = i; float r1 = frac(sin(fi * 78.233) * 43758.5); float r2 = frac(sin(fi * 12.989) * 24634.6);

  float len = 0.55 + 0.45 * r1;

  float w = fi * 0.698 + 0.35 * (r2 - 0.5) + 0.05 * sin(d * 23 + fi * 3.1) + 0.025 * sin(d * 61 + fi * 7.7) + 0.012 * sin(d * 137 + fi * 1.3);

  float da = abs(fmod(a - w + 31.4159, 6.28318) - 3.14159) * d;

  float along = saturate(1 - d / len); float th = W * (0.35 + 0.65 * along);

  c = max(c, saturate(1 - da / th) * saturate(along * 4));

  h = max(h, saturate(1 - da / (th * 6)) * along);

  for (int j = 0; j < 2; j++) {

    float fj = j * 2 - 1; float s0 = len * (0.35 + 0.25 * j + 0.1 * r2); float bl = len * (0.35 + 0.2 * r1);

    float t = (d - s0) / bl;

    float wb = w + fj * (0.12 + 0.25 * t) + 0.03 * sin(d * 47 + fi + fj);

    float db = abs(fmod(a - wb + 31.4159, 6.28318) - 3.14159) * d;

    float m = step(0, t) * saturate(1 - t); float tb = W * 0.6 * (0.3 + 0.7 * saturate(1 - t));

    c = max(c, saturate(1 - db / tb) * m * saturate(t * 8));

    h = max(h, saturate(1 - db / (tb * 5)) * m * 0.7);

  }

}

c *= saturate((d - 0.03) * 20);

return float2(c, h * 0.55);
''')
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    ins = []
    for name in ('UV', 'W'):
        ci = unreal.CustomInput(); ci.set_editor_property('input_name', name); ins.append(ci)
    custom.set_editor_property('inputs', ins)
    MEL.connect_material_expressions(uv, '', custom, 'UV')
    MEL.connect_material_expressions(width, '', custom, 'W')

    crack = MEL.create_material_expression(m, unreal.MaterialExpressionComponentMask, -450, 0)
    crack.set_editor_property('r', True); crack.set_editor_property('g', False)
    MEL.connect_material_expressions(custom, '', crack, '')
    halo = MEL.create_material_expression(m, unreal.MaterialExpressionComponentMask, -450, 100)
    halo.set_editor_property('r', False); halo.set_editor_property('g', True)
    MEL.connect_material_expressions(custom, '', halo, '')

    # 금 안의 빛이 천천히 숨 쉬듯 흔들린다.
    flicker = MEL.create_material_expression(m, unreal.MaterialExpressionCustom, -450, 200)
    flicker.set_editor_property('code', 'return 0.85 + 0.15 * sin(T * 5.0) * sin(T * 2.3 + 1.0);')
    flicker.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    ti = unreal.CustomInput(); ti.set_editor_property('input_name', 'T')
    flicker.set_editor_property('inputs', [ti])
    MEL.connect_material_expressions(tm, '', flicker, 'T')

    color = MEL.create_material_expression(m, unreal.MaterialExpressionVectorParameter, -450, 300)
    color.set_editor_property('parameter_name', 'GlowColor')
    color.set_editor_property('default_value', unreal.LinearColor(0.55, 0.18, 1.0, 1.0))
    glow = MEL.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -450, 420)
    glow.set_editor_property('parameter_name', 'Glow')
    glow.set_editor_property('default_value', 5.0)
    life = MEL.create_material_expression(m, unreal.MaterialExpressionDecalLifetimeOpacity, -450, 520)

    e1 = MEL.create_material_expression(m, unreal.MaterialExpressionMultiply, -250, 0)
    MEL.connect_material_expressions(crack, '', e1, 'A'); MEL.connect_material_expressions(flicker, '', e1, 'B')
    e2 = MEL.create_material_expression(m, unreal.MaterialExpressionMultiply, -150, 100)
    MEL.connect_material_expressions(e1, '', e2, 'A'); MEL.connect_material_expressions(color, '', e2, 'B')
    e3 = MEL.create_material_expression(m, unreal.MaterialExpressionMultiply, -50, 200)
    MEL.connect_material_expressions(e2, '', e3, 'A'); MEL.connect_material_expressions(glow, '', e3, 'B')
    e4 = MEL.create_material_expression(m, unreal.MaterialExpressionMultiply, 50, 300)
    MEL.connect_material_expressions(e3, '', e4, 'A'); MEL.connect_material_expressions(life, '', e4, 'B')
    MEL.connect_material_property(e4, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # 금과 둘레 그을음은 검게 탄 바닥색으로 덮는다.
    base = MEL.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -250, 450)
    base.set_editor_property('constant', unreal.LinearColor(0.02, 0.012, 0.03, 1.0))
    MEL.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)
    op = MEL.create_material_expression(m, unreal.MaterialExpressionMax, -250, 550)
    MEL.connect_material_expressions(crack, '', op, 'A'); MEL.connect_material_expressions(halo, '', op, 'B')
    op2 = MEL.create_material_expression(m, unreal.MaterialExpressionMultiply, -50, 550)
    MEL.connect_material_expressions(op, '', op2, 'A'); MEL.connect_material_expressions(life, '', op2, 'B')
    MEL.connect_material_property(op2, '', unreal.MaterialProperty.MP_OPACITY)
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m)
    L('decal %s' % m.get_path_name())
    return m


CRACK_HALF_WIDTH_CM = 4.0


def crack_instance(parent, radius):
    name = 'MI_Heukgwan_FinalRoarCrack_%d' % int(radius)
    mi = fresh(name, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property('parent', parent)
    MEL.set_material_instance_scalar_parameter_value(mi, 'Width', CRACK_HALF_WIDTH_CM / radius)
    EAL.save_loaded_asset(mi)
    return mi


def systems():
    smoke = unreal.load_asset(JY_MAT + 'M_Janyeol_BreathSmoke')
    ember = unreal.load_asset(JY_MAT + 'M_Janyeol_Ember')
    core = unreal.load_asset(HK_MAT + 'MI_Heukgwan_BreathCore_Rage')
    breath = B.build_dark_breath_charge_system(ROAR + '/NS_Heukgwan_FinalRoarBreath', core, smoke, ember, OWNER_SCALE)
    dust = B.build_wing_gust_dust_system(ROAR + '/NS_Heukgwan_FinalRoarDust', smoke, 1600.0, unreal.LinearColor(0.42, 0.38, 0.44, 1.0))
    # 이펙트 품질(sg.EffectsQuality 0~3, 낮음~매우 높음). 입 안 보라 빛은 "최후 궁극기 시작" 신호라 모든 단계에 남기고,
    # 연기는 중간부터, 불티는 높음부터 낸다. 흙먼지는 장식(NET_Monster_Decor: 0 / 0.5 / 0.8 / 1.0).
    # 바닥 균열은 데칼 3장으로 싸고, 빠지면 도입부가 빈 화면이 되므로 모든 단계에 둔다.
    signal = unreal.load_asset('/Game/Knight/Creatures/Shared/Effects/NET_Monster_Signal')
    decor = unreal.load_asset('/Game/Knight/Creatures/Shared/Effects/NET_Monster_Decor')
    for name, min_q, scales in (('Glow', 0, (1.0, 1.0, 1.0, 1.0)), ('Smoke', 1, (0.0, 1.0, 1.0, 1.0)), ('Embers', 2, (0.0, 0.0, 1.0, 1.0))):
        if not B.configure_emitter_scalability(breath, signal, name, min_q, *scales):
            L('ERR breath emitter %s' % name)
    if not B.configure_emitter_scalability(dust, decor, 'None', 1, 0.0, 0.5, 0.8, 1.0):
        L('ERR dust scalability')
    for s in (breath, dust):
        EAL.save_loaded_asset(s)
        L('system %s' % s.get_path_name())
    return breath, dust


def notifies(breath, dust, crack):
    AL = unreal.AnimationLibrary
    m = unreal.load_asset(MONTAGE)
    keep_rate, sounds = 1.5, {}
    for e in AL.get_animation_notify_events(m):
        n = e.notify or e.notify_state_class
        if not n:
            continue
        cls = n.get_class().get_name()
        if cls == 'knightAnimNotifyState_PlayRate':
            keep_rate = n.get_editor_property('play_rate')
        elif cls == 'AnimNotify_PlaySound':
            s = n.get_editor_property('sound')
            sounds[s.get_name()] = s
    for name in ('SC_Heukgwan_WingFlap_Heavy', 'S_Heukgwan_Roar_Encounter'):
        if name not in sounds:
            sounds[name] = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/Sounds/' + name)
    for t in list(AL.get_animation_notify_track_names(m)):
        AL.remove_animation_notify_track(m, t)
    for t in ('PlayRate', 'Sound', 'Breath', 'Ground', 'Screen'):
        AL.add_animation_notify_track(m, t)

    pr = AL.add_animation_notify_state_event(m, 'PlayRate', 1.75, 1.75, unreal.load_class(None, '/Script/knight.knightAnimNotifyState_PlayRate'))
    pr.set_editor_property('play_rate', keep_rate)

    def sound(at, name):
        n = AL.add_animation_notify_event(m, 'Sound', at, unreal.AnimNotify_PlaySound)
        n.set_editor_property('sound', sounds[name])
        n.set_editor_property('follow', True)
        n.set_editor_property('attach_name', 'head')
    sound(1.5, 'SC_Heukgwan_WingFlap_Heavy')   # 날개를 펴며 일어설 때
    sound(2.0, 'S_Heukgwan_Roar_Encounter')    # 턱이 열릴 때

    fx_class = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MonsterNiagara')
    def fx(track, at, dur, system, socket, scale=1.0):
        n = AL.add_animation_notify_state_event(m, track, at, dur, fx_class)
        n.set_editor_property('template', system)
        n.set_editor_property('socket_name', socket)
        n.set_editor_property('scale', unreal.Vector(scale, scale, scale))
    # 입: 턱이 열리면서부터 도입부 끝까지 검보라 연기와 불티.
    fx('Breath', 2.0, 2.9, breath, 'mouth', 1.6)
    # 바닥: 머리를 치켜드는 순간 흙먼지가 밀려 나간다(월드 cm로 만든 이펙트라 메시 배율을 되돌린다).
    fx('Ground', 2.9, 1.2, dust, 'root', 1.0 / OWNER_SCALE)

    decal_class = unreal.load_class(None, '/Script/knight.knightAnimNotify_SpawnGroundDecal')
    for at, radius in ((2.85, 550.0), (3.1, 1050.0), (3.4, 1650.0)):
        d = AL.add_animation_notify_event(m, 'Ground', at, decal_class)
        d.set_editor_property('decal_material', crack_instance(crack, radius))
        d.set_editor_property('offset', unreal.Vector2D(0.0, 0.0))
        d.set_editor_property('radius', radius)
        d.set_editor_property('projection_depth', 400.0)
        d.set_editor_property('life_time', 3.5)
        d.set_editor_property('fade_time', 1.5)
        d.set_editor_property('random_yaw', True)
        d.set_editor_property('max_ground_distance', 1500.0)

    # 굴절 고리 없이 흔들림만 남긴다.
    sw = AL.add_animation_notify_state_event(m, 'Screen', 2.2, 2.5, unreal.load_class(None, '/Script/knight.knightAnimNotifyState_RoarShockwave'))
    sw.set_editor_property('pulses', False)
    sw.set_editor_property('strength', 0.5)
    EAL.save_loaded_asset(m)
    for e in AL.get_animation_notify_events(m):
        n = e.notify or e.notify_state_class
        L('notify %s' % (n.get_class().get_name() if n else e.notify_name))


# 앞선 시안(보라 고리)의 에셋은 지운다.
for old in ('M_Heukgwan_FinalRoarRing', 'NS_Heukgwan_FinalRoarWave', 'NS_Heukgwan_FinalRoarGround'):
    if EAL.does_asset_exist(ROAR + '/' + old):
        EAL.delete_asset(ROAR + '/' + old)
crack = crack_decal()
breath, dust = systems()
notifies(breath, dust, crack)
L('DONE')
