"""Put the Cheolsan body on the tutorial monster (BP_Minotaur), after rebuild_cheolsan_montages.py and tune_cheolsan_abilities.py.

Mesh SK_Cheolsan at 2.2x (head height matches the old body), facing +X so yaw 0, capsule unchanged.
Component bone names move to the Biped bones and the hit stagger clips become 011_Dmg_SmallBounce.
"""
import re
import unreal

ROOT = '/Game/Knight/Creatures/Minotaur/'
CS = '/Game/Knight/Creatures/Cheolsan/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanBody| ' + str(s))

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
MESH_SCALE = 2.2

mesh = unreal.load_asset(CS + 'Mesh/SK_Cheolsan')
abp = unreal.load_asset(CS + 'Animations/ABP_Cheolsan')
flinch = CS + 'Animations/AN_Cheolsan_011_Dmg_SmallBounce.AN_Cheolsan_011_Dmg_SmallBounce'

bp = unreal.load_asset(ROOT + 'BP_Minotaur')
cdo = unreal.get_default_object(bp.generated_class())
comp = cdo.get_editor_property('mesh')
comp.set_editor_property('skeletal_mesh_asset', mesh)
comp.set_editor_property('anim_class', abp.generated_class())
comp.set_editor_property('relative_rotation', unreal.Rotator(0., 0., 0.))
comp.set_editor_property('relative_scale3d', unreal.Vector(MESH_SCALE, MESH_SCALE, MESH_SCALE))
log('mesh=%s anim=%s physics=%s loc=%s' % (comp.get_editor_property('skeletal_mesh_asset').get_name(), abp.get_name(),
                                          mesh.get_editor_property('physics_asset').get_name() if mesh.get_editor_property('physics_asset') else None,
                                          comp.get_editor_property('relative_location')))

total = 0
for c in cdo.get_components_by_class(unreal.ActorComponent):
    n = ML.remap_name_properties(c, BONES)
    if n:
        log('  %s bones=%d' % (c.get_name(), n))
    total += n
for name in ('knightMonsterHitStagger_GEN_VARIABLE', 'knightTutorialMonster_GEN_VARIABLE'):
    t = unreal.find_object(None, bp.generated_class().get_path_name() + ':' + name)
    if not t:
        log('ERR missing template ' + name)
        continue
    n = ML.remap_name_properties(t, BONES)
    total += n
    if 'HitStagger' in name:
        for prop in ('Front', 'Back', 'Left', 'Right'):
            ok = ML.import_object_property(t, prop, '("/Script/Engine.AnimSequence\'%s\'")' % flinch)
            log('  stagger %s=%s' % (prop, ok))
    log('  %s bones=%d' % (name, n))

death = unreal.load_asset(ROOT + 'Abilities/GA_Minotaur_Death')
n = ML.remap_name_properties(unreal.get_default_object(death.generated_class()), BONES)
EAL.save_loaded_asset(death, only_if_is_dirty=False)
log('GA Death bones=%d' % n)

unreal.BlueprintEditorLibrary.compile_blueprint(bp)
EAL.save_loaded_asset(bp, only_if_is_dirty=False)

# read back after compile
cdo = unreal.get_default_object(bp.generated_class())
comp = cdo.get_editor_property('mesh')
log('after compile mesh=%s rot=%s scale=%s anim=%s total bones=%d' % (comp.get_editor_property('skeletal_mesh_asset').get_name(),
    comp.get_editor_property('relative_rotation'), comp.get_editor_property('relative_scale3d'),
    comp.get_editor_property('anim_class').get_name(), total))
for line in ML.dump_object_properties(unreal.find_object(None, bp.generated_class().get_path_name() + ':knightMonsterHitStagger_GEN_VARIABLE')).splitlines():
    if line.startswith(('Front', 'Left')):
        log('  ' + line[:200])
log('END')
