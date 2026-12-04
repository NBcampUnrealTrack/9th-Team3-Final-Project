"""Cheolsan animations: take the hip sway out of the root bone's (Bip001) rotation.

The skeleton is a 3ds Max Biped whose top bone Bip001 is the centre of mass, so its yaw sways
+-30 degrees during every motion. Root motion reads that bone, which would make the monster turn
with every sway and push its dashes off line. This keeps Bip001's path and its real turns (start
and end heading), smooths the yaw in between, and moves the removed sway into its children
(Bip001-Pelvis, RootBone) so the rendered pose is unchanged.
Run it on freshly imported clips; running it twice smooths the root a little further.

Run headless:
  UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<this file> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

ROOT = 'Bip001'
CHILDREN = ('Bip001-Pelvis', 'RootBone')
FOLDER = '/Game/Knight/Creatures/Cheolsan/Animations'
SKELETAL_MESH = '/Game/Knight/Creatures/Cheolsan/Mesh/SK_Cheolsan'
SMOOTH_SECONDS = 1.0

AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
log = lambda s: unreal.log_warning('CheolsanRoot| ' + str(s))


def track(anim, bone, n):
    # Bone-space keys straight from the model (the raw track getters return nothing in 5.8).
    keys = [AL.get_bone_pose_for_frame(anim, bone, i, False) for i in range(n)]
    return [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys]


def xform(p, q, s):
    t = unreal.Transform()
    t.translation, t.rotation, t.scale3d = p, q, s
    return t


def unwrap(yaws):
    out = [yaws[0]]
    for y in yaws[1:]:
        d = (y - out[-1] + 180.) % 360. - 180.
        out.append(out[-1] + d)
    return out


def steady_yaw(yaws, keys_per_second):
    # Moving average drops the hip sway; a linear correction pins both ends so a real turn
    # (the clip ending in a new heading) is still carried by root motion and the next clip starts aligned.
    half = max(1, int(SMOOTH_SECONDS * keys_per_second / 2))
    n = len(yaws)
    avg = [sum(yaws[max(0, i - half):i + half + 1]) / len(yaws[max(0, i - half):i + half + 1]) for i in range(n)]
    a0, a1 = yaws[0] - avg[0], yaws[-1] - avg[-1]
    return [avg[i] + a0 + (a1 - a0) * (i / (n - 1) if n > 1 else 0.) for i in range(n)]


def bake(anim, ref_rot):
    n = AL.get_num_keys(anim)
    rp, rr, rs = track(anim, ROOT, n)
    ref = ref_rot.rotator()
    yaws = unwrap([q.rotator().yaw for q in rr])
    steady = steady_yaw(yaws, (n - 1) / max(AL.get_sequence_length(anim), 1e-3))
    new_rot = [unreal.Rotator(roll=ref.roll, pitch=ref.pitch, yaw=y).quaternion() for y in steady]
    old_root = [xform(rp[i], rr[i], rs[i]) for i in range(n)]
    new_root = [xform(rp[i], new_rot[i], rs[i]) for i in range(n)]
    worst = max(abs(yaws[i] - steady[i]) for i in range(n))
    turn = yaws[-1] - yaws[0]
    ctrl = anim.get_editor_property('controller')
    ctrl.open_bracket(unreal.Text('Lock Cheolsan root rotation'), False)
    for child in CHILDREN:
        cp, cr, cs = track(anim, child, n)
        np_, nr, ns = [], [], []
        for i in range(n):
            # Same pose relative to the clip origin: child * oldRoot == newChild * newRoot.
            t = xform(cp[i], cr[i], cs[i]) * old_root[i] * new_root[i].inverse()
            np_.append(t.translation); nr.append(t.rotation); ns.append(t.scale3d)
        ctrl.set_bone_track_keys(child, np_, nr, ns, False)
    ctrl.set_bone_track_keys(ROOT, rp, new_rot, rs, False)
    ctrl.close_bracket(False)
    return n, worst, turn


mesh = unreal.load_asset(SKELETAL_MESH)
ref = APE.get_reference_pose(mesh.get_editor_property('skeleton'))
ref_rot = APE.get_bone_pose(ref, ROOT, unreal.AnimPoseSpaces.LOCAL).rotation
for path in unreal.EditorAssetLibrary.list_assets(FOLDER, recursive=True):
    anim = unreal.load_asset(path.split('.')[0])
    if not isinstance(anim, unreal.AnimSequence):
        continue
    keys, sway, turn = bake(anim, ref_rot)
    unreal.EditorAssetLibrary.save_loaded_asset(anim, only_if_is_dirty=False)
    log('%s keys=%d sway removed=%.1f deg, kept turn=%.1f deg' % (anim.get_name(), keys, sway, turn))
log('END')
