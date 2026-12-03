"""Author per-boss entrance tracks with the editor, preserving source animations/maps/combat rules."""
import unreal, re, json, pathlib, sys

sys.path.insert(0, str(pathlib.Path(unreal.Paths.project_dir()).resolve() / 'Tools/Editor'))
from heukgwan_intro_gaze import bake_gaze, takeoff_source_time, set_entrance_camera_marks

def heukgwan_legs():
    for side in ('L', 'R'):
        yield ('pelvis', 'thigh_'+side, 'shin_'+side, 'hock_'+side, 'hind_toe_01_02_'+side)
        yield tuple(bone+'_'+side for bone in ('scapula', 'upperarm', 'forearm', 'front_paw', 'front_toe_01_02'))

def pin_leg(pose, names, delta, local, preserve_bend=False):
    parent, upper, lower, end, _ = names
    world = lambda bone: unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD)
    a, b, c = (world(bone) for bone in (upper, lower, end))
    ap, bp, cp = a.translation, b.translation, c.translation
    target = cp + delta
    pole = bp
    if preserve_bend:
        # Carry the authored bend plane along with the ankle target. Projecting the
        # original elbow onto the new aim can flip it as the shoulder moves over the paw.
        turn = unreal.MathLibrary.quat_find_between_vectors(cp - ap, target - ap)
        pole = ap + unreal.MathLibrary.quat_rotate_vector(turn, bp - ap)
    knee, ankle = unreal.AnimGraphLibrary.two_bone_ik(ap, bp, cp, pole, target)
    a.rotation = unreal.MathLibrary.quat_find_between_vectors(bp - ap, knee - ap) * a.rotation
    b.rotation = unreal.MathLibrary.quat_find_between_vectors(cp - bp, ankle - knee) * b.rotation
    b.translation, c.translation = knee, ankle
    for name, child, base in ((upper, a, world(parent)), (lower, b, a), (end, c, b)):
        local[name.casefold()] = unreal.MathLibrary.make_relative_transform(child, base)

def planted_leg_keys(pose, t, plants):
    """Bake planar sole locks into the landing pose. Keep paw rotation, vertical compression and original bone lengths."""
    get_world = lambda bone: unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD)
    root = get_world('root').translation
    local = {}
    for (parent, upper, lower, end, toe), contact, anchor in plants:
        # Move toward the plant while the foot is still airborne.
        weight = max(0., min(1., (t - contact + .24) / .24))
        if weight <= 0.:
            continue
        weight = weight * weight * (3. - 2. * weight)
        delta = anchor - (get_world(toe).translation - root)
        delta.z = 0.
        pin_leg(pose, (parent, upper, lower, end, toe), delta * weight, local, preserve_bend=True)
    return local

