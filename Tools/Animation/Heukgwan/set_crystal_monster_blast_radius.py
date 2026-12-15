"""흑관 결정 폭발이 보스를 잡는 반경을 넓힌다.

플레이어 피해 반경(ExplosionRadius 1100)은 그대로 두고, 몬스터가 휘말리는 반경(MonsterExplosionRadius)만 1600으로 둔다.
결정을 강공격으로 친 뒤 폭발까지 예고 시간(PrimeTime) 동안 보스가 조금 움직여도 폭발에 걸리게 한다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
여러 번 실행해도 결과가 같다.
"""
import unreal

MONSTER_RADIUS = 1600.0
CRYSTALS = (
    '/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal',
    '/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal_B',
    '/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal_C',
)

for path in CRYSTALS:
    name = path.rsplit('/', 1)[1]
    cls = unreal.load_object(None, '%s.%s_C' % (path, name))
    cdo = unreal.get_default_object(cls)
    before = cdo.get_editor_property('monster_explosion_radius')
    cdo.set_editor_property('monster_explosion_radius', MONSTER_RADIUS)
    unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)
    unreal.log_warning('CRYSTAL| %s monster radius %.0f -> %.0f (player radius %.0f)' % (
        name, before, MONSTER_RADIUS, cdo.get_editor_property('explosion_radius')))
