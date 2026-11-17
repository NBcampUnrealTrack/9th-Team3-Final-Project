"""One-time, idempotent hard quest authoring. Run with UnrealEditor-Cmd -run=pythonscript.

Only the three existing hard quest packages are saved. Normal quantities remain authoritative
for the two basic materials; all existing hard reinforced/rare quantities and chances are retained.
"""
import unreal

ROOT = '/Game/Knight/Data/Quests/'
SOCKETS = '/Game/Knight/Items/Sockets/DA_Socket_'
CONFIG = [
    ('DA_Quest_Janyeol_Normal', 'DA_Quest_Janyeol_Hard', ('AttackEfficiency', 'FullPower')),
    ('DA_Quest_Janhyang_Normal', 'DA_Quest_Janhyang_Hard', ('CoolantCycle', 'ChargeAssist')),
    ('DA_Quest_Raid03_Normal', 'DA_Quest_Heukgwan_Hard', ('LoadReinforce', 'RepairExpansion')),
]

def get(obj, field):
    return obj.get_editor_property(field)

def load(path):
    obj = unreal.load_asset(path)
    if obj is None:
        raise RuntimeError('Missing required asset: ' + path)
    return obj

# Preflight every reference before touching or saving any package.
plans = []
assigned = set()
for normal_name, hard_name, socket_names in CONFIG:
    normal, hard = load(ROOT + normal_name), load(ROOT + hard_name)
    boss = str(get(normal, 'boss_id'))
    assert boss == str(get(hard, 'boss_id'))
    assert get(normal, 'difficulty') == unreal.KnightQuestDifficulty.NORMAL
    assert get(hard, 'difficulty') == unreal.KnightQuestDifficulty.HARD
    basic = []
    for suffix in ('Hide', 'Bone'):
        expected = 'DA_Material_' + boss + '_' + suffix
        rows = [r for r in get(normal, 'clear_rewards') if get(r, 'item').get_name() == expected]
        assert len(rows) == 1 and get(rows[0], 'chance') == 1.0
        basic.append(rows[0])
    basic_names = {get(r, 'item').get_name() for r in basic}
    retained = [r for r in get(hard, 'clear_rewards') if get(r, 'item').get_name() not in basic_names]
    assert len(retained) == 4
    pool = [load(SOCKETS + name) for name in socket_names]
    for item in pool:
        assert item.get_path_name() not in assigned
        assigned.add(item.get_path_name())
    parts = list(get(normal, 'part_break_rewards'))
    assert len(parts) == 2
    plans.append((normal, hard, basic + retained, pool, parts))
assert len(assigned) == 6

for normal, hard, rewards, pool, parts in plans:
    for field in ('stage_id', 'boss_definition'):
        hard.set_editor_property(field, get(normal, field))
    hard.set_editor_property('prerequisite_quest_ids', [get(normal, 'quest_id')])
    hard.set_editor_property('clear_rewards', rewards)
    hard.set_editor_property('part_break_rewards', parts)
    hard.set_editor_property('hard_socket_reward_pool', pool)
    hard.set_editor_property('content_enabled', True)
for _, hard, _, _, _ in plans:
    if not unreal.EditorAssetLibrary.save_loaded_asset(hard, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + hard.get_path_name())
    unreal.log('HARD_REWARDS_CONFIGURED ' + hard.get_path_name())
unreal.log('HARD_REWARDS_CONFIG_COMPLETE')
