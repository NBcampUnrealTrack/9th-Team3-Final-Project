"""Phase 4: 흑관(4-1~4-4) 및 잔여 공용/몬스터 Niagara 68종 + 흑관 몽타주 9종 4단계 VFX 스칼라빌리티 구성.

실행:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<abs>/Tools/Monster/setup_heukgwan_vfx_scalability.py -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

다시 실행해도 동일한 결과를 만든다(멱등성 보장).
새 노티파이를 추가하거나 기존 노티파이를 삭제하지 않으며, Q3(매우 높음)은 원본 100%를 유지한다.
미추적 WIP 에셋(NS_Heukgwan_PawSlam_Gather 등) 및 External/SoftTofu/RepairWeldSpark 에셋은 건드리지 않는다.
"""
import unreal

AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary
ML = unreal.knightMontageEditLibrary
FX = unreal.knightMonsterFXBuilder

SHARED = '/Game/Knight/Creatures/Shared/Effects/'
SHARED_VFX = '/Game/Knight/Creatures/Shared/VFX/'
HEUK_SYS = '/Game/Knight/Creatures/Heukgwan/VFX/Systems/'
HEUK_ROAR = '/Game/Knight/Creatures/Heukgwan/VFX/Roar/'
HEUK_FINAL = '/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/RockContact/Volume/'
HEUK_MONT = '/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_'
MINO_SYS = '/Game/Knight/Creatures/Minotaur/VFX/Systems/'
JAN_VFX = '/Game/Knight/Creatures/Janyeol/VFX/'
JAN_SYS = '/Game/Knight/Creatures/Janyeol/VFX/Systems/'

log = lambda s: unreal.log_warning('HeukgwanVFX| ' + str(s))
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
check(et_signal is not None, 'NET_Monster_Signal')

et_decor = unreal.load_asset(SHARED + 'NET_Monster_Decor') or FX.build_monster_effect_type(
    SHARED + 'NET_Monster_Decor', 0.0, 0.5, 0.8, 1.0
)
check(et_decor is not None, 'NET_Monster_Decor')

# ---------------------------------------------------------------------------
# 2. 흑관(59) + 잔여 공용/몬스터(9) Niagara 시스템 68종 (Q3 = 1.00 유지)
# ---------------------------------------------------------------------------
BREATH_JET = [
    ('Core', 0, (0.70, 0.85, 0.95, 1.0)),
    ('Inner', 0, (0.60, 0.78, 0.90, 1.0)),
    ('Body', 0, (0.45, 0.68, 0.85, 1.0)),
    ('Rim', 1, (0.0, 0.60, 0.82, 1.0)),
    ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Smoke', 2, (0.0, 0.0, 0.65, 1.0)),
]

BREATH_FLAME_RAGE = [
    ('Core', 0, (0.70, 0.85, 0.95, 1.0)),
    ('Inner', 0, (0.60, 0.78, 0.90, 1.0)),
    ('Fire', 0, (0.45, 0.68, 0.85, 1.0)),
    ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Smoke', 2, (0.0, 0.0, 0.65, 1.0)),
]

BREATH_SPRAY = [
    ('Core', 0, (0.70, 0.85, 0.95, 1.0)),
    ('Inner', 0, (0.60, 0.78, 0.90, 1.0)),
    ('Body', 0, (0.45, 0.68, 0.85, 1.0)),
    ('Rim', 1, (0.0, 0.60, 0.82, 1.0)),
    ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
]

