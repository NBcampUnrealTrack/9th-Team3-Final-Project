"""철산 뒤로 뛰기(GA_Minotaur_BackHop) 에셋을 만든다(12/04 튜토리얼 분노 첫 돌진).

튜토리얼에서 분노 첫 돌진(Ram)으로 구르기를 가르치는데, 플레이어가 붙어 있으면 달리는 시간이 없어 안내 중에 부딪힌다.
그때 철산이 플레이어를 바라본 채 뒤로 가볍게 한 번 뛰어 거리를 벌린다(KnightTutorialGameMode, 최대 두 번).

1. AN_Cheolsan_BackHop: 004(도약 내려찍기)에서 웅크림 끝(2.60~3.00) → 박차기·체공(4.10~4.75) → 착지(4.90~5.40)를
   0.1초씩 섞어 이은 약 1.1초(꼭대기에서 떠 있는 구간은 건너뜀). 루트(Bip001)는 첫 자세에 고정해 제자리 점프로 만들고(이동은 어빌리티의 힘),
   골반이 솟는 높이는 LIFT 비율로 눌러 낮게 뛴다(원본 체공은 골반이 약 3.3m 솟는다).
2. AM_Minotaur_BackHop: 위 애니 한 클립 + 착지 순간 지면 충격(흙먼지·약한 흔들림, LeapSlam 착지 복사).
3. GA_Minotaur_BackHop(knightGameplayAbility_MonsterBackHop) + AS_Minotaur·레시피 부여.

다시 실행해도 같은 결과다(애니·몽타주는 다시 만들고, 값은 정해진 값으로 넣는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
A = '/Game/Knight/Creatures/Cheolsan/Animations/'
AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanBackHop| ' + str(s))
ROOT, PELVIS = 'Bip001', 'Bip001-Pelvis'
IMPACT = 'knightAnimNotify_GroundImpact'

# 원본 004 시간. 꼭대기(4.45~4.62)에서 떠 있는 구간은 건너뛰어 둥실 뜨지 않게 한다.
SEGMENTS = [(2.60, 3.00), (4.10, 4.45), (4.62, 4.80), (4.92, 5.40)]
MIX = 0.10
LIFT = 0.15            # 골반이 솟는 높이 비율(배율 2.2에서 약 0.8m)
LIFT_FROM = 4.10       # 이 순간 골반 위치를 기준으로 눌러 준다
HOP_DISTANCE = 400.0
ok_all = True


def bones_of(anim):
    return [str(b) for b in APE.get_bone_names(APE.get_reference_pose(anim.get_editor_property('skeleton')))]


def pose(anim, bone, t):
    return AL.get_bone_pose_for_time(anim, bone, max(0.0, min(t, anim.get_play_length())), False)


def blend(a, b, alpha):
    return unreal.MathLibrary.t_lerp(a, b, alpha, unreal.LerpInterpolationMode.QUAT_INTERP)


def smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return None


def find_notifies(montage, cls):
    out, misses, i = [], 0, 0
    while misses < 4:
        o = unreal.find_object(None, '%s:%s_%d' % (montage.get_path_name(), cls, i))
        if o:
            out.append(o)
        else:
            misses += 1
        i += 1
    return out


# --- 1. 애니 ---
src = unreal.load_asset(A + 'AN_Cheolsan_004_Attack04')
starts, t = [], 0.0
for a, b in SEGMENTS:
    starts.append(t)
    t += (b - a) - MIX
total = t + MIX
root0 = pose(src, ROOT, SEGMENTS[0][0])
lift_base = pose(src, PELVIS, LIFT_FROM).translation


def seg_pose(i, bone, t):
    a, b = SEGMENTS[i]
    p = pose(src, bone, a + (t - starts[i]))
    if bone == ROOT:
        p.translation = root0.translation          # 제자리: 이동은 어빌리티의 힘으로
    elif bone == PELVIS and i in (1, 2):
        d = p.translation - lift_base
        p.translation = lift_base + d * LIFT       # 낮게 뛴다
    return p


def sample(bone, t):
    i = max(k for k in range(len(SEGMENTS)) if starts[k] <= t + 1e-6)
    cur = seg_pose(i, bone, t)
    if i > 0 and t - starts[i] < MIX:
        return blend(seg_pose(i - 1, bone, t), cur, smooth((t - starts[i]) / MIX))
    return cur


target = A + 'AN_Cheolsan_BackHop'
if EAL.does_asset_exist(target):
    EAL.delete_asset(target)
anim = EAL.duplicate_asset(src.get_path_name().split('.')[0], target)
fps = AL.get_num_frames(src) / src.get_play_length()
count = int(round(total * fps))
ctrl = anim.get_editor_property('controller')
ctrl.open_bracket(unreal.Text('Cheolsan back hop'), False)
ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
for bone in bones_of(src):
    keys = [sample(bone, i / fps) for i in range(count + 1)]
    ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
ctrl.close_bracket(False)
AL.remove_all_animation_notify_tracks(anim)
EAL.save_loaded_asset(anim, only_if_is_dirty=False)
# 발이 떠나고 닿는 시각: 골반이 서 있을 때보다 솟은 높이의 25%를 넘는 구간.
times = [x / 60.0 for x in range(0, int(anim.get_play_length() * 60) + 1)]
zs = [pose(anim, PELVIS, x).translation.z for x in times]
ground = zs[0]
peak = max(zs)
mark = ground + (peak - ground) * 0.25
TAKEOFF = next(x for x, z in zip(times, zs) if z > mark)
LAND = next(x for x, z in zip(times, zs) if x > TAKEOFF and z < mark)
log('anim len=%.3f pelvis lift %.0f cm (x2.2), takeoff %.3f land %.3f' % (anim.get_play_length(), (peak - ground) * 2.2, TAKEOFF, LAND))

# --- 2. 몽타주 ---
mpath = R + 'Montages/AM_Minotaur_BackHop'
if not EAL.does_asset_exist(mpath):
    EAL.duplicate_asset(R + 'Montages/AM_Minotaur_Hit', mpath)
montage = unreal.load_asset(mpath)
ok_all = ML.rebuild_montage_clips(montage, [anim], [0.0], [anim.get_play_length()], ['Default'], 'None') and ok_all
AL.remove_all_animation_notify_tracks(montage)
AL.add_animation_notify_track(montage, 'Impact', unreal.LinearColor(1, .6, .2, 1))
template = find_notifies(unreal.load_asset(R + 'Montages/AM_Minotaur_LeapSlam'), IMPACT)
if template:
    impact = AL.add_animation_notify_event(montage, 'Impact', LAND, unreal.load_class(None, '/Script/knight.' + IMPACT))
    for line in ML.dump_object_properties(template[0]).splitlines():
        name, _, value = line.partition('=')
        if name not in ('NotifyColor',) and value:
            ML.import_object_property(impact, name, value)
    ML.import_object_property(impact, 'Bone', 'Bip001-Pelvis')
    impact.set_editor_property('shake_scale', 0.8)
    ML.import_object_property(impact, 'Debris', 'None')   # 바위 파편은 내려찍기용. 뛰기 착지는 흙먼지만.
    try:
        impact.set_editor_property('dust_scale', 0.7)
    except Exception as e:
        log('dust_scale %s' % e)
    log('impact %s' % ' '.join(l for l in ML.dump_object_properties(impact).splitlines() if l.split('=')[0] in ('Bone', 'ShakeScale', 'DustScale', 'Shake', 'Dust', 'Crack', 'CrackDecal', 'Debris')))
else:
    log('ERR LeapSlam has no ground impact to copy')
    ok_all = False
EAL.save_loaded_asset(montage, only_if_is_dirty=False)
log('montage len=%.3f %s' % (montage.get_play_length(), ML.describe_notifies(montage)))

# --- 3. GA ---
gpath = R + 'Abilities/GA_Minotaur_BackHop'
if not EAL.does_asset_exist(gpath):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property('parent_class', unreal.load_class(None, '/Script/knight.knightGameplayAbility_MonsterBackHop'))
    unreal.AssetToolsHelpers.get_asset_tools().create_asset('GA_Minotaur_BackHop', R + 'Abilities', unreal.Blueprint, factory)
ga = unreal.load_asset(gpath)
unreal.BlueprintEditorLibrary.compile_blueprint(ga)
cdo = unreal.get_default_object(ga.generated_class())
for name, value in (('Montage', montage.get_path_name()), ('HopDistance', '%.1f' % HOP_DISTANCE),
                    ('TakeoffTime', '%.3f' % TAKEOFF), ('AirTime', '%.3f' % (LAND - TAKEOFF))):
    ok_all = ML.import_object_property(cdo, name, value) and ok_all
EAL.save_loaded_asset(ga, only_if_is_dirty=False)
ga_path = "/Script/Engine.BlueprintGeneratedClass'%s'" % ga.generated_class().get_path_name()

ability_set = unreal.load_asset(R + 'Data/AS_Minotaur')
granted = prop_text(ability_set, 'GrantedGameplayAbilities')
if 'GA_Minotaur_BackHop' not in granted:
    ok_all = ML.import_object_property(ability_set, 'GrantedGameplayAbilities', granted[:-1] + ',(Ability="%s"))' % ga_path) and ok_all
    EAL.save_loaded_asset(ability_set, only_if_is_dirty=False)
recipe = unreal.load_asset(R + 'DA_Recipe_Minotaur')
extra = prop_text(recipe, 'ExtraAbilities')
if 'GA_Minotaur_BackHop' not in extra:
    ok_all = ML.import_object_property(recipe, 'ExtraAbilities', extra[:-1] + ',"%s")' % ga_path) and ok_all
    EAL.save_loaded_asset(recipe, only_if_is_dirty=False)
log('GA %s' % ' '.join(l for l in ML.dump_object_properties(cdo).splitlines() if l.split('=')[0] in ('Montage', 'HopDistance', 'TakeoffTime', 'AirTime')))
log('granted=%s recipe=%s' % ('GA_Minotaur_BackHop' in prop_text(ability_set, 'GrantedGameplayAbilities'),
                              'GA_Minotaur_BackHop' in prop_text(recipe, 'ExtraAbilities')))
log('END ok=%s' % ok_all)
