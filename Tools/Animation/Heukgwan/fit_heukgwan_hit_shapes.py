"""흑관 근접 판정을 머리·앞발 굵기에 맞추고, 앞발 내려찍기를 "내려오는 앞발(패링 가능) → 착지 충격파(패링 불가)"로 나눈다 (#1170).

게임 측정(변경 전, 패링 순간 플레이어 캡슐과 부위 사이 거리):
  Bite 턱 156~224, ClawCombo 앞발 176 / 발끝 190~249.
  PawSlam 발끝 212~323, GrabPin 발끝 168~347. 둘 다 몸 앞 큰 구(470, 420) 하나로 착지 순간에만 판정했다.
  PawSlam은 몸이 타깃을 정면으로 보는데 오른 앞발은 정면에서 오른쪽 250cm에 떨어져, 정면에 선 대상은 앞발과 닿지 않았다.

피직스 에셋 실측(메시 스케일 12 × 캡슐 스케일 0.9, cm): 위팔 59, 아래팔 53, 앞발 46, 머리 75, 턱 24.
판정 반지름은 여기에 여유를 둔다.
  휘두르기(ClawCombo): 아래팔~앞발 150 → 120, 앞발~발끝 170 → 120. 패링 예고(달아오름)는 발끝 구간만.
  물기(Bite): 머리~턱 200 → 140, 송곳니 160 → 120. 입이 타깃을 따라가므로(Head Aim) 반지름을 줄여도 닿는다.
  내려찍기(PawSlam, GrabPin): 위팔~아래팔 130, 아래팔~앞발 130, 앞발~발끝 150. 손바닥 전체가 내려오므로 휘두르기보다 넓게 둔다.

내려찍기 궤적(몽타주 시각, 오른 앞발 높이 실측)
  PawSlam_Raised: 2.90까지 높이 670 → 3.20에 450 → 3.865 착지. 충격파는 발동 2.62초(몽타주 3.89).
  GrabPin_Clasp: 1.57에 높이 430 → 1.88 착지. 충격파는 착지 전(1.78초, 몽타주 1.83)에 나가던 것을 착지 직후(1.86초, 몽타주 1.96)로 옮긴다.
앞발 판정은 앞발이 플레이어 키 근처로 내려오는 구간에만 연다.

PawSlam은 시작 회전을 -20도로 틀어 오른 앞발이 타깃 위에 떨어지게 하고, 충격파 중심도 앞발이 닿는 자리로 옮긴다.
같은 몽타주를 쓰는 FrenzySlam은 판정 구간을 듣지 않으므로(bTraceBeforeImpacts 꺼짐) 그대로다.
ClawSwipe 몽타주는 지금 쓰는 어빌리티가 없어 건드리지 않는다.

다시 실행해도 같은 결과다(판정 구간을 지우고 표대로 다시 놓는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

BASE = '/Game/Knight/Creatures/Heukgwan/'
AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
TRACE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MeleeTrace')
log = lambda s: unreal.log_warning('HitShape| ' + str(s))
ok_all = True


def trace(start, end, radius, samples=3, tell=False):
    return '(StartSocket="%s",EndSocket="%s",Radius=%f,BladeSamples=%d,bParryTell=%s)' % (start, end, radius, samples, tell)


SWIPE_ARM = [trace('forearm_R', 'front_paw_R', 120.0, 4), trace('front_paw_R', 'front_toe_02_02_R', 120.0, 4, True)]
SLAM_ARM = [trace('upperarm_R', 'forearm_R', 130.0), trace('forearm_R', 'front_paw_R', 130.0, 4),
            trace('front_paw_R', 'front_toe_02_02_R', 150.0, 4, True)]

# 몽타주 → [(시작, 길이, 판정 목록)]
TRACES = {
    'Bite': [(0.70, 0.25, [trace('head', 'jaw', 140.0, 4, True), trace('BiteFang_Upper', 'BiteFang_Lower', 120.0, 4, True)])],
    'ClawCombo': [(1.05, 0.50, SWIPE_ARM)],
    'PawSlam_Raised': [(3.15, 0.74, SLAM_ARM)],
    'GrabPin_Clasp': [(1.62, 0.34, SLAM_ARM)],
}

# 어빌리티 → {속성: 값}. AreaOffset은 캡슐 스케일(0.9) 전 값이다. 앞발이 닿는 자리(693, 247) / 0.9.
ABILITIES = {
    'PawSlam': {'bTraceBeforeImpacts': 'True', 'StartTurnYaw': '-20.0', 'AreaOffset': '(X=770.0,Y=275.0,Z=-300.0)'},
    'GrabPin': {'bTraceBeforeImpacts': 'True', 'WindupTime': '1.86'},
}


def set_prop(obj, name, text):
    global ok_all
    ok = ML.import_object_property(obj, name, text)
    ok_all = ok_all and ok
    return ok


def track_name(montage, index):
    name = 'Hit%d' % (index + 1)
    if unreal.Name(name) not in AL.get_animation_notify_track_names(montage):
        AL.add_animation_notify_track(montage, name)
    return name


for name, windows in TRACES.items():
    montage = unreal.load_asset(BASE + 'Montages/AM_Heukgwan_' + name)
    removed = ML.remove_notifies_of_class(montage, TRACE)
    added = 0
    for start, duration, shapes in windows:
        for index, text in enumerate(shapes):
            state = AL.add_animation_notify_state_event(montage, track_name(montage, index), start, duration, TRACE)
            if state and set_prop(state, 'TraceParams', text):
                added += 1
            else:
                ok_all = False
                log('ERR %s trace %.2f %s' % (name, start, text))
    montage.modify()
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    log('%s traces removed %d, added %d' % (name, removed, added))
    for line in ML.describe_notifies(montage):
        if 'Melee' in line:
            log('    ' + line[:220])

for name, props in ABILITIES.items():
    asset = unreal.load_asset(BASE + 'Abilities/GA_Heukgwan_' + name)
    cdo = unreal.get_default_object(asset.generated_class())
    results = ['%s=%s %s' % (key, value, set_prop(cdo, key, value)) for key, value in props.items()]
    cdo.modify()
    EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    log('GA_Heukgwan_%s %s' % (name, ', '.join(results)))
    for line in ML.dump_object_properties(cdo).splitlines():
        if line.startswith(tuple(props)):
            log('    ' + line[:200])

log('END ok=%s' % ok_all)
