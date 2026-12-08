"""흑관 Bite 다듬기: 무는 순간 몸 방향·전진, 판정 구간, 무는 순간 이펙트.

Bite 애니는 머리를 몸 오른쪽으로 크게 휘두르며 물어서(0.54~0.79초 동안 약 5.5m) 턱이 닫히는 자리(0.83~0.875초)가
타깃의 오른쪽 앞(플레이어가 보기에 왼편)이 된다. 판정도 0.55초부터 목~머리 전체를 훑어 휘두르는 목에 맞아도 물린 것이 됐다.

1. 루트 모션: 휘두르는 동안 몸을 왼쪽으로 TURN_DEG만큼 돌리고(턱이 닫히는 자리를 정면으로), 앞으로 FORWARD_CM만큼 더 나간다.
   Bite 몽타주가 쓰는 두 애니(물기, 회복)의 루트 키가 같아서 둘 다 같은 값으로 굽는다.
2. 판정: 머리~턱, 송곳니 위~아래 두 개로 바꾸고 턱이 닫히는 HIT_START~HIT_END에만 둔다.
3. 이펙트: 턱이 닫히는 순간 입에서 앞으로 튀는 불티(NS_Heukgwan_BiteSnap).

원본 애니(루트 키를 아직 굽지 않은 것)에 한 번만 실행한다. 두 번 돌리면 회전·전진이 겹친다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import math
import unreal as u

LOG = lambda s: u.log_warning('BitePolish| ' + str(s))
AL = u.AnimationLibrary
E = u.knightMontageEditLibrary
FX = u.knightMonsterFXBuilder
A = u.EditorAssetLibrary

HEUK = '/Game/Knight/Creatures/Heukgwan/'
ANIMS = [HEUK + 'Animations/RootMotion/AN_Heukgwan_Skill2_2_RM', HEUK + 'Animations/RootMotion/AN_Heukgwan_BiteRecovery']
MONTAGE = HEUK + 'Montages/AM_Heukgwan_Bite'
SNAP_FX = HEUK + 'VFX/Systems/NS_Heukgwan_BiteSnap'

MESH_SCALE = 12.0 * 0.9    # 메시 12배 x BP 루트 0.9
TURN_DEG = -7.0            # 음수 = 왼쪽
TURN_START, TURN_END = 0.45, 0.85
FORWARD_CM = 70.0
FORWARD_START, FORWARD_END = 0.40, 0.80
HIT_START, HIT_END = 0.70, 0.95
SNAP_TIME = 0.83


def smooth(t, a, b):
    x = min(1.0, max(0.0, (t - a) / (b - a)))
    return x * x * (3.0 - 2.0 * x)


def yaw_quat(deg):
    return u.Rotator(roll=0.0, pitch=0.0, yaw=deg).quaternion()


def rotate_z(v, deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    return u.Vector(v.x * c - v.y * s, v.x * s + v.y * c, v.z)


def bake_root(path):
    anim = u.load_asset(path)
    n = AL.get_num_keys(anim)
    length = anim.get_play_length()
    keys = [AL.get_bone_pose_for_frame(anim, 'root', i, False) for i in range(n)]
    yaws = [keys[0].rotation.rotator().yaw]
    for k in keys[1:]:
        y = k.rotation.rotator().yaw
        yaws.append(yaws[-1] + (y - yaws[-1] + 180.0) % 360.0 - 180.0)
    forward = FORWARD_CM / MESH_SCALE
    pos, rot, scl = [keys[0].translation], [keys[0].rotation], [keys[0].scale3d]
    for i in range(1, n):
        t = length * i / (n - 1)
        turn = TURN_DEG * smooth(t, TURN_START, TURN_END)
        # 원래 이동은 돌린 몸 방향으로 따라 돌리고, 더하는 전진은 그 순간 몸이 보는 쪽(+X를 루트가 돈 만큼 돌린 방향)으로 둔다.
        step = rotate_z(keys[i].translation - keys[i - 1].translation, turn)
        push = forward * (smooth(t, FORWARD_START, FORWARD_END) - smooth(length * (i - 1) / (n - 1), FORWARD_START, FORWARD_END))
        step += rotate_z(u.Vector(push, 0.0, 0.0), yaws[i] - yaws[0] + turn)
        pos.append(pos[-1] + step)
        rot.append(yaw_quat(turn) * keys[i].rotation)
        scl.append(keys[i].scale3d)
    bones = [str(b) for b in AL.get_animation_track_names(anim)]
    controller = anim.get_editor_property('controller')
    controller.open_bracket('Bite 무는 동안 몸 방향·전진', False)
    try:
        assert controller.set_bone_track_keys('root', pos, rot, scl, False)
    finally:
        controller.close_bracket(False)
    assert A.save_loaded_asset(anim, False)
    end = pos[-1] - pos[0]
    LOG('%s keys %d root end (%.1f, %.1f) cm, yaw %.1f -> %.1f' % (anim.get_name(), n, end.x * MESH_SCALE, end.y * MESH_SCALE,
                                                                  yaws[-1] - yaws[0], (yaws[-1] - yaws[0]) + TURN_DEG))
    assert 'root' in bones


def build_snap_fx():
    mats = HEUK + 'VFX/Materials/'
    ns = FX.build_hit_surface_system(SNAP_FX, u.load_asset(mats + 'M_Heukgwan_Strand'), u.load_asset(mats + 'M_Heukgwan_DustGrain'),
                                     u.LinearColor(6.0, 1.1, 0.25, 1.0), u.LinearColor(0.06, 0.035, 0.03, 1.0),
                                     18, 6, 1100.0, 9.0, 6, 0.5, False)
    assert ns
    signal = u.load_asset('/Game/Knight/Creatures/Shared/Effects/NET_Monster_Signal')
    for name, quality, scales in (('Glow', 0, (0.65, 0.82, 0.92, 1.0)), ('Chips', 1, (0.0, 0.60, 0.85, 1.0)), ('Linger', 2, (0.0, 0.0, 0.75, 1.0))):
        assert FX.configure_emitter_scalability(ns, signal, name, quality, *scales), name
    assert A.save_loaded_asset(ns, False)
    LOG('built ' + SNAP_FX)
    return ns


def edit_montage(snap):
    m = u.load_asset(MONTAGE)
    traces = []
    for e in AL.get_animation_notify_events(m):
        state = e.get_editor_property('notify_state_class')
        if state and state.get_class().get_name() == 'knightAnimNotifyState_MeleeTrace':
            traces.append(state)
    assert len(traces) == 2, len(traces)
    # 목~머리 판정은 송곳니 사이로 바꾼다: 휘두르는 목이 아니라 닫히는 입에 맞아야 물린 것이다.
    for state, (start, end, radius) in zip(traces, (('head', 'jaw', 200.0), ('BiteFang_Upper', 'BiteFang_Lower', 160.0))):
        params = state.get_editor_property('trace_params')
        params.set_editor_property('start_socket', start)
        params.set_editor_property('end_socket', end)
        params.set_editor_property('radius', radius)
        state.set_editor_property('trace_params', params)
        assert E.set_notify_state_range(m, state, HIT_START, HIT_END - HIT_START)
    niagara = u.AnimNotify_PlayNiagaraEffect.static_class()
    E.remove_notifies_of_class(m, niagara)
    tracks = [str(t) for t in AL.get_animation_notify_track_names(m)]
    if 'FX' not in tracks:
        AL.add_animation_notify_track(m, 'FX')
    fx = AL.add_animation_notify_event(m, 'FX', SNAP_TIME, niagara)
    fx.set_editor_property('template', snap)
    fx.set_editor_property('socket_name', 'mouth')
    fx.set_editor_property('attached', False)
    # 효과의 +Z(튀는 방향)를 입 소켓의 +X(입이 향한 쪽)로.
    fx.set_editor_property('rotation_offset', u.Rotator(roll=0.0, pitch=-90.0, yaw=0.0))
    for line in E.describe_notifies(m):
        LOG('  ' + line)
    assert A.save_asset(MONTAGE, False)


for path in ANIMS:
    bake_root(path)
edit_montage(build_snap_fx())
