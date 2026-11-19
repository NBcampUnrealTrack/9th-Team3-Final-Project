"""Author per-boss entrance tracks with the editor, preserving source animations/maps/combat rules."""
import unreal, re, json, pathlib, sys

sys.path.insert(0, str(pathlib.Path(unreal.Paths.project_dir()).resolve() / 'Tools/Editor'))
from heukgwan_intro_gaze import bake_gaze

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
        a, b, c = (get_world(bone) for bone in (upper, lower, end))
        ap, bp, cp = a.translation, b.translation, c.translation
        knee, ankle = unreal.AnimGraphLibrary.two_bone_ik(ap, bp, cp, bp, cp + delta * weight)
        a.rotation = unreal.MathLibrary.quat_find_between_vectors(bp - ap, knee - ap) * a.rotation
        b.rotation = unreal.MathLibrary.quat_find_between_vectors(cp - bp, ankle - knee) * b.rotation
        b.translation, c.translation = knee, ankle
        for name, child, base in ((upper, a, get_world(parent)), (lower, b, a), (end, c, b)):
            local[name.casefold()] = unreal.MathLibrary.make_relative_transform(child, base)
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

    # Each foot touches down separately. Anchor to its own grounded pose, in the in-place root frame.
    plants = []
    for side in ('L', 'R'):
        for chain, contact in [(('pelvis', 'thigh', 'shin', 'hock', 'hind_toe_01_02'), 5.375 if side == 'L' else 5.4375),
                               (('scapula', 'upperarm', 'forearm', 'front_paw', 'front_toe_01_02'), 5.75 if side == 'L' else 5.66)]:
            names = [bone if bone == 'pelvis' else bone + '_' + side for bone in chain]
            # The right foreleg reaches full extension on impact; retain its contact footprint there.
            anchor_time = contact if names[-1] == 'front_toe_01_02_R' else length
            anchor_pose = sample(10.0 + 1/12 + anchor_time - splice)
            positions = [poses.get_bone_pose(anchor_pose, bone, unreal.AnimPoseSpaces.WORLD).translation
                         for bone in (names[-1], 'root')]
            plants.append((names, contact, positions[0] - positions[1]))

    bones = unreal.AnimationLibrary.get_animation_track_names(source)
    tracks = {str(bone): ([], [], []) for bone in bones}
    for frame in range(round(fps * length) + 1):
        t = frame / fps
        since_splice = t - splice
        takeoff = sample(0.85 + t) if since_splice < 0.30 else None
        landing = sample(10.0 + 1/12 + since_splice) if since_splice >= 0 else None
        blend = max(0.0, min(1.0, since_splice / 0.30))
        blend = blend * blend * (3.0 - 2.0 * blend)
        leg_keys = planted_leg_keys(landing, t, plants) if t > plants[0][1] - .24 else {}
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
                translation = unreal.Vector(0, 0, translation.z)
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

out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
folder='/Game/Knight/Cinematics/Intros'
unreal.EditorAssetLibrary.make_directory(folder)
profiles = [
    dict(boss='Janyeol',idle='Animations/V2/AN_Janyeol_V2_015_idle',walk='Animations/V2/AN_Janyeol_V2_030_walk_forward',
         roar='Animations/V2/AN_Janyeol_V2_001_alarm',sound='Sounds/S_Janyeol_Roar_Engage',start=5.3,rate=.8966666,delay=.25,stride=864.,cycles=1.5,
         close=(1500,850,150),wide=(2600,1100,250),low=(2500,1000,-60)),
    dict(boss='Janhyang',idle='Animations/States/AN_Janhyang_V2_023_idle',walk='Animations/Locomotion/AN_Janhyang_V2_045_walk_forward',
         roar='Animations/Attacks/AN_Janhyang_V2_017_sonic_wave',sound='Sounds/S_Janhyang_Roar_Encounter',start=0,rate=1.5,delay=.6,stride=142.,cycles=2.,
         close=(900,500,80),wide=(1900,700,180),low=(1850,650,-60)),
    dict(boss='Heukgwan',idle='Animations/AN_Heukgwan_Stand',walk='Animations/Locomotion/AN_Heukgwan_Walk_Stride',
         roar='Animations/RootMotion/AN_Heukgwan_Equip_RM',sound='Sounds/S_Heukgwan_Roar_Encounter',start=5.75,rate=1.60,delay=.24,stride=770.,cycles=1.,
         close=(2450,1250,320),wide=(6400,2800,1500),low=(2300,1050,180))]