def bake_heukgwan_jump(source, destination):
    # Two excerpts from Skill11_Fly, in presentation seconds. Blend the wing poses across the aerial cut.
    fps = 96  # Native frame rate of the smoothed Skill 11 track.
    splice = 2.625
    length = 6.25
    poses = unreal.AnimPoseExtensions
    options = unreal.AnimPoseEvaluationOptions()
    def sample(time):
        return poses.get_anim_pose_at_time(source, time, options)
    def world(pose, bone):
        return poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation
    def ramp(value):
        u = min(1., max(0., value))
        return u*u*(3.-2.*u)

    # Clearance of the animated sole patches above the actual L_Raid03 stair treads, in cm
    # at the boss's 12x world scale. The last hind paw rolls onto its toes during extension.
    # Times are relative to the start of the Skill 11 excerpt.
    tread_drop_cm = {
        'hind_toe_01_02_L': ((.68, 62.), (.885, 46.), (.99, 24.)),
        'hind_toe_01_02_R': ((.68, 51.), (.885, 56.)),
        'front_toe_01_02_L': ((.68, 31.5), (.885, 0.)),
        'front_toe_01_02_R': ((.68, 0.),),
    }
    def sole_drop(toe, t):
        samples = tread_drop_cm[toe]
        for (a, low), (b, high) in zip(samples, samples[1:]):
            if t <= b:
                return (low + (high-low)*ramp((t-a)/(b-a))) / 12.
        return samples[-1][1] / 12.

    # Each foot touches down separately. Anchor to its own grounded pose, in the in-place root frame.
    plants = []
    supports = []
    for side in ('L', 'R'):
        for chain, contact in [(('pelvis', 'thigh', 'shin', 'hock', 'hind_toe_01_02'), 5.375 if side == 'L' else 5.4375),
                               (('scapula', 'upperarm', 'forearm', 'front_paw', 'front_toe_01_02'), 5.75 if side == 'L' else 5.66)]:
            names = [bone if bone == 'pelvis' else bone + '_' + side for bone in chain]
            # The right foreleg reaches full extension on impact; retain its contact footprint there.
            anchor_time = contact if names[-1] == 'front_toe_01_02_R' else length
            anchor_pose = sample(10.0 + 1/12 + anchor_time - splice)
            positions = [poses.get_bone_pose(anchor_pose, bone, unreal.AnimPoseSpaces.WORLD).translation
                         for bone in (names[-1], 'root')]
            footprint = positions[0] - positions[1]
            if names[-1] == 'front_toe_01_02_R':
                # Keep this footprint within reach throughout the airborne approach.
                # The original contact point briefly overextends the foreleg before it settles.
                footprint -= unreal.Vector(3.5, 2.25, 0.)
            plants.append((names, contact, footprint))
            # Four different release beats. The left hind toes remain on the tread
            # through the last extension, so the capsule's first airborne sample lifts them.
            is_hind = names[0] == 'pelvis'
            # The final left-toe footprint must remain within reach at full extension.
            foot_time = (.91 if side == 'L' else .80) if is_hind else .42
            planted = sample(.85 + foot_time)
            anchor = world(planted, names[-1]) - world(planted, 'root')
            anchor.z = world(sample(.85), names[-1]).z
            release = (1. if side == 'L' else .945) if is_hind else (.81 if side == 'L' else .72)
            supports.append((names, anchor, release))

    bones = unreal.AnimationLibrary.get_animation_track_names(source)
    tracks = {str(bone): ([], [], []) for bone in bones}
    for frame in range(round(fps * length) + 1):
        t = frame / fps
        since_splice = t - splice
        takeoff = sample(takeoff_source_time(t)) if since_splice < 0.30 else None
        landing = sample(10.0 + 1/12 + since_splice) if since_splice >= 0 else None
        blend = max(0.0, min(1.0, since_splice / 0.30))
        blend = blend * blend * (3.0 - 2.0 * blend)
        leg_keys = planted_leg_keys(landing, t, plants) if t > plants[0][1] - .24 else {}
        # Keep the targets inside the extended legs' reach, then give the body back to
        # the airborne motion. Root/capsule flight still starts at the precise toe-off.
        stance_lowering = (55./12.) * ramp(t/.36) * (1.-ramp((t-1.)/.16))
        if 0. < t < 1.18:
            for names, anchor, release in supports:
                weight = ramp(t/.36) * (1.-ramp((t-release)/.16))
                if weight:
                    delta = anchor - (world(takeoff, names[-1]) - world(takeoff, 'root'))
                    delta.z += 55./12. - sole_drop(names[-1], t)
                    pin_leg(takeoff, names, delta * weight, leg_keys)
        for bone in bones:
            key = str(bone).casefold()
            if key in leg_keys:
                pose = leg_keys.pop(key)
            else:
                pose = poses.get_bone_pose(landing if takeoff is None else takeoff, bone, unreal.AnimPoseSpaces.LOCAL)
            if takeoff is not None and landing is not None:
                target = poses.get_bone_pose(landing, bone, unreal.AnimPoseSpaces.LOCAL)
                pose = unreal.MathLibrary.t_lerp(pose, target, blend)
            pos, rot, scale = tracks[str(bone)]
            translation = pose.translation
            if str(bone) == 'root':
                # The capsule owns horizontal travel. Retain the pose's vertical lift until the toes plant.
                translation = unreal.Vector(0, 0, translation.z - stance_lowering)
            pos.append(translation)
            rot.append(pose.rotation)
            scale.append(pose.scale3d)
        assert not leg_keys, f'Missing landing bone tracks: {list(leg_keys)}'

    assets = unreal.EditorAssetLibrary
    sequence = assets.load_asset(destination) if assets.does_asset_exist(destination) else assets.duplicate_asset(source.get_path_name(), destination)
    controller = sequence.get_editor_property('controller')
    if not controller:
        controller = unreal.AnimDataController()
        controller.set_model(sequence.get_editor_property('data_model'))
    controller.open_bracket('Bake cinematic jump and landing', False)
    try:
        controller.set_frame_rate(unreal.FrameRate(fps, 1), False)
        controller.set_number_of_frames(unreal.FrameNumber(round(fps * length)), False)
        for bone in bones:
            assert controller.set_bone_track_keys(bone, *tracks[str(bone)], False), str(bone)
    finally:
        controller.close_bracket(False)
    unreal.AnimationLibrary.remove_all_animation_notify_tracks(sequence)
    assert not unreal.AnimationLibrary.get_animation_notify_events(sequence)
    assert assets.save_loaded_asset(sequence, False)
    return sequence


