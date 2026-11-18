"""Read actual player/boss transforms without saving any map."""
import unreal, json, re
out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
editor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
rows = []
for i in range(1, 4):
    path = '/Game/Knight/Maps/L_Raid0' + str(i)
    unreal.EditorLoadingAndSavingUtils.load_map(path)
    actors = []
    for actor in editor.get_all_level_actors():
        if isinstance(actor, (unreal.PlayerStart, unreal.knightMonsterCharacterBase)):
            actors.append(dict(name=actor.get_actor_label(), cls=actor.get_class().get_path_name(),
                               location=str(actor.get_actor_location()), rotation=str(actor.get_actor_rotation()),
                               bounds=str(actor.get_actor_bounds(False))))
    rows.append(dict(map=path, actors=actors))
with open(out+'/MapAudit.json', 'w', encoding='utf-8') as f: json.dump(rows, f, ensure_ascii=False, indent=2)
unreal.log('BOSS_APPROACH_AUDIT_COMPLETE')