BREATH_SPRAYER = [
    ('NE_Audio', 0, (1.0, 1.0, 1.0, 1.0)),
    ('NE_Audio001', 0, (1.0, 1.0, 1.0, 1.0)),
    ('CoreBright', 0, (0.60, 0.80, 0.92, 1.0)),
    ('Core', 0, (0.55, 0.75, 0.90, 1.0)),
    ('Overall', 0, (0.50, 0.72, 0.88, 1.0)),
    ('Toon', 0, (0.50, 0.72, 0.88, 1.0)),
    ('BlackStart', 0, (0.45, 0.68, 0.85, 1.0)),
    ('BlackBillBoard', 0, (0.40, 0.65, 0.85, 1.0)),
    ('NE_FlipBooks004', 1, (0.0, 0.58, 0.82, 1.0)),
    ('NE_FlipBooks006', 1, (0.0, 0.58, 0.82, 1.0)),
    ('NE_FlipBooks008', 1, (0.0, 0.58, 0.82, 1.0)),
    ('Black', 1, (0.0, 0.55, 0.80, 1.0)),
    ('add', 1, (0.0, 0.58, 0.82, 1.0)),
    ('add001', 1, (0.0, 0.58, 0.82, 1.0)),
    ('Dot', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Dot001', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Dot002', 2, (0.0, 0.0, 0.70, 1.0)),
    ('AirDistort', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Dot003', 3, (0.0, 0.0, 0.0, 1.0)),
    ('Dot004', 3, (0.0, 0.0, 0.0, 1.0)),
    ('Dot005', 3, (0.0, 0.0, 0.0, 1.0)),
    ('AirDistort001', 3, (0.0, 0.0, 0.0, 1.0)),
]

# ShotBall & Fireball (Smoke, Rim, Body, Core, Embers — no Inner)
FIREBALL_JET = [e for e in BREATH_JET if e[0] != 'Inner']

# FireballImpact & ShotImpact (Scorch, Smoke, Rim, Body, Core, Embers)
FIREBALL_IMPACT = [('Scorch', 0, (1.0, 1.0, 1.0, 1.0))] + FIREBALL_JET
FIREBALL_IMPACT_NOSMOKE = [e for e in FIREBALL_IMPACT if e[0] != 'Smoke']

BREATH_GROUND = [
    ('Scorch', 0, (1.0, 1.0, 1.0, 1.0)),
    ('LingerGlow', 0, (0.65, 0.82, 0.92, 1.0)),
    ('Linger', 0, (0.50, 0.70, 0.88, 1.0)),
    ('RollBody', 1, (0.0, 0.60, 0.82, 1.0)),
    ('RollRim', 1, (0.0, 0.60, 0.82, 1.0)),
    ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Smoke', 2, (0.0, 0.0, 0.65, 1.0)),
]

# ShotGround_Rage and ShotImpact_Rage keep Smoke disabled (exec=0 in source)
BREATH_GROUND_NOSMOKE = [e for e in BREATH_GROUND if e[0] != 'Smoke']

SHOCK_BLAST = [
    ('Scorch', 0, (1.0, 1.0, 1.0, 1.0)),
    ('WaveFlat', 0, (0.75, 0.88, 0.96, 1.0)),
    ('Flash', 0, (0.75, 0.88, 0.96, 1.0)),
    ('Column', 0, (0.55, 0.75, 0.90, 1.0)),
    ('ColumnRim', 0, (0.60, 0.80, 0.92, 1.0)),
    ('WaveBody', 1, (0.0, 0.60, 0.82, 1.0)),
    ('WaveRim', 1, (0.0, 0.60, 0.82, 1.0)),
    ('Roll', 1, (0.0, 0.58, 0.80, 1.0)),
    ('WaveEmbers', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
]

SHOCK_BLAST_NOSCORCH = [e for e in SHOCK_BLAST if e[0] != 'Scorch']
ROCK_BLAST = [
    ('WaveFlat', 0, (0.75, 0.88, 0.96, 1.0)),
    ('Flash', 0, (0.75, 0.88, 0.96, 1.0)),
    ('Column', 0, (0.55, 0.75, 0.90, 1.0)),
    ('ColumnRim', 0, (0.60, 0.80, 0.92, 1.0)),
    ('WaveBody', 1, (0.0, 0.60, 0.82, 1.0)),
    ('WaveRim', 1, (0.0, 0.60, 0.82, 1.0)),
    ('Roll', 1, (0.0, 0.58, 0.80, 1.0)),
    ('WaveEmbers', 2, (0.0, 0.0, 0.70, 1.0)),
    ('Embers001', 2, (0.0, 0.0, 0.70, 1.0)),
]

EMITTER_SPECS = [
    # --- 4-1 Breath / Shots / WindLeap / Blink (26) ---
    (HEUK_SYS + 'NS_Heukgwan_Breath', et_signal, BREATH_JET),
    (HEUK_SYS + 'NS_Heukgwan_Breath_Rage', et_signal, BREATH_JET),
    (HEUK_SYS + 'NS_Heukgwan_BreathFlame_Rage', et_signal, BREATH_FLAME_RAGE),
    (HEUK_SYS + 'NS_Heukgwan_BreathSprayLong', et_signal, BREATH_SPRAY),
    (HEUK_SYS + 'NS_Heukgwan_BreathSprayLong_Rage', et_signal, BREATH_SPRAY),
    (HEUK_SYS + 'NS_Heukgwan_BreathSpray_Rage', et_signal, BREATH_SPRAY),
    (HEUK_SYS + 'NS_Heukgwan_BreathSprayer', et_signal, BREATH_SPRAYER),
    (HEUK_SYS + 'NS_Heukgwan_BreathSprayer_Rage', et_signal, BREATH_SPRAYER),
    (HEUK_SYS + 'NS_Heukgwan_BreathCharge', et_signal, [
        ('Glow', 0, (0.75, 0.88, 0.96, 1.0)),
        ('Embers', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.68, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_BreathCharge_Rage', et_signal, [
        ('Glow', 0, (0.75, 0.88, 0.96, 1.0)),
        ('Embers', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Smoke', 2, (0.0, 0.0, 0.68, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_SweepLip', et_signal, [
        ('Glow', 0, (0.75, 0.88, 0.96, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_BreathHeat', et_decor, [
        ('Heat', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (HEUK_FINAL + 'NS_Heukgwan_FirstBreath', et_signal, [
        ('Wave', 0, (0.50, 0.72, 0.90, 1.0)),
    ]),
    (HEUK_FINAL + 'NS_Heukgwan_FaceRecoil', et_decor, [
        ('Wave', 1, (0.0, 0.55, 0.80, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_BreathGround', et_signal, BREATH_GROUND),
    (HEUK_SYS + 'NS_Heukgwan_BreathGround_Rage', et_signal, BREATH_GROUND),
    (HEUK_SYS + 'NS_Heukgwan_BreathGround_Long', et_signal, BREATH_GROUND),
    (HEUK_SYS + 'NS_Heukgwan_BreathGround_Long_Rage', et_signal, BREATH_GROUND),
    (HEUK_SYS + 'NS_Heukgwan_ShotGround', et_signal, BREATH_GROUND),
    (HEUK_SYS + 'NS_Heukgwan_ShotGround_Rage', et_signal, BREATH_GROUND_NOSMOKE),
    (HEUK_SYS + 'NS_Heukgwan_ShotBall', et_signal, FIREBALL_JET),
    (HEUK_SYS + 'NS_Heukgwan_ShotBall_Rage', et_signal, FIREBALL_JET),
    (HEUK_SYS + 'NS_Heukgwan_Fireball', et_signal, FIREBALL_JET),
    (HEUK_SYS + 'NS_Heukgwan_Fireball_Rage', et_signal, FIREBALL_JET),
    (HEUK_SYS + 'NS_Heukgwan_FireballImpact', et_signal, FIREBALL_IMPACT),
    (HEUK_SYS + 'NS_Heukgwan_ShotImpact', et_signal, FIREBALL_IMPACT),
    (HEUK_SYS + 'NS_Heukgwan_ShotImpact_Rage', et_signal, FIREBALL_IMPACT_NOSMOKE),
    (HEUK_SYS + 'NS_Heukgwan_WingInhaleDust', et_signal, [
        ('Draw', 0, (0.50, 0.72, 0.88, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_WingGustDust', et_signal, [
        ('Sheet', 0, (0.55, 0.75, 0.90, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_WindHitDust', et_signal, [
        ('Puff', 0, (0.55, 0.75, 0.90, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_BlinkDepart', et_signal, [
        ('Column', 0, (0.55, 0.75, 0.90, 1.0)),
        ('ColumnRim', 0, (0.60, 0.80, 0.92, 1.0)),
        ('Gust', 0, (0.45, 0.68, 0.85, 1.0)),
        ('Roll', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Haze', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_BlinkSmoke', et_signal, [
        ('Column', 0, (0.55, 0.75, 0.90, 1.0)),
        ('ColumnRim', 0, (0.60, 0.80, 0.92, 1.0)),
        ('Gust', 0, (0.45, 0.68, 0.85, 1.0)),
        ('Roll', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_BlinkTrail', et_signal, [
        ('Streak', 0, (0.50, 0.72, 0.88, 1.0)),
        ('Wisp', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Sparks', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_PounceGust', et_signal, [
        ('Sheet', 0, (0.50, 0.72, 0.88, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),

    # --- 4-2 Rock Throw / Ult Shockwave / Collapse ---
    (HEUK_SYS + 'NS_Heukgwan_RockForm', et_signal, [
        ('CoreGlow001', 0, (0.65, 0.82, 0.92, 1.0)),
        ('CoreFlames', 1, (0.0, 0.60, 0.85, 1.0)),
        ('CoreRim', 1, (0.0, 0.60, 0.85, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockFormBurst', et_signal, [
        ('Haze', 0, (0.50, 0.72, 0.88, 1.0)),
        ('Grit', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Pebbles', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Sparks', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockLaunchBurst', et_signal, [
        ('DustRing', 0, (0.55, 0.75, 0.90, 1.0)),
        ('AirRing', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockRelease', et_signal, [
        ('Strands', 0, (0.55, 0.75, 0.90, 1.0)),
        ('RimStrands', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockDust', et_decor, [
        ('Haze', 1, (0.0, 0.55, 0.80, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Pebbles', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockShakeDebris', et_decor, [
        ('Grit', 1, (0.0, 0.55, 0.80, 1.0)),
        ('Chips', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockWallCrumble', et_decor, [
        ('Haze', 1, (0.0, 0.55, 0.80, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Chips', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RockBlast', et_signal, ROCK_BLAST),
    (HEUK_SYS + 'NS_Heukgwan_UltCharge', et_signal, [
        ('Glow', 0, (0.75, 0.88, 0.96, 1.0)),
        ('Inflow', 0, (0.50, 0.72, 0.88, 1.0)),
        ('Aura', 1, (0.0, 0.62, 0.85, 1.0)),
        ('Streaks', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_UltBlast', et_signal, SHOCK_BLAST),
    (HEUK_SYS + 'NS_Heukgwan_UltField', et_signal, [
        ('EdgeRim', 0, (0.70, 0.85, 0.95, 1.0)),
        ('EdgeBody001', 0, (0.50, 0.72, 0.88, 1.0)),
        ('Embers001', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_UltShockSector', et_signal, [
        ('DustSheet', 0, (0.70, 0.85, 0.95, 1.0)),
        ('DustWall', 0, (0.55, 0.75, 0.90, 1.0)),
        ('Grit', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Pebbles', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_UltRockBlock', et_decor, [
        ('Haze', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Grit', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Pebbles', 2, (0.0, 0.0, 0.72, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_CollapseBlast', et_signal, SHOCK_BLAST),

    # --- 4-3 Enrage / DustAura / Roar / Melee / FootDust ---
    (HEUK_SYS + 'NS_Heukgwan_DustAura', et_signal, [
        ('Settle', 0, (0.70, 0.85, 0.95, 1.0)),
        ('Grains', 0, (0.55, 0.75, 0.90, 1.0)),
        ('HazeNear', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Haze', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Shed', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_EnrageShock', et_signal, SHOCK_BLAST_NOSCORCH),
    (HEUK_SYS + 'NS_Heukgwan_EnrageErupt', et_signal, [
        ('Flame', 0, (0.45, 0.68, 0.85, 1.0)),
        ('Haze', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_EnragedBody', et_signal, [
        ('Wisps', 0, (0.45, 0.68, 0.85, 1.0)),
        ('Haze', 2, (0.0, 0.0, 0.68, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.68, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_PawSlam_Release', et_signal, [
        ('Glow', 0, (0.75, 0.88, 0.95, 1.0)),
        ('Threads', 1, (0.0, 0.65, 0.85, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_ChargeKick', et_decor, [
        ('Puff', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Clods', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Chips', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_ChargeKick_Rage', et_decor, [
        ('Puff', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Clods', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Chips', 2, (0.0, 0.0, 0.70, 1.0)),
        ('Embers', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RoarGround', et_signal, [
        ('Dust', 1, (0.0, 0.60, 0.82, 1.0)),
        ('Rings', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_RoarWave', et_decor, [
        ('Rings001', 2, (0.0, 0.0, 0.75, 1.0)),
        ('Haze', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (HEUK_ROAR + 'NS_Heukgwan_MouthPressure', et_decor, [
        ('Rings', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (HEUK_SYS + 'NS_Heukgwan_FootDust', et_decor, [
        ('Puff', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Grit', 2, (0.0, 0.0, 0.70, 1.0)),
    ]),

    # --- Shared / Minotaur / Janyeol Remaining (9) ---
    (SHARED_VFX + 'NS_Heukgwan_HitScale', et_decor, [
        ('Scales', 1, (0.0, 0.60, 0.90, 1.0)),
        ('Dust', 2, (0.0, 0.0, 0.80, 1.0)),
    ]),
    (SHARED_VFX + 'NS_Minotaur_HitDust', et_decor, [
        ('Dust', 1, (0.0, 0.60, 0.85, 1.0)),
    ]),
    (SHARED_VFX + 'NS_Monster_HitCrystal', et_signal, [
        ('Glow', 0, (0.65, 0.82, 0.92, 1.0)),
        ('Chips', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Linger', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (SHARED_VFX + 'NS_Monster_HitHard', et_signal, [
        ('Glow', 0, (0.65, 0.82, 0.92, 1.0)),
        ('Chips', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Linger', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (MINO_SYS + 'NS_Minotaur_HornBreak', et_signal, [
        ('Haze', 0, (0.55, 0.75, 0.90, 1.0)),
        ('Grit', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Pebbles', 2, (0.0, 0.0, 0.75, 1.0)),
    ]),
    (MINO_SYS + 'NS_Minotaur_SnortBreath', et_decor, [
        ('Breath', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Motes', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JAN_VFX + 'NS_Janyeol_StumpSmoke', et_decor, [
        ('Breath', 1, (0.0, 0.60, 0.85, 1.0)),
        ('Motes', 3, (0.0, 0.0, 0.0, 1.0)),
    ]),
    (JAN_SYS + 'NS_Janyeol_GroundFireBurst', et_signal, [
        ('Fountain', 0, (0.55, 0.75, 0.90, 1.0)),
    ]),
    (JAN_SYS + 'NS_Janyeol_Mouth_Trail', et_decor, [
        ('Fountain', 1, (0.0, 0.55, 0.80, 1.0)),
    ]),
]

check(len(EMITTER_SPECS) == 68, 'Expected 68 Niagara systems, got %d' % len(EMITTER_SPECS))

for sys_path, et, emitters in EMITTER_SPECS:
    ns = unreal.load_asset(sys_path)
    if check(ns is not None, 'Load ' + sys_path):
        for em_name, min_q, scales in emitters:
            check(
                FX.configure_emitter_scalability(ns, et, em_name, min_q, *scales),
                '%s.%s' % (sys_path, em_name),
            )
        save(ns)

# ---------------------------------------------------------------------------
# 3. 흑관 몽타주 13종 비파괴 스칼라빌리티 구성 (노티파이 추가/삭제 0건)
# ---------------------------------------------------------------------------
CLS_TRAIL = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_AttackTrail')
CLS_IMPACT = unreal.load_class(None, '/Script/knight.knightAnimNotify_GroundImpact')
CLS_MONSTER_NS = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MonsterNiagara')
CLS_FIRELIGHT = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_FireLight')


def configure_firelights(montage, mname):
    lights = find_notifies(montage, CLS_FIRELIGHT)
    if check(len(lights) == 1, '%s FireLight count=%d' % (mname, len(lights))):
        fl = lights[0][2]
        set_prop(fl, 'MinEffectsQuality', '1')
        set_prop(fl, 'MediumIntensityScale', '0.65')
        set_prop(fl, 'MediumRadiusScale', '0.75')
        set_prop(fl, 'HighIntensityScale', '0.85')
        set_prop(fl, 'HighRadiusScale', '0.90')

# 3-1. AM_Heukgwan_Bite
am_bite = unreal.load_asset(HEUK_MONT + 'Bite')
if check(am_bite is not None, 'Load AM_Heukgwan_Bite'):
    trails = find_notifies(am_bite, CLS_TRAIL, near=0.550, tol=0.03)
    if check(len(trails) == 2, 'Bite AttackTrail count=%d' % len(trails)):
        for _, _, obj in trails:
            set_prop(obj, 'MinEffectsQuality', '0')
            set_prop(obj, 'LowLifetimeScale', '0.65')
            set_prop(obj, 'MediumLifetimeScale', '0.80')
            set_prop(obj, 'HighLifetimeScale', '0.92')
    imps = find_notifies(am_bite, CLS_IMPACT, near=0.900, tol=0.03)
    if check(len(imps) == 1, 'Bite GroundImpact count=%d' % len(imps)):
        imp = imps[0][2]
        set_prop(imp, 'DustMinQuality', '1')
        set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
        set_prop(imp, 'DebrisMinQuality', '2')
    save(am_bite)

# 3-2. AM_Heukgwan_ClawCombo
am_combo = unreal.load_asset(HEUK_MONT + 'ClawCombo')
if check(am_combo is not None, 'Load AM_Heukgwan_ClawCombo'):
    trails = find_notifies(am_combo, CLS_TRAIL, near=1.050, tol=0.03)
    if check(len(trails) == 3, 'ClawCombo AttackTrail count=%d' % len(trails)):
        for _, _, obj in trails:
            base_sock = get_prop_val(obj, 'BaseSocket')
            if 'front_paw_R' in base_sock:
                set_prop(obj, 'MinEffectsQuality', '0')
                set_prop(obj, 'LowLifetimeScale', '0.60')
                set_prop(obj, 'MediumLifetimeScale', '0.78')
                set_prop(obj, 'HighLifetimeScale', '0.90')
                set_prop(obj, 'GougeMinQuality', '2')
                set_prop(obj, 'SparkMinQuality', '2')
                set_prop(obj, 'PebbleMinQuality', '3')
            else:
                set_prop(obj, 'MinEffectsQuality', '1')
                set_prop(obj, 'MediumLifetimeScale', '0.70')
                set_prop(obj, 'HighLifetimeScale', '0.88')
                set_prop(obj, 'GougeMinQuality', '2')
                set_prop(obj, 'SparkMinQuality', '2')
                set_prop(obj, 'PebbleMinQuality', '3')
    imps = find_notifies(am_combo, CLS_IMPACT)
    if check(len(imps) == 3, 'ClawCombo GroundImpact count=%d' % len(imps)):
        for t, _, imp in imps:
            if abs(t - 1.250) < 0.02:
                set_prop(imp, 'DustMinQuality', '1')
                set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
                set_prop(imp, 'DebrisMinQuality', '2')
            elif abs(t - 1.350) < 0.02:
                set_prop(imp, 'DustMinQuality', '2')
                set_prop(imp, 'DebrisMinQuality', '3')
            elif abs(t - 1.450) < 0.02:
                set_prop(imp, 'DustMinQuality', '3')
                set_prop(imp, 'DebrisMinQuality', '3')
            else:
                check(False, 'Unexpected ClawCombo GroundImpact @%.3f' % t)
    save(am_combo)

# 3-3. AM_Heukgwan_ClawSwipe (only Material != None trails)
am_swipe = unreal.load_asset(HEUK_MONT + 'ClawSwipe')
if check(am_swipe is not None, 'Load AM_Heukgwan_ClawSwipe'):
    active_trails = [
        (t, d, o) for t, d, o in find_notifies(am_swipe, CLS_TRAIL)
        if get_prop_val(o, 'Material').strip()
    ]
    if check(len(active_trails) == 2, 'ClawSwipe active AttackTrail count=%d' % len(active_trails)):
        for t, _, obj in active_trails:
            if abs(t - 1.200) < 0.03:
                set_prop(obj, 'MinEffectsQuality', '0')
                set_prop(obj, 'LowLifetimeScale', '0.60')
                set_prop(obj, 'MediumLifetimeScale', '0.78')
                set_prop(obj, 'HighLifetimeScale', '0.90')
                set_prop(obj, 'GougeMinQuality', '2')
                set_prop(obj, 'SparkMinQuality', '2')
                set_prop(obj, 'PebbleMinQuality', '3')
            elif abs(t - 2.620) < 0.03:
                set_prop(obj, 'MinEffectsQuality', '0')
                set_prop(obj, 'LowLifetimeScale', '0.60')
                set_prop(obj, 'MediumLifetimeScale', '0.80')
                set_prop(obj, 'HighLifetimeScale', '0.90')
            else:
                check(False, 'Unexpected ClawSwipe trail @%.3f' % t)
    save(am_swipe)

# 3-4 & 3-5. AM_Heukgwan_PawSlam & AM_Heukgwan_PawSlam_Raised
for mname in ('PawSlam', 'PawSlam_Raised'):
    am_slam = unreal.load_asset(HEUK_MONT + mname)
    if not check(am_slam is not None, 'Load AM_Heukgwan_' + mname):
        continue
    imps = find_notifies(am_slam, CLS_IMPACT)
    if check(len(imps) == 2, '%s GroundImpact count=%d' % (mname, len(imps))):
        for _, _, imp in imps:
            bone = get_prop_val(imp, 'Bone')
            if 'front_paw_L' in bone:
                set_prop(imp, 'DustMinQuality', '0')
                set_prop(imp, 'DecalMinQuality', '1')
                set_prop(imp, 'MediumDecalLifeMultiplier', '0.65')
                set_prop(imp, 'DebrisMinQuality', '2')
            elif 'front_paw_R' in bone:
                set_prop(imp, 'DustMinQuality', '1')
                set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
                set_prop(imp, 'DecalMinQuality', '2')
                set_prop(imp, 'DebrisMinQuality', '3')
            else:
                check(False, '%s unexpected Bone=%s' % (mname, bone))
    save(am_slam)

# 3-6 & 3-7. AM_Heukgwan_GrabPin & AM_Heukgwan_GrabPin_Clasp
for mname in ('GrabPin', 'GrabPin_Clasp'):
    am_grab = unreal.load_asset(HEUK_MONT + mname)
    if not check(am_grab is not None, 'Load AM_Heukgwan_' + mname):
        continue
    imps = find_notifies(am_grab, CLS_IMPACT)
    if check(len(imps) == 3, '%s GroundImpact count=%d' % (mname, len(imps))):
        for t, _, imp in imps:
            dust = get_prop_val(imp, 'Dust')
            if abs(t - 1.750) < 0.02:
                set_prop(imp, 'DustMinQuality', '1')
                set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
                set_prop(imp, 'DebrisMinQuality', '2')
            elif abs(t - 1.880) < 0.02 and 'PounceGust' in dust:
                set_prop(imp, 'DustMinQuality', '0')
                set_prop(imp, 'DebrisMinQuality', '2')
            elif abs(t - 1.880) < 0.02:
                set_prop(imp, 'DustMinQuality', '1')
                set_prop(imp, 'MediumDustScaleMultiplier', '0.70')
                set_prop(imp, 'DecalMinQuality', '1')
                set_prop(imp, 'MediumDecalLifeMultiplier', '0.65')
                set_prop(imp, 'DebrisMinQuality', '2')
            else:
                check(False, '%s unexpected GroundImpact @%.3f' % (mname, t))
    save(am_grab)

# 3-8. AM_Heukgwan_BreathSweep
am_sweep = unreal.load_asset(HEUK_MONT + 'BreathSweep')
if check(am_sweep is not None, 'Load AM_Heukgwan_BreathSweep'):
    imps = find_notifies(am_sweep, CLS_IMPACT, near=2.420, tol=0.03)
    if check(len(imps) == 1, 'BreathSweep GroundImpact count=%d' % len(imps)):
        imp = imps[0][2]
        set_prop(imp, 'DustMinQuality', '1')
        set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
        set_prop(imp, 'DecalMinQuality', '1')
        set_prop(imp, 'MediumDecalLifeMultiplier', '0.65')
        set_prop(imp, 'DebrisMinQuality', '2')
    mns = [
        (t, d, o) for t, d, o in find_notifies(am_sweep, CLS_MONSTER_NS, near=7.600, tol=0.03)
        if 'BreathHeat' in get_prop_val(o, 'Template')
    ]
    if check(len(mns) == 1, 'BreathSweep BreathHeat notify count=%d' % len(mns)):
        set_prop(mns[0][2], 'MinEffectsQuality', '2')
    configure_firelights(am_sweep, 'BreathSweep')
    save(am_sweep)

# 3-9. AM_Heukgwan_Ult
am_ult = unreal.load_asset(HEUK_MONT + 'Ult')
if check(am_ult is not None, 'Load AM_Heukgwan_Ult'):
    imps = find_notifies(am_ult, CLS_IMPACT)
    if check(len(imps) == 4, 'Ult GroundImpact count=%d' % len(imps)):
        for t, _, imp in imps:
            if abs(t - 2.000) < 0.02:
                set_prop(imp, 'DustMinQuality', '1')
                set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
                set_prop(imp, 'DebrisMinQuality', '2')
            elif abs(t - 4.300) < 0.02 or abs(t - 5.700) < 0.02:
                set_prop(imp, 'DustMinQuality', '2')
                set_prop(imp, 'DebrisMinQuality', '3')
            elif abs(t - 12.950) < 0.02:
                set_prop(imp, 'DustMinQuality', '1')
                set_prop(imp, 'MediumDustScaleMultiplier', '0.65')
                set_prop(imp, 'DecalMinQuality', '1')
                set_prop(imp, 'MediumDecalLifeMultiplier', '0.65')
                set_prop(imp, 'DebrisMinQuality', '2')
            else:
                check(False, 'Ult unexpected GroundImpact @%.3f' % t)
    configure_firelights(am_ult, 'Ult')
    save(am_ult)

# 3-10~3-13. Breath FireLight Montages (AirBreath, BlinkBack, BreathShot, WindLeap)
for mname in ('AirBreath', 'BlinkBack', 'BreathShot', 'WindLeap'):
    am_fl = unreal.load_asset(HEUK_MONT + mname)
    if check(am_fl is not None, 'Load AM_Heukgwan_' + mname):
        configure_firelights(am_fl, mname)
        save(am_fl)

log('END ok=%s' % ok_all)
if not ok_all:
    raise RuntimeError('setup_heukgwan_vfx_scalability failed!')
