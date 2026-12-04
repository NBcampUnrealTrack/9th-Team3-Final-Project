"""철산 애니메이션의 발이 덜렁거리지 않게 발목을 단단하게 다듬는다(12/04).

원본 애니는 발이 땅에서 떨어진 동안 발목·발가락이 순간적으로 크게 꺾인다(Attack04 발목 최대 2200°/s).
다리 IK(LegPlacement)를 꺼도 같아서 애니 데이터 문제다. 발이 들린 동안만 종아리·발·발가락의 로컬 회전을
시간축으로 부드럽게 해(가우시안), 근육으로 버티는 발처럼 보이게 한다. 디딘 발(발가락 높이가 가장 낮은 높이 근처)은
그대로 두므로 바닥에 닿는 자세는 바뀌지 않는다. 들린 정도는 발가락 높이로 정하고 부드럽게 섞는다.

접지 커브(FootLock_<발 뼈>)는 굽지 않는다. 철산에 구우면 대기 중 발목이 떨리고(최대 999°/s) Attack04에서 무릎이 뒤집혔다(최대 9123°/s).

한 번 처리한 애니에는 메타데이터 AnkleStiffened를 남겨 다시 실행해도 두 번 다듬지 않는다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import math
import unreal

ROOT = '/Game/Knight/Creatures/Cheolsan/Animations'
TAG = 'AnkleStiffened'
# 걷기·달리기는 뒤꿈치에서 발끝으로 구르는 발목 움직임이 자연스럽고, 다듬으면 흔드는 발가락이 바닥을 긁는다(걷기 오른발 8cm). 빼둔다.
SKIP = ('_Walk', '_Run')
# 뼈별 다듬는 정도(가우시안 표준편차, 초). 발 끝으로 갈수록 세게.
SIGMA = {'Calf': 0.04, 'Foot': 0.08, 'Toe0': 0.09}
# 발가락 높이가 가장 낮은 높이보다 LIFT_START 넘게 오르면 섞기 시작해 LIFT_FULL에서 다 섞는다(스켈레톤 단위).
LIFT_START, LIFT_FULL = 3.0, 12.0

AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
EAL = unreal.EditorAssetLibrary
WORLD = unreal.AnimPoseSpaces.WORLD
log = lambda s: unreal.log_warning('StiffenFeet| ' + str(s))


def quat_avg(quats, weights):
    ref = quats[0]
    x = y = z = w = 0.0
    for q, k in zip(quats, weights):
        s = 1.0 if (q.x * ref.x + q.y * ref.y + q.z * ref.z + q.w * ref.w) >= 0 else -1.0
        x += q.x * k * s; y += q.y * k * s; z += q.z * k * s; w += q.w * k * s
    n = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    return unreal.Quat(x / n, y / n, z / n, w / n)


def smooth(quats, dt, sigma):
    half = max(1, int(round(sigma * 3 / dt)))
    out = []
    for i in range(len(quats)):
        idx = range(max(0, i - half), min(len(quats), i + half + 1))
        ws = [math.exp(-0.5 * ((j - i) * dt / sigma) ** 2) for j in idx]
        # 가운데 프레임이 첫 기준이 되게 순서를 바꾼다(부호 맞추기 기준).
        order = sorted(range(len(ws)), key=lambda k: abs(list(idx)[k] - i))
        out.append(quat_avg([quats[list(idx)[k]] for k in order], [ws[k] for k in order]))
    return out


def smoothstep(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def stiffen(anim):
    n = AL.get_num_frames(anim)
    length = anim.get_play_length()
    if n < 4 or length <= 0:
        return False
    dt = length / (n - 1)
    opt = unreal.AnimPoseEvaluationOptions()
    poses = [APE.get_anim_pose_at_time(anim, i * dt, opt) for i in range(n)]
    controller = anim.get_editor_property('controller')
    for side in 'LR':
        toe_z = [APE.get_bone_pose(p, 'Bip001-%s-Toe0' % side, WORLD).translation.z for p in poses]
        floor = min(toe_z)
        lift = [smoothstep((z - floor - LIFT_START) / (LIFT_FULL - LIFT_START)) for z in toe_z]
        # 들림 가중치도 살짝 부드럽게 해 섞기 경계에서 튀지 않게 한다.
        lift = [sum(lift[max(0, i - 3):i + 4]) / len(lift[max(0, i - 3):i + 4]) for i in range(n)]
        for part, sigma in SIGMA.items():
            bone = 'Bip001-%s-%s' % (side, part)
            local = [AL.get_bone_pose_for_time(anim, bone, i * dt, False) for i in range(n)]
            rots = [t.rotation for t in local]
            soft = smooth(rots, dt, sigma)
            new_rot = [quat_avg([rots[i], soft[i]], [1.0 - lift[i], lift[i]]) for i in range(n)]
            controller.set_bone_track_keys(bone, [t.translation for t in local], new_rot, [t.scale3d for t in local], True)
    return True


done = skipped = 0
for path in EAL.list_assets(ROOT, recursive=True, include_folder=False):
    anim = unreal.load_asset(path)
    if not isinstance(anim, unreal.AnimSequence):
        continue
    if EAL.get_metadata_tag(anim, TAG) == '1' or anim.get_name().endswith(SKIP):
        skipped += 1
        continue
    if stiffen(anim):
        EAL.set_metadata_tag(anim, TAG, '1')
        EAL.save_loaded_asset(anim, only_if_is_dirty=False)
        done += 1
        log('stiffened %s' % anim.get_name())
log('END done=%d skipped=%d' % (done, skipped))