def bake_heukgwan_roar_plants(source, roar, flight, start):
    # Match the landing footprints at the cut. The two forepaws then follow
    # their separately authored lifts into the roar, followed by the hind legs.
    release = {'front_toe_01_02_R': (.22, .43), 'front_toe_01_02_L': (.33, .57),
               'hind_toe_01_02_L': (.37, .73), 'hind_toe_01_02_R': (.37, .73)}
    poses = unreal.AnimPoseExtensions
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('incorporate_root_motion_into_pose', False)
    options.set_editor_property('extract_root_motion', True)
    end = poses.get_anim_pose_at_time(flight, flight.get_play_length(), options)
    world = lambda pose, bone: poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD)
    legs = list(heukgwan_legs())
    feet = {leg[-1]: world(end, leg[-1]).translation for leg in legs}
    tracks = {bone: ([], [], []) for leg in legs for bone in leg[1:4]}
    frames = unreal.AnimationLibrary.get_num_frames(roar)
    length = roar.get_play_length()
    assert unreal.AnimationLibrary.get_num_frames(source) == frames and abs(source.get_play_length()-length) < .001
    reference = poses.get_anim_pose_at_time(source, start, options)
    current = poses.get_anim_pose_at_time(roar, start, options)
    for bone in ('root', 'pelvis'):
        assert (world(current, bone).translation - world(reference, bone).translation).length() < .001
    for frame in range(frames+1):
        t = frame * length / frames
        pose = poses.get_anim_pose_at_time(source, t, options)
        locked = {}
        for leg in legs:
            toe = leg[-1]
            begin, done = release[toe]
            # Include the preceding key so an interpolated first roar sample is also locked.
            if start - length / frames <= t < start + done:
                u = min(1., max(0., (t - start - begin) / (done - begin)))
                delta = feet[toe] - world(pose, toe).translation
                delta.z = 0.
                pin_leg(pose, leg, delta * (1. - u*u*(3. - 2.*u)), locked, preserve_bend=True)
        for bone, (positions, rotations, scales) in tracks.items():
            key = locked.get(bone.casefold())
            if key is None:
                key = poses.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.LOCAL)
            positions.append(key.translation)
            rotations.append(key.rotation)
            scales.append(key.scale3d)
    controller = roar.get_editor_property('controller')
    controller.open_bracket('Keep landed paws stable entering the cinematic roar', False)
    try:
        for bone, keys in tracks.items():
            assert controller.set_bone_track_keys(bone, *keys, False), bone
    finally:
        controller.close_bracket(False)
    assert unreal.EditorAssetLibrary.save_loaded_asset(roar, False)


