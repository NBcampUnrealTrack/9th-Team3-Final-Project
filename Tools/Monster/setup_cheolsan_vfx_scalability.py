"""Phase 0 + Phase 1: 공용 몬스터 VFX 스칼라빌리티 및 철산(1-1~1-3) 4단계 품질 구성.

실행:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=Tools/Monster/setup_cheolsan_vfx_scalability.py -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

다시 실행해도 동일한 결과를 만든다(멱등성 보장).
"""
import os
import runpy
import unreal

AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary
ML = unreal.knightMontageEditLibrary
FX = unreal.knightMonsterFXBuilder

SHARED = '/Game/Knight/Creatures/Shared/Effects/'
MINOTAUR_VFX = '/Game/Knight/Creatures/Minotaur/VFX/'
MINOTAUR_MONT = '/Game/Knight/Creatures/Minotaur/Montages/AM_Minotaur_'
MINOTAUR_GA = '/Game/Knight/Creatures/Minotaur/Abilities/'

log = lambda s: unreal.log_warning('CheolsanVFX| ' + str(s))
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


# ---------------------------------------------------------------------------
# 1. M_Monster_ChargeWindShell 머티리얼 재생성 (BowWeight / StreakWeight / ExtraStreakWeight)
# ---------------------------------------------------------------------------
wind_shell_script = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_charge_wind_shell_material.py')
log('Running ' + wind_shell_script)
runpy.run_path(wind_shell_script, run_name='__main__')

# ---------------------------------------------------------------------------
# 2. 공용 Niagara EffectType 생성
# ---------------------------------------------------------------------------
et_signal = FX.build_monster_effect_type(SHARED + 'NET_Monster_Signal', 1.0, 1.0, 1.0, 1.0)
check(et_signal is not None, 'Build NET_Monster_Signal')
if et_signal:
    save(et_signal)

et_decor = FX.build_monster_effect_type(SHARED + 'NET_Monster_Decor', 0.0, 0.5, 0.8, 1.0)
check(et_decor is not None, 'Build NET_Monster_Decor')
if et_decor:
    save(et_decor)

# ---------------------------------------------------------------------------
# 3. 공용 & 철산 Niagara 시스템 스칼라빌리티 구성
# ---------------------------------------------------------------------------
ns_glint = unreal.load_asset(SHARED + 'NS_Monster_WarningGlint')
if check(ns_glint is not None, 'Load NS_Monster_WarningGlint'):
    check(FX.configure_emitter_scalability(ns_glint, et_signal, 'Glint', 0, 1.0, 1.0, 1.0, 1.0), 'NS_Monster_WarningGlint.Glint')
    check(FX.configure_emitter_scalability(ns_glint, et_signal, 'Sparks', 0, 0.5, 0.75, 1.0, 1.0), 'NS_Monster_WarningGlint.Sparks')
    save(ns_glint)

ns_ember = unreal.load_asset(SHARED + 'NS_Monster_WarningEmber')
if check(ns_ember is not None, 'Load NS_Monster_WarningEmber'):
    check(FX.configure_emitter_scalability(ns_ember, et_decor, 'Embers', 1, 0.0, 0.45, 0.75, 1.0), 'NS_Monster_WarningEmber.Embers')
    save(ns_ember)

ns_shockwave = unreal.load_asset(SHARED + 'NS_Monster_Shockwave')
if check(ns_shockwave is not None, 'Load NS_Monster_Shockwave'):
    check(FX.configure_emitter_scalability(ns_shockwave, et_signal, 'Fountain', 0, 1.0, 1.0, 1.0, 1.0), 'NS_Monster_Shockwave.Fountain')
    save(ns_shockwave)

shock_mat = FX.get_first_renderer_material(ns_shockwave)
check(shock_mat is not None, 'GetFirstRendererMaterial(NS_Monster_Shockwave)')
ns_slam_ring = FX.build_shockwave_system(MINOTAUR_VFX + 'Systems/NS_Minotaur_SlamRing', shock_mat, 227.0)
if check(ns_slam_ring is not None, 'Build NS_Minotaur_SlamRing'):
    check(FX.configure_emitter_scalability(ns_slam_ring, et_signal, 'None', 0, 1.0, 1.0, 1.0, 1.0), 'NS_Minotaur_SlamRing')
    save(ns_slam_ring)

