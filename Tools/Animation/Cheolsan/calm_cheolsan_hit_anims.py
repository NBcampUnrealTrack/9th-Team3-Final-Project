"""철산 피격 모션에서 다리가 날아다니고 팔이 크게 휘둘러지는 것을 줄인다(12/05).

원본 피격 애니는 맞는 순간 다리를 차올리고(넙다리 회전 최대 147~172도) 팔을 크게 휘두른다(위팔 100~143도).
큰 몸이 맞을 때마다 흐물거리게 보이는 이유다.

- 다리: 발목을 첫 프레임 자리(Bip001 기준)에 붙이고, 골반이 움직인 만큼만 무릎을 굽혀 맞춘다(2본 IK).
  발 방향은 첫 프레임 그대로, 무릎은 첫 프레임과 같은 쪽으로 굽힌다.
- 골반: 첫 프레임에서 벗어난 회전·위치를 PELVIS_KEEP만큼만 남긴다(다리를 고정한 채 골반이 크게 돌면 엉덩이가 꺾인다).
- 팔: 쇄골·위팔·아래팔·손 로컬 회전의 첫 프레임 대비 움직임을 ARM_KEEP(절반)만 남긴다.
- 뒤로 밀리는 거리(Bip001)와 척추·머리는 그대로다.

011(HitFlinch)은 첫 프레임 기준 가산 포즈로 쓰이므로 첫 프레임에 고정한 뼈는 가산값이 0이 된다.
한 번 처리한 애니에는 메타데이터 HitCalmed를 남겨 다시 실행해도 두 번 처리하지 않는다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import math
import unreal

A = '/Game/Knight/Creatures/Cheolsan/Animations/'
NAMES = ('AN_Cheolsan_009_Dmg_KnockDown_Short', 'AN_Cheolsan_010_Dmg_KnockUp_Short', 'AN_Cheolsan_011_Dmg_SmallBounce')
TAG = 'HitCalmed'
ROOT = 'Bip001'
PELVIS = 'Bip001-Pelvis'
PELVIS_KEEP = 0.5
ARM_KEEP = 0.5
SIDES = ('L', 'R')
THIGHS = ['Bip001-%s-Thigh' % s for s in SIDES]
LEGS = ['Bip001-%s-%s' % (s, b) for s in SIDES for b in ('Thigh', 'Calf', 'Foot', 'Toe0')]
ARMS = ['Bip001-%s-%s' % (s, b) for s in SIDES for b in ('Clavicle', 'UpperArm', 'Forearm', 'Hand')]

AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CalmHit| ' + str(s))


def q(t):
    r = t.rotation
    return (r.w, r.x, r.y, r.z)


def qmul(a, b):
    aw, ax, ay, az = a
    bw, bx, by, bz = b
    return (aw * bw - ax * bx - ay * by - az * bz,
            aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw)


def qinv(a):
    return (a[0], -a[1], -a[2], -a[3])


def qrot(a, v):
    w, x, y, z = qmul(qmul(a, (0.0,) + tuple(v)), qinv(a))
    return (x, y, z)


def qblend(a, b, keep):
    """a에서 b 쪽으로 keep만큼 간 회전(정규화한 선형 보간, 짧은 쪽)."""
    if sum(i * j for i, j in zip(a, b)) < 0:
        b = tuple(-i for i in b)
    m = [i * (1 - keep) + j * keep for i, j in zip(a, b)]
    n = math.sqrt(sum(i * i for i in m)) or 1.0
    return tuple(i / n for i in m)


def vadd(a, b):
    return tuple(x + y for x, y in zip(a, b))


def vsub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def vscale(a, k):
    return tuple(x * k for x in a)


def vdot(a, b):
    return sum(x * y for x, y in zip(a, b))


def vlen(a):
    return math.sqrt(vdot(a, a))


def from_to(a, b):
    """방향 a를 b로 돌리는 가장 짧은 회전."""
    a = vscale(a, 1.0 / (vlen(a) or 1.0))
    b = vscale(b, 1.0 / (vlen(b) or 1.0))
    c = (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
    r = (1.0 + vdot(a, b),) + c
    n = math.sqrt(sum(x * x for x in r)) or 1.0
    return tuple(x / n for x in r)


def to_quat(a):
    return unreal.Quat(a[1], a[2], a[3], a[0])


def vec(t):
    v = t.translation
    return (v.x, v.y, v.z)


def find_parents(anim, bones, all_bones):
    """월드 위치가 '부모 월드 + 부모 회전 * 로컬 위치'와 맞는 뼈를 부모로 본다."""
    pose = APE.get_anim_pose_at_time(anim, anim.get_play_length() * 0.3, unreal.AnimPoseEvaluationOptions())
    world = {b: APE.get_bone_pose(pose, b, unreal.AnimPoseSpaces.WORLD) for b in all_bones}
    parents = {}
    for b in bones:
        local = AL.get_bone_pose_for_time(anim, b, anim.get_play_length() * 0.3, False)
        best, err = None, 1e9
        for c in all_bones:
            if c == b:
                continue
            p = qrot(q(world[c]), vec(local))
            guess = [vec(world[c])[k] + p[k] for k in range(3)]
            e = sum((guess[k] - vec(world[b])[k]) ** 2 for k in range(3))
            # 회전도 맞아야 한다(부호 무시).
            rq = qmul(q(world[c]), q(local))
            d = abs(sum(x * y for x, y in zip(rq, q(world[b]))))
            if d < 0.999:
                continue
            if e < err:
                best, err = c, e
        parents[b] = best
    return parents


def chain(bone, parents):
    out = []
    while bone and bone != ROOT:
        out.append(bone)
        bone = parents.get(bone)
    return list(reversed(out))


def calm(anim, all_bones):
    n = AL.get_num_frames(anim)
    length = anim.get_play_length()
    dt = length / (n - 1)
    # 넙다리 부모 사슬(Bip001 아래). 이 사슬에서 바뀌는 건 골반뿐이다.
    parents = find_parents(anim, THIGHS + [PELVIS, 'Bip001-Spine'], all_bones)
    for t in THIGHS:
        parents_t = parents[t]
        while parents_t and parents_t != ROOT and parents_t not in parents:
            parents.update(find_parents(anim, [parents_t], all_bones))
            parents_t = parents[parents_t]
    log('  parents ' + ' '.join('%s<%s' % (k, v) for k, v in parents.items()))

    local = {}
    needed = set(LEGS + ARMS + [PELVIS])
    for t in THIGHS:
        needed.update(chain(parents[t], parents))
    for b in needed:
        local[b] = [AL.get_bone_pose_for_time(anim, b, i * dt, False) for i in range(n)]

    def bip_xf(bone, i, rots, poss):
        """Bip001 기준 회전·위치(사슬의 로컬 변환을 차례로 곱한다)."""
        r, p = (1.0, 0.0, 0.0, 0.0), (0.0, 0.0, 0.0)
        for c in chain(bone, parents):
            lp = poss[c][i] if c in poss else vec(local[c][i])
            p = vadd(p, qrot(r, lp))
            r = qmul(r, rots[c][i] if c in rots else q(local[c][i]))
        return r, p

    new_rot = {}
    new_pos = {}
    # 골반: 첫 프레임 대비 움직임을 줄인다.
    p0r, p0t = q(local[PELVIS][0]), vec(local[PELVIS][0])
    new_rot[PELVIS] = [qblend(p0r, q(t), PELVIS_KEEP) for t in local[PELVIS]]
    new_pos[PELVIS] = [tuple(a + (b - a) * PELVIS_KEEP for a, b in zip(p0t, vec(t))) for t in local[PELVIS]]
    # 다리: 발목을 첫 프레임 자리(Bip001 기준)에 두고 무릎은 첫 프레임과 같은 쪽으로 굽힌다(2본 IK).
    for side in SIDES:
        thigh, calf, foot, toe = ('Bip001-%s-%s' % (side, b) for b in ('Thigh', 'Calf', 'Foot', 'Toe0'))
        t0r, h0 = bip_xf(thigh, 0, {}, {})
        k0 = vadd(h0, qrot(t0r, vec(local[calf][0])))
        c0r = qmul(t0r, q(local[calf][0]))
        f0 = vadd(k0, qrot(c0r, vec(local[foot][0])))
        foot0r = qmul(c0r, q(local[foot][0]))
        a, b = vlen(vsub(k0, h0)), vlen(vsub(f0, k0))
        rt, rc, rf = [], [], []
        for i in range(n):
            pr, pp = bip_xf(parents[thigh], i, new_rot, new_pos)
            hi = vadd(pp, qrot(pr, vec(local[thigh][i])))
            v = vsub(f0, hi)
            d = min(max(vlen(v), abs(a - b) + 0.01), a + b - 0.01)
            u = vscale(v, 1.0 / (vlen(v) or 1.0))
            pole = vsub(vsub(k0, h0), vscale(u, vdot(vsub(k0, h0), u)))
            pole = vscale(pole, 1.0 / (vlen(pole) or 1.0))
            x = (a * a + d * d - b * b) / (2 * d)
            ki = vadd(hi, vadd(vscale(u, x), vscale(pole, math.sqrt(max(0.0, a * a - x * x)))))
            fi = vadd(hi, vscale(u, d))
            r1 = from_to(vsub(k0, h0), vsub(ki, hi))
            ti = qmul(r1, t0r)
            r2 = from_to(qrot(r1, vsub(f0, k0)), vsub(fi, ki))
            ci = qmul(r2, qmul(r1, c0r))
            rt.append(qmul(qinv(pr), ti))
            rc.append(qmul(qinv(ti), ci))
            rf.append(qmul(qinv(ci), foot0r))
        new_rot[thigh], new_rot[calf], new_rot[foot] = rt, rc, rf
        new_rot[toe] = [q(local[toe][0])] * n
    for b in ARMS:
        r0 = q(local[b][0])
        new_rot[b] = [qblend(r0, q(t), ARM_KEEP) for t in local[b]]

    controller = anim.get_editor_property('controller')
    for b, rots in new_rot.items():
        src = local[b]
        if b in new_pos:
            pos = [unreal.Vector(*p) for p in new_pos[b]]
        else:
            pos = [t.translation for t in src]
        if b in LEGS and b not in THIGHS:
            pos = [src[0].translation] * n
        controller.set_bone_track_keys(b, pos, [to_quat(r) for r in rots], [t.scale3d for t in src], True)
    return True


ref_bones = None
done = skipped = 0
for name in NAMES:
    anim = unreal.load_asset(A + name)
    if anim is None:
        log('missing ' + name)
        continue
    if EAL.get_metadata_tag(anim, TAG) == '1':
        skipped += 1
        continue
    if ref_bones is None:
        ref_bones = [str(b) for b in APE.get_bone_names(APE.get_reference_pose(anim.get_editor_property('skeleton')))]
        missing = [b for b in LEGS + ARMS + [PELVIS] if b not in ref_bones]
        if missing:
            log('ERR missing bones %s' % missing)
            break
    log('calming %s' % name)
    if calm(anim, ref_bones):
        EAL.set_metadata_tag(anim, TAG, '1')
        EAL.save_loaded_asset(anim, only_if_is_dirty=False)
        done += 1
log('END done=%d skipped=%d' % (done, skipped))
