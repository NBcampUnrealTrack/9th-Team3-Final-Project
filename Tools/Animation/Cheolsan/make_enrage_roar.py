"""Cheolsan enrage roar: frames 70-270 of AN_Cheolsan_043_Spawn, brought down from the ledge.

In Spawn the roar is performed standing on a ledge about 5 m high, so the body sits that far above
the root. This duplicates Spawn, crops it to the roar, and lowers everything under the root by the
measured ledge height so the feet stand where they do in Idle. Facial curves and root motion stay.
Run after bake_root_yaw.py:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<this file> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

SOURCE = '/Game/Knight/Creatures/Cheolsan/Animations/AN_Cheolsan_043_Spawn'
IDLE = '/Game/Knight/Creatures/Cheolsan/Animations/AN_Cheolsan_014_Idle'
TARGET = '/Game/Knight/Creatures/Cheolsan/Animations/AN_Cheolsan_043_Spawn_Roar'
FIRST, LAST = 70, 270
ROOT = 'Bip001'
CHILDREN = ('Bip001-Pelvis', 'RootBone')
TOES = ('Bip001-L-Toe0', 'Bip001-R-Toe0')

AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
EAL = unreal.EditorAssetLibrary
WORLD = unreal.AnimPoseSpaces.WORLD
log = lambda s: unreal.log_warning('CheolsanRoar| ' + str(s))


def lowest_toe(anim, frames):
    opt = unreal.AnimPoseEvaluationOptions()
    out = []
    for f in frames:
        pose = APE.get_anim_pose_at_frame(anim, f, opt)
        out.append(min(APE.get_bone_pose(pose, t, WORLD).translation.z for t in TOES))
    return sorted(out)[len(out) // 2]


source = unreal.load_asset(SOURCE)
idle = unreal.load_asset(IDLE)
# Median over the roar so a raised foot does not count as the ledge.
drop = lowest_toe(source, range(FIRST, LAST + 1, 10)) - lowest_toe(idle, range(0, 100, 10))
log('ledge height %.1f cm' % drop)

if EAL.does_asset_exist(TARGET):
    EAL.delete_asset(TARGET)
roar = EAL.duplicate_asset(SOURCE, TARGET)
ctrl = roar.get_editor_property('controller')
count = LAST - FIRST
rate = AL.get_num_frames(source) / source.get_play_length()
bones = [str(b) for b in APE.get_bone_names(APE.get_reference_pose(source.get_editor_property('skeleton')))]
ctrl.open_bracket(unreal.Text('Cheolsan roar'), False)
# Length first; the keys are then written from the source range (resizing alone keeps the clip's start).
ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
for bone in bones:
    keys = [AL.get_bone_pose_for_frame(source, bone, FIRST + i, False) for i in range(count + 1)]
    if bone in CHILDREN:
        roots = [AL.get_bone_pose_for_frame(source, ROOT, FIRST + i, False) for i in range(count + 1)]
        lowered = []
        for local, root in zip(keys, roots):
            world = local * root
            world.translation = unreal.Vector(world.translation.x, world.translation.y, world.translation.z - drop)
            lowered.append(world * root.inverse())
        keys = lowered
    ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
ctrl.close_bracket(False)

# Facial curves: same range, shifted to start at 0, with a key at each end so the cut points hold their value.
start, end = FIRST / rate, LAST / rate
opt = unreal.AnimPoseEvaluationOptions()
first_pose, last_pose = APE.get_anim_pose_at_frame(source, FIRST, opt), APE.get_anim_pose_at_frame(source, LAST, opt)
for curve in APE.get_curve_names(first_pose):
    times, values = AL.get_float_keys(source, curve)
    inner = [(t - start, v) for t, v in zip(times, values) if start < t < end]
    keys = [(0., APE.get_curve_weight(first_pose, curve))] + inner + [(end - start, APE.get_curve_weight(last_pose, curve))]
    AL.remove_curve(roar, curve, False)
    AL.add_curve(roar, curve, unreal.RawCurveTrackTypes.RCT_FLOAT, False)
    AL.add_float_curve_keys(roar, curve, [k[0] for k in keys], [k[1] for k in keys])

# Spawn's notifies belong to the entrance timing; the montage places its own.
AL.remove_all_animation_notify_tracks(roar)
EAL.save_loaded_asset(roar, only_if_is_dirty=False)
log('%s frames=%d length=%.3f' % (roar.get_name(), AL.get_num_frames(roar), roar.get_play_length()))
log('END')
