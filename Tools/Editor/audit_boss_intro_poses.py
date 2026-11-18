"""Read-only pose/stride survey; output goes to the isolated validation directory."""
import unreal, json, re
out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
rows = []
walks = ['Animations/V2/AN_Janyeol_V2_030_walk_forward', 'Animations/Locomotion/AN_Janhyang_V2_045_walk_forward', 'Animations/Locomotion/AN_Heukgwan_Walk_Stride']
for boss, walk in zip(('Janyeol','Janhyang','Heukgwan'), walks):
    root = '/Game/Knight/Creatures/'+boss+'/'
    seq = unreal.load_asset(root+walk)
    opts = unreal.AnimPoseEvaluationOptions()
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(seq, 0.0, opts)
    names = unreal.AnimPoseExtensions.get_bone_names(pose)
    names = [str(x) for x in names]
    selected = [x for x in names if any(w in x.lower() for w in ('head','jaw','eye','foot','toe','ankle'))]
    samples = []
    for frame in range(25):
        t = seq.get_play_length()*frame/24
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(seq,t,opts)
        values = {}
        for name in selected:
            tr = unreal.AnimPoseExtensions.get_bone_pose(pose,name,unreal.AnimPoseSpaces.WORLD)
            v=tr.translation
            values[name]=[v.x,v.y,v.z]
        samples.append({'time':t,'bones':values})
    rows.append({'boss':boss,'bones':names,'samples':samples})
with open(out+'/Audit/Poses.json','w') as f: json.dump(rows,f,indent=2)
unreal.log('BOSS_INTRO_POSES_COMPLETE')
