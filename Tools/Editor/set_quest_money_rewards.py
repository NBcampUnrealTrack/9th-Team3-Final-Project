"""보스 퀘스트 클리어 골드를 레이드 순서(잔열 → 잔향 → 흑관)대로 30%씩 올린다.

에디터를 닫고 커맨드렛으로 실행한다. 다시 실행해도 같은 값이 들어간다.
"""
import unreal

L = lambda s: unreal.log_warning('QUESTMONEY| ' + str(s))

QUEST_DIR = '/Game/Knight/Data/Quests/DA_Quest_'
MONEY = {
    'Janyeol_Normal': 1000,
    'Janyeol_Hard': 2000,
    'Janhyang_Normal': 1300,
    'Janhyang_Hard': 2600,
    'Raid03_Normal': 1700,
    'Heukgwan_Hard': 3400,
}


def main():
    for name, money in MONEY.items():
        quest = unreal.load_asset(QUEST_DIR + name)
        if not quest:
            raise RuntimeError('missing quest %s' % name)
        before = quest.get_editor_property('money_reward')
        if before != money:
            quest.set_editor_property('money_reward', money)
            unreal.EditorAssetLibrary.save_loaded_asset(quest, False)
        L('%s %d -> %d' % (name, before, money))
    L('DONE')


main()
