"""Place one independently queryable entrance volume in each existing raid, preserving starts/bosses."""
import unreal, json, re
out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
editor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
rows = []
for i in range(1, 4):
    path = '/Game/Knight/Maps/L_Raid0' + str(i)
    unreal.EditorLoadingAndSavingUtils.load_map(path)
    actors = editor.get_all_level_actors()
    bosses = [a for a in actors if isinstance(a, unreal.knightMonsterCharacterBase)]
    starts = [a for a in actors if isinstance(a, unreal.PlayerStart)]
    triggers = [a for a in actors if isinstance(a, unreal.knightRaidIntroTrigger)]
    assert len(bosses) == 1 and starts and len(triggers) <= 1, path
    boss = bosses[0]
    center = boss.get_actor_location()
    radius = 2400.0
    distances = [(s.get_actor_location() - center).length() for s in starts]
    assert min(distances) > radius + 500.0, (path, distances)
    trigger = triggers[0] if triggers else editor.spawn_actor_from_class(unreal.knightRaidIntroTrigger, center)
    trigger.set_actor_label('BossEntrance_Approach')
    trigger.set_actor_location(center, False, False)
    trigger.set_editor_property('detection_radius', radius)
    trigger.get_editor_property('detection').set_sphere_radius(radius)
    assert unreal.EditorLoadingAndSavingUtils.save_current_level(), path
    rows.append(dict(map=path, actor=trigger.get_path_name(), center=[center.x, center.y, center.z],
                     radius=radius, player_start_distances=distances, boss=boss.get_path_name()))
with open(out+'/TriggerPlacement.json', 'w', encoding='utf-8') as f: json.dump(rows, f, ensure_ascii=False, indent=2)
unreal.log('BOSS_APPROACH_PLACEMENT_COMPLETE')
