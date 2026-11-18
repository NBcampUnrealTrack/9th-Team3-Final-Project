"""Update only unlock prerequisites/repeatability; preserve IDs, rewards and shared stages."""
import unreal

ROOT = '/Game/Knight/Data/Quests/'
ROWS = [
    ('DA_Quest_Janyeol_Normal', 'Quest_0001', []),
    ('DA_Quest_Janyeol_Hard', 'Quest_Janyeol_Hard', ['Quest_0001']),
    ('DA_Quest_Janhyang_Normal', 'Quest_0002', ['Quest_0001']),
    ('DA_Quest_Janhyang_Hard', 'Quest_Janhyang_Hard', ['Quest_0002']),
    ('DA_Quest_Raid03_Normal', 'Quest_0003', ['Quest_0002']),
    ('DA_Quest_Heukgwan_Hard', 'Quest_Heukgwan_Hard', ['Quest_0003']),
]
plans = []
for name, quest_id, required in ROWS:
    quest = unreal.load_asset(ROOT + name)
    assert quest and str(quest.get_editor_property('quest_id')) == quest_id
    assert quest.get_editor_property('content_enabled')
    plans.append((quest, required))
for quest, required in plans:
    old = [str(x) for x in quest.get_editor_property('prerequisite_quest_ids')]
    changed = old != required or not quest.get_editor_property('repeatable')
    if changed:
        quest.set_editor_property('prerequisite_quest_ids', [unreal.Name(x) for x in required])
        quest.set_editor_property('repeatable', True)
        assert unreal.EditorAssetLibrary.save_loaded_asset(quest, only_if_is_dirty=False)
    unreal.log('QUEST_UNLOCK ' + str(quest.get_editor_property('quest_id'))
               + ' stage=' + str(quest.get_editor_property('stage_id'))
               + ' old=' + str(old) + ' required=' + str(required) + ' saved=' + str(changed))
for name in ('DA_RaidStage01', 'DA_RaidStage02', 'DA_RaidStage03'):
    raid = unreal.load_asset('/Game/Knight/Raids/' + name)
    assert raid
    unreal.log('STAGE_GATE ' + name + ' quest=' + str(raid.get_editor_property('required_completed_quest_id'))
               + ' legacy_stage=' + str(raid.get_editor_property('required_cleared_stage_id')))
unreal.log('QUEST_UNLOCK_CONFIG_COMPLETE')
