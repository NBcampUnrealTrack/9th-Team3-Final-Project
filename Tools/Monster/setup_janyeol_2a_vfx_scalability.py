"""Phase 2A: 잔열(2-1 지면 분출, 등가시 비, 추적 브레스) 4단계 VFX 스칼라빌리티 구성.

실행:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=Tools/Monster/setup_janyeol_2a_vfx_scalability.py -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

다시 실행해도 동일한 결과를 만든다(멱등성 보장).
"""
import unreal

EAL = unreal.EditorAssetLibrary
ML = unreal.knightMontageEditLibrary
FX = unreal.knightMonsterFXBuilder

SHARED = '/Game/Knight/Creatures/Shared/Effects/'
JANYEOL_VFX = '/Game/Knight/Creatures/Janyeol/VFX/'
JANYEOL_SYS = JANYEOL_VFX + 'Systems/'
JANYEOL_MAT = JANYEOL_VFX + 'Materials/'
JANYEOL_GA = '/Game/Knight/Creatures/Janyeol/Abilities/'

log = lambda s: unreal.log_warning('Janyeol2AVFX| ' + str(s))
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


# ---------------------------------------------------------------------------
# 1. 공용 EffectType 로드(없으면 생성)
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
# 2. 브레스 바닥 보조 레이어 추가 & 열기 왜곡 범위 축소(기존 #445/#581/#1049 유지)
# ---------------------------------------------------------------------------
ns_breath_ground = unreal.load_asset(JANYEOL_SYS + 'NS_Janyeol_BreathGround')
smoke_mat = unreal.load_asset(JANYEOL_MAT + 'MI_Janyeol_BreathSmoke_Stream') or unreal.load_asset(JANYEOL_MAT + 'M_Janyeol_BreathSmoke')
ember_mat = unreal.load_asset(JANYEOL_MAT + 'M_Janyeol_Ember')
if check(ns_breath_ground is not None and smoke_mat is not None and ember_mat is not None, 'Load BreathGround & contact mats'):
    check(FX.add_breath_ground_contact_layers(ns_breath_ground, smoke_mat, ember_mat), 'AddBreathGroundContactLayers')

ns_breath_heat = unreal.load_asset(JANYEOL_SYS + 'NS_Janyeol_BreathHeat')
if check(ns_breath_heat is not None, 'Load NS_Janyeol_BreathHeat'):
    check(FX.tighten_breath_heat_system(ns_breath_heat), 'TightenBreathHeatSystem')

