"""흑관 지연 앞발 내려찍기(GA_Heukgwan_PawSlamDelayed)를 만든다.

PawSlam과 같은 동작인데, 앞발을 다 들어 올린 자세에서 HOLD_EXTRA초 더 버틴 뒤 내리친다.
빠른 PawSlam과 섞여 나오면 플레이어가 외운 회피·패링 타이밍이 어긋나서, 들어 올린 자세를 보고 내리치는 순간을 읽어야 한다.

버티는 구간은 재생 속도를 늦추지 않고 새 동작으로 끼운다(늦추면 꼬리·날개·숨쉬기까지 같이 멈춰 흑관만 정지한 것처럼 보인다).
1. AN_Heukgwan_PawSlam_Delayed: AN_Heukgwan_PawSlam_Raised의 정점(SPLIT)에 HOLD_ANIM초를 끼운 애니.
   - 몸통·앞다리·목(RISE_BONES): 정점 직전의 들어 올리는 방향으로 조금씩 더 들어 올린다(힘을 모으는 자세). 내리치기 동안 원래 자세로 돌아온다.
   - 가슴·척추·목(BREATH_BONES): AN_Heukgwan_Stand의 숨쉬기를 더한다.
   - 꼬리·날개·머리(SWAY_BONES): 원래 동작을 정점 앞뒤로 살짝 오가며 계속 흔들린다(버티기 시작·끝에서 원래 흐름과 속도가 이어진다).
   - 뒷다리·골반·루트는 정점 자세에 고정(디딘 발이 미끄러지지 않게).
   - 발바닥 충전 커브(PawSlamSoleCharge)는 버티는 동안 최대값까지 올린다.
2. AM_Heukgwan_PawSlam_Delayed: AM_Heukgwan_PawSlam_Raised의 노티파이를 SPLIT 뒤로 HOLD_ANIM만큼 민다. 버티는 구간도 앞뒤처럼 2배속.
3. GA_Heukgwan_PawSlamDelayed: GA_Heukgwan_PawSlam 복제. WindupTime·전진 구간은 실제 초라 늘어난 시간만큼 뒤로 민다.
   가중치를 PawSlam보다 낮게 두어 기본은 빠른 PawSlam이 더 자주 나온다.
4. AS_Heukgwan·DA_Recipe_Heukgwan에 부여, ClawCombo 연계 후보(Bite + PawSlam).

다시 실행해도 같은 결과다(애니·몽타주는 원본에서 다시 만들고, 어빌리티 값은 PawSlam 기준으로 다시 넣는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import math
import re
import unreal

R = '/Game/Knight/Creatures/Heukgwan/'
AN = R + 'Animations/RootMotion/'
AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('PawDelay| ' + str(s))
PLAY_RATE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_PlayRate')

SPLIT = 2.8                 # 애니 시간. 앞발을 다 들고 머리가 가장 높은 순간(몽타주 배속 구간 경계)
HOLD_RATE = 2.0             # 버티는 구간 배속(앞뒤 구간과 같게)
HOLD_EXTRA = 0.7            # 더 버티는 실제 초
HOLD_ANIM = HOLD_EXTRA * HOLD_RATE
RISE_FROM = 2.3             # 들어 올리는 방향을 잴 시작 시간(SPLIT까지의 움직임을 이어 간다)
RISE_MAX = 1.0              # 버티기 끝에서 더 들어 올린 양(RISE_FROM→SPLIT 움직임의 비율)
RISE_RETURN = 0.6           # 버티기 뒤 원래 자세로 돌아오는 애니 시간(내리치기 동안)
BREATH_WEIGHT = 0.6
SWAY_EXTRA = 0.06           # 꼬리·날개·머리가 앞뒤로 오가는 폭(애니 초)
IMPACT_POSITION = 3.865     # 원래 몽타주의 판정 위치(두 번째 Ground Impact)
WEIGHT, COOLDOWN = 0.8, 14.0

RISE_BONES = {'spine_01': 1.0, 'spine_02': 1.0, 'chest': 1.0, 'neck_01': 1.0, 'neck_02': 0.5, 'neck_03': 0.5, 'head': 0.5,
              'scapula_L': 1.0, 'scapula_R': 1.0, 'upperarm_L': 1.0, 'upperarm_R': 1.0, 'forearm_L': 1.0, 'forearm_R': 1.0,
              'front_paw_L': 1.0, 'front_paw_R': 1.0}
BREATH_BONES = {'spine_01': 1.0, 'spine_02': 1.0, 'chest': 1.0, 'neck_01': 0.8, 'neck_02': 0.6, 'neck_03': 0.6, 'head': 0.4}
ok_all = True


def is_sway(bone):
    return bone.startswith(('tail_', 'wing_', 'neck_02', 'neck_03', 'head', 'jaw'))


# --- 쿼터니언 ---
def q(t):
    r = t.rotation
    return (r.x, r.y, r.z, r.w)


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def qinv(a):
    return (-a[0], -a[1], -a[2], a[3])


def qpow(a, k):
    if a[3] < 0:
        a = (-a[0], -a[1], -a[2], -a[3])
    w = max(-1.0, min(1.0, a[3]))
    half = math.acos(w)
    s = math.sin(half)
    if s < 1e-6:
        return (0.0, 0.0, 0.0, 1.0)
    nh = half * k
    f = math.sin(nh) / s
    return (a[0] * f, a[1] * f, a[2] * f, math.cos(nh))


def qangle(a, b):
    d = abs(sum(x * y for x, y in zip(a, b)))
    return math.degrees(2 * math.acos(min(1.0, d)))


def smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def setp(obj, name, value):
    global ok_all
    ok = ML.import_object_property(obj, name, value)
    if not ok:
        log('ERR set %s.%s = %s' % (obj.get_name(), name, value[:120]))
    ok_all = ok_all and ok


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return None


def class_path(asset):
    return "/Script/Engine.BlueprintGeneratedClass'%s'" % asset.generated_class().get_path_name()


def rate_windows(montage):
    out = []
    for ev in AL.get_animation_notify_events(montage):
        state = ev.get_editor_property('notify_state_class')
        if state and state.get_class().get_name() == 'knightAnimNotifyState_PlayRate':
            text = ev.export_text()
            start = float(re.findall(r'LinkValue=([-0-9.]+)', text)[-1])
            out.append((start, start + float(re.search(r',Duration=([0-9.]+)', text).group(1)), state.get_editor_property('play_rate')))
    return out


def play_seconds(windows, start, end):
    cuts = sorted({start, end} | {min(max(t, start), end) for w in windows for t in w[:2]})
    seconds = 0.0
    for a, b in zip(cuts, cuts[1:]):
        if b > a:
            mid = (a + b) * 0.5
            rate = 1.0
            for w in windows:
                if w[0] <= mid < w[1]:
                    rate *= w[2]
            seconds += (b - a) / rate
    return seconds


# --- 1. 애니 ---
src = unreal.load_asset(AN + 'AN_Heukgwan_PawSlam_Raised')
stand = unreal.load_asset(R + 'Animations/AN_Heukgwan_Stand')
src_len = src.get_play_length()
fps = AL.get_num_frames(src) / src_len
bones = [str(n) for n in APE.get_bone_names(APE.get_reference_pose(src.get_editor_property('skeleton')))]
cache = {}


def pose(anim, bone, t):
    t = max(0.0, min(t, anim.get_play_length()))
    key = (anim.get_name(), bone, round(t, 5))
    if key not in cache:
        cache[key] = AL.get_bone_pose_for_time(anim, bone, t, False)
    return cache[key]


def with_rot(tr, rot):
    return unreal.Transform(tr.translation, unreal.Quat(*rot).rotator(), tr.scale3d)


def sway_time(tau):
    """정점 앞뒤로 오가는 원래 동작 시간. 시작·끝에서 원래 흐름과 속도(기울기 1)가 이어진다."""
    x = tau / HOLD_ANIM
    return SPLIT + tau - HOLD_ANIM * smooth(x) + SWAY_EXTRA * math.sin(2 * math.pi * x) * math.sin(math.pi * x)


rise_delta = {b: qmul(qinv(q(pose(src, b, RISE_FROM))), q(pose(src, b, SPLIT))) for b in RISE_BONES}


def sample(bone, t):
    if t <= SPLIT:
        return pose(src, bone, t)
    if t >= SPLIT + HOLD_ANIM:
        u = t - SPLIT - HOLD_ANIM
        p = pose(src, bone, SPLIT + u)
        if bone in RISE_BONES and u < RISE_RETURN:
            return with_rot(p, qmul(q(p), qpow(rise_delta[bone], RISE_MAX * RISE_BONES[bone] * (1 - smooth(u / RISE_RETURN)))))
        return p
    tau = t - SPLIT
    x = tau / HOLD_ANIM
    if is_sway(bone):
        p = pose(src, bone, sway_time(tau))
    else:
        p = pose(src, bone, SPLIT)
    rot = q(p)
    if bone in RISE_BONES:
        rot = qmul(rot, qpow(rise_delta[bone], RISE_MAX * RISE_BONES[bone] * smooth(x)))
    if bone in BREATH_BONES:
        w = BREATH_WEIGHT * BREATH_BONES[bone] * math.sin(math.pi * x) ** 2
        breath = qmul(qinv(q(pose(stand, bone, 0.0))), q(pose(stand, bone, tau / HOLD_RATE)))
        rot = qmul(rot, qpow(breath, w))
    return with_rot(p, rot)


target = AN + 'AN_Heukgwan_PawSlam_Delayed'
if EAL.does_asset_exist(target):
    EAL.delete_asset(target)
anim = EAL.duplicate_asset(src.get_path_name().split('.')[0], target)
count = int(round((src_len + HOLD_ANIM) * fps))
ctrl = anim.get_editor_property('controller')
ctrl.open_bracket(unreal.Text('Heukgwan delayed paw slam'), False)
ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
jumps = {}
for bone in bones:
    keys = [sample(bone, i / fps) for i in range(count + 1)]
    ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
    rots = [q(k) for k in keys]
    jumps[bone] = max(qangle(a, b) for a, b in zip(rots, rots[1:]))
ctrl.close_bracket(False)
AL.remove_all_animation_notify_tracks(anim)
# 발바닥 충전 커브: 정점 뒤 키는 뒤로 밀고, 버티는 동안 최대값까지 올린다.
for curve in [str(c) for c in AL.get_animation_curve_names(src, unreal.RawCurveTrackTypes.RCT_FLOAT)]:
    keys_t, keys_v = [list(k) for k in AL.get_float_keys(src, curve)]
    i = max(k for k, kt in enumerate(keys_t) if kt <= SPLIT)
    if i + 1 < len(keys_t):
        f = (SPLIT - keys_t[i]) / max(1e-6, keys_t[i + 1] - keys_t[i])
        at_split = keys_v[i] + (keys_v[i + 1] - keys_v[i]) * f
    else:
        at_split = keys_v[i]
    peak = max(keys_v)
    new_t = [kt for kt in keys_t if kt <= SPLIT] + [SPLIT, SPLIT + HOLD_ANIM] + [kt + HOLD_ANIM for kt in keys_t if kt > SPLIT]
    new_v = [kv for kt, kv in zip(keys_t, keys_v) if kt <= SPLIT] + [at_split, peak] + [kv for kt, kv in zip(keys_t, keys_v) if kt > SPLIT]
    AL.remove_curve(anim, curve, False)
    AL.add_curve(anim, curve, unreal.RawCurveTrackTypes.RCT_FLOAT, False)
    AL.add_float_curve_keys(anim, curve, new_t, new_v)
    log('curve %s: %d keys, %.2f at split -> %.2f at hold end' % (curve, len(new_t), at_split, peak))
EAL.save_loaded_asset(anim, only_if_is_dirty=False)
log('anim len %.3f -> %.3f (%d frames, %.0f fps)' % (src_len, anim.get_play_length(), count, fps))
worst = sorted(jumps.items(), key=lambda kv: -kv[1])[:6]
log('largest per-frame rotation: %s' % ', '.join('%s %.1f' % kv for kv in worst))
src_jumps = {}
for bone, _ in worst:
    rots = [q(pose(src, bone, i / fps)) for i in range(int(src_len * fps) + 1)]
    src_jumps[bone] = max(qangle(a, b) for a, b in zip(rots, rots[1:]))
log('same bones in source: %s' % ', '.join('%s %.1f' % kv for kv in src_jumps.items()))
opts = unreal.AnimPoseEvaluationOptions()
for t in (SPLIT - 0.2, SPLIT, SPLIT + HOLD_ANIM * 0.25, SPLIT + HOLD_ANIM * 0.5, SPLIT + HOLD_ANIM * 0.75, SPLIT + HOLD_ANIM, SPLIT + HOLD_ANIM + 0.3):
    p = APE.get_anim_pose_at_time(anim, t, opts)
    z = {b: APE.get_bone_pose(p, b, unreal.AnimPoseSpaces.WORLD).translation.z for b in ('head', 'front_paw_L', 'front_paw_R', 'chest')}
    log('  t=%.2f head %.1f pawL %.1f pawR %.1f chest %.1f' % (t, z['head'], z['front_paw_L'], z['front_paw_R'], z['chest']))

# --- 2. 몽타주 ---
source = unreal.load_asset(R + 'Montages/AM_Heukgwan_PawSlam_Raised')
mpath = R + 'Montages/AM_Heukgwan_PawSlam_Delayed'
if EAL.does_asset_exist(mpath):
    EAL.delete_asset(mpath)
EAL.duplicate_asset(source.get_path_name().split('.')[0], mpath)
montage = unreal.load_asset(mpath)
base_windows = rate_windows(source)
ok_all = ML.rebuild_montage_clips(montage, [anim], [0.0], [anim.get_play_length()], ['Default'], 'None') and ok_all
ML.remove_notifies_of_class(montage, PLAY_RATE)
ML.retime_montage_notifies(montage, [SPLIT - 0.01, SPLIT], [SPLIT - 0.01, SPLIT + HOLD_ANIM])
track = str(AL.get_animation_notify_track_names(montage)[0])
windows = []
for a, b, rate in base_windows + [(SPLIT, SPLIT, HOLD_RATE)]:
    if a >= SPLIT:
        a, b = (SPLIT, SPLIT + HOLD_ANIM) if a == b == SPLIT else (a + HOLD_ANIM, b + HOLD_ANIM)
    state = AL.add_animation_notify_state_event(montage, track, a, b - a, PLAY_RATE)
    state.set_editor_property('play_rate', rate)
    windows.append((a, b, rate))
montage.modify()
EAL.save_loaded_asset(montage, only_if_is_dirty=False)
extra = play_seconds(windows, 0.0, IMPACT_POSITION + HOLD_ANIM) - play_seconds(base_windows, 0.0, IMPACT_POSITION)
log('montage len %.3f, impact %.3f s -> %.3f s (+%.3f), hold real %.2f-%.2f s' % (montage.get_play_length(),
    play_seconds(base_windows, 0.0, IMPACT_POSITION), play_seconds(windows, 0.0, IMPACT_POSITION + HOLD_ANIM), extra,
    play_seconds(windows, 0.0, SPLIT), play_seconds(windows, 0.0, SPLIT + HOLD_ANIM)))
for line in ML.describe_notifies(montage):
    log('    ' + line[:120])

# --- 3. 어빌리티 ---
paw_asset = unreal.load_asset(R + 'Abilities/GA_Heukgwan_PawSlam')
paw = unreal.get_default_object(paw_asset.generated_class())
gpath = R + 'Abilities/GA_Heukgwan_PawSlamDelayed'
if not EAL.does_asset_exist(gpath):
    EAL.duplicate_asset(R + 'Abilities/GA_Heukgwan_PawSlam', gpath)
ga = unreal.load_asset(gpath)
unreal.BlueprintEditorLibrary.compile_blueprint(ga)
cdo = unreal.get_default_object(ga.generated_class())
setp(cdo, 'Montage', montage.get_path_name())
for name in ('WindupTime', 'AdvanceStartTime', 'AdvanceEndTime'):
    setp(cdo, name, '%.3f' % (float(prop_text(paw, name)) + extra))
selection = prop_text(paw, 'Selection')
selection = re.sub(r'Weight=[0-9.]+', 'Weight=%.6f' % WEIGHT, selection)
selection = re.sub(r'Cooldown=[0-9.]+', 'Cooldown=%.6f' % COOLDOWN, selection)
setp(cdo, 'Selection', selection)
ga.modify()
EAL.save_loaded_asset(ga, only_if_is_dirty=False)
for line in ML.dump_object_properties(cdo).splitlines():
    if line.split('=')[0] in ('Montage', 'WindupTime', 'AdvanceStartTime', 'AdvanceEndTime', 'Selection'):
        log('  GA ' + line[:200])

# --- 4. 부여 + ClawCombo 연계 ---
ga_path = class_path(ga)
ability_set = unreal.load_asset(R + 'Data/AS_Heukgwan')
granted = prop_text(ability_set, 'GrantedGameplayAbilities')
if 'GA_Heukgwan_PawSlamDelayed' not in granted:
    setp(ability_set, 'GrantedGameplayAbilities', granted[:-1] + ',(Ability="%s"))' % ga_path)
    EAL.save_loaded_asset(ability_set, only_if_is_dirty=False)
recipe = unreal.load_asset(R + 'DA_Recipe_Heukgwan')
extra_abilities = prop_text(recipe, 'ExtraAbilities')
if extra_abilities is not None and 'GA_Heukgwan_PawSlamDelayed' not in extra_abilities:
    value = '("%s")' % ga_path if extra_abilities in ('', '()') else extra_abilities[:-1] + ',"%s")' % ga_path
    setp(recipe, 'ExtraAbilities', value)
    EAL.save_loaded_asset(recipe, only_if_is_dirty=False)
claw_asset = unreal.load_asset(R + 'Abilities/GA_Heukgwan_ClawCombo')
claw = unreal.get_default_object(claw_asset.generated_class())
setp(claw, 'FollowUpAttacks', '("%s","%s")' % (class_path(unreal.load_asset(R + 'Abilities/GA_Heukgwan_Bite')), class_path(paw_asset)))
claw_asset.modify()
EAL.save_loaded_asset(claw_asset, only_if_is_dirty=False)
log('granted=%s recipe=%s' % ('GA_Heukgwan_PawSlamDelayed' in prop_text(ability_set, 'GrantedGameplayAbilities'),
                              'GA_Heukgwan_PawSlamDelayed' in (prop_text(recipe, 'ExtraAbilities') or '')))
log('END ok=%s' % ok_all)
