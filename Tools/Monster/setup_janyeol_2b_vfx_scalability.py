"""Phase 2B: 잔열(2-2 노심 폭주 6단계 + 2-3 기본기·이동·전환) 4단계 VFX 스칼라빌리티 구성.

실행:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=Tools/Monster/setup_janyeol_2b_vfx_scalability.py -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

다시 실행해도 동일한 결과를 만든다(멱등성 보장).
Rake / Tackle (보류) 에셋은 의도적으로 건드리지 않는다.
"""
import unreal

AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary
ML = unreal.knightMontageEditLibrary
FX = unreal.knightMonsterFXBuilder

SHARED = '/Game/Knight/Creatures/Shared/Effects/'
SHARED_VFX = '/Game/Knight/Creatures/Shared/VFX/'
JANYEOL_DATA = '/Game/Knight/Creatures/Janyeol/Data/'
JANYEOL_GA = '/Game/Knight/Creatures/Janyeol/Abilities/'
JANYEOL_MONT = '/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_'
JANYEOL_SYS = '/Game/Knight/Creatures/Janyeol/VFX/Systems/'
JANYEOL_MAT = '/Game/Knight/Creatures/Janyeol/VFX/Materials/'

log = lambda s: unreal.log_warning('Janyeol2BVFX| ' + str(s))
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


def ensure_notify(montage, cls, at_time, match_substr=None, tol=0.03):
    track = str(AL.get_animation_notify_track_names(montage)[0])
    existing = find_notifies(montage, cls, near=at_time, tol=tol)
    inst = None
    if match_substr:
        for _, _, obj in existing:
            if match_substr in ML.dump_object_properties(obj):
                inst = obj
                break
    elif existing:
        inst = existing[0][2]
    if not inst:
        inst = AL.add_animation_notify_event(montage, track, at_time, cls)
    check(inst is not None, 'ensure_notify %s @%.3f' % (montage.get_name(), at_time))
    if inst:
        check(ML.set_notify_time(montage, inst, at_time), 'set_notify_time %s @%.3f' % (montage.get_name(), at_time))
    return inst


