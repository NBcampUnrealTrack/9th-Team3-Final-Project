"""Place one independently queryable entrance volume in each existing raid, preserving starts/bosses."""
import unreal, json, re
out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
editor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
rows = []
map_arg = re.search(r'-BossIntroMap=([123])', unreal.SystemLibrary.get_command_line())
for i in range(1, 4):
    if map_arg and i != int(map_arg.group(1)):
        continue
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
    if i == 3:
        # Opening view faces the perch; walking forward from spawn must enter its sphere.
        spawn = starts[0].get_actor_location()
        offset = boss.get_actor_location() - spawn
        heading = unreal.Vector(offset.x, offset.y, 0)
        center = spawn + heading * (720.0 / heading.length())
        radius = 350.0
    distances = [(s.get_actor_location() - center).length() for s in starts]
    assert min(distances) > radius + 200.0, (path, distances)
    trigger = triggers[0] if triggers else editor.spawn_actor_from_class(unreal.knightRaidIntroTrigger, center)
    trigger.set_actor_label('BossEntrance_Approach')
    trigger.set_actor_location(center, False, False)
    trigger.set_editor_property('detection_radius', radius)
    trigger.get_editor_property('detection').set_sphere_radius(radius)
    landing = None
    if i == 3:
        # Keep the placed boss on the upper platform. Measure the arena floor along the approach.
        probe = starts[0].get_actor_location() + starts[0].get_actor_forward_vector() * 3500
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        hit = unreal.SystemLibrary.line_trace_single(world, probe + unreal.Vector(0, 0, 500),
                probe - unreal.Vector(0, 0, 1500), unreal.TraceTypeQuery.ECC_VISIBILITY,
                True, [boss, trigger], unreal.DrawDebugTrace.NONE, True)
        assert hit and hit.to_tuple()[6].z > 0.85, 'Expected open walkable arena floor'
        landing = hit.to_tuple()[4] + unreal.Vector(0, 0, boss.capsule_component.get_scaled_capsule_half_height() + 2)
        assert landing.z < boss.get_actor_location().z - 500
        trigger.set_editor_property('flight_landing_point', trigger.get_actor_transform().inverse_transform_location(landing))
    assert unreal.EditorLoadingAndSavingUtils.save_current_level(), path
    rows.append(dict(map=path, actor=trigger.get_path_name(), center=[center.x, center.y, center.z],
                     perch=str(boss.get_actor_location()), landing=[landing.x, landing.y, landing.z] if landing else None, radius=radius, player_start_distances=distances, boss=boss.get_path_name()))
with open(out+'/TriggerPlacement.json', 'w', encoding='utf-8') as f: json.dump(rows, f, ensure_ascii=False, indent=2)
unreal.log('BOSS_APPROACH_PLACEMENT_COMPLETE')
