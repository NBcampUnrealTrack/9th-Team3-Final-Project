"""Phase 3: 잔향(3-1 공명/암전, 3-2 음파/브레스/급강하/회오리, 3-3 기본기/상태) 4단계 VFX 스칼라빌리티 구성.

실행:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=Tools/Monster/setup_janhyang_vfx_scalability.py -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

다시 실행해도 동일한 결과를 만든다(멱등성 보장).
새 노티파이를 추가하거나 기존 노티파이를 삭제하지 않으며, Q3(매우 높음)은 원본 100%를 유지한다.
"""
import re
import unreal

AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary
ML = unreal.knightMontageEditLibrary
FX = unreal.knightMonsterFXBuilder

SHARED = '/Game/Knight/Creatures/Shared/Effects/'
SHARED_VFX = '/Game/Knight/Creatures/Shared/VFX/'
JANHYANG_MONT = '/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_'
JANHYANG_SYS = '/Game/Knight/Creatures/Janhyang/VFX/Systems/'
JANHYANG_RES = '/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/'

log = lambda s: unreal.log_warning('JanhyangVFX| ' + str(s))
ok_all = True


def check(cond, msg):
    global ok_all
    if not cond:
        ok_all = False
        log('ERR: ' + msg)
    return cond


def set_prop(obj, name, value):
    ok = ML.import_object_property(obj, name, value)
    check(ok, 'import_object_property %s.%s = %s' % (obj.get_name(), name, value))
    return ok


def save(asset):
    ok = EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    check(ok, 'save_loaded_asset ' + asset.get_path_name())
    return ok


def find_notifies(montage, cls, near=None, tol=0.03):
    out = []
    for ev in AL.get_animation_notify_events(montage):
        obj = ev.get_editor_property('notify_state_class') or ev.get_editor_property('notify')
        if not obj or obj.get_class() != cls:
            continue
        t = AL.get_anim_notify_event_trigger_time(ev)
        if near is None or abs(t - near) <= tol:
            out.append((t, AL.get_anim_notify_event_duration(ev), obj))
    return out


def get_prop_val(obj, key):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(key + '='):
            return line.split('=', 1)[1]
    return ''


# ---------------------------------------------------------------------------
# 1. 공용 EffectType 로드
# ---------------------------------------------------------------------------
et_signal = unreal.load_asset(SHARED + 'NET_Monster_Signal') or FX.build_monster_effect_type(
    SHARED + 'NET_Monster_Signal', 1.0, 1.0, 1.0, 1.0
)
if check(et_signal is not None, 'NET_Monster_Signal'):
    save(et_signal)

et_decor = unreal.load_asset(SHARED + 'NET_Monster_Decor') or FX.build_monster_effect_type(
    SHARED + 'NET_Monster_Decor', 0.0, 0.5, 0.8, 1.0
)
if check(et_decor is not None, 'NET_Monster_Decor'):
    save(et_decor)

