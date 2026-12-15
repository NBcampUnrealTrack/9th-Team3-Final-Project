"""흑관 근접 공격에 공격 전진(Attack|Advance)을 넣는다.

전진은 애니메이션 루트 모션 위에 더하는 가산 이동이라, 제자리에서 휘두르는 애니에도 몸이 실린 전진이 생긴다.
시간은 발동부터 몬스터 시간 초(Play Rate 구간을 반영한 실제 재생 시간)로, 판정 순간 무렵에 끝나게 둔다.
거리는 (타깃 거리 - StopDistance)를 MaxDistance까지만 쓰므로 이미 붙어 있으면 움직이지 않는다.

실행:
UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=Tools/Animation/Heukgwan/set_attack_advance.py
"""
import unreal

ROOT = '/Game/Knight/Creatures/Heukgwan/Abilities/'

# 이름: (최대 거리 cm, 멈출 거리 cm, 시작 s, 끝 s)
# 준비 동작(들어 올리기·뒤로 빼기) 동안은 움직이지 않고, 내리치거나 내지르는 구간에서만 나간다.
# 앞발·머리 뼈 궤적으로 찾은 내리치기 구간(실제 초): PawSlam 1.63~1.95(앞발 정점 → 바닥),
# GrabPin·Pounce 1.6~1.85(앞발·머리가 내려오는 구간), Bite 0.9~1.2(고개를 든 뒤 내지르기), ClawCombo 1.0~1.35(뒤로 뺀 뒤 내지르기).
ADVANCE = {
    'GA_Heukgwan_Bite': (100.0, 900.0, 0.9, 1.2),
    'GA_Heukgwan_ClawCombo': (100.0, 900.0, 1.0, 1.35),
    'GA_Heukgwan_GrabPin': (125.0, 750.0, 1.6, 1.85),
    'GA_Heukgwan_Pounce': (125.0, 500.0, 1.6, 1.85),
    'GA_Heukgwan_PawSlam': (150.0, 750.0, 1.63, 1.95),
}


def main():
    for name, (max_distance, stop_distance, start, end) in ADVANCE.items():
        cls = unreal.load_object(None, '%s%s.%s_C' % (ROOT, name, name))
        cdo = unreal.get_default_object(cls)
        cdo.set_editor_property('advance_max_distance', max_distance)
        cdo.set_editor_property('advance_stop_distance', stop_distance)
        cdo.set_editor_property('advance_start_time', start)
        cdo.set_editor_property('advance_end_time', end)
        unreal.EditorAssetLibrary.save_asset(ROOT + name, False)
        unreal.log_warning('ADVANCE| %s max %.0f stop %.0f %.2f-%.2f s' % (name, max_distance, stop_distance, start, end))


main()