def ensure_notify_state(montage, cls, start, duration, match_socket=None):
    track = str(AL.get_animation_notify_track_names(montage)[0])
    existing = find_notifies(montage, cls, near=start, tol=0.03)
    state = None
    if match_socket:
        for _, _, obj in existing:
            if ('SocketName=' + match_socket) in ML.dump_object_properties(obj):
                state = obj
                break
    elif existing:
        state = existing[0][2]
    if not state:
        state = AL.add_animation_notify_state_event(montage, track, start, duration, cls)
    check(state is not None, 'ensure_notify_state %s @%.3f' % (montage.get_name(), start))
    if state:
        check(ML.set_notify_state_range(montage, state, start, duration),
              'set_notify_state_range %s @%.3f' % (montage.get_name(), start))
    return state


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
# 2. 공용 & 잔열 Phase 2B Niagara 시스템 스칼라빌리티
# ---------------------------------------------------------------------------
EMITTER_SPECS = [
    (SHARED + 'NS_Monster_Shockwave_Large', et_signal, [
        ('Fountain', 0, (0.85, 0.92, 1.0, 1.0)),
    ]),
    (SHARED + 'NS_Monster_WindStreak', et_signal, [
        ('Fountain', 0, (0.65, 0.80, 1.0, 1.0)),
    ]),
    (SHARED + 'NS_Monster_GroundDust', et_signal, [
        ('Fountain', 0, (0.60, 0.75, 1.0, 1.0)),
    ]),
    (SHARED + 'NS_Monster_RunDust', et_signal, [
        ('Fountain', 0, (0.60, 0.75, 1.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_CorePillarLoop', et_signal, [
        ('Scorch', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Fire', 0, (0.60, 0.75, 1.0, 1.0)),
        # Smoke / Core는 원본에서 exec=0 상태지만 스칼라빌리티 메타데이터도 2+로 맞춘다.
        ('Smoke', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Core', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_BodyDropLeap', et_decor, [
        ('Smoke', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Fire', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Core', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_BodyDropFall', et_decor, [
        ('Smoke', 2, (0.0, 0.0, 0.80, 1.0)),
        ('Flames', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_BodyDropImpact', et_decor, [
        ('Scorch', 1, (0.0, 0.70, 1.0, 1.0)),
        ('Smoke', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Fire', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Core', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_SideRollFlank', et_decor, [
        ('Smoke', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Flames', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_SideRollScorch', et_decor, [
        ('Smoke', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Scorch', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Flames', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_Back_Low', et_signal, [
        ('Fountain', 0, (0.65, 0.80, 0.95, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_Back_Enraged', et_signal, [
        ('Fountain', 0, (0.65, 0.80, 0.95, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_Mouth_Smoke', et_decor, [
        ('Fountain', 1, (0.0, 0.55, 0.85, 1.0)),
    ]),
    (JANYEOL_SYS + 'NS_Janyeol_DownContact', et_decor, [
        ('Glow', 1, (0.0, 0.65, 0.90, 1.0)),
        ('Dust', 1, (0.0, 0.55, 0.85, 1.0)),
        ('Flames', 2, (0.0, 0.0, 0.85, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (SHARED_VFX + 'NS_Janyeol_HitScale', et_decor, [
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
# 3. DA_Janyeol & 어빌리티 블루프린트 CDO 구성 (Rake/Tackle 보류, 미수정)
# ---------------------------------------------------------------------------
da = unreal.load_asset(JANYEOL_DATA + 'DA_Janyeol')
if check(da is not None, 'Load DA_Janyeol'):
    foot_dust = da.get_editor_property('foot_dust')
    foot_dust.set_editor_property('min_effects_quality', 1)
    foot_dust.set_editor_property('medium_scale_multiplier', 0.65)
    da.set_editor_property('foot_dust', foot_dust)
    down_contact = da.get_editor_property('down_contact')
    down_contact.set_editor_property('min_effects_quality', 1)
    da.set_editor_property('down_contact', down_contact)
    da.modify()
    save(da)

for ga_name in ('GA_Janyeol_JumpRush', 'GA_Janyeol_Charge'):
    ga = unreal.load_asset(JANYEOL_GA + ga_name)
    if check(ga is not None, 'Load ' + ga_name):
        cdo = unreal.get_default_object(ga.generated_class())
        rush = cdo.get_editor_property('rush_effects')
        rush.set_editor_property('wind_min_quality', 2)
        rush.set_editor_property('trail_dust_min_quality', 1)
        rush.set_editor_property('medium_trail_dust_scale', 0.65)
        cdo.set_editor_property('rush_effects', rush)
        cdo.modify()
        save(ga)

# ---------------------------------------------------------------------------
# 4. 잔열 2-3 몽타주 비파괴 스칼라빌리티 구성 (Q3 원본 노티파이 100% 보존)
# ---------------------------------------------------------------------------
CLS_TRAIL = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_AttackTrail')
CLS_IMPACT = unreal.load_class(None, '/Script/knight.knightAnimNotify_GroundImpact')
CLS_DRAG = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_GroundDrag')
CLS_NIAGARA = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MonsterNiagara')
CLS_SPGF = unreal.load_class(None, '/Script/knight.knightAnimNotify_SpawnGroundFX')


def configure_claw_triplet(montage, start_time, side_suffix):
    trails = find_notifies(montage, CLS_TRAIL, near=start_time, tol=0.03)
    check(len(trails) == 3, '%s trails @%.3f count=%d' % (montage.get_name(), start_time, len(trails)))
    for _, _, obj in trails:
        base_sock = get_prop_val(obj, 'BaseSocket')
        if ('front_digit_02_' + side_suffix) in base_sock:
            set_prop(obj, 'MinEffectsQuality', '0')
            set_prop(obj, 'LowLifetimeScale', '0.65')
            set_prop(obj, 'MediumLifetimeScale', '0.85')
        elif ('front_digit_01_' + side_suffix) in base_sock:
            set_prop(obj, 'MinEffectsQuality', '1')
            set_prop(obj, 'MediumLifetimeScale', '0.75')
        elif ('front_digit_03_' + side_suffix) in base_sock:
            set_prop(obj, 'MinEffectsQuality', '2')


def configure_ground_dust_only(montage, label, times, tol=0.01):
    for t_imp in times:
        imps = find_notifies(montage, CLS_IMPACT, near=t_imp, tol=tol)
        if check(len(imps) == 1, '%s GroundImpact @%.3f' % (label, t_imp)):
            imp = imps[0][2]
            set_prop(imp, 'DustMinQuality', '1')
            set_prop(imp, 'MediumDustScaleMultiplier', '0.65')


# 4-1. AM_Janyeol_SwipeL / AM_Janyeol_SwipeR
for name, suffix in (('SwipeL', 'L'), ('SwipeR', 'R')):
    am = unreal.load_asset(JANYEOL_MONT + name)
    if check(am is not None, 'Load AM_Janyeol_' + name):
        configure_claw_triplet(am, 0.620, suffix)
        save(am)

# 4-2. AM_Janyeol_ComboLRSlam
am_combo = unreal.load_asset(JANYEOL_MONT + 'ComboLRSlam')
if check(am_combo is not None, 'Load AM_Janyeol_ComboLRSlam'):
    configure_claw_triplet(am_combo, 0.620, 'L')
    configure_claw_triplet(am_combo, 1.870, 'R')
    configure_ground_dust_only(am_combo, 'ComboLRSlam', (3.719, 3.798))
    save(am_combo)

# 4-3. AM_Janyeol_TurnSwipe
am_turn = unreal.load_asset(JANYEOL_MONT + 'TurnSwipe')
if check(am_turn is not None, 'Load AM_Janyeol_TurnSwipe'):
    tail_trails = find_notifies(am_turn, CLS_TRAIL, near=0.900, tol=0.03)
    if check(len(tail_trails) == 1, 'TurnSwipe tail trail'):
        tt = tail_trails[0][2]
        set_prop(tt, 'MinEffectsQuality', '0')
        set_prop(tt, 'LowLifetimeScale', '0.65')
        set_prop(tt, 'MediumLifetimeScale', '0.85')
    configure_claw_triplet(am_turn, 2.100, 'R')
    configure_ground_dust_only(am_turn, 'TurnSwipe', (2.500,), tol=0.02)
    save(am_turn)

# 4-4. AM_Janyeol_SlamL / SlamBoth / SlamBothDelayed
for name, times, tol in (
    ('SlamL', (2.270,), 0.02),
    ('SlamBoth', (1.169, 1.248), 0.01),
    ('SlamBothDelayed', (2.544, 2.619), 0.01),
):
    am = unreal.load_asset(JANYEOL_MONT + name)
    if check(am is not None, 'Load AM_Janyeol_' + name):
        configure_ground_dust_only(am, name, times, tol=tol)
        save(am)

# 4-5. AM_Janyeol_SideRollL / AM_Janyeol_SideRollR
for name in ('SideRollL', 'SideRollR'):
    am_sr = unreal.load_asset(JANYEOL_MONT + name)
    if check(am_sr is not None, 'Load AM_Janyeol_' + name):
        flank = find_notifies(am_sr, CLS_NIAGARA, near=0.000, tol=0.02)
        if check(len(flank) == 1, name + ' SideRollFlank'):
            set_prop(flank[0][2], 'MinEffectsQuality', '2')
        drag = find_notifies(am_sr, CLS_DRAG, near=0.200, tol=0.02)
        if check(len(drag) == 1, name + ' GroundDrag'):
            set_prop(drag[0][2], 'DustMinQuality', '1')
            set_prop(drag[0][2], 'MarkMinQuality', '2')
        save(am_sr)

# 4-6. AM_Janyeol_Charge
am_chg = unreal.load_asset(JANYEOL_MONT + 'Charge')
if check(am_chg is not None, 'Load AM_Janyeol_Charge'):
    configure_ground_dust_only(am_chg, 'Charge', (0.430, 0.500, 0.640, 1.167, 1.529, 1.996, 2.362))
    save(am_chg)

# 4-7. AM_Janyeol_BodyDrop (원본 SpawnGroundFX 개수/배치 보존, MinEffectsQuality만 분배)
am_bd = unreal.load_asset(JANYEOL_MONT + 'BodyDrop')
if check(am_bd is not None, 'Load AM_Janyeol_BodyDrop'):
    leap_sps = [x for x in find_notifies(am_bd, CLS_SPGF, near=0.030, tol=0.02) if 'BodyDropLeap' in get_prop_val(x[2], 'Template')]
    if check(len(leap_sps) == 3, 'BodyDropLeap SpawnGroundFX count=%d' % len(leap_sps)):
        for (_, _, obj), q in zip(leap_sps, (1, 2, 3)):
            set_prop(obj, 'MinEffectsQuality', str(q))
    ring_sps = [x for x in find_notifies(am_bd, CLS_SPGF, near=0.660, tol=0.02) if 'NS_Monster_Shockwave_Large' in get_prop_val(x[2], 'Template')]
    if check(len(ring_sps) == 1, 'BodyDrop Shockwave SpawnGroundFX count=%d' % len(ring_sps)):
        set_prop(ring_sps[0][2], 'MinEffectsQuality', '0')
    imp_sps = [x for x in find_notifies(am_bd, CLS_SPGF, near=0.660, tol=0.02) if 'BodyDropImpact' in get_prop_val(x[2], 'Template')]
    if check(len(imp_sps) == 5, 'BodyDropImpact SpawnGroundFX count=%d' % len(imp_sps)):
        for (_, _, obj), q in zip(imp_sps, (1, 2, 2, 3, 3)):
            set_prop(obj, 'MinEffectsQuality', str(q))
    configure_ground_dust_only(am_bd, 'BodyDrop', (0.030, 0.660))
    save(am_bd)

# 4-8. AM_Janyeol_EnrageStart & AM_Janyeol_Down
am_enr = unreal.load_asset(JANYEOL_MONT + 'EnrageStart')
if check(am_enr is not None, 'Load AM_Janyeol_EnrageStart'):
    configure_ground_dust_only(am_enr, 'EnrageStart', (2.411, 2.453))
    save(am_enr)

am_down = unreal.load_asset(JANYEOL_MONT + 'Down')
if check(am_down is not None, 'Load AM_Janyeol_Down'):
    configure_ground_dust_only(am_down, 'Down', (1.500, 1.850, 1.880, 1.920, 2.450), tol=0.008)
    for t_sp in (1.500, 1.850):
        sps = find_notifies(am_down, CLS_SPGF, near=t_sp, tol=0.01)
        if check(len(sps) == 1, 'Down SpawnGroundFX @%.3f' % t_sp):
            set_prop(sps[0][2], 'MinEffectsQuality', '2')
    save(am_down)

log('END ok=%s' % ok_all)
if not ok_all:
    raise RuntimeError('setup_janyeol_2b_vfx_scalability failed!')