def author_heukgwan_takeoff(profile):
    source = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly')
    assert source and not source.get_editor_property('enable_root_motion')
    jump = bake_heukgwan_jump(source, '/Game/Knight/Cinematics/Intros/AN_Intro_Heukgwan_JumpLanding')
    bake_gaze(source, jump, True)
    profile.set_editor_property('flight', jump)
    profile.set_editor_property('wide_offset', unreal.Vector(3100., 4300., 650.))
    # Front-load vertical travel at toe-off. Positive matched tangents carry the
    # crest into the shoulder shot without a stop; descent retains its acceleration.
    progress = [(0., 0., 2.25), (.08, .146, 1.52), (.18, .256, .84), (.29, .331, .61),
                (.40, .405, .77), (.62, .585, 1.10), (.84, .84, 1.18), (1., 1., .52)]
    keys = [f'(Time={t},Value={u},InterpMode=RCIM_Cubic,TangentMode=RCTM_User,ArriveTangent={s},LeaveTangent={s})'
            for t, u, s in progress]
    assert unreal.knightMontageEditLibrary.import_object_property(
        profile, 'FlightProgress', '(EditorCurveData=(Keys=(' + ','.join(keys) + ')))')


def bind_heukgwan_return_pose(profile):
    # The opening uses its own clip. During camera handoff the boss is in combat stance:
    # use the very same neutral clip that the restored locomotion graph will evaluate.
    locomotion = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/Animations/Locomotion/BS_Heukgwan_Locomotion')
    samples = locomotion.get_editor_property('sample_data')
    neutral = [s.get_editor_property('animation') for s in samples
               if s.get_editor_property('sample_value').length() < .001]
    assert len(neutral) == 1 and neutral[0], 'Expected one zero-speed combat animation'
    profile.set_editor_property('idle', neutral[0])


def author_heukgwan_opening(profile):
    # Equip's first planted steps turn the body on the stair. Its later roar is a separate shot.
    source = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/Animations/RootMotion/AN_Heukgwan_Equip_RM')
    flight = profile.get_editor_property('flight')
    assert source and flight
    start, end = .75, 4.75
    fps = round(unreal.AnimationLibrary.get_num_frames(source) / source.get_play_length())
    frames = round((end-start)*fps)
    poses = unreal.AnimPoseExtensions
    opts = unreal.AnimPoseEvaluationOptions()
    sample = lambda seq, t: poses.get_anim_pose_at_time(seq, t, opts)
    key = lambda pose, name: poses.get_bone_pose(pose, name, unreal.AnimPoseSpaces.LOCAL)
    last = key(sample(source, end), 'root')
    launch = key(sample(flight, 0.), 'root')
    # A constant rigid rebase preserves the source's turn and footprints, ending at the launch root.
    align = launch.rotation * unreal.MathLibrary.quat_inversed(last.rotation)
    tracks = {str(bone): ([], [], []) for bone in unreal.AnimationLibrary.get_animation_track_names(source)}
    for frame in range(frames+1):
        pose = sample(source, start + frame/fps)
        for bone, (translations, rotations, scales) in tracks.items():
            tr = key(pose, bone)
            if bone == 'root':
                tr.translation = launch.translation + unreal.MathLibrary.quat_rotate_vector(align, tr.translation-last.translation)
                tr.rotation = align * tr.rotation
            translations.append(tr.translation)
            rotations.append(tr.rotation)
            scales.append(tr.scale3d)
    path = '/Game/Knight/Cinematics/Intros/AN_Intro_Heukgwan_Opening'
    assets = unreal.EditorAssetLibrary
    seq = assets.load_asset(path) if assets.does_asset_exist(path) else assets.duplicate_asset(source.get_path_name(), path)
    assert seq and seq != source
    unreal.AnimationLibrary.set_root_motion_enabled(seq, False)
    unreal.AnimationLibrary.set_is_root_motion_lock_forced(seq, False)
    unreal.AnimationLibrary.remove_all_animation_notify_tracks(seq)
    controller = seq.get_editor_property('controller')
    if not controller:
        controller = unreal.AnimDataController()
        controller.set_model(seq.get_editor_property('data_model'))
    controller.open_bracket('Bake perched encounter turn', False)
    try:
        controller.set_number_of_frames(unreal.FrameNumber(frames), False)
        for bone, values in tracks.items():
            assert controller.set_bone_track_keys(bone, *values, False), bone
    finally:
        controller.close_bracket(False)
    assert abs(seq.get_play_length() - (end-start)) < .001 and not unreal.AnimationLibrary.get_animation_notify_events(seq)
    assert assets.save_loaded_asset(seq, False)
    profile.set_editor_property('opening', seq)
    bind_heukgwan_return_pose(profile)
    profile.set_editor_property('close_duration', end-start)
    profile.set_editor_property('vertical_rise_fraction', .89)
    return {'opening': path, 'source': source.get_path_name(), 'section': [start, end], 'fps': fps,
            'duration': end-start, 'vertical_rise_fraction': .89}

