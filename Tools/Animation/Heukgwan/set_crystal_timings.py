"""흑관 결정의 오염 유지 시간과 폭발 예고 시간을 맞춘다.

- ContaminatedTime 40초: 오염된 결정을 강공격으로 터뜨릴 기회를 넉넉히 준다. 마지막 오염부터 다시 센다.
  지나면 방치 자폭 예고로 넘어간다(bExplodeOnContaminationExpire, 플레이어만 맞는다).
- PrimeTime 3초: 양손 무기 강공격은 후딜레이가 길어서 2초로는 폭발 범위를 벗어나거나 구르기를 준비하기 어렵다.
  예고 빛(머티리얼 Prime)은 PrimeTime에 맞춰 차오르므로 따로 손대지 않는다.
  경고음(S_Heukgwan_Crystal_Detonate_Warn)은 같은 시간에 맞춘 3.15초 버전이다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
여러 번 실행해도 결과가 같다.
"""
import unreal

CONTAMINATED_TIME = 40.0
PRIME_TIME = 3.0
CRYSTALS = (
    '/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal',
    '/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal_B',
    '/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal_C',
)

for path in CRYSTALS:
    name = path.rsplit('/', 1)[1]
    cls = unreal.load_object(None, '%s.%s_C' % (path, name))
    cdo = unreal.get_default_object(cls)
    before = (cdo.get_editor_property('contaminated_time'), cdo.get_editor_property('prime_time'))
    cdo.set_editor_property('contaminated_time', CONTAMINATED_TIME)
    cdo.set_editor_property('prime_time', PRIME_TIME)
    unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)
    sound = cdo.get_editor_property('prime_sound')
    unreal.log_warning('CRYSTAL| %s contaminated %.1f -> %.1f, prime %.2f -> %.2f, self-destruct %s, warn sound %.2fs' % (
        name, before[0], CONTAMINATED_TIME, before[1], PRIME_TIME, cdo.get_editor_property('explode_on_contamination_expire'),
        sound.get_editor_property('duration') if sound else -1.0))