ns_slam_dust = unreal.load_asset(MINOTAUR_VFX + 'Systems/NS_Minotaur_SlamDust')
if check(ns_slam_dust is not None, 'Load NS_Minotaur_SlamDust'):
    check(FX.configure_emitter_scalability(ns_slam_dust, et_decor, 'Sheet', 1, 0.0, 0.5, 1.0, 1.0), 'NS_Minotaur_SlamDust.Sheet')
    check(FX.configure_emitter_scalability(ns_slam_dust, et_decor, 'Grit', 2, 0.0, 0.0, 1.0, 1.0), 'NS_Minotaur_SlamDust.Grit')
    save(ns_slam_dust)

ns_slam_burst = unreal.load_asset(MINOTAUR_VFX + 'Systems/NS_Minotaur_SlamBurst')
if check(ns_slam_burst is not None, 'Load NS_Minotaur_SlamBurst'):
    check(FX.configure_emitter_scalability(ns_slam_burst, et_decor, 'Haze', 2, 0.0, 0.0, 0.8, 1.0), 'NS_Minotaur_SlamBurst.Haze')
    check(FX.configure_emitter_scalability(ns_slam_burst, et_decor, 'Grit', 2, 0.0, 0.0, 0.8, 1.0), 'NS_Minotaur_SlamBurst.Grit')
    check(FX.configure_emitter_scalability(ns_slam_burst, et_decor, 'Pebbles', 3, 0.0, 0.0, 0.0, 1.0), 'NS_Minotaur_SlamBurst.Pebbles')
    save(ns_slam_burst)

ns_foot_dust = unreal.load_asset(MINOTAUR_VFX + 'Systems/NS_Minotaur_FootDust')
if check(ns_foot_dust is not None, 'Load NS_Minotaur_FootDust'):
    check(FX.configure_emitter_scalability(ns_foot_dust, et_decor, 'Puff', 2, 0.0, 0.0, 1.0, 1.0), 'NS_Minotaur_FootDust.Puff')
    check(FX.configure_emitter_scalability(ns_foot_dust, et_decor, 'Grit', 2, 0.0, 0.0, 1.0, 1.0), 'NS_Minotaur_FootDust.Grit')
    save(ns_foot_dust)

ns_charge_wind = unreal.load_asset(MINOTAUR_VFX + 'Systems/NS_Minotaur_ChargeWind')
if check(ns_charge_wind is not None, 'Load NS_Minotaur_ChargeWind'):
    check(FX.configure_emitter_scalability(ns_charge_wind, et_decor, 'Fountain', 2, 0.0, 0.0, 0.8, 1.0), 'NS_Minotaur_ChargeWind.Fountain')
    save(ns_charge_wind)

# ---------------------------------------------------------------------------
# 4. 철산 7개 패턴 어빌리티·몽타주 설정
# ---------------------------------------------------------------------------
CLS_TRAIL = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_AttackTrail')
CLS_IMPACT = unreal.load_class(None, '/Script/knight.knightAnimNotify_GroundImpact')
CLS_DRAG = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_GroundDrag')
CLS_NIAGARA = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MonsterNiagara')
CLS_MELEE_AREA = unreal.load_class(None, '/Script/knight.knightAnimNotify_MeleeArea')

TRAIL_MAT = "/Script/Engine.MaterialInstanceConstant'/Game/Knight/Creatures/Minotaur/VFX/Materials/MI_Minotaur_FistTrail.MI_Minotaur_FistTrail'"
FOOT_DUST_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Minotaur/VFX/Systems/NS_Minotaur_FootDust.NS_Minotaur_FootDust'"
SHOCKWAVE_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Shared/Effects/NS_Monster_Shockwave.NS_Monster_Shockwave'"
SLAM_RING_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Minotaur/VFX/Systems/NS_Minotaur_SlamRing.NS_Minotaur_SlamRing'"
SLAM_DUST_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Minotaur/VFX/Systems/NS_Minotaur_SlamDust.NS_Minotaur_SlamDust'"

# 1-1 Ram
am_ram = unreal.load_asset(MINOTAUR_MONT + 'Ram')
ram_trails = find_notifies(am_ram, CLS_TRAIL, near=1.012, tol=0.03)
if check(len(ram_trails) == 1, 'AM_Minotaur_Ram trail count'):
    set_prop(ram_trails[0][2], 'MinEffectsQuality', '2')
    save(am_ram)