out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
folder='/Game/Knight/Cinematics/Intros'
unreal.EditorAssetLibrary.make_directory(folder)
profiles = [
    dict(boss='Janyeol',idle='Animations/V2/AN_Janyeol_V2_015_idle',walk='Animations/V2/AN_Janyeol_V2_030_walk_forward',
         roar='Animations/V2/AN_Janyeol_V2_001_alarm',sound='Sounds/S_Janyeol_Roar_Engage',start=5.16,rate=.78,delay=(5.90-5.16)/.78,stride=864.,cycles=1.,
         close=(1480,-1420,-130),wide=(1160,-1930,125),low=(980,-2080,130)),
    dict(boss='Janhyang',idle='Animations/States/AN_Janhyang_V2_023_idle',walk='Animations/Locomotion/AN_Janhyang_V2_045_walk_forward',
         roar='Animations/Attacks/AN_Janhyang_V2_017_sonic_wave',sound='Sounds/S_Janhyang_Roar_Encounter',start=0,rate=1.5,delay=.6,stride=142.,cycles=2.,
         close=(900,500,80),wide=(1900,700,180),low=(1850,650,-60)),
    dict(boss='Heukgwan',idle='Animations/AN_Heukgwan_Stand',walk='Animations/Locomotion/AN_Heukgwan_Walk_Stride',
         roar='Animations/RootMotion/AN_Heukgwan_Equip_RM',sound='Sounds/S_Heukgwan_Roar_Encounter',start=5.75,rate=1.60,delay=.24,stride=770.,cycles=1.,
         close=(2450,1250,320),wide=(6400,2800,1500),low=(2300,1050,180))]
report=[]
if '-HeukgwanLandingOnly' in unreal.SystemLibrary.get_command_line():
    profile = unreal.load_asset(folder+'/DA_Intro_Heukgwan')
    flight = profile.get_editor_property('flight')
    source = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly')
    assert flight.get_path_name() == folder+'/AN_Intro_Heukgwan_JumpLanding.AN_Intro_Heukgwan_JumpLanding'
    bake_heukgwan_jump(source, folder+'/AN_Intro_Heukgwan_JumpLanding')
    bake_gaze(source, flight, True)
    roar = profile.get_editor_property('roar')
    equip = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/Animations/RootMotion/AN_Heukgwan_Equip_RM')
    bake_heukgwan_roar_plants(equip, roar, flight, profile.get_editor_property('roar_start_time'))
    report.append({'flight': flight.get_path_name(), 'roar': roar.get_path_name()})
    profiles = []
if '-HeukgwanTakeoffOnly' in unreal.SystemLibrary.get_command_line():
    profile = unreal.load_asset(folder+'/DA_Intro_Heukgwan')
    author_heukgwan_takeoff(profile)
    bind_heukgwan_return_pose(profile)
    assert unreal.EditorAssetLibrary.save_loaded_asset(profile, False)
    report.append(dict(flight=profile.get_editor_property('flight').get_path_name(),
                       return_pose=profile.get_editor_property('idle').get_path_name()))
    profiles = []
if '-HeukgwanOpeningOnly' in unreal.SystemLibrary.get_command_line():
    profile = unreal.load_asset(folder+'/DA_Intro_Heukgwan')
    report.append(author_heukgwan_opening(profile))
    set_entrance_camera_marks(profile)
    assert unreal.EditorAssetLibrary.save_loaded_asset(profile, False)
    profiles = []
