"""Bake Heukgwan BreathTriple timing/recovery assets. Run with UE Python commandlet.
Only this attack's generated assets and ability defaults are saved; source clips are read-only.
"""
import unreal as u
import math

ROOT='/Game/Knight/Creatures/Heukgwan'
A=u.EditorAssetLibrary
P=u.AnimPoseExtensions
EDIT=u.knightMontageEditLibrary
opts=u.AnimPoseEvaluationOptions()
clips={n:u.load_asset(ROOT+'/Animations/RootMotion/AN_Heukgwan_Skill7_'+n+'_RM') for n in ['Start','Loop','End']}
assert all(clips.values())
def pose(name,t):return P.get_anim_pose_at_time(clips[name],t,opts)
def local(p,n):return P.get_bone_pose(p,n,u.AnimPoseSpaces.LOCAL)
base=pose('Start',0)
names=P.get_bone_names(base)
root=local(base,'root')
low=pose('End',3.125)
neck=P.get_bone_pose(low,'neck_01',u.AnimPoseSpaces.WORLD)
angle=math.radians(40)/2
neck.rotation=u.MathLibrary.multiply_quat_quat(u.Quat(0,math.sin(angle),0,math.cos(angle)),neck.rotation)
low=P.set_bone_pose(low,neck,'neck_01',u.AnimPoseSpaces.WORLD)
rest=pose('End',3.125)
# Python returns the updated in/out AnimPose struct; retain that returned pose.
low_local={str(n):local(low,n) for n in names}
assert P.get_bone_pose(low,'head',u.AnimPoseSpaces.WORLD).translation.z < 20
rest_local={str(n):local(rest,n) for n in names}

def smooth(x):
 x=max(0.,min(1.,x));return x*x*(3-2*x)
def sample_start(t):
 if t<.5:return pose('Start',t*2)
 if t<2:return pose('Start',t+.5)
 if t<2.5:return pose('Start',2.5+(t-2)*2)
 if t<3.375:return pose('Start',t+1)
 return pose('Loop',(t-3.375)%(11/6))
def bake(name,length,recovery):
 path=ROOT+'/Animations/RootMotion/'+name
 seq=A.load_asset(path) if A.does_asset_exist(path) else A.duplicate_asset(clips['Start'].get_path_name(),path)
 assert seq
 tracks={str(n):[[],[],[]] for n in names}
 frames=round(length*96)
 for i in range(frames+1):
  t=i/96
  if recovery:
   src=pose('Loop',min(.905+t,11/6)) if t<1.2 else None
   alpha=smooth((t-.3)/.9)
   rise=smooth((t-3.6)/.9)
  else:src=sample_start(t)
  for n in names:
   key=str(n)
   if key=='root':tr=root
   elif not recovery:tr=local(src,n)
   elif t<1.2:tr=u.MathLibrary.t_lerp(local(src,n),low_local[key],alpha)
   else:tr=u.MathLibrary.t_lerp(low_local[key],rest_local[key],rise)
   tracks[key][0].append(tr.translation);tracks[key][1].append(tr.rotation);tracks[key][2].append(tr.scale3d)
 controller=seq.get_editor_property('controller')
 if not controller:
  controller=u.AnimDataController();controller.set_model(seq.get_editor_property('data_model'))
 controller.open_bracket('Bake BreathTriple',False)
 controller.set_frame_rate(u.FrameRate(96,1),False)
 controller.set_number_of_frames(u.FrameNumber(frames),False)
 for n in names:
  assert controller.set_bone_track_keys(n,*tracks[str(n)],False)
 controller.close_bracket(False)
 assert EDIT.import_object_property(seq,'Notifies','()')
 assert A.save_loaded_asset(seq,False)
 u.log('BREATH_BAKE '+path+' '+str(length))
 return seq

start=bake('AN_Heukgwan_BreathTriple_Attack',8.0,False)
recovery=bake('AN_Heukgwan_BreathTriple_Recovery',4.5,True)
bp=A.load_asset(ROOT+'/Abilities/GA_Heukgwan_BreathTriple')
cdo=u.get_default_object(bp.generated_class())
original=A.load_asset(ROOT+'/Montages/AM_Heukgwan_BreathTriple')
def montage(name,seq,charge):
 path=ROOT+'/Montages/'+name
 m=A.load_asset(path) if A.does_asset_exist(path) else A.duplicate_asset(original.get_path_name(),path)
 assert EDIT.set_montage_animation(m,seq)
 props=dict(line.split('=',1) for line in EDIT.dump_object_properties(m).splitlines() if '=' in line)
 assert EDIT.import_object_property(m,'Notifies',props['Notifies'].replace('2.450000','1.950000') if charge else '()')
 assert EDIT.import_object_property(m,'BlendIn','(BlendTime=0.05)' if not charge else '(BlendTime=0.25)')
 assert A.save_loaded_asset(m,False)
 return m
attack_m=montage('AM_Heukgwan_BreathTriple_Attack',start,True)
recovery_m=montage('AM_Heukgwan_BreathTriple_Recovery',recovery,False)
cdo.set_editor_property('montage',attack_m)
cdo.set_editor_property('recovery_montage',recovery_m)
cdo.set_editor_property('shot_times',[4.28,6.113333,7.946667])
cdo.set_editor_property('recovery_time',4.5)
cdo.set_editor_property('world_time_recovery',True)
cdo.set_editor_property('suspend_aura_during_recovery',True)
cdo.set_editor_property('hold_position_during_recovery',True)
cdo.set_editor_property('aim_lock_lead_times',[.45,.60,.60])
cdo.set_editor_property('enraged_aim_lock_lead_times',[.40,.55,.80])
cdo.set_editor_property('aura_resume_after_last_shot',8.0)
cdo.set_editor_property('next_attack_minimum_preparation',1.3)
warning=cdo.get_editor_property('warning')
warning.set_editor_property('enabled',True)
cdo.set_editor_property('warning',warning)
u.BlueprintEditorLibrary.compile_blueprint(bp)
assert A.save_loaded_asset(bp,False)
u.log('BREATH_BAKE_COMPLETE')
