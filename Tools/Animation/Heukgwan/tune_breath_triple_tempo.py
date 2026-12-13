"""흑관 3연발 브레스(BreathTriple)의 박자를 당기고, 예고를 실제 판정(패링 가능)에 맞춘다.

예고
  탄은 평소에 패링되는데 예고는 패링 불가로 떴다. 예고를 패링 가능으로 바꾼다.
  분노 중에는 탄이 패링 불가가 되고(bUnparryableWhenEnraged) 예고도 코드에서 패링 불가로 바뀐다.

박자
  몽타주 재생 속도를 RATE배로 올리고, 발사 시각(ShotTimes)을 같은 비율로 당겨 입을 내미는 동작과 발사가 계속 맞게 한다.
  기준 발사 시각(BASE_SHOTS)은 재생 속도 1.0일 때 입을 내미는 몽타주 시각이다.
  탄 속도도 올린다. 발 사이 간격이 패링 뒤에 몇 걸음 다가설 수 있는 길이로 남아야 한다.
    발 사이 간격 = (BASE_SHOTS 간격 1.528) / RATE
    날아오는 시간 = 거리 / PROJECTILE_SPEED

다시 실행해도 같은 결과다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

BASE = '/Game/Knight/Creatures/Heukgwan/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda text: unreal.log_warning('BreathTempo| ' + str(text))

BASE_SHOTS = (3.75, 5.278, 6.806)
RATE = 1.3
PROJECTILE_SPEED = 4200.0

montage = unreal.load_asset(BASE + 'Montages/AM_Heukgwan_BreathTriple')
ability = unreal.load_asset(BASE + 'Abilities/GA_Heukgwan_BreathTriple')
cdo = unreal.get_default_object(ability.generated_class())

montage.modify()
montage.set_editor_property('rate_scale', RATE)
ok = EAL.save_loaded_asset(montage, only_if_is_dirty=False)

props = {
    'ShotTimes': '(%s)' % ','.join('%.3f' % (time / RATE) for time in BASE_SHOTS),
    'ProjectileSpeed': '%.1f' % PROJECTILE_SPEED,
    'Warning': '(bParryable=True)',
}
for key, value in props.items():
    ok = ML.import_object_property(cdo, key, value) and ok
cdo.modify()
ok = EAL.save_loaded_asset(ability, only_if_is_dirty=False) and ok

log('montage rate=%.2f length=%.2f' % (montage.get_editor_property('rate_scale'), montage.get_play_length()))
for line in ML.dump_object_properties(cdo).splitlines():
    if line.startswith(tuple(props)):
        log('    ' + line[:260])
log('END ok=%s' % ok)
