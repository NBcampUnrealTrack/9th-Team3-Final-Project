"""Author the dragon entrance camera marks and the gaze in its cinematic animation copies."""
import math
import unreal


def set_entrance_camera_marks(profile):
    opening = profile.get_editor_property("opening")
    hold = 0.70
    marks = {
        "approach_spawn_distance": 350.,
        "opening_hold_time": hold,
        "close_duration": opening.get_play_length() + hold,
        "close_offset": unreal.Vector(3300., 1350., -350.),
        "wide_offset": unreal.Vector(3900., 2750., -200.),
        "field_of_view": 61.,
        "shoulder_offset": unreal.Vector(-315., 135., 100.),
        "shoulder_fov": 82.,
        "roar_eye_offset": unreal.Vector(-245., 125., 8.),
        "roar_aim_offset": unreal.Vector(300., 0., 355.),
        "roar_shot_fov": 74.,
        "roar_reframe_duration": .62,
        "return_duration": .80,
        "perch_dust": unreal.load_asset("/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_FootDust"),
        "landing_drift": unreal.load_asset("/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_WindHitDust"),
        "landing_ground_material": unreal.load_asset("/Game/Knight/Cinematics/Intros/M_Intro_Heukgwan_LandingFront"),
        "landing_dust_scale": unreal.Vector(.54, .54, .43),
        "fill_color": unreal.LinearColor(.91, .81, 1., 1.),
    }
    for field, value in marks.items():
        profile.set_editor_property(field, value)


def takeoff_source_time(t):
    # Give the hind legs time to load, then play their extension in one fast beat.
    # Hermite tangents match at each key and return to native speed before the aerial splice.
    keys = ((0., 0., 1.), (.50, .47, .82), (.66, .55, .28), (.77, .58, .36),
            (.94, .885, 2.05), (1.03, 1.04, 1.1), (1.18, 1.18, 1.))
    for (a, x, m), (b, y, n) in zip(keys, keys[1:]):
        if t <= b:
            u = (t-a)/(b-a)
            return .85 + (1-u)**2*((1+2*u)*x + u*(b-a)*m) + u*u*((3-2*u)*y + (u-1)*(b-a)*n)
    return .85+t


def bake_gaze(source, destination, landing):
    poses = unreal.AnimPoseExtensions
    mathlib = unreal.MathLibrary
    options = unreal.AnimPoseEvaluationOptions()
    source_pose = lambda t: poses.get_anim_pose_at_time(source, t, options)
    world = lambda pose, bone: poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD)
    local = lambda pose, bone: poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.LOCAL)
    chain = ('neck_01', 'neck_02', 'neck_03', 'head')
    fractions = (.24, .30, .29, .17)
    # Centroid of the central 25 upper-muzzle vertices on SK_Heukgwan (>=80% head weight).
    muzzle = unreal.Vector(.153791, -.239060, 24.094702)
    ref = poses.get_ref_bone_pose(source_pose(0.), 'head', unreal.AnimPoseSpaces.WORLD)
    vertical = unreal.Vector(0., 0., 1.)
    up = mathlib.quat_unrotate_vector(ref.rotation, vertical)
    local_frame = mathlib.conv_rotator_to_quaternion(mathlib.make_rot_from_xz(muzzle, up))
    nose_to_bone = mathlib.quat_inversed(local_frame)
    identity = unreal.Quat(0, 0, 0, 1)
    first_root = world(source_pose(0.), 'root').rotation
    tracks = {bone: ([], [], []) for bone in chain}
    frames = unreal.AnimationLibrary.get_num_frames(destination)
    length = destination.get_play_length()

    def ramp(t, start, end):
        u = min(1., max(0., (t-start) / (end-start)))
        return u*u*(3.-2.*u)

    for index in range(frames+1):
        t = length * index / frames
        if landing:
            # Use the exact splice from bake_heukgwan_jump, even when rebaking over an existing edit.
            blend = ramp(t, 2.625, 2.925)
            pose = source_pose(takeoff_source_time(t) if blend < 1. else 10.+1./12.+t-2.625)
            next_pose = source_pose(10.+1./12.+t-2.625) if 0. < blend < 1. else None
            weight = ramp(t, 3.90, 5.20)
        else:
            pose = source_pose(t)
            next_pose = None
            weight = ramp(t, 4.65, 5.65) * (1. - ramp(t, 10.65, 11.85))
        keys = [local(pose, bone) for bone in chain]
        if next_pose:
            keys = [mathlib.t_lerp(key, local(next_pose, bone), blend) for key, bone in zip(keys, chain)]
        if weight > 0.:
            absolute = [world(pose, bone) for bone in chain]
            root = world(pose, 'root')
            # The intro roar locks to its first root. Its combat source carries an animated turn.
            to_locked = identity if landing else first_root * mathlib.quat_inversed(root.rotation)
            head = absolute[-1]
            neck_start = mathlib.quat_rotate_vector(to_locked, absolute[0].translation-root.translation)
            head_rot = to_locked * head.rotation
            bone_positions = [mathlib.quat_rotate_vector(to_locked, b.translation-root.translation) for b in absolute]
            # Player eyes at the nominal 19 m encounter distance. Sequence-local mesh scale is 12.
            # Preserve a small amount of the shout's authored accent without aiming away from the player.
            original_forward = mathlib.quat_rotate_vector(head_rot, muzzle)
            lateral = 2.0 * math.tanh(original_forward.y/12.)
            lift = 2.8 * math.tanh(original_forward.z/12.)
            target = unreal.Vector(1900./12., lateral, 135./12.+lift-root.translation.z)
            aim_origin = bone_positions[-1]
            for _ in range(2):
                aim = target - aim_origin
                aim_rot = mathlib.conv_rotator_to_quaternion(mathlib.make_rot_from_xz(aim, vertical))
                correction = aim_rot * nose_to_bone * mathlib.quat_inversed(head_rot)
                # Distributing the rotation also moves the head pivot. Refine the aim using that new position.
                aim_origin = neck_start
                cumulative = 0.
                for i in range(len(chain)-1):
                    cumulative += fractions[i]
                    part = mathlib.quat_slerp(identity, correction, weight*cumulative)
                    aim_origin += mathlib.quat_rotate_vector(part, bone_positions[i+1]-bone_positions[i])
            for i, key in enumerate(keys):
                parent = to_locked * absolute[i].rotation * mathlib.quat_inversed(key.rotation)
                share = mathlib.quat_slerp(identity, correction, weight*fractions[i])
                key.rotation = mathlib.quat_inversed(parent) * share * parent * key.rotation
        for name, key in zip(chain, keys):
            trans, rots, scales = tracks[name]
            trans.append(key.translation)
            rots.append(key.rotation)
            scales.append(key.scale3d)

    controller = destination.get_editor_property('controller')
    if not controller:
        controller = unreal.AnimDataController()
        controller.set_model(destination.get_editor_property('data_model'))
    controller.open_bracket('Author player-facing landing and roar', False)
    try:
        for name in chain:
            assert controller.set_bone_track_keys(name, *tracks[name], False), name
    finally:
        controller.close_bracket(False)
    assert unreal.EditorAssetLibrary.save_loaded_asset(destination, False), destination.get_path_name()
