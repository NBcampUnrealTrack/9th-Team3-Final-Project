"""철산 애니메이션의 상체가 흐물거리지 않게 척추·목·머리를 단단하게 다듬는다(12/05).

원본 애니는 상체(Spine1)와 머리가 짧은 주기로 출렁인다. 걷기 Spine1은 흔들림 20° 중 8°, 달리기는 48° 중 17°가
0.1초보다 빠른 떨림이다(이전 미노타우르스 걷기 Spine1 회전 속도 10°/s, 철산 234°/s). 큰 몸이 젤리처럼 보이는 이유다.

- 모든 애니: Spine·Spine1·Neck·Head 로컬 회전을 시간축으로 부드럽게 한다(가우시안). 팔·골반은 두어 공격 궤적과 타격 시점은 그대로다.
- 이동·대기(_Walk, _Run, _Idle): 반복 애니라 앞뒤를 이어서 다듬고, 상체 흔들림 폭도 LOOP_KEEP만큼만 남긴다(평균 자세 쪽으로 당김).

한 번 처리한 애니에는 메타데이터 UpperBodySoftened를 남겨 다시 실행해도 두 번 다듬지 않는다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import math
import unreal

ROOT = '/Game/Knight/Creatures/Cheolsan/Animations'
TAG = 'UpperBodySoftened'
LOOPS = ('_Walk', '_Run', '_Idle')
# 뼈별 다듬는 정도(가우시안 표준편차, 초). 머리 쪽으로 갈수록 세게.
SIGMA = {'Bip001-Spine': 0.05, 'Bip001-Spine1': 0.07, 'Bip001-Neck': 0.08, 'Bip001-Head': 0.09}
# 이동·대기에서 평균 자세에서 벗어난 만큼 중 남길 비율.
LOOP_KEEP = {'Bip001-Spine': 0.6, 'Bip001-Spine1': 0.5, 'Bip001-Neck': 0.6, 'Bip001-Head': 0.5}

AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('SoftenUpper| ' + str(s))


def quat_avg(quats, weights):
    ref = quats[0]
    x = y = z = w = 0.0
    for q, k in zip(quats, weights):
        s = 1.0 if (q.x * ref.x + q.y * ref.y + q.z * ref.z + q.w * ref.w) >= 0 else -1.0
        x += q.x * k * s; y += q.y * k * s; z += q.z * k * s; w += q.w * k * s
    n = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    return unreal.Quat(x / n, y / n, z / n, w / n)


def smooth(quats, dt, sigma, loop):
    n = len(quats)
    # 반복 애니는 마지막 프레임이 첫 프레임과 같은 자세라 한 바퀴를 n-1 프레임으로 본다.
    period = n - 1
    half = max(1, int(round(sigma * 3 / dt)))
    out = []
    for i in range(n):
        offsets = sorted(range(-half, half + 1), key=abs)
        picked, weights = [], []
        for o in offsets:
            j = i + o
            if loop:
                j %= period
            elif j < 0 or j >= n:
                continue
            picked.append(quats[j])
            weights.append(math.exp(-0.5 * (o * dt / sigma) ** 2))
        out.append(quat_avg(picked, weights))
    return out


def soften(anim):
    n = AL.get_num_frames(anim)
    length = anim.get_play_length()
    if n < 4 or length <= 0:
        return False
    dt = length / (n - 1)
    loop = anim.get_name().endswith(LOOPS)
    controller = anim.get_editor_property('controller')
    for bone, sigma in SIGMA.items():
        local = [AL.get_bone_pose_for_time(anim, bone, i * dt, False) for i in range(n)]
        rots = smooth([t.rotation for t in local], dt, sigma, loop)
        if loop:
            mean = quat_avg(rots, [1.0] * n)
            keep = LOOP_KEEP[bone]
            rots = [quat_avg([mean, q], [1.0 - keep, keep]) for q in rots]
        if loop:
            rots[-1] = rots[0]
        controller.set_bone_track_keys(bone, [t.translation for t in local], rots, [t.scale3d for t in local], True)
    return True


done = skipped = 0
for path in EAL.list_assets(ROOT, recursive=True, include_folder=False):
    anim = unreal.load_asset(path)
    if not isinstance(anim, unreal.AnimSequence):
        continue
    if EAL.get_metadata_tag(anim, TAG) == '1':
        skipped += 1
        continue
    if soften(anim):
        EAL.set_metadata_tag(anim, TAG, '1')
        EAL.save_loaded_asset(anim, only_if_is_dirty=False)
        done += 1
        log('softened %s' % anim.get_name())
log('END done=%d skipped=%d' % (done, skipped))
