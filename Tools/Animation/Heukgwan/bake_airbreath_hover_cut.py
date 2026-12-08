"""AirBreath 공중 정지 구간에서 날갯짓 한 번을 잘라 낸 전용 애니를 굽고 몽타주에 잇는다.

배속(PlayRate)으로 줄이면 흑관만 빨리 감기처럼 보여서, 자세가 가장 비슷한 두 순간(원본 4.167초, 5.635초)을
찾아 그 사이 날갯짓 한 번을 빼고 이음매 0.5초는 두 자세를 섞는다. 나머지는 원래 속도 그대로다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import unreal as u

LOG = lambda s: u.log_warning('AirBreathCut| ' + str(s))
L = u.AnimationLibrary
E = u.knightMontageEditLibrary
A = u.EditorAssetLibrary
P = u.AnimPoseExtensions

SOURCE = '/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly'
TARGET = '/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly_AirBreath'
MONTAGE = '/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_AirBreath'
GA = '/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_AirBreath'

FPS = 96                 # Smoothed Skill11 원본 프레임 수
CUT_FRAME = 400          # 4.167초: 날개가 내려간 뒤 다시 들기 직전
GAP_FRAMES = 141         # 5.635초의 같은 자세까지(날갯짓 한 번, 1.469초)
BLEND_HALF = 24          # 이음매 앞뒤 0.25초씩 섞는다
SEGMENT_START = 0.6      # 몽타주가 애니 0.6초부터 쓴다
SPRAY_START = 6.4        # 원래 몽타주에서 불을 뿜기 시작하는 위치
CHARGE_LEAD = 1.75       # 입에 불이 모이는 이펙트는 뿜기 1.75초 전부터


def smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3.0 - 2.0 * x)


def blend(a, b, w):
    """로컬 공간 뼈 자세 둘을 섞는다(위치·크기는 선형, 회전은 짧은 쪽으로 정규화 선형 보간)."""
    qa, qb = a.rotation, b.rotation
    sign = 1.0 if qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w >= 0.0 else -1.0
    q = u.Quat(qa.x + (qb.x * sign - qa.x) * w, qa.y + (qb.y * sign - qa.y) * w,
               qa.z + (qb.z * sign - qa.z) * w, qa.w + (qb.w * sign - qa.w) * w)
    q.normalize()
    out = u.Transform()
    out.translation = a.translation + (b.translation - a.translation) * w
    out.rotation = q
    out.scale3d = a.scale3d + (b.scale3d - a.scale3d) * w
    return out


def bake():
    source = u.load_asset(SOURCE)
    assert source and not source.get_editor_property('enable_root_motion')
    total = L.get_num_frames(source)
    frames = total - GAP_FRAMES
    opts = u.AnimPoseEvaluationOptions()
    bones = [str(b) for b in L.get_animation_track_names(source)]
    tracks = {b: ([], [], []) for b in bones}
    for f in range(frames + 1):
        pose_a = P.get_anim_pose_at_time(source, min(f, total) / FPS, opts)
        w = smooth((f - (CUT_FRAME - BLEND_HALF)) / (2.0 * BLEND_HALF))
        pose_b = P.get_anim_pose_at_time(source, min(f + GAP_FRAMES, total) / FPS, opts) if w > 0.0 else None
        for bone, (pos, rot, scl) in tracks.items():
            key = P.get_bone_pose(pose_a, bone, u.AnimPoseSpaces.LOCAL)
            if pose_b is not None:
                other = P.get_bone_pose(pose_b, bone, u.AnimPoseSpaces.LOCAL)
                key = other if w >= 1.0 else blend(key, other, w)
            pos.append(key.translation)
            rot.append(key.rotation)
            scl.append(key.scale3d)
    seq = A.load_asset(TARGET) if A.does_asset_exist(TARGET) else A.duplicate_asset(SOURCE, TARGET)
    assert seq and seq.get_path_name() != source.get_path_name()
    controller = seq.get_editor_property('controller')
    if not controller:
        controller = u.AnimDataController()
        controller.set_model(seq.get_editor_property('data_model'))
    controller.open_bracket('AirBreath 공중 날갯짓 한 번 빼기', False)
    try:
        controller.set_number_of_frames(u.FrameNumber(frames), False)
        for bone, keys in tracks.items():
            assert controller.set_bone_track_keys(bone, *keys, False), bone
    finally:
        controller.close_bracket(False)
    assert abs(seq.get_play_length() - frames / FPS) < 0.001
    assert A.save_loaded_asset(seq, False)
    LOG('baked %s %d frames (%.3f s, -%.3f s)' % (TARGET, frames, frames / FPS, GAP_FRAMES / FPS))
    return seq


def retime_montage(seq):
    m = u.load_asset(MONTAGE)
    rate = u.load_class(None, '/Script/knight.knightAnimNotifyState_PlayRate')
    sound = u.load_class(None, '/Script/Engine.AnimNotify_PlaySound')
    # 예전에 넣은 2.2배 구간과, 잘려 나간 날갯짓의 소리를 뺀다.
    LOG('removed rate %d, flap sound %d' % (E.remove_notifies_at(m, rate, 3.0, 0.01), E.remove_notifies_at(m, sound, 3.7, 0.01)))
    cut = CUT_FRAME / FPS - SEGMENT_START
    gap = GAP_FRAMES / FPS
    end = seq.get_play_length()
    assert E.rebuild_montage_clips(m, [seq], [SEGMENT_START], [end], [m.get_section_name(0)], 'None')
    LOG('retimed %d' % E.retime_montage_notifies(m, [0.0, cut, cut + gap], [0.0, cut, cut]))
    for e in L.get_animation_notify_events(m):
        state = e.get_editor_property('notify_state_class')
        if state and state.get_class().get_name() == 'knightAnimNotifyState_MonsterNiagara':
            assert E.set_notify_state_range(m, state, SPRAY_START - gap - CHARGE_LEAD, CHARGE_LEAD)
    for line in E.describe_notifies(m):
        LOG('  ' + line)
    assert A.save_asset(MONTAGE, False)
    # 불을 뿜기 시작하는 실제 초(이 앞 구간은 배속 1, 몽타주 RateScale만 곱해진다).
    ga = u.get_default_object(u.load_class(None, GA + '.GA_Heukgwan_AirBreath_C'))
    windup = (SPRAY_START - gap) / m.get_editor_property('rate_scale')
    ga.set_editor_property('windup_time', round(windup, 3))
    assert A.save_asset(GA, False)
    LOG('montage %.3f s, windup %.3f' % (m.get_play_length(), ga.get_editor_property('windup_time')))


retime_montage(bake())
