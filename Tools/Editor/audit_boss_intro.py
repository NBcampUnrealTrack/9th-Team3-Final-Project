"""Read-only editor audit of the actual raid actors and cinematic source animations."""
import unreal, json, os, re
out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
os.makedirs(out + '/Audit', exist_ok=True)
def get(obj, name):
    try: return str(obj.get_editor_property(name))
    except Exception: return 'not exposed'
rows = []
for boss in ('Janyeol', 'Janhyang', 'Heukgwan'):
    root = '/Game/Knight/Creatures/' + boss
    definition = unreal.load_asset(root + '/Data/DA_' + boss)
    bp = unreal.load_asset(root + '/BP_' + boss)
    cdo = unreal.get_default_object(bp.generated_class())
    mesh = cdo.get_component_by_class(unreal.SkeletalMeshComponent)
    info = {'boss':boss, 'mesh':get(mesh,'skeletal_mesh_asset'), 'relative_transform':str(mesh.get_relative_transform()),
            'anim_class':get(mesh,'anim_class'), 'animations':[]}
    for path in unreal.EditorAssetLibrary.list_assets(root, recursive=True, include_folder=False):
        name = path.rsplit('/',1)[-1].split('.')[0]
        if any(x in name.lower() for x in ('walk','roar','idle','scream','shout')):
            asset = unreal.load_asset(path)
            if isinstance(asset, (unreal.AnimSequence, unreal.AnimMontage)):
                info['animations'].append({'path':path,'class':asset.get_class().get_name(), 'length':asset.get_play_length(), 'root_motion':get(asset,'enable_root_motion'), 'skeleton':get(asset,'skeleton')})
                if isinstance(asset, unreal.AnimMontage):
                    info['animations'][-1]['tracks'] = get(asset, 'slot_anim_tracks')
                    info['animations'][-1]['notifies'] = get(asset, 'notifies')
                if isinstance(asset, unreal.AnimSequence):
                    info['animations'][-1]['root_start'] = str(unreal.AnimationLibrary.extract_root_track_transform(asset, 0.0))
                    info['animations'][-1]['root_end'] = str(unreal.AnimationLibrary.extract_root_track_transform(asset, asset.get_play_length()))
    rows.append(info)
with open(out + '/Audit/Index.json','w',encoding='utf-8') as f: json.dump(rows,f,ensure_ascii=False,indent=2)
unreal.log('BOSS_INTRO_AUDIT_COMPLETE')
