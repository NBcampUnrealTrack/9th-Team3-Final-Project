"""잔열 근접 판정을 팔·머리·꼬리 굵기에 맞추고, 양발 내려찍기를 "내려오는 팔(패링 가능) → 착지 충격파(패링 불가)"로 나눈다 (#1170).

문제: 판정이 위팔~발끝을 반지름 187 구 하나로 훑어서, 패링 순간 앞발과 플레이어 사이가 232cm(= 187 + 플레이어 캡슐)였다.
양발 내려찍기는 내려오는 동안 판정이 없고 착지 순간 앞발 둘레 350 구로 패링까지 판정했다.

피직스 에셋 실측(메시 스케일 8 반영, cm): 위팔 109~114, 아래팔 85, 앞발 35~43, 머리·턱 56~71, 꼬리 3~6번 26~47.
판정 반지름은 여기에 여유를 둔다.
  팔: 위팔~아래팔 110, 아래팔~앞발 100, 앞발~발끝 100. 패링 예고(달아오름)는 발끝 구간만.
    발끝 소켓은 가운데 발가락 끝이라 양옆 발가락 폭을 더했다. 65로 두면 발톱이 몸 옆 70~90cm를 스치는데도 빗나갔다(게임 측정).
  머리(Bite): 260 → 190. 입 소켓이 턱 안쪽이라 무는 순간에도 플레이어와 177cm 떨어져 있다(게임 측정). 더 줄이면 정면에서도 빗나간다.
  꼬리(TurnSwipe): 300 → 150.
  양발 공격(Rake, 내려찍기): 두 앞발 사이·두 발끝 사이를 잇는 판정(110)을 더해 앞발 사이에 선 대상도 패링할 수 있게 한다.

내려찍기 궤적(몽타주 시각, 앞발 높이 실측): SlamBoth는 1.05에 꼭대기(1200) → 오른발 1.20, 왼발 1.25 착지.
SlamBothDelayed는 2.35 → 오른발 2.55, 왼발 2.63. ComboLRSlam 마무리는 3.60 → 오른발 3.75, 왼발 3.80.
팔 판정은 앞발이 플레이어 키 근처로 내려오는 구간에만 연다(예고 시각이 실제 닿는 때와 어긋나지 않게).
충격파는 두 발이 모두 닿은 직후 한 번에 낸다. 먼저 닿은 발의 충격파가 아직 내려오는 반대쪽 팔보다 먼저 맞지 않게 하기 위해서다.

다시 실행해도 같은 결과다(판정 구간을 지우고 표대로 다시 놓는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

BASE = '/Game/Knight/Creatures/Janyeol/'
AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
TRACE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MeleeTrace')
AREA = unreal.load_class(None, '/Script/knight.knightAnimNotify_MeleeArea')
log = lambda s: unreal.log_warning('HitShape| ' + str(s))
ok_all = True


def trace(start, end, radius, samples=3, tell=False):
    return '(StartSocket="%s",EndSocket="%s",Radius=%f,BladeSamples=%d,bParryTell=%s)' % (start, end, radius, samples, tell)


def arm(side):
    """위팔·아래팔·앞발 세 구간. 예고는 발끝 구간만."""
    return [trace('upperarm_' + side, 'forearm_' + side, 110.0),
            trace('forearm_' + side, 'front_paw_' + side, 100.0),
            trace('front_paw_' + side, 'front_digit_02_tip_' + side, 100.0, tell=True)]


def between_paws():
    """두 앞발 사이, 두 발끝 사이, 두 팔꿈치 사이(몸 쪽으로 바짝 붙어 선 대상)."""
    return [trace('front_paw_L', 'front_paw_R', 110.0, 8), trace('front_digit_02_tip_L', 'front_digit_02_tip_R', 110.0, 8),
            trace('forearm_L', 'forearm_R', 150.0, 6)]


BOTH = arm('L') + arm('R') + between_paws()

# 몽타주 → [(시작, 길이, 판정 목록)]
TRACES = {
    'SwipeL': [(0.75, 0.17, arm('L'))],
    'SwipeR': [(0.75, 0.17, arm('R'))],
    'Rake': [(2.40, 0.40, BOTH)],
    'ComboLRSlam': [(0.75, 0.17, arm('L')), (2.00, 0.17, arm('R')), (3.68, 0.15, BOTH)],
    'Bite': [(0.66, 0.26, [trace('head', 'mouth', 190.0, 3, True)])],
    'TurnSwipe': [(0.70, 2.30, [trace('tail_03', 'tail_07', 150.0, 6, True)]),
                  (2.20, 0.45, [trace('forearm_R', 'front_toes_R', 120.0, 4, True)])],
    'SlamBoth': [(1.13, 0.17, BOTH)],
    'SlamBothDelayed': [(2.47, 0.22, BOTH)],
}

# 몽타주 → (원래 시각, 새 시각): 착지 범위 판정을 패링 불가 충격파로. 새 시각은 두 발이 모두 닿은 직후.
AREAS = {'Rake': (2.76, 2.76), 'ComboLRSlam': (3.721, 3.81)}

# 어빌리티 → 충격파 시각(발동 후 몬스터 시간, 초). SlamBoth 몽타주는 0~1.0을 0.667배로 틀어 몽타주 1.28 = 1.78초.
IMPACTS = {'SlamBoth': 1.78, 'SlamBothDelayed': 2.67, 'SlamBothDelayed_P2': 2.67}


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
    montage = unreal.load_asset(BASE + 'Montages/AM_Janyeol_' + name)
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
    if name in AREAS:
        old_time, new_time = AREAS[name]
        found = False
        for ev in AL.get_animation_notify_events(montage):
            area = ev.get_editor_property('notify')
            time = AL.get_anim_notify_event_trigger_time(ev)
            if area and area.get_class() == AREA and (abs(time - old_time) < 0.02 or abs(time - new_time) < 0.02):
                found = set_prop(area, 'bUnparryable', 'True')
                if abs(time - new_time) >= 0.005:
                    found = ML.set_notify_time(montage, area, new_time) and found
        ok_all = ok_all and found
        log('%s area -> unparryable at %.3f %s' % (name, new_time, found))
    montage.modify()
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    log('%s traces removed %d, added %d' % (name, removed, added))
    for line in ML.describe_notifies(montage):
        if 'Melee' in line:
            log('    ' + line[:220])

for name, time in IMPACTS.items():
    asset = unreal.load_asset(BASE + 'Abilities/GA_Janyeol_' + name)
    cdo = unreal.get_default_object(asset.generated_class())
    impacts = '(%s)' % ','.join('(Time=%f,Socket="front_paw_%s",Radius=350.000000,MaxHeight=200.000000)' % (time, side) for side in 'RL')
    a = set_prop(cdo, 'Impacts', impacts)
    b = set_prop(cdo, 'bTraceBeforeImpacts', 'True')
    cdo.modify()
    EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    log('GA_Janyeol_%s impacts %.2f %s, trace first %s' % (name, time, a, b))
    for line in ML.dump_object_properties(cdo).splitlines():
        if line.startswith(('Impacts', 'bTraceBeforeImpacts')):
            log('    ' + line[:260])

log('END ok=%s' % ok_all)