if '-HeukgwanGazeOnly' in unreal.SystemLibrary.get_command_line():
    heukgwan = '/Game/Knight/Creatures/Heukgwan/Animations/'
    for source, target, landing in [('Smoothed/AN_Heukgwan_Skill11_Fly', 'JumpLanding', True),
                                    ('RootMotion/AN_Heukgwan_Equip_RM', 'Roar', False)]:
        seq = unreal.load_asset(folder+'/AN_Intro_Heukgwan_'+target)
        bake_gaze(unreal.load_asset(heukgwan+source), seq, landing)
        report.append({'sequence': seq.get_path_name(), 'tracks': ['neck_01', 'neck_02', 'neck_03', 'head']})
    profiles = []
for i,p in enumerate(profiles,1):
    if '-JanyeolDirectionOnly' in unreal.SystemLibrary.get_command_line() and i != 1:
        continue
    choice = re.search(r'-BossIntroProfile=([123,]+)', unreal.SystemLibrary.get_command_line())
    if choice and str(i) not in choice.group(1).split(','):
        continue
    root='/Game/Knight/Creatures/'+p['boss']+'/'
    path=folder+'/DA_Intro_'+p['boss']
    asset=unreal.load_asset(path)
    if not asset:
        factory=unreal.DataAssetFactory()
        factory.set_editor_property('data_asset_class',unreal.knightRaidIntroDefinition)
        asset=unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_Intro_'+p['boss'],folder,unreal.knightRaidIntroDefinition,factory)
    for prop in ('idle','walk','roar'):
        source=unreal.load_asset(root+p[prop])
        assert source,root+p[prop]
        # Dedicated pose-only copies: lock source root translation without changing any combat animation.
        target=folder+'/AN_Intro_'+p['boss']+'_'+prop.title()
        anim=unreal.load_asset(target)
        if not anim:
            anim=unreal.EditorAssetLibrary.duplicate_asset(root+p[prop],target)
            unreal.AnimationLibrary.set_root_motion_enabled(anim,False)
            unreal.AnimationLibrary.set_is_root_motion_lock_forced(anim,True)
            unreal.EditorAssetLibrary.save_loaded_asset(anim)
        asset.set_editor_property(prop,anim)
    for prop,value in dict(head_bone='head',close_duration=2.,walk_duration=3.,roar_duration=2.5,return_duration=.5,
                           walk_cycles=p['cycles'],stride_distance=p['stride'],roar_start_time=p['start'],roar_play_rate=p['rate'],sound_delay=p['delay'],
                           close_offset=unreal.Vector(*p['close']),wide_offset=unreal.Vector(*p['wide']),roar_offset=unreal.Vector(*p['low']),
                           roar_sound=unreal.load_asset(root+p['sound']),field_of_view=45.,fill_intensity=200. if i==2 else 0.,
                           fill_color=unreal.LinearColor(.7,.82,1.,1.) if i==2 else unreal.LinearColor(1.,.88,.72,1.),
                           focus_offset=unreal.Vector(120,0,80) if i==1 else unreal.Vector(220,0,-80) if i==3 else unreal.Vector(0,0,0),exposure_bias=-1. if i==1 else 0.).items():
        asset.set_editor_property(prop,value)
    asset.set_editor_property('start_on_raid_ready', i in (1, 2))
    asset.set_editor_property('ground_walk', p['boss'] == 'Janyeol')
    asset.set_editor_property('visible_on_approach', True)
    if i == 1:
        sand = folder+'/NS_Intro_Janyeol_FootSand'
        if not unreal.EditorAssetLibrary.does_asset_exist(sand):
            dust = unreal.load_asset('/Game/Knight/Abilities/Cues/M_Knight_Dust')
            system = unreal.knightMonsterFXBuilder.build_foot_dust_system(
                sand, dust, 140., unreal.LinearColor(.52, .39, .26, .75))
            assert system and unreal.EditorAssetLibrary.save_loaded_asset(system), sand
        for key, value in dict(close_duration=1.8, walk_duration=2.65, roar_duration=3.8,
                               return_duration=.8, field_of_view=56., roar_shake=5.).items():
            asset.set_editor_property(key, value)
        for key, path in dict(roar_flame=root+'VFX/Systems/NS_Janyeol_Breath',
                              roar_heat=root+'VFX/Systems/NS_Janyeol_BreathHeat',
                              roar_flame_sound=root+'Sounds/S_Janyeol_Breath_Fire_Loop',
                              step_dust=sand,
                              step_sound=root+'Sounds/SC_Janyeol_Footstep').items():
            effect = unreal.load_asset(path)
            assert effect, path
            asset.set_editor_property(key, effect)
    if i == 3:
        author_heukgwan_takeoff(asset)
        bake_gaze(unreal.load_asset(root+p['roar']), asset.get_editor_property('roar'), False)
        asset.set_editor_property('lift_off_time', 1.0)
        asset.set_editor_property('flight_duration', 4.60)
        asset.set_editor_property('jump_height', 1850.)
        # Original 12.8333s hind-toe plant, after the aerial splice.
        asset.set_editor_property('touchdown_time', 5.375)
        author_heukgwan_opening(asset)
        asset.set_editor_property('roar_duration', 3.00)
        asset.set_editor_property('return_duration', 0.65)
        # Give the spreading wings and settling feet clearance inside the existing 2.39:1 bars.
        asset.set_editor_property('field_of_view', 56.)
        asset.set_editor_property('focus_speed', 8.)
        asset.set_editor_property('use_landing_shot', True)
        asset.set_editor_property('shoulder_offset', unreal.Vector(-355.,145.,78.))
        asset.set_editor_property('shoulder_fov', 78.)
        asset.set_editor_property('roar_aim_offset', unreal.Vector(300., 0., 345.))
        asset.set_editor_property('roar_shot_fov', 80.)
        asset.set_editor_property('roar_reframe_duration', .48)
        asset.set_editor_property('landing_key_offset', unreal.Vector(1050.,-1100.,750.))
        asset.set_editor_property('fill_intensity', 500.)
        asset.set_editor_property('fill_color', unreal.LinearColor(.78,.88,1.,1.))
        asset.set_editor_property('landing_shake', 7.)
        asset.set_editor_property('landing_player_distance', 1900.)
        asset.set_editor_property('landing_shake_duration', .22)
        asset.set_editor_property('landing_sole_offset', unreal.Vector(-1.992, .260, .326))
        asset.set_editor_property('landing_contact_bone', 'hind_toe_01_02_L')
        asset.set_editor_property('landing_dust', unreal.load_asset(root+'VFX/Systems/NS_Heukgwan_WingGustDust'))
        asset.set_editor_property('landing_dust_scale', unreal.Vector(.8,.8,.85))
        asset.set_editor_property('landing_sound', unreal.load_asset(root+'Sounds/S_Heukgwan_Landing_Thud'))
        bake_heukgwan_roar_plants(unreal.load_asset(root+p['roar']), asset.get_editor_property('roar'),
                                  asset.get_editor_property('flight'), asset.get_editor_property('roar_start_time'))
        set_entrance_camera_marks(asset)
    if p['boss'] == 'Janhyang':
        from janhyang_intro_waterpass import author_janhyang_water_pass
        author_janhyang_water_pass(asset)
    assert asset.get_editor_property('roar_sound'),p['sound']
    assert unreal.EditorAssetLibrary.save_loaded_asset(asset)
    raid=unreal.load_asset('/Game/Knight/Raids/DA_RaidStage0'+str(i))
    if raid.get_editor_property('entrance') != asset:
        raid.set_editor_property('entrance',asset)
        unreal.EditorAssetLibrary.save_loaded_asset(raid)
    report.append({'profile':path,'raid':raid.get_path_name(),'source':p,
                   'sound_duration':asset.get_editor_property('roar_sound').get_editor_property('duration'),
                   'animation_lengths':{key:asset.get_editor_property(key).get_play_length() for key in ('idle','walk','roar')}})
with open(out+'/Authored.json','w',encoding='utf-8') as f:json.dump(report,f,ensure_ascii=False,indent=2)
unreal.log('BOSS_INTRO_ASSETS_SAVED')
