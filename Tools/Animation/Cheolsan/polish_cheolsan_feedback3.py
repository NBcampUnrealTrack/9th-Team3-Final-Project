"""철산 피드백 3차(12/04): 조우 포효 원속도 + 포효 반복, Attack3 내려찍기 흙먼지·흔들림, 공격 흔들림 2배.

1. 조우 포효(AM_Minotaur_Roar): 043_Spawn_Roar(2.083초)를 0.3배속으로 늘려 7초를 채우던 것을 원속도로 돌린다.
   길이는 0.8배(7.0 → 5.6초). 남는 시간은 울부짖는 구간(0.95~1.90초)을 겹쳐 섞으며 되풀이한
   AN_Cheolsan_043_Spawn_Roar_Long으로 채운다. 마지막 반복은 원본 끝(2.083초)까지 이어 원래대로 마무리한다.
2. Attack3: 두 손이 땅에 닿는 1.26초(손 높이 168 → 36)에 Attack1과 같은 지면 충격(흙먼지·파편·균열·흔들림)과
   오른손 흙먼지.
3. 공격 흔들림 2배(GroundImpact ShakeScale): Attack1 1.6 → 3.2, Attack4 0.6 → 1.2, LeapSlam 착지 1.6 → 3.2.
   Attack3도 3.2. 쓰러짐·사망·분노 포효처럼 공격이 아닌 흔들림은 그대로 둔다.

1번 포효는 polish_cheolsan_feedback4.py가 "버티는 포효"(AN_Cheolsan_043_Spawn_Roar_Hold)로 다시 바꾼다.
이 파일을 다시 돌리면 4차 스크립트도 이어서 돌린다.
다시 실행해도 같은 결과다(포효 애니는 다시 만들고, 값은 정해진 값으로 넣는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
A = '/Game/Knight/Creatures/Cheolsan/Animations/'
AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanPolish3| ' + str(s))
IMPACT = 'knightAnimNotify_GroundImpact'

ROAR_TIME = 5.6          # 조우 포효 길이(이전 7.0초의 0.8배)
LOOP_FROM = 0.95         # 울부짖는 구간 시작(머리 높이가 116~124로 머무는 구간)
FIRST_END = 1.90         # 첫 재생은 여기까지
LOOPS = 4                # 가운데 반복 횟수
MIX = 0.25               # 이어지는 두 구간을 겹쳐 섞는 시간


def bones_of(anim):
    return [str(b) for b in APE.get_bone_names(APE.get_reference_pose(anim.get_editor_property('skeleton')))]


def pose(anim, bone, t):
    return AL.get_bone_pose_for_time(anim, bone, min(max(t, 0.0), anim.get_play_length()), False)


def blend(a, b, alpha):
    return unreal.MathLibrary.t_lerp(a, b, alpha, unreal.LerpInterpolationMode.QUAT_INTERP)


def write_anim(target, source, length, sample):
    """source를 복제해 length초로 만들고, 매 프레임 sample(bone, t)이 돌려준 로컬 트랜스폼으로 채운다."""
    if EAL.does_asset_exist(target):
        EAL.delete_asset(target)
    anim = EAL.duplicate_asset(source.get_path_name().split('.')[0], target)
    fps = AL.get_num_frames(source) / source.get_play_length()
    count = int(round(length * fps))
    ctrl = anim.get_editor_property('controller')
    ctrl.open_bracket(unreal.Text('Cheolsan polish 3'), False)
    ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
    for bone in bones_of(source):
        keys = [sample(bone, i / fps) for i in range(count + 1)]
        ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
    ctrl.close_bracket(False)
    AL.remove_all_animation_notify_tracks(anim)
    EAL.save_loaded_asset(anim, only_if_is_dirty=False)
    log('%s frames=%d length=%.3f' % (anim.get_name(), AL.get_num_frames(anim), anim.get_play_length()))
    return anim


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


def set_shake(montage_name, scales):
    """몽타주의 흔들림 있는 지면 충격 노티파이에 차례대로 ShakeScale을 넣는다."""
    m = unreal.load_asset(R + 'Montages/' + montage_name)
    shaking = [n for n in find_notifies(m, IMPACT) if n.get_editor_property('shake')]
    if len(shaking) != len(scales):
        log('ERR %s shaking impacts %d != %d' % (montage_name, len(shaking), len(scales)))
        return False
    for n, s in zip(shaking, scales):
        n.set_editor_property('shake_scale', s)
    EAL.save_loaded_asset(m, only_if_is_dirty=False)
    log('%s ShakeScale %s' % (montage_name, scales))
    return True


ok_all = True

# --- 1. 조우 포효 ---
roar_src = unreal.load_asset(A + 'AN_Cheolsan_043_Spawn_Roar')
src_len = roar_src.get_play_length()
# 구간: (원본 시작, 길이). 앞 구간 끝 MIX초와 다음 구간 처음 MIX초가 겹친다.
last = src_len - LOOP_FROM
loop_len = (ROAR_TIME - FIRST_END - last + MIX * (LOOPS + 1)) / LOOPS
segments = [(0.0, FIRST_END)] + [(LOOP_FROM, loop_len)] * LOOPS + [(LOOP_FROM, last)]
starts, t = [], 0.0
for _, d in segments:
    starts.append(t)
    t += d - MIX
log('Roar segments loop_len=%.3f starts=%s' % (loop_len, ['%.2f' % s for s in starts]))


def roar_sample(bone, t):
    i = max(k for k in range(len(segments)) if starts[k] <= t + 1e-6)
    src0, _ = segments[i]
    cur = pose(roar_src, bone, src0 + (t - starts[i]))
    if i > 0 and t - starts[i] < MIX:
        prev_src, _ = segments[i - 1]
        x = (t - starts[i]) / MIX
        return blend(pose(roar_src, bone, prev_src + (t - starts[i - 1])), cur, x * x * (3 - 2 * x))
    return cur


roar_long = write_anim(A + 'AN_Cheolsan_043_Spawn_Roar_Long', roar_src, ROAR_TIME, roar_sample)
roar = unreal.load_asset(R + 'Montages/AM_Minotaur_Roar')
old_len = roar.get_play_length()
ok = ML.rebuild_montage_clips(roar, [roar_long], [0.0], [roar_long.get_play_length()], ['Default'], 'None')
if ok and abs(old_len - roar_long.get_play_length()) > 0.01:
    # 충격파는 팔을 벌리며 울부짖는 0.75초에 그대로 두고, 뒤쪽은 늘어난 길이에 맞춰 편다.
    ML.retime_montage_notifies(roar, [0.0, 0.75, old_len], [0.0, 0.75, roar_long.get_play_length()])
roar.set_editor_property('rate_scale', 1.0)
EAL.save_loaded_asset(roar, only_if_is_dirty=False)
ok_all = ok_all and ok
log('Roar len=%.3f rate=%.2f %s' % (roar.get_play_length(), roar.get_editor_property('rate_scale'), ML.describe_notifies(roar)))
ga_roar = unreal.load_asset(R + 'Abilities/GA_Minotaur_EngageRoar')
ok_all = ML.import_object_property(unreal.get_default_object(ga_roar.generated_class()), 'HoldTime', '%.3f' % ROAR_TIME) and ok_all
EAL.save_loaded_asset(ga_roar, only_if_is_dirty=False)

# --- 2. Attack3 내려찍기 ---
attack1 = unreal.load_asset(R + 'Montages/AM_Minotaur_Attack1')
attack3 = unreal.load_asset(R + 'Montages/AM_Minotaur_Attack3')
template = find_notifies(attack1, IMPACT)[0]
impact_cls = unreal.load_class(None, '/Script/knight.knightAnimNotify_GroundImpact')
if not find_notifies(attack3, IMPACT):
    track = str(AL.get_animation_notify_track_names(attack3)[0])
    main = AL.add_animation_notify_event(attack3, track, 1.26, impact_cls)
    for line in ML.dump_object_properties(template).splitlines():
        name, _, value = line.partition('=')
        if name not in ('Bone', 'NotifyColor') and value:
            ML.import_object_property(main, name, value)
    ML.import_object_property(main, 'Bone', 'Bip001-L-Hand')
    # 오른손 자리에는 흙먼지만(흔들림·균열은 한 번).
    side = AL.add_animation_notify_event(attack3, track, 1.27, impact_cls)
    ML.import_object_property(side, 'Bone', 'Bip001-R-Hand')
    side.set_editor_property('dust', template.get_editor_property('dust'))
    side.set_editor_property('dust_scale', 0.9)
    EAL.save_loaded_asset(attack3, only_if_is_dirty=False)
log('Attack3 %s' % ML.describe_notifies(attack3))

# --- 3. 공격 흔들림 2배 ---
ok_all = set_shake('AM_Minotaur_Attack1', [3.2]) and ok_all
ok_all = set_shake('AM_Minotaur_Attack3', [3.2]) and ok_all
ok_all = set_shake('AM_Minotaur_Attack4', [1.2]) and ok_all
ok_all = set_shake('AM_Minotaur_LeapSlam', [3.2]) and ok_all

log('END ok=%s' % ok_all)

# 뒤 차수가 이 파일의 일부를 다시 바꾸므로 이어서 돌린다.
import os
import runpy
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'polish_cheolsan_feedback4.py'), run_name='__main__')
