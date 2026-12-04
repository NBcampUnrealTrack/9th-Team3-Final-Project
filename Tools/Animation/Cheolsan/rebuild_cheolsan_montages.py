"""Rebuild the tutorial monster montages (AM_Minotaur_*) on the Cheolsan animations.

Abilities, the tutorial and tests look the montages up by name, so the assets stay and only their clips change.
Notifies (hit traces, trails, sounds, tutorial pause points, ground impacts) are moved from the old hit moments
to the Cheolsan ones with a piecewise-linear time map. Hit moments were read from hand/head speed peaks.
The old play-rate windows slowed short Minotaur clips down; the Cheolsan clips already have that pacing, so they go.
Bone names in notifies (trace sockets, effect attach points) are renamed to the Biped bones.

Note: 018/036 and 019/037 are the same motion, so Attack4 uses 019 and Attack5 chains 018 -> 019.
Run headless (pythonscript commandlet). Rerunnable only from the original montages (git checkout first).
"""
import unreal

MONT = '/Game/Knight/Creatures/Minotaur/Montages/AM_Minotaur_'
ANIM = '/Game/Knight/Creatures/Cheolsan/Animations/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanMontage| ' + str(s))

BONES = {
    'pelvis': 'Bip001-Pelvis', 'spine_01': 'Bip001-Spine', 'spine_02': 'Bip001-Spine', 'spine_03': 'Bip001-Spine1',
    'neck_01': 'Bip001-Neck', 'head': 'Bip001-Head', 'jaw': 'Bip001-Head',
    'clavicle_l': 'Bip001-L-Clavicle', 'clavicle_r': 'Bip001-R-Clavicle',
    'upperarm_l': 'Bip001-L-UpperArm', 'upperarm_r': 'Bip001-R-UpperArm',
    'lowerarm_l': 'Bip001-L-Forearm', 'lowerarm_r': 'Bip001-R-Forearm',
    'hand_l': 'Bip001-L-Hand', 'hand_r': 'Bip001-R-Hand',
    'thigh_l': 'Bip001-L-Thigh', 'thigh_r': 'Bip001-R-Thigh', 'calf_l': 'Bip001-L-Calf', 'calf_r': 'Bip001-R-Calf',
    'foot_l': 'Bip001-L-Foot', 'foot_r': 'Bip001-R-Foot', 'ball_l': 'Bip001-L-Toe0', 'ball_r': 'Bip001-R-Toe0',
    # The ram trace ran along the horn; Cheolsan rams with the upper body.
    'weapon_start': 'Bip001-Spine1', 'weapon_end': 'Bip001-Head',
}

A01, A03, A04 = 'AN_Cheolsan_001_Attack01', 'AN_Cheolsan_003_Attack03', 'AN_Cheolsan_004_Attack04'
KNOCKBACK, KNOCKDOWN = 'AN_Cheolsan_008_Dmg_KnockBack', 'AN_Cheolsan_009_Dmg_KnockDown'
PAR_END, PAR_LOOP, PAR_START = 'AN_Cheolsan_015_Paralyze_End', 'AN_Cheolsan_016_Paralyze_Loop', 'AN_Cheolsan_017_Paralyze_Start'
AS1, AS2 = 'QTE/AN_Cheolsan_018_QTE_AS_Attack01', 'QTE/AN_Cheolsan_019_QTE_AS_Attack02'
DEAD, RUN, SPOT = 'QTE/AN_Cheolsan_032_QTE_GL_Dead', 'QTE/AN_Cheolsan_034_QTE_GL_Run', 'QTE/AN_Cheolsan_039_QTE_WI_Idle'
ROAR = 'AN_Cheolsan_043_Spawn_Roar'
END = None  # to the end of the clip

DOWN = dict(clips=[(PAR_START, 0, END, 'Default'), (PAR_LOOP, 0, END, 'Loop')], loop='Loop',
            # the body hits the ground at 1.55 s (head and right hand speed peak, pelvis drops)
            old=[0, 0.64, 1.0], new=[0, 1.55, 2.083])
GETUP = dict(clips=[(PAR_END, 0, END, 'Default')], old=[0, 5.2], new=[0, 1.208])