report=[]
if '-HeukgwanGazeOnly' in unreal.SystemLibrary.get_command_line():
    heukgwan = '/Game/Knight/Creatures/Heukgwan/Animations/'
    for source, target, landing in [('Smoothed/AN_Heukgwan_Skill11_Fly', 'JumpLanding', True),
                                    ('RootMotion/AN_Heukgwan_Equip_RM', 'Roar', False)]:
        seq = unreal.load_asset(folder+'/AN_Intro_Heukgwan_'+target)
        bake_gaze(unreal.load_asset(heukgwan+source), seq, landing)
        report.append({'sequence': seq.get_path_name(), 'tracks': ['neck_01', 'neck_02', 'neck_03', 'head']})
    profiles = []
for i,p in enumerate(profiles,1):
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
                           focus_offset=unreal.Vector(120,0,-60) if i==1 else unreal.Vector(220,0,-80) if i==3 else unreal.Vector(0,0,0),exposure_bias=-1. if i==1 else 0.).items():
        asset.set_editor_property(prop,value)
    asset.set_editor_property('start_on_raid_ready', i in (1, 2))
    asset.set_editor_property('ground_walk', p['boss'] == 'Janyeol')
    asset.set_editor_property('visible_on_approach', True)
    if i == 3:
        flight = unreal.load_asset(root+'Animations/Smoothed/AN_Heukgwan_Skill11_Fly')
        assert flight and not flight.get_editor_property('enable_root_motion')
        jump = bake_heukgwan_jump(flight, folder+'/AN_Intro_Heukgwan_JumpLanding')
        bake_gaze(flight, jump, True)
        bake_gaze(unreal.load_asset(root+p['roar']), asset.get_editor_property('roar'), False)
        asset.set_editor_property('flight', jump)
        asset.set_editor_property('lift_off_time', 1.0)
        asset.set_editor_property('flight_duration', 4.60)
        asset.set_editor_property('jump_height', 1850.)
        # Original 12.8333s hind-toe plant, after the aerial splice.
        asset.set_editor_property('touchdown_time', 5.375)
        progress = [(0, 0, 1.15), (.18, .205, .90), (.40, .35, .70),
                    (.62, .565, 1.22), (.84, .84, 1.19), (1, 1, .52)]
        keys = [f'(Time={t},Value={u},InterpMode=RCIM_Cubic,TangentMode=RCTM_User,ArriveTangent={s},LeaveTangent={s})'
                for t, u, s in progress]
        assert unreal.knightMontageEditLibrary.import_object_property(
            asset, 'FlightProgress', '(EditorCurveData=(Keys=(' + ','.join(keys) + ')))')
        asset.set_editor_property('close_duration', 0.90)
        asset.set_editor_property('roar_duration', 3.00)
        asset.set_editor_property('return_duration', 0.65)
        # Give the spreading wings and settling feet clearance inside the existing 2.39:1 bars.
        asset.set_editor_property('field_of_view', 56.)
        asset.set_editor_property('focus_speed', 8.)
        asset.set_editor_property('use_landing_shot', True)
        asset.set_editor_property('shoulder_offset', unreal.Vector(-355.,145.,78.))
        asset.set_editor_property('shoulder_fov', 78.)
        asset.set_editor_property('roar_reframe_duration', 1.4)
        asset.set_editor_property('landing_key_offset', unreal.Vector(1050.,-1100.,750.))
        asset.set_editor_property('fill_intensity', 500.)
        asset.set_editor_property('fill_color', unreal.LinearColor(.78,.88,1.,1.))
        asset.set_editor_property('landing_shake', 10.)
        asset.set_editor_property('landing_player_distance', 1900.)
        asset.set_editor_property('landing_shake_duration', .22)
        asset.set_editor_property('landing_sound_display_delay', .050)
        asset.set_editor_property('landing_contact_bone', 'hind_toe_01_02_L')
        asset.set_editor_property('landing_dust', unreal.load_asset(root+'VFX/Systems/NS_Heukgwan_WingGustDust'))
        asset.set_editor_property('landing_dust_scale', unreal.Vector(.8,.8,.85))
        asset.set_editor_property('landing_sound', unreal.load_asset(root+'Sounds/S_Heukgwan_Landing_Thud'))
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
