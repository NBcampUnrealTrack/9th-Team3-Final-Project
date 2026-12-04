"""Fit the tutorial monster abilities and data to the Cheolsan montages (run after rebuild_cheolsan_montages.py).

- The Cheolsan attack clips walk forward mostly after the hit (recovery steps). The code lunge still closes the gap before
  the hit, now ending at the new hit moment, and RootMotionReach shortens the travel left after the first hit so the body
  stops short of the target instead of walking through it. The Attack3 recoil is off (the clip has its own windup).
- Times that were tuned to the old play-rate windows follow the new hit moments.
- Reaction hold/recover times match the new clip lengths.
- Bone names (head aim, warning socket, part bones, effect sockets) move to the Biped bones.
- Small hit flinches use 011_Dmg_SmallBounce for every direction (Cheolsan has one flinch clip).
"""
import re
import unreal

ROOT = '/Game/Knight/Creatures/Minotaur/'
ANIM = '/Game/Knight/Creatures/Cheolsan/Animations/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanTune| ' + str(s))

BONES = {
    'pelvis': 'Bip001-Pelvis', 'spine_01': 'Bip001-Spine', 'spine_02': 'Bip001-Spine', 'spine_03': 'Bip001-Spine1',
    'neck_01': 'Bip001-Neck', 'head': 'Bip001-Head', 'jaw': 'Bip001-Head',
    'clavicle_l': 'Bip001-L-Clavicle', 'clavicle_r': 'Bip001-R-Clavicle',
    'upperarm_l': 'Bip001-L-UpperArm', 'upperarm_r': 'Bip001-R-UpperArm',
    'lowerarm_l': 'Bip001-L-Forearm', 'lowerarm_r': 'Bip001-R-Forearm',
    'hand_l': 'Bip001-L-Hand', 'hand_r': 'Bip001-R-Hand',
    'thigh_l': 'Bip001-L-Thigh', 'thigh_r': 'Bip001-R-Thigh', 'calf_l': 'Bip001-L-Calf', 'calf_r': 'Bip001-R-Calf',
    'foot_l': 'Bip001-L-Foot', 'foot_r': 'Bip001-R-Foot', 'ball_l': 'Bip001-L-Toe0', 'ball_r': 'Bip001-R-Toe0',
}

def lunge(distance, start, end, reach):
    return dict(LungeMaxDistance=str(distance), LungeStartTime=str(start), LungeEndTime=str(end), RootMotionReach=str(reach))


ABILITIES = {
    # first hit 0.80 (lunge distances and reaches are the old ones)
    'Attack1': lunge(213.333, 0.55, 0.80, 120.0),
    # first hit 0.48
    'Attack2': lunge(133.333, 0.25, 0.48, 150.0),
    # smash at 1.02; head aim follows it (hit 1.02-1.32)
    'Attack3': dict(lunge(400.0, 0.75, 1.02, 130.0), RecoilDistance='0.0', HeadAimStartTime='0.6', HeadAimEndTime='1.25'),
    # area hit lands with the right hand at 0.42
    'Attack4': dict(lunge(133.333, 0.20, 0.42, 170.0), WindupTime='0.42'),
    # the lunge closes in for the second blow (2.45); after the first hit the body stays put
    'Attack5': lunge(133.333, 2.20, 2.45, 150.0),
    # Crouch section is 1.0 s (default CrouchSeconds). The ability flies the body itself, so the clip's own travel is off.
    'LeapSlam': dict(bIgnoreAnimRootMotion='True'),
    # Paw section is a 1.0 s windup; the run loop matches DashSpeed 1000 at 1.2x (830 cm/s natural at scale 2.2).
    # Dash, impact push and brake are code forces, so the clip's own travel (008 recoils about 6 m) is off.
    'Ram': dict(PawSeconds='1.0', DashPlayRate='1.2', bIgnoreAnimRootMotion='True'),
    'Parried': dict(HoldTime='1.208'),
    'BreakFlinch': dict(HoldTime='1.208'),
    'Down': dict(RecoverTime='1.208'),
    'Exhaust': dict(RecoverTime='1.208'),
    'EngageRoar': dict(HoldTime='3.75'),
    'EnrageRoar': dict(HoldTime='2.083'),
}

ok_all = True
for name, values in ABILITIES.items():
    bp = unreal.load_asset(ROOT + 'Abilities/GA_Minotaur_' + name)
    cdo = unreal.get_default_object(bp.generated_class())
    changes = []
    for prop, text in values.items():
        ok = ML.import_object_property(cdo, prop, text)
        ok_all = ok_all and ok
        changes.append('%s=%s%s' % (prop, text, '' if ok else '(FAIL)'))
    renamed = ML.remap_name_properties(cdo, BONES)
    cdo.modify()
    EAL.save_loaded_asset(bp, only_if_is_dirty=False)
    log('GA %s %s bones=%d' % (name, ' '.join(changes), renamed))

flinch = ANIM + 'AN_Cheolsan_011_Dmg_SmallBounce.AN_Cheolsan_011_Dmg_SmallBounce'
for path in ('Data/DA_Minotaur', 'Data/DA_Minotaur_Parts', 'DA_Recipe_Minotaur'):
    asset = unreal.load_asset(ROOT + path)
    renamed = ML.remap_name_properties(asset, BONES)
    note = ''
    if path == 'Data/DA_Minotaur':
        for line in ML.dump_object_properties(asset).splitlines():
            if line.startswith('HitFlinch='):
                text = re.sub(r"/Game/Knight/Creatures/Minotaur/Animations/AN_Minotaur_GetHit\w+\.AN_Minotaur_GetHit\w+", flinch, line[len('HitFlinch='):])
                ok = ML.import_object_property(asset, 'HitFlinch', text)
                ok_all = ok_all and ok
                note = 'flinch=%s' % ok
    EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    log('%s bones=%d %s' % (path, renamed, note))
    for line in ML.dump_object_properties(asset).splitlines():
        if any(k in line for k in ('HitFlinch', 'Socket', 'Bones', 'LockOn')):
            log('    ' + line[:300])
log('END ok=%s' % ok_all)