# ---------------------------------------------------------------------------
# 2. 잔향 Niagara 시스템 39종 스칼라빌리티 (모든 이미터 Q3 배율 = 1.00 유지)
# ---------------------------------------------------------------------------
EMITTER_SPECS = [
    # FinalResonance (3)
    (JANHYANG_RES + 'NS_ResonanceWallWarning', et_signal, [
        ('Surface', 0, (1.0, 1.0, 1.0, 1.0)),
    ]),
    (JANHYANG_RES + 'NS_ResonanceOutward', et_signal, [
        ('Surface', 0, (0.85, 0.92, 1.0, 1.0)),
    ]),
    (JANHYANG_RES + 'NS_ResonanceEcho', et_signal, [
        ('Surface', 0, (0.85, 0.92, 1.0, 1.0)),
    ]),
    # Sonic & SonicShock (8)
    (JANHYANG_SYS + 'NS_Janhyang_Sonic_v2', et_signal, [
        ('Wave', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Streaks', 1, (0.0, 0.60, 0.85, 1.0)),
        ('EchoNear', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.75, 1.0)),
        ('EchoFar', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_Sonic_Resonance_v2', et_signal, [
        ('Wave', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Streaks', 1, (0.0, 0.60, 0.85, 1.0)),
        ('EchoNear', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.75, 1.0)),
        ('EchoFar', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_Sonic', et_signal, [
        ('Wave', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Streaks', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_Sonic_Resonance', et_signal, [
        ('Wave', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Streaks', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicParry', et_signal, [
        ('Ring', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Flash', 0, (0.85, 0.92, 1.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicHit', et_signal, [
        ('Ring', 0, (0.85, 0.92, 1.0, 1.0)),
        ('Flash', 1, (0.0, 0.75, 1.0, 1.0)),
        ('Shards', 2, (0.0, 0.0, 0.80, 1.0)),
        ('Gust', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicGuard', et_signal, [
        ('Ring', 0, (0.85, 0.92, 1.0, 1.0)),
        ('Shards', 2, (0.0, 0.0, 0.80, 1.0)),
        ('Gust', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBurst', et_signal, [
        ('Ring', 0, (0.85, 0.92, 1.0, 1.0)),
        ('Gust', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    # SonicBreath (11)
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathCharge', et_signal, [
        ('Glow', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Inflow', 0, (0.55, 0.75, 0.90, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathCharge_Resonance', et_signal, [
        ('Glow', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Inflow', 0, (0.55, 0.75, 0.90, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathGround', et_signal, [
        ('Streaks', 0, (0.75, 0.85, 1.0, 1.0)),
        ('Wisps', 1, (0.0, 0.60, 0.85, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathGround_Resonance', et_signal, [
        ('Streaks', 0, (0.75, 0.85, 1.0, 1.0)),
        ('Wisps', 1, (0.0, 0.60, 0.85, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathPillar', et_decor, [
        ('Streaks', 1, (0.0, 0.65, 0.85, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathPillar_Resonance', et_decor, [
        ('Streaks', 1, (0.0, 0.65, 0.85, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathTrail', et_decor, [
        ('Wisps', 1, (0.0, 0.55, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathTrail_Resonance', et_decor, [
        ('Wisps', 1, (0.0, 0.55, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathInflow', et_decor, [
        ('Lift', 3, (0.0, 0.0, 0.0, 1.0)),
        ('Streaks', 3, (0.0, 0.0, 0.0, 1.0)),
        ('Grains', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathInflowWater', et_decor, [
        ('Lift', 3, (0.0, 0.0, 0.0, 1.0)),
        ('Streaks', 3, (0.0, 0.0, 0.0, 1.0)),
        ('Grains', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_SonicBreathWaterSpray', et_decor, [
        ('Sheet', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Mist', 2, (0.0, 0.0, 0.65, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    # Dive (8)
    (JANHYANG_SYS + 'NS_Janhyang_DiveCharge', et_signal, [
        ('Glow', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Inflow', 0, (0.60, 0.80, 0.92, 1.0)),
        ('Wisps', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveShock', et_signal, [
        ('Ring', 0, (0.85, 0.92, 1.0, 1.0)),
        ('Shards', 2, (0.0, 0.0, 0.80, 1.0)),
        ('Gust', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveBoom', et_decor, [
        ('Ring', 1, (0.0, 0.65, 0.90, 1.0)),
        ('Flash', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Gust', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveBow', et_decor, [
        ('Wave', 1, (0.0, 0.65, 0.90, 1.0)),
        ('Streaks', 2, (0.0, 0.0, 0.80, 1.0)),
        ('Wisps', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveStreak', et_decor, [
        ('Fountain', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveSkim', et_decor, [
        ('Sheet', 2, (0.0, 0.0, 0.65, 1.0)),
        ('Mist', 3, (0.0, 0.0, 0.0, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveSplash', et_decor, [
        ('Sheet', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Mist', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_DiveSplashFall', et_decor, [
        ('Sheet', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Mist', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    # Tornado (4)
    (JANHYANG_SYS + 'NS_Janhyang_Tornado', et_signal, [
        ('Skirt', 0, (0.50, 0.70, 0.85, 1.0)),
        ('Column', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Climb', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Sheet', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Top', 2, (0.0, 0.0, 0.80, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
        ('Shed', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_TornadoForm', et_signal, [
        ('Ring', 0, (0.85, 0.92, 1.0, 1.0)),
        ('Inflow', 1, (0.0, 0.65, 0.85, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_TornadoBurst', et_decor, [
        ('Sheet', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Mist', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_TornadoCollapse', et_decor, [
        ('Sheet', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Mist', 2, (0.0, 0.0, 0.65, 1.0)),
        ('Drops', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    # Body / Part / Wing / Shared Hit (5)
    (JANHYANG_SYS + 'NS_Janhyang_ExhaustBreath', et_signal, [
        ('Breath', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Motes', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_StumpDark', et_decor, [
        ('Breath', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Motes', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_WingEnvelope', et_signal, [
        ('Fountain', 1, (0.0, 0.60, 0.85, 1.0)),
    ]),
    (JANHYANG_SYS + 'NS_Janhyang_WingFlow', et_decor, [
        ('Fountain', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (SHARED_VFX + 'NS_Janhyang_HitScale', et_decor, [
        ('Scales', 1, (0.0, 0.60, 0.90, 1.0)),
        ('Dust', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
]

for sys_path, et, emitters in EMITTER_SPECS:
    ns = unreal.load_asset(sys_path)
    if check(ns is not None, 'Load ' + sys_path):
        for em_name, min_q, scales in emitters:
            check(
                FX.configure_emitter_scalability(ns, et, em_name, min_q, *scales),
                '%s.%s' % (sys_path, em_name),
            )
        save(ns)
        log('NS| ' + FX.describe_system_scalability(ns))

# ---------------------------------------------------------------------------
# 3. 잔향 몽타주 5종 비파괴 스칼라빌리티 구성 (노티파이 추가/삭제 0건)
# ---------------------------------------------------------------------------
CLS_TRAIL = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_AttackTrail')
CLS_CONTACT = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_ContactImpact')

# 3-1. AM_Janhyang_TailStrike: 꼬리 궤적 0+, 보조 날개 궤적 1+
am_tail = unreal.load_asset(JANHYANG_MONT + 'TailStrike')
if check(am_tail is not None, 'Load AM_Janhyang_TailStrike'):
    trails = find_notifies(am_tail, CLS_TRAIL, near=0.550, tol=0.03)
    if check(len(trails) == 3, 'TailStrike AttackTrail count=%d' % len(trails)):
        for _, _, obj in trails:
            base_sock = get_prop_val(obj, 'BaseSocket')
            if 'tail_05' in base_sock:
                set_prop(obj, 'MinEffectsQuality', '0')
                set_prop(obj, 'LowLifetimeScale', '0.55')
                set_prop(obj, 'MediumLifetimeScale', '0.75')
                set_prop(obj, 'HighLifetimeScale', '0.90')
            elif 'wing_fore_L' in base_sock or 'wing_fore_R' in base_sock:
                set_prop(obj, 'MinEffectsQuality', '1')
                set_prop(obj, 'MediumLifetimeScale', '0.60')
                set_prop(obj, 'HighLifetimeScale', '0.85')
            else:
                check(False, 'Unexpected TailStrike trail BaseSocket=' + base_sock)
    save(am_tail)

# 3-2. AM_Janhyang_WingStrike: 날개 궤적 0+, 보조 꼬리 궤적 1+
am_wing = unreal.load_asset(JANHYANG_MONT + 'WingStrike')
if check(am_wing is not None, 'Load AM_Janhyang_WingStrike'):
    trails = find_notifies(am_wing, CLS_TRAIL, near=0.550, tol=0.03)
    if check(len(trails) == 3, 'WingStrike AttackTrail count=%d' % len(trails)):
        for _, _, obj in trails:
            base_sock = get_prop_val(obj, 'BaseSocket')
            if 'wing_fore_L' in base_sock or 'wing_fore_R' in base_sock:
                set_prop(obj, 'MinEffectsQuality', '0')
                set_prop(obj, 'LowLifetimeScale', '0.55')
                set_prop(obj, 'MediumLifetimeScale', '0.75')
                set_prop(obj, 'HighLifetimeScale', '0.90')
            elif 'tail_05' in base_sock:
                set_prop(obj, 'MinEffectsQuality', '1')
                set_prop(obj, 'MediumLifetimeScale', '0.70')
                set_prop(obj, 'HighLifetimeScale', '0.85')
            else:
                check(False, 'Unexpected WingStrike trail BaseSocket=' + base_sock)
    save(am_wing)

# 3-3. AM_Janhyang_DiveFall / DiveStuck / TornadoLand ContactImpact Steps[0..1]
for name, t_ci in (('DiveFall', 2.500), ('DiveStuck', 2.840), ('TornadoLand', 0.000)):
    am = unreal.load_asset(JANHYANG_MONT + name)
    if not check(am is not None, 'Load AM_Janhyang_' + name):
        continue
    cis = find_notifies(am, CLS_CONTACT, near=t_ci, tol=0.03)
    if not check(len(cis) == 1, '%s ContactImpact @%.3f count=%d' % (name, t_ci, len(cis))):
        continue
    ci = cis[0][2]
    steps_raw = get_prop_val(ci, 'Steps')
    imp_paths = re.findall(r"Impact=\"([^\"]+)\"", steps_raw)
    if not check(len(imp_paths) == 2, '%s ContactImpact steps=%d' % (name, len(imp_paths))):
        continue
    imp0 = unreal.find_object(None, imp_paths[0].split("'", 1)[-1].rstrip("'"))
    imp1 = unreal.find_object(None, imp_paths[1].split("'", 1)[-1].rstrip("'"))
    if check(imp0 is not None and imp1 is not None, name + ' ContactImpact step objects'):
        set_prop(imp0, 'DustMinQuality', '1')
        set_prop(imp0, 'MediumDustScaleMultiplier', '0.65')
        set_prop(imp0, 'WaterSplashMinQuality', '1')
        set_prop(imp0, 'MediumWaterSplashScaleMultiplier', '0.60')
        set_prop(imp0, 'HighWaterSplashScaleMultiplier', '0.85')

        set_prop(imp1, 'DustMinQuality', '2')
        set_prop(imp1, 'WaterSplashMinQuality', '3')
        am.modify()
    save(am)

log('END ok=%s' % ok_all)
if not ok_all:
    raise RuntimeError('setup_janhyang_vfx_scalability failed!')