# 1-2 Attack1
am1 = unreal.load_asset(MINOTAUR_MONT + 'Attack1')
a1_trails = find_notifies(am1, CLS_TRAIL, near=0.752, tol=0.03)
if check(len(a1_trails) == 1, 'AM_Minotaur_Attack1 trail count'):
    set_prop(a1_trails[0][2], 'BaseSocket', 'Bip001-L-Forearm')
    set_prop(a1_trails[0][2], 'TipSocket', 'Bip001-L-Hand')
    set_prop(a1_trails[0][2], 'MinEffectsQuality', '1')
    set_prop(a1_trails[0][2], 'MediumLifetimeScale', '0.55')
a1_impacts = find_notifies(am1, CLS_IMPACT, near=0.920, tol=0.03)
if check(len(a1_impacts) == 1, 'AM_Minotaur_Attack1 impact count'):
    set_prop(a1_impacts[0][2], 'DustMinQuality', '2')
    set_prop(a1_impacts[0][2], 'DecalMinQuality', '2')
    set_prop(a1_impacts[0][2], 'DebrisMinQuality', '3')
    set_prop(a1_impacts[0][2], 'DebrisScale', '0.75')
save(am1)

# 1-2 Attack2
am2 = unreal.load_asset(MINOTAUR_MONT + 'Attack2')
a2_trails = find_notifies(am2, CLS_TRAIL, near=0.444, tol=0.03)
if check(len(a2_trails) == 1, 'AM_Minotaur_Attack2 trail count'):
    set_prop(a2_trails[0][2], 'MinEffectsQuality', '1')
    set_prop(a2_trails[0][2], 'MediumLifetimeScale', '0.55')
a2_contact = ensure_notify_state(am2, CLS_NIAGARA, 0.50, 0.12, match_socket='Bip001-L-Hand')
if a2_contact:
    set_prop(a2_contact, 'Template', FOOT_DUST_PATH)
    set_prop(a2_contact, 'SocketName', 'Bip001-L-Hand')
    set_prop(a2_contact, 'Scale', '(X=0.45,Y=0.45,Z=0.45)')
    set_prop(a2_contact, 'MinEffectsQuality', '2')
    set_prop(a2_contact, 'bDestroyAtEnd', 'False')
save(am2)

# 1-2 Attack3
am3 = unreal.load_asset(MINOTAUR_MONT + 'Attack3')
a3_areas = find_notifies(am3, CLS_MELEE_AREA, near=1.250, tol=0.03)
if check(len(a3_areas) == 1, 'AM_Minotaur_Attack3 MeleeArea count'):
    set_prop(a3_areas[0][2], 'ImpactRingEffect', SHOCKWAVE_PATH)
    set_prop(a3_areas[0][2], 'ImpactRingReferenceRadius', '500.0')
a3_impL = find_notifies(am3, CLS_IMPACT, near=1.260, tol=0.005)
if check(len(a3_impL) == 1, 'AM_Minotaur_Attack3 L-Hand impact count'):
    set_prop(a3_impL[0][2], 'DecalMinQuality', '1')
    set_prop(a3_impL[0][2], 'MediumDecalLifeMultiplier', '0.35')
    set_prop(a3_impL[0][2], 'DustMinQuality', '2')
    set_prop(a3_impL[0][2], 'DebrisMinQuality', '3')
    set_prop(a3_impL[0][2], 'DebrisScale', '0.85')
a3_impR = find_notifies(am3, CLS_IMPACT, near=1.270, tol=0.005)
if check(len(a3_impR) == 1, 'AM_Minotaur_Attack3 R-Hand impact count'):
    set_prop(a3_impR[0][2], 'DustMinQuality', '2')
a3_trails = find_notifies(am3, CLS_TRAIL, near=0.986, tol=0.03)
if check(len(a3_trails) == 1, 'AM_Minotaur_Attack3 trail count'):
    set_prop(a3_trails[0][2], 'MinEffectsQuality', '2')
a3_wind = find_notifies(am3, CLS_NIAGARA, near=0.986, tol=0.03)
if check(len(a3_wind) == 1, 'AM_Minotaur_Attack3 ChargeWind count'):
    set_prop(a3_wind[0][2], 'MinEffectsQuality', '2')
a3_drag = find_notifies(am3, CLS_DRAG, near=1.003, tol=0.03)
if check(len(a3_drag) == 1, 'AM_Minotaur_Attack3 GroundDrag count'):
    set_prop(a3_drag[0][2], 'DustMinQuality', '2')
    set_prop(a3_drag[0][2], 'MarkMinQuality', '2')
save(am3)