PLAN = {
    # hands peak at 0.85-0.90
    'Attack1': dict(clips=[(A01, 0, END, 'Default')], old=[0, 0.27, 0.37, 0.50], new=[0, 0.68, 0.80, 0.98]),
    # left hand peaks at 0.54
    'Attack2': dict(clips=[(AS1, 0, END, 'Default')], old=[0, 0.30, 0.38, 0.43, 0.62], new=[0, 0.36, 0.44, 0.48, 0.66]),
    # both hands and the head peak at 1.15 (jumping smash)
    'Attack3': dict(clips=[(A03, 0, END, 'Default')], old=[0, 0.27, 0.34, 0.61], new=[0, 0.90, 1.02, 1.32]),
    # right hand and head peak at 0.42
    'Attack4': dict(clips=[(AS2, 0, END, 'Default')], old=[0, 0.23, 0.29, 0.33], new=[0, 0.28, 0.35, 0.42]),
    # 018 then 019: hits at 0.54 and 2.50. The old middle two swings have no counterpart.
    'Attack5': dict(clips=[(AS1, 0, END, 'Default'), (AS2, 0, END, None)],
                    drop=[('knightAnimNotifyState_AttackTrail', 0.82), ('AnimNotify_PlaySound', 0.85), ('knightAnimNotifyState_MeleeTrace', 0.87),
                          ('knightAnimNotifyState_AttackTrail', 1.22), ('AnimNotify_PlaySound', 1.25), ('knightAnimNotifyState_MeleeTrace', 1.27)],
                    old=[0, 0.20, 0.37, 0.50, 2.17, 2.53, 2.72], new=[0, 0.36, 0.48, 0.66, 2.20, 2.45, 2.62]),
    # windup, take-off, airborne loop, landing (feet touch at 5.0 in the clip). The ground run-up (3.0-4.0) is
    # skipped because the ability moves the body itself.
    'LeapSlam': dict(clips=[(A04, 2.0, 3.0, 'Crouch'), (A04, 4.0, 4.35, 'Rise'), (A04, 4.35, 4.6, 'Air'), (A04, 4.9, END, 'Land')], loop='Air',
                     old=[0, 0.4, 0.667, 1.333, 1.388, 1.70], new=[0, 1.0, 1.35, 1.6, 1.70, 2.49]),
    # paw = Attack03 windup (looped while aiming), dash = run loop, impact = recoil, brake = stagger and fall.
    'Ram': dict(clips=[(A03, 0, 1.0, 'Paw'), (RUN, 0, END, 'Dash'), (KNOCKBACK, 0, 0.67, 'Impact'), (KNOCKBACK, 0.67, END, 'Brake')], loop='Paw',
                old=[0, 0.55, 1.217, 1.917, 2.433], new=[0, 1.0, 1.792, 2.462, 4.459]),
    'Hit': dict(clips=[(KNOCKDOWN, 0, END, 'Default')], old=[], new=[]),
    'Down': DOWN, 'Exhaust': DOWN, 'GetUp': GETUP, 'ExhaustEnd': GETUP,
    # the body drops at 1.15 and settles at 2.6
    'Death': dict(clips=[(DEAD, 0, END, 'Default')], old=[0, 0.70, 1.12, 1.333], new=[0, 1.15, 2.6, 3.083]),
    # spotting the player; looks around at 1.0-1.35
    'Roar': dict(clips=[(SPOT, 0, END, 'Default')], old=[0, 0.4, 1.333], new=[0, 1.0, 3.75]),
    # roar on the high ledge (Spawn 70-270 f); arms flare at 0.8
    'EnrageStart': dict(clips=[(ROAR, 0, END, 'Default')], old=[0, 0.4, 0.45, 1.333], new=[0, 0.75, 0.8, 2.083]),
}

play_rate = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_PlayRate')
ok_all = True
for name, plan in PLAN.items():
    montage = unreal.load_asset(MONT + name)
    for cls_name, t in plan.get('drop', []):
        cls = unreal.load_class(None, ('/Script/Engine.' if cls_name.startswith('AnimNotify_') else '/Script/knight.') + cls_name)
        if ML.remove_notifies_at(montage, cls, t, 0.02) != 1:
            log('ERR %s drop %s %.2f' % (name, cls_name, t))
            ok_all = False
    removed = ML.remove_notifies_of_class(montage, play_rate)
    seqs, starts, ends, sections = [], [], [], []
    for anim, start, end, section in plan['clips']:
        seq = unreal.load_asset(ANIM + anim)
        seqs.append(seq)
        starts.append(float(start))
        ends.append(float(seq.get_play_length() if end is None else end))
        sections.append(section or 'None')
    ok = ML.rebuild_montage_clips(montage, seqs, starts, ends, sections, plan.get('loop', 'None'))
    moved = ML.retime_montage_notifies(montage, plan['old'], plan['new'])
    renamed = ML.remap_name_properties(montage, BONES)
    ok_all = ok_all and ok
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    log('%s ok=%s len=%.3f playrate-=%d moved=%d bones=%d skel=%s' % (name, ok, montage.get_play_length(), removed, moved, renamed,
                                                                     montage.get_editor_property('skeleton').get_name()))
    for line in ML.describe_notifies(montage):
        log('    ' + line)
log('END ok=%s' % ok_all)
