"""흑관 앞발 내려찍기(PawSlam)의 들어 올리는 구간을 빠르게 한다.

AM_Heukgwan_PawSlam_Raised의 몽타주 1.5~2.8초(앞발을 들고 머리를 천천히 올리는 구간)에 Knight Play Rate 구간을 넣는다.
몽타주 시간축은 그대로라 근접 판정·지면 충격·이펙트 노티파이는 옮기지 않는다.
이 몽타주를 쓰는 두 어빌리티(GA_Heukgwan_PawSlam, GA_Heukgwan_FrenzySlam)는 WindupTime을 실제 초로 재므로,
줄어든 시간만큼 WindupTime을 당긴다.

이미 같은 구간이 들어가 있으면 아무것도 바꾸지 않는다.

실행:
UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=Tools/Animation/Heukgwan/speed_up_pawslam_raise.py
"""
import unreal

MONTAGE = '/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_PawSlam_Raised'
ABILITIES = (
    '/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_PawSlam',
    '/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_FrenzySlam',
)
RAISE_START = 1.5
RAISE_END = 2.8
RAISE_RATE = 2.0
# 판정이 나는 몽타주 위치(두 번째 Ground Impact). 이 위치까지의 실제 시간 차이만큼 WindupTime을 당긴다.
IMPACT_POSITION = 3.865


def log(msg):
    unreal.log_warning('PAWSLAM| ' + msg)


def ev_duration(ev):
    import re
    return float(re.search(r',Duration=([0-9.]+)', ev.export_text()).group(1))


def ev_start(ev):
    # FAnimNotifyEvent 자체의 위치(LinkValue)는 export 문자열의 마지막 LinkValue다(앞의 것은 EndLink).
    import re
    return float(re.findall(r'LinkValue=([-0-9.]+)', ev.export_text())[-1])


def play_seconds(windows, start, end):
    cuts = sorted({start, end} | {min(max(t, start), end) for w in windows for t in w[:2]})
    seconds = 0.0
    for a, b in zip(cuts, cuts[1:]):
        if b <= a:
            continue
        mid = (a + b) * 0.5
        rate = 1.0
        for w in windows:
            if w[0] <= mid < w[1]:
                rate *= w[2]
        seconds += (b - a) / rate
    return seconds


def main():
    montage = unreal.load_asset(MONTAGE)
    windows = []
    for ev in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = ev.get_editor_property('notify_state_class')
        if state and state.get_class().get_name() == 'knightAnimNotifyState_PlayRate':
            s = ev_start(ev)
            windows.append((s, s + ev_duration(ev), state.get_editor_property('play_rate')))
    log('rate windows before: %s' % [(round(a, 3), round(b, 3), round(r, 3)) for a, b, r in windows])
    if any(abs(a - RAISE_START) < 0.01 and abs(b - RAISE_END) < 0.01 for a, b, _ in windows):
        log('raise window already present, nothing to do')
        return

    before = play_seconds(windows, 0.0, IMPACT_POSITION)
    track = str(unreal.AnimationLibrary.get_animation_notify_track_names(montage)[0])
    state_class = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_PlayRate')
    state = unreal.AnimationLibrary.add_animation_notify_state_event(montage, track, RAISE_START, RAISE_END - RAISE_START, state_class)
    state.set_editor_property('play_rate', RAISE_RATE)
    windows.append((RAISE_START, RAISE_END, RAISE_RATE))
    after = play_seconds(windows, 0.0, IMPACT_POSITION)
    saved = before - after
    log('impact at montage %.3f: %.3f s -> %.3f s (saved %.3f s), track %s' % (IMPACT_POSITION, before, after, saved, track))
    unreal.EditorAssetLibrary.save_loaded_asset(montage, False)

    for path in ABILITIES:
        cls = unreal.load_object(None, '%s.%s_C' % (path, path.rsplit('/', 1)[1]))
        cdo = unreal.get_default_object(cls)
        old = cdo.get_editor_property('windup_time')
        new = round(old - saved, 3)
        cdo.set_editor_property('windup_time', new)
        log('%s WindupTime %.3f -> %.3f, StartTurnMaxTime %.3f' % (
            path.rsplit('/', 1)[1], old, new, cdo.get_editor_property('start_turn_max_time')))
        unreal.EditorAssetLibrary.save_asset(path, False)


main()
