"""잔향 근접 판정을 실제로 닿는 부위와 시점에 맞춘다 (#1170).

게임 측정(변경 전, 패링 순간 플레이어 캡슐과 가장 가까운 부위 사이 거리)
  WingStrike: 머리 100~120. 날개·꼬리·목 판정이 이미 굵기에 맞춰져 있어 그대로 둔다.
  Bite: 발 22~498. 발톱으로 앞을 내려차는 동작인데 몸 앞 533 구 하나로 판정해, 발이 닿지 않는 950cm 앞에서도 패링됐다.
  ShoulderSlam: 머리 428~514. 몸이 날아오는 도중(발동 1.077초, 몽타주 0.73)에 몸 앞 467 구로 판정했다. 몸이 닿는 건 몽타주 0.85 이후다.

Bite (발톱 차기)
  발 궤적(몽타주 시각, 몬스터 기준 앞/높이): 0.94 (190, 375) → 1.01 (377, 234) → 1.06 왼발 (507, 98) 착지, 오른발은 1.18~1.24 착지.
  다리 굵기(피직스 에셋, 스케일 8)와 발가락 길이(발에서 약 50cm)에 여유를 두어 종아리~발목 110, 발목~발 120으로 훑는다.
  몸 앞 구 판정은 끈다(AreaRadius 0, bTraceBeforeImpacts). 패링 예고는 발 구간만 달아오른다.
  닿는 거리가 1000 → 약 700으로 줄어 선택 거리(MaxRange)를 1067 → 700으로 맞춘다.

ShoulderSlam (몸통 박치기)
  몸이 이동 캡슐(반지름 267)보다 앞으로 나오지 않아 몸 굵기 판정으로는 타깃에 닿지 않는다. 구 판정은 유지하되
  몸이 내려앉는 때(발동 1.20초, 몽타주 0.86)로 늦추고 반지름을 467 → 300으로 줄인다.

다시 실행해도 같은 결과다(판정 구간을 지우고 표대로 다시 놓는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

BASE = '/Game/Knight/Creatures/Janhyang/'
AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
TRACE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MeleeTrace')
log = lambda s: unreal.log_warning('HitShape| ' + str(s))
ok_all = True


def trace(start, end, radius, samples=3, tell=False):
    return '(StartSocket="%s",EndSocket="%s",Radius=%f,BladeSamples=%d,bParryTell=%s)' % (start, end, radius, samples, tell)


def leg(side):
    return [trace('calf_' + side, 'hock_' + side, 110.0), trace('hock_' + side, 'foot_' + side, 120.0, 3, True)]


# 몽타주 → [(시작, 길이, 판정 목록)]. 왼발이 먼저 닿고 오른발이 뒤따른다.
TRACES = {
    'Bite': [(0.96, 0.16, leg('L')), (0.96, 0.28, leg('R'))],
}

# 어빌리티 → {속성: 값}
ABILITIES = {
    'Bite': {'bTraceBeforeImpacts': 'True', 'AreaRadius': '0.0', 'Selection': '(MaxRange=700.0)'},
    'ShoulderSlam': {'WindupTime': '1.2', 'AreaRadius': '300.0'},
    # 급강하는 구르기나 가드로만 받는다. 경고가 이미 패링 불가로 뜨고 있었다. 가드하면 깨지지 않고 크게 밀린다.
    'Dive': {'HitParams': '(bCanBeParried=False)', 'GuardReaction': 'Heavy'},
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
    montage = unreal.load_asset(BASE + 'Montages/AM_Janhyang_' + name)
    removed = ML.remove_notifies_of_class(montage, TRACE)
    added = 0
    for start, duration, shapes in windows:
        for text in shapes:
            state = AL.add_animation_notify_state_event(montage, track_name(montage, added), start, duration, TRACE)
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
    asset = unreal.load_asset(BASE + 'Abilities/GA_Janhyang_' + name)
    cdo = unreal.get_default_object(asset.generated_class())
    results = ['%s=%s %s' % (key, value, set_prop(cdo, key, value)) for key, value in props.items()]
    cdo.modify()
    EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    log('GA_Janhyang_%s %s' % (name, ', '.join(results)))
    for line in ML.dump_object_properties(cdo).splitlines():
        if line.startswith(tuple(props)):
            log('    ' + line[:260])

log('END ok=%s' % ok_all)
