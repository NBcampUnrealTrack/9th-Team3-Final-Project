"""Apply the approved monster-only followup tuning, in numbered stages."""
import json, os, unreal as u

ROOT='/Game/Knight/Creatures/Heukgwan/Abilities/'
stage=int(os.environ.get('KNIGHT_BREATH_STAGE','1'))
out=os.environ['KNIGHT_BREATH_OUT']
os.makedirs(out,exist_ok=True)
bp=u.load_asset(ROOT+'GA_Heukgwan_BreathTriple')
cdo=u.get_default_object(bp.generated_class())
if stage>=1:cdo.set_editor_property('enraged_aim_lock_lead_times',[.4,.55,.8])
if stage>=2:cdo.set_editor_property('aura_resume_after_last_shot',8.0)
if stage>=3:cdo.set_editor_property('next_attack_minimum_preparation',1.3)
u.BlueprintEditorLibrary.compile_blueprint(bp)
assert u.EditorAssetLibrary.save_loaded_asset(bp,False)
if stage>=3:
    sweep=u.load_asset(ROOT+'GA_Heukgwan_BreathSweep')
    settings=u.get_default_object(sweep.generated_class())
    settings.set_editor_property('counter_followup_sweep_lead_time',.6)
    settings.set_editor_property('counter_followup_cone_half_angle',10.0)
    u.BlueprintEditorLibrary.compile_blueprint(sweep)
    assert u.EditorAssetLibrary.save_loaded_asset(sweep,False)
for name in ['BreathTriple','BreathSweep']:
    asset=u.load_asset(ROOT+'GA_Heukgwan_'+name)
    obj=u.get_default_object(asset.generated_class())
    with open(out+'/'+name+'-stage'+str(stage)+'.txt','w',encoding='utf8') as f:
        f.write(u.knightMontageEditLibrary.dump_object_properties(obj))
u.log('BREATH_TUNE_COMPLETE stage='+str(stage))
