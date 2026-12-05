"""철산 내려찍기(Attack3)를 범위 공격으로, 돌진(Ram) 판정을 몸통까지 넓힌다(12/05).

Attack3: 두 손으로 땅을 내려찍는데 판정이 팔·머리·몸통 칼날 판정이라, 옆에 서 있으면 몸에 밀려나며 안 맞았다.
  칼날 판정 4개를 지우고 손이 땅에 닿는 순간(1.25초) 범위 판정 하나로 바꾼다.
  게임 측정(몬스터 로컬, 캡슐 반높이 210 → 바닥 Z -210): 1.23~1.27초에 왼손 (118~166, -23~-10, -177),
  오른손 (140~176, 180, -55). 중심은 두 손 사이 바닥 쪽 (160, 60, -150), 반지름 260
  (두 손에서 바깥으로 130cm 이상, 몬스터 양옆까지 덮고 등 뒤는 덮지 않음).
Ram: 머리 쪽(Spine1~Head, 반지름 100)만 판정이라 맞기 어려웠다 → 몸통부터(Spine~Head), 반지름 120.

2차(같은 날): 맞을 때 플레이어가 몸통을 따라 옆으로 쭉 밀렸다. 측정하니 0.9~1.4초에 철산이 약 165cm 전진하며
(애니 이동 ~75 + Lunge 최대 150) 1.1초에 캡슐이 맞닿고, 타격 전에 플레이어를 옆으로 105~120cm 떠밀었다.
  - GA_Minotaur_Attack3: Lunge 끔(LungeMaxDistance 0), 애니 루트 이동 무시(bIgnoreAnimRootMotion) → 제자리 내려찍기.
    범위(반지름 260)가 앞을 덮으므로 전진이 없어도 맞는다.
  - 범위 판정 넉백: 내려찍은 자리에서 바깥으로(bKnockbackFromCenter), 거리 2배(KnockbackScale 2, 60 → 120cm).

다시 실행해도 같은 결과다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

M = '/Game/Knight/Creatures/Minotaur/Montages/'
AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
TRACE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MeleeTrace')
AREA = unreal.load_class(None, '/Script/knight.knightAnimNotify_MeleeArea')
log = lambda s: unreal.log_warning('SlamArea| ' + str(s))
ok_all = True

SLAM_TIME = 1.25
SLAM_OFFSET = '(X=160.000000,Y=60.000000,Z=-150.000000)'
SLAM_RADIUS = '260.000000'


def events(montage, cls):
    out = []
    for ev in AL.get_animation_notify_events(montage):
        obj = ev.get_editor_property('notify_state_class') or ev.get_editor_property('notify')
        if obj and obj.get_class() == cls:
            out.append((AL.get_anim_notify_event_trigger_time(ev), obj))
    return out


a3 = unreal.load_asset(M + 'AM_Minotaur_Attack3')
removed = ML.remove_notifies_of_class(a3, TRACE)
log('Attack3 removed %d melee traces' % removed)
areas = events(a3, AREA)
if not areas:
    track = AL.get_animation_notify_track_names(a3)[0]
    area = AL.add_animation_notify_event(a3, track, SLAM_TIME, AREA)
    areas = [(SLAM_TIME, area)] if area else []
for t, area in areas:
    ok = (ML.import_object_property(area, 'Offset', SLAM_OFFSET) and ML.import_object_property(area, 'Radius', SLAM_RADIUS)
          and ML.import_object_property(area, 'bKnockbackFromCenter', 'True') and ML.import_object_property(area, 'KnockbackScale', '2.000000'))
    ok_all = ok_all and ok
    log('Attack3 area %.3f %s' % (t, ok))
if not areas:
    ok_all = False
    log('ERR Attack3 area not added')

ga3 = unreal.load_asset('/Game/Knight/Creatures/Minotaur/Abilities/GA_Minotaur_Attack3')
cdo3 = unreal.get_default_object(ga3.generated_class())
for prop, text in (('LungeMaxDistance', '0.000000'), ('bIgnoreAnimRootMotion', 'True')):
    ok = ML.import_object_property(cdo3, prop, text)
    ok_all = ok_all and ok
    log('GA_Minotaur_Attack3 %s=%s %s' % (prop, text, ok))
cdo3.modify()
EAL.save_loaded_asset(ga3, only_if_is_dirty=False)
for line in ML.dump_object_properties(cdo3).splitlines():
    if line.startswith(('LungeMaxDistance', 'bIgnoreAnimRootMotion', 'RootMotionReach', 'Recoil')):
        log('  GA ' + line)

ram = unreal.load_asset(M + 'AM_Minotaur_Ram')
for t, state in events(ram, TRACE):
    ok = ML.import_object_property(state, 'TraceParams', '(StartSocket="Bip001-Spine",EndSocket="Bip001-Head",Radius=120.000000,BladeSamples=4)')
    ok_all = ok_all and ok
    log('Ram trace %.3f -> Spine-Head r120 %s' % (t, ok))

for montage in (a3, ram):
    montage.modify()
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    for line in ML.describe_notifies(montage):
        if 'Melee' in line:
            log('  %s %s' % (montage.get_name(), line[:200]))
    for t, obj in events(montage, TRACE) + events(montage, AREA):
        props = [l for l in ML.dump_object_properties(obj).splitlines() if l.startswith(('TraceParams', 'Offset', 'Radius', 'bKnockback', 'Knockback'))]
        log('  %s %.3f %s' % (montage.get_name(), t, ' ; '.join(props)))
log('END ok=%s' % ok_all)
