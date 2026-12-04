"""Cheolsan locomotion blend space and anim blueprint.

ABP_Cheolsan is ABP_Minotaur moved to the Cheolsan skeleton (same graph: locomotion -> slot -> hit flinch
-> look at -> leg placement), so the tutorial monster keeps its behaviour with the new body.
Speeds: Cheolsan's walk steps at about 82 cm/s, 180 cm/s at the 2.2 mesh scale. BP_Minotaur walks at
155 and moves at up to 220, so the walk plays at 0.86-1.22. There is only a forward walk, so every
direction uses it (the body turns to face the move).
"""
import unreal

ROOT = '/Game/Knight/Creatures/Cheolsan'
ANIMS = ROOT + '/Animations'
MESH_SCALE = 2.2
WALK_STEP_SPEED = 82.0  # cm/s at scale 1, measured from planted toes in AN_Cheolsan_046_Walk
SPEEDS = (155.0, 220.0)  # BP_Minotaur MaxWalkSpeed and RunSpeed

EAL = unreal.EditorAssetLibrary
LIB = unreal.knightMonsterRecipeLibrary
log = lambda s: unreal.log_warning('CheolsanABP| ' + str(s))

mesh = unreal.load_asset(ROOT + '/Mesh/SK_Cheolsan')
skeleton = mesh.get_editor_property('skeleton')
idle = unreal.load_asset(ANIMS + '/AN_Cheolsan_014_Idle')
walk = unreal.load_asset(ANIMS + '/AN_Cheolsan_046_Walk')
source_bs = unreal.load_asset('/Game/Knight/Creatures/Minotaur/Animations/BS_Minotaur_DirectionalLocomotion')

bs_path = ANIMS + '/BS_Cheolsan_Locomotion'
bs = unreal.load_asset(bs_path) if EAL.does_asset_exist(bs_path) else None
if not bs:
    factory = unreal.BlendSpaceFactoryNew()
    factory.set_editor_property('target_skeleton', skeleton)
    bs = unreal.AssetToolsHelpers.get_asset_tools().create_asset('BS_Cheolsan_Locomotion', ANIMS, unreal.BlendSpace, factory)
bs.set_editor_property('blend_parameters', source_bs.get_editor_property('blend_parameters'))
def sample(anim, speed, direction, rate):
    # BlendSample's fields are not exposed to Python; fill it from text.
    s = unreal.BlendSample()
    s.import_text('(Animation="%s",SampleValue=(X=%f,Y=%f,Z=0),RateScale=%f)' % (anim.get_path_name(), speed, direction, rate))
    return s


samples = []
natural = WALK_STEP_SPEED * MESH_SCALE
for direction in (-180., -90., 0., 90., 180.):
    samples.append(sample(idle, 0., direction, 1.))
    for speed in SPEEDS:
        samples.append(sample(walk, speed, direction, speed / natural))
bs.set_editor_property('sample_data', samples)
LIB.resample_blend_space(bs)
EAL.save_loaded_asset(bs, only_if_is_dirty=False)
log('blend space %d samples, walk rate %.2f-%.2f' % (len(samples), SPEEDS[0] / natural, SPEEDS[1] / natural))

abp_path = ANIMS + '/ABP_Cheolsan'
abp = unreal.load_asset(abp_path) if EAL.does_asset_exist(abp_path) else EAL.duplicate_asset('/Game/Knight/Creatures/Minotaur/Animations/ABP_Minotaur', abp_path)
ok = LIB.retarget_anim_blueprint(abp, mesh, bs, ['Bip001-L-Foot', 'Bip001-R-Foot'], 'Bip001-Pelvis')
look = LIB.setup_look_at(abp, ['Bip001-Neck', 'Bip001-Head'], [0.4, 0.6], 60., 40., True)
EAL.save_loaded_asset(abp, only_if_is_dirty=False)
log('ABP retarget=%s lookat=%s skeleton=%s' % (ok, look, abp.get_editor_property('target_skeleton').get_name()))
log('END')