# ---------------------------------------------------------------------------
# 3. Phase 2A Niagara 시스템별 EffectType + 이미터 스칼라빌리티 설정
# ---------------------------------------------------------------------------
EMITTER_SPECS = [
    ('NS_Janyeol_GroundFireWarning', et_decor, [
        ('Glow', 1, (0.0, 0.8, 1.0, 1.0)),
        ('Smoke', 1, (0.0, 0.5, 0.8, 1.0)),
        ('Embers', 1, (0.0, 0.5, 0.8, 1.0)),
    ]),
    ('NS_Janyeol_GroundFireWarningBeat', et_signal, [
        ('Flash', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Embers', 1, (0.0, 0.5, 0.8, 1.0)),
    ]),
    ('NS_Janyeol_GroundFireEruption_Monster', et_signal, [
        # NOTE: Scorch는 의도적으로 exec=0으로 꺼져 있으므로 손대지 않는다.
        ('Fire', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Core', 1, (0.0, 0.8, 1.0, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.8, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.8, 1.0)),
    ]),
    ('NS_Janyeol_GroundFireEruption', et_signal, [
        ('Scorch', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Fire', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Core', 1, (0.0, 0.8, 1.0, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.8, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.8, 1.0)),
    ]),
    ('NS_Janyeol_GroundFireHeat', et_decor, [
        ('Heat', 2, (0.0, 0.0, 0.8, 1.0)),
    ]),
    ('NS_Janyeol_SpikeLaunch', et_signal, [
        ('Fountain', 0, (0.6, 0.8, 1.0, 1.0)),
    ]),
    ('NS_Janyeol_SpikeImpact', et_signal, [
        ('Scorch', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Fire', 0, (0.85, 1.0, 1.0, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.8, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.8, 1.0)),
    ]),
    ('NS_Janyeol_SpikeFire', et_decor, [
        ('Flames', 2, (0.0, 0.0, 0.8, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.7, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.7, 1.0)),
    ]),
    ('NS_Janyeol_SpikeBurn', et_decor, [
        ('Flames', 2, (0.0, 0.0, 0.8, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.7, 1.0)),
        ('Embers', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    ('NS_Janyeol_BreathCharge', et_signal, [
        ('Glow', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.7, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.7, 1.0)),
    ]),
    ('NS_Janyeol_Breath', et_signal, [
        ('Fire', 0, (1.0, 1.0, 1.0, 1.0)),
        ('Core', 1, (0.0, 0.85, 1.0, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    ('NS_Janyeol_BreathGround', et_signal, [
        ('Scorch', 0, (1.0, 1.0, 1.0, 1.0)),
        ('GroundFlames', 0, (0.85, 0.9, 1.0, 1.0)),
        ('GroundSmoke', 2, (0.0, 0.0, 0.75, 1.0)),
        ('GroundEmbers', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    ('NS_Janyeol_BreathHeat', et_decor, [
        ('Heat', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
]

for sys_name, et, emitters in EMITTER_SPECS:
    ns = unreal.load_asset(JANYEOL_SYS + sys_name)
    if check(ns is not None, 'Load ' + sys_name):
        for em_name, min_q, scales in emitters:
            check(
                FX.configure_emitter_scalability(ns, et, em_name, min_q, *scales),
                '%s.%s' % (sys_name, em_name),
            )
        save(ns)
        log('NS| ' + FX.describe_system_scalability(ns))

# ---------------------------------------------------------------------------
# 4. 어빌리티 블루프린트 CDO 스칼라빌리티 프로퍼티 구성
# ---------------------------------------------------------------------------
# 4-1. GA_Janyeol_GroundFire
ga_gf = unreal.load_asset(JANYEOL_GA + 'GA_Janyeol_GroundFire')
if check(ga_gf is not None, 'Load GA_Janyeol_GroundFire'):
    cdo_gf = unreal.get_default_object(ga_gf.generated_class())
    set_prop(cdo_gf, 'WarningEffectMinQuality', '1')
    set_prop(cdo_gf, 'bFinalBeatOnlyAtLow', 'True')
    set_prop(cdo_gf, 'SecondaryImpactEffectsMinQuality', '2')
    set_prop(cdo_gf, 'LowScatterScale', '(X=1.350000,Y=1.350000,Z=0.650000)')
    set_prop(cdo_gf, 'HighScatterHeightScaleRange', '(X=0.750000,Y=1.350000)')
    set_prop(cdo_gf, 'HeatEffectMinQuality', '2')
    set_prop(cdo_gf, 'AfterglowMinQuality', '3')
    cdo_gf.modify()
    save(ga_gf)

# 4-2. GA_Janyeol_BackSpike
SPIKE_IMP_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_SpikeImpact.NS_Janyeol_SpikeImpact'"
RUN_DUST_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Shared/Effects/NS_Monster_RunDust.NS_Monster_RunDust'"
SHOCKWAVE_LG_PATH = "/Script/Niagara.NiagaraSystem'/Game/Knight/Creatures/Shared/Effects/NS_Monster_Shockwave_Large.NS_Monster_Shockwave_Large'"

ga_bs = unreal.load_asset(JANYEOL_GA + 'GA_Janyeol_BackSpike')
if check(ga_bs is not None, 'Load GA_Janyeol_BackSpike'):
    cdo_bs = unreal.get_default_object(ga_bs.generated_class())
    set_prop(cdo_bs, 'ImpactEffects', '("%s")' % SPIKE_IMP_PATH)
    set_prop(cdo_bs, 'HighImpactEffects', '("%s")' % RUN_DUST_PATH)
    set_prop(cdo_bs, 'TrailMinQuality', '1')
    set_prop(cdo_bs, 'MediumTrailTimeMultiplier', '0.55')
    set_prop(cdo_bs, 'SpikeEffectMinQuality', '2')
    set_prop(cdo_bs, 'StuckEffectMinQuality', '2')
    set_prop(cdo_bs, 'CoolingHeatMinQuality', '3')

    finale = cdo_bs.get_editor_property('finale')
    ns_spike_imp = unreal.load_asset(JANYEOL_SYS + 'NS_Janyeol_SpikeImpact')
    ns_shock_lg = unreal.load_asset(SHARED + 'NS_Monster_Shockwave_Large')
    ns_run_dust = unreal.load_asset(SHARED + 'NS_Monster_RunDust')
    if check(ns_spike_imp is not None and ns_shock_lg is not None and ns_run_dust is not None, 'Load BackSpike Finale FX'):
        finale.set_editor_property('impact_effects', [ns_spike_imp, ns_shock_lg])
        finale.set_editor_property('epic_impact_effects', [ns_run_dust])
        cdo_bs.set_editor_property('finale', finale)
    cdo_bs.modify()
    save(ga_bs)

# 4-3. GA_Janyeol_Breath & GA_Janyeol_Breath_P2
for br_name in ('GA_Janyeol_Breath', 'GA_Janyeol_Breath_P2'):
    ga_br = unreal.load_asset(JANYEOL_GA + br_name)
    if check(ga_br is not None, 'Load ' + br_name):
        cdo_br = unreal.get_default_object(ga_br.generated_class())
        set_prop(cdo_br, 'AimSweepFlameEmitters', '("GroundFlames","GroundSmoke","GroundEmbers")')
        cdo_br.modify()
        save(ga_br)

log('END ok=%s' % ok_all)
if not ok_all:
    raise RuntimeError('setup_janyeol_2a_vfx_scalability failed!')