# 1-2 Attack4
ga4 = unreal.load_asset(MINOTAUR_GA + 'GA_Minotaur_Attack4')
cdo4 = unreal.get_default_object(ga4.generated_class())
set_prop(cdo4, 'HitAreaEffects', '("%s","%s")' % (SLAM_RING_PATH, SLAM_DUST_PATH))
set_prop(cdo4, 'HitAreaEffectScale', '1.0')
cdo4.modify()
save(ga4)

am4 = unreal.load_asset(MINOTAUR_MONT + 'Attack4')
a4_impacts = find_notifies(am4, CLS_IMPACT, near=0.420, tol=0.03)
if check(len(a4_impacts) == 1, 'AM_Minotaur_Attack4 impact count'):
    set_prop(a4_impacts[0][2], 'DecalMinQuality', '1')
    set_prop(a4_impacts[0][2], 'MediumDecalLifeMultiplier', '0.35')
save(am4)

# 1-2 Attack5
am5 = unreal.load_asset(MINOTAUR_MONT + 'Attack5')
ML.remove_notifies_of_class(am5, CLS_TRAIL)
track5 = str(AL.get_animation_notify_track_names(am5)[0])
for start, dur, base_sock, tip_sock, med_scale in (
    (0.452, 0.227, 'Bip001-L-Forearm', 'Bip001-L-Hand', '0.50'),
    (1.447, 0.211, 'Bip001-R-Forearm', 'Bip001-R-Hand', '0.55'),
):
    tr = AL.add_animation_notify_state_event(am5, track5, start, dur, CLS_TRAIL)
    check(tr is not None, 'AM_Attack5 add trail @%.3f' % start)
    check(ML.set_notify_state_range(am5, tr, start, dur), 'AM_Attack5 range @%.3f' % start)
    set_prop(tr, 'BaseSocket', base_sock)
    set_prop(tr, 'TipSocket', tip_sock)
    set_prop(tr, 'Material', TRAIL_MAT)
    set_prop(tr, 'TipExtension', '25.0')
    set_prop(tr, 'Lifetime', '0.28')
    set_prop(tr, 'FadeIn', '0.04')
    set_prop(tr, 'MinSpeed', '600.0')
    set_prop(tr, 'FullSpeed', '2000.0')
    set_prop(tr, 'MinEffectsQuality', '1')
    set_prop(tr, 'MediumLifetimeScale', med_scale)

a5_wind = find_notifies(am5, CLS_NIAGARA, near=1.433, tol=0.02)
if check(len(a5_wind) == 1, 'AM_Minotaur_Attack5 ChargeWind count'):
    set_prop(a5_wind[0][2], 'MinEffectsQuality', '2')

for hit_time, hit_sock in ((0.50, 'Bip001-L-Hand'), (1.49, 'Bip001-R-Hand')):
    c = ensure_notify_state(am5, CLS_NIAGARA, hit_time, 0.12, match_socket=hit_sock)
    if c:
        set_prop(c, 'Template', FOOT_DUST_PATH)
        set_prop(c, 'SocketName', hit_sock)
        set_prop(c, 'Scale', '(X=0.45,Y=0.45,Z=0.45)')
        set_prop(c, 'MinEffectsQuality', '2')
        set_prop(c, 'bDestroyAtEnd', 'False')

a5_drag = find_notifies(am5, CLS_DRAG, near=1.447, tol=0.03)
if check(len(a5_drag) == 1, 'AM_Minotaur_Attack5 GroundDrag count'):
    set_prop(a5_drag[0][2], 'DustMinQuality', '2')
    set_prop(a5_drag[0][2], 'MarkMinQuality', '2')
save(am5)

# 1-3 BackHop
am_bh = unreal.load_asset(MINOTAUR_MONT + 'BackHop')
bh_impacts = find_notifies(am_bh, CLS_IMPACT, near=0.700, tol=0.03)
if check(len(bh_impacts) == 1, 'AM_Minotaur_BackHop impact count'):
    imp = bh_impacts[0][2]
    set_prop(imp, 'Bone', 'Bip001-Pelvis')
    set_prop(imp, 'Decal', 'None')
    set_prop(imp, 'ScreenShockwave', '0.0')
    set_prop(imp, 'Dust', SLAM_DUST_PATH)
    set_prop(imp, 'DustScale', '0.85')
    set_prop(imp, 'DustMinQuality', '1')
    set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
    set_prop(imp, 'Debris', 'None')
    set_prop(imp, 'ShakeScale', '0.8')
save(am_bh)

log('END ok=%s' % ok_all)
if not ok_all:
    raise RuntimeError('setup_cheolsan_vfx_scalability failed one or more checks')
