"""철산 피드백 4차(12/04): 조우 포효를 "버티는 포효"로, Ram 돌진을 빠르게 하고 지나쳐 멈추게.

1. 조우 포효(AM_Minotaur_Roar): 3차에서 울부짖는 구간을 여러 번 되풀이했더니 춤추는 것처럼 보였다.
   AN_Cheolsan_043_Spawn_Roar_Hold를 새로 만든다.
   - 일어서며 팔을 벌리는 앞부분(0~1.0초)과 끝(1.95초~)은 원래 속도.
   - 울부짖는 자세 구간(1.0~1.95초, 뼈 속도 30~100cm/s로 거의 멈춘 구간)만 HOLD_TIME초로 늘린다.
     속도가 바뀌는 앞뒤 0.12초는 부드럽게 섞는다.
   - 버티는 동안 목·머리·가슴·어깨에 잘게 떨리는 진동을 얹어 힘을 쥐어짜는 느낌을 낸다.
   포효 소리(S_Minotaur_Roar_Enrage, 1.5초)는 하나뿐이라 버티는 동안 낮은 음높이로 두 번 더 겹쳐 길게 이어 간다.
2. Ram: 달리는 속도 1.2배(DashSpeed 1000 → 1200, DashPlayRate 1.2 → 1.44).
   피하면 타깃을 지나 3~4걸음(한 걸음 약 3.3m) 더 달린 뒤 멈춘다(OvershootDistance 400 → 1100,
   MaxDashDistance 1500 → 2800: 타깃 거리 + 지나치는 거리가 잘리지 않게).

3차 스크립트(polish_cheolsan_feedback3.py)의 포효 부분과 AN_Cheolsan_043_Spawn_Roar_Long은 이 파일로 바뀐다.
다시 실행해도 같은 결과다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import math
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
A = '/Game/Knight/Creatures/Cheolsan/Animations/'
AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
MATH = unreal.MathLibrary
log = lambda s: unreal.log_warning('CheolsanPolish4| ' + str(s))

HOLD_FROM, HOLD_TO = 1.0, 1.95   # 원본에서 울부짖는 자세 구간
HOLD_TIME = 3.3                  # 그 구간을 이만큼 늘린다
EASE = 0.12                      # 속도가 바뀌는 앞뒤 섞기(원본 시간)
# 떨림: 뼈별 세기(도). 11Hz·17Hz를 섞어 일정하지 않게.
TREMOR = {'Bip001-Head': 1.6, 'Bip001-Neck': 1.0, 'Bip001-Spine1': 0.5, 'Bip001-L-Clavicle': 0.8, 'Bip001-R-Clavicle': 0.8}
TREMOR_FADE = 0.35               # 떨림이 켜지고 꺼지는 시간(결과 시간)


def bones_of(anim):
    return [str(b) for b in APE.get_bone_names(APE.get_reference_pose(anim.get_editor_property('skeleton')))]


def pose(anim, bone, t):
    return AL.get_bone_pose_for_time(anim, bone, min(max(t, 0.0), anim.get_play_length()), False)


def write_anim(target, source, length, sample):
    """source를 복제해 length초로 만들고, 매 프레임 sample(bone, t)이 돌려준 로컬 트랜스폼으로 채운다."""
    if EAL.does_asset_exist(target):
        EAL.delete_asset(target)
    anim = EAL.duplicate_asset(source.get_path_name().split('.')[0], target)
    fps = AL.get_num_frames(source) / source.get_play_length()
    count = int(round(length * fps))
    ctrl = anim.get_editor_property('controller')
    ctrl.open_bracket(unreal.Text('Cheolsan polish 4'), False)
    ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
    for bone in bones_of(source):
        keys = [sample(bone, i / fps) for i in range(count + 1)]
        ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
    ctrl.close_bracket(False)
    AL.remove_all_animation_notify_tracks(anim)
    EAL.save_loaded_asset(anim, only_if_is_dirty=False)
    log('%s frames=%d length=%.3f' % (anim.get_name(), AL.get_num_frames(anim), anim.get_play_length()))
    return anim


def smoothstep(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


ok_all = True

# --- 1. 조우 포효: 버티는 포효 ---
src = unreal.load_asset(A + 'AN_Cheolsan_043_Spawn_Roar')
src_len = src.get_play_length()
rate = (HOLD_TO - HOLD_FROM) / HOLD_TIME


def speed(ts):
    """원본 시간 ts에서의 재생 속도. 구간 밖 1, 안 rate, 경계 EASE초는 부드럽게."""
    w = smoothstep((ts - HOLD_FROM + EASE) / EASE) * smoothstep((HOLD_TO + EASE - ts) / EASE)
    return 1.0 + (rate - 1.0) * w


# 원본 시간 → 결과 시간 표(적분)를 만들고, 거꾸로 찾아 쓴다.
STEP = 1.0 / 480
src_t, out_t = [0.0], [0.0]
while src_t[-1] < src_len:
    ts = min(src_len, src_t[-1] + STEP)
    out_t.append(out_t[-1] + (ts - src_t[-1]) / speed((ts + src_t[-1]) * 0.5))
    src_t.append(ts)
total = out_t[-1]
hold_start_out = next(o for s, o in zip(src_t, out_t) if s >= HOLD_FROM)
hold_end_out = next(o for s, o in zip(src_t, out_t) if s >= HOLD_TO)
log('Roar hold rate=%.3f total=%.3f hold %.2f~%.2f' % (rate, total, hold_start_out, hold_end_out))


def to_src(to):
    lo, hi = 0, len(out_t) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if out_t[mid] <= to:
            lo = mid
        else:
            hi = mid
    span = out_t[hi] - out_t[lo]
    x = 0.0 if span <= 0 else (to - out_t[lo]) / span
    return src_t[lo] + (src_t[hi] - src_t[lo]) * x


def tremor_weight(to):
    return smoothstep((to - hold_start_out) / TREMOR_FADE) * smoothstep((hold_end_out - to) / TREMOR_FADE)


def roar_sample(bone, to):
    p = pose(src, bone, to_src(to))
    amp = TREMOR.get(bone, 0.0) * tremor_weight(to)
    if amp <= 0.0:
        return p
    seed = (sum(map(ord, bone)) % 97) * 0.37
    wobble = lambda f1, f2, k: amp * (0.65 * math.sin(2 * math.pi * f1 * to + seed + k) + 0.35 * math.sin(2 * math.pi * f2 * to + seed * 1.7 + k))
    off = unreal.Transform(unreal.Vector(0, 0, 0), unreal.Rotator(roll=wobble(11.0, 17.0, 0.0), pitch=wobble(12.5, 19.0, 1.3), yaw=wobble(10.0, 15.5, 2.1) * 0.5), unreal.Vector(1, 1, 1))
    return MATH.compose_transforms(off, p)


hold_anim = write_anim(A + 'AN_Cheolsan_043_Spawn_Roar_Hold', src, total, roar_sample)
roar = unreal.load_asset(R + 'Montages/AM_Minotaur_Roar')
old_len = roar.get_play_length()
ok = ML.rebuild_montage_clips(roar, [hold_anim], [0.0], [hold_anim.get_play_length()], ['Default'], 'None')
new_len = hold_anim.get_play_length()
if ok and abs(old_len - new_len) > 0.01:
    # 충격파는 0.75초 시작 그대로, 끝은 버티는 구간 끝 무렵으로.
    ML.retime_montage_notifies(roar, [0.0, 0.75, old_len], [0.0, 0.75, new_len])
roar.set_editor_property('rate_scale', 1.0)
ok_all = ok_all and ok

# 포효 소리를 버티는 동안 낮은 음높이로 두 번 더 겹친다(이미 세 개면 건너뛴다).
sound_cls = unreal.load_class(None, '/Script/Engine.AnimNotify_PlaySound')
roar_sound = unreal.load_asset(R + 'Sounds/S_Minotaur_Roar_Enrage')
sounds = [d for d in ML.describe_notifies(roar) if d.startswith('AnimNotify_PlaySound')]
if len(sounds) < 3:
    track = str(AL.get_animation_notify_track_names(roar)[0])
    for t, pitch, vol in ((1.40, 0.92, 0.9), (2.75, 0.85, 0.7)):
        n = AL.add_animation_notify_event(roar, track, t, sound_cls)
        n.set_editor_property('sound', roar_sound)
        n.set_editor_property('pitch_multiplier', pitch)
        n.set_editor_property('volume_multiplier', vol)
EAL.save_loaded_asset(roar, only_if_is_dirty=False)
log('Roar len=%.3f %s' % (roar.get_play_length(), ML.describe_notifies(roar)))
ga_roar = unreal.load_asset(R + 'Abilities/GA_Minotaur_EngageRoar')
ok_all = ML.import_object_property(unreal.get_default_object(ga_roar.generated_class()), 'HoldTime', '%.3f' % new_len) and ok_all
EAL.save_loaded_asset(ga_roar, only_if_is_dirty=False)
old_long = A + 'AN_Cheolsan_043_Spawn_Roar_Long'
if EAL.does_asset_exist(old_long):
    log('delete %s %s' % (old_long, EAL.delete_asset(old_long)))

# --- 2. Ram ---
ram = unreal.load_asset(R + 'Abilities/GA_Minotaur_Ram')
cdo = unreal.get_default_object(ram.generated_class())
for name, value in (('DashSpeed', '1200'), ('DashPlayRate', '1.44'), ('OvershootDistance', '1100'), ('MaxDashDistance', '2800')):
    ok_all = ML.import_object_property(cdo, name, value) and ok_all
EAL.save_loaded_asset(ram, only_if_is_dirty=False)
log('Ram ' + ' '.join(l for l in ML.dump_object_properties(cdo).splitlines() if l.startswith(('DashSpeed', 'DashPlayRate', 'Overshoot', 'MaxDash'))))

log('END ok=%s' % ok_all)
