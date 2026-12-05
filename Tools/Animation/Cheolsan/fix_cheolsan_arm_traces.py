"""철산 팔 공격 판정을 실제로 휘두르는 팔에 맞춘다(12/05).

팔 판정 반지름을 87 → 45로 줄인 뒤 드러난 문제: 미노타우르스 몽타주를 철산 골격으로 옮기면서 판정 뼈가
철산 동작과 어긋난 곳이 있었다. 게임 측정(거리 300·220·측면 ±150)에서 확인한 것:
- Attack3(내려찍기): 왼팔이 플레이어 캡슐을 35~39cm 파고드는데 판정은 머리·몸통뿐이었다.
  범위 공격으로 바꿨다(make_cheolsan_slam_area.py). 이 스크립트는 Attack3를 건드리지 않는다.
- Attack5 첫 타: 휘두르는 팔은 왼팔(-22cm). 왼팔은 아래팔~손만 판정이라 위팔까지 넓힌다(오른팔 판정은 그대로, 218cm 이상 떨어져 닿지 않음).
- Attack5 둘째 타: 오른팔이 -29cm까지 들어오는데 판정은 머리·몸통 → 머리 판정을 오른팔로 바꾼다.
- Attack2·Attack5 후려치기: 아래팔~손만 판정이라 팔뚝이 캡슐 겉면을 아슬아슬하게 지나가면 빗나감 → 위팔~손 전체.
반지름은 45 그대로 둔다(판정이 보이는 것보다 일찍 나던 문제를 되살리지 않기 위해).

다시 실행해도 같은 결과다(이미 바뀐 판정은 건너뛴다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

M = '/Game/Knight/Creatures/Minotaur/Montages/'
AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
TRACE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MeleeTrace')
log = lambda s: unreal.log_warning('ArmTrace| ' + str(s))
ok_all = True


def params(start, end, radius=45.0):
    return '(StartSocket="%s",EndSocket="%s",Radius=%f,BladeSamples=4)' % (start, end, radius)


def traces(montage):
    """(시작 시각, 끝 시각, 노티파이 상태, 시작 뼈, 끝 뼈) 목록."""
    out = []
    for ev in AL.get_animation_notify_events(montage):
        state = ev.get_editor_property('notify_state_class')
        if not state or state.get_class() != TRACE:
            continue
        text = ML.dump_object_properties(state)
        start = text.split('StartSocket="')[1].split('"')[0]
        end = text.split('EndSocket="')[1].split('"')[0]
        t = AL.get_anim_notify_event_trigger_time(ev)
        out.append((t, t + AL.get_anim_notify_event_duration(ev), state, start, end))
    return out


def retarget(montage, near, old_start, old_end, new_start, new_end):
    """near 시각에 시작하는 old 판정을 new 뼈로 바꾼다."""
    global ok_all
    for t0, t1, state, s, e in traces(montage):
        if abs(t0 - near) > 0.02:
            continue
        if (s, e) == (new_start, new_end):
            log('  %s %.3f already %s-%s' % (montage.get_name(), t0, s, e))
            return
        if (s, e) == (old_start, old_end):
            ok = ML.import_object_property(state, 'TraceParams', params(new_start, new_end))
            ok_all = ok_all and ok
            log('  %s %.3f-%.3f %s-%s -> %s-%s %s' % (montage.get_name(), t0, t1, s, e, new_start, new_end, ok))
            return
    ok_all = False
    log('  ERR %s: no %s-%s trace at %.3f' % (montage.get_name(), old_start, old_end, near))


a2 = unreal.load_asset(M + 'AM_Minotaur_Attack2')
retarget(a2, 0.48, 'Bip001-L-Forearm', 'Bip001-L-Hand', 'Bip001-L-UpperArm', 'Bip001-L-Hand')

a5 = unreal.load_asset(M + 'AM_Minotaur_Attack5')
retarget(a5, 0.48, 'Bip001-L-Forearm', 'Bip001-L-Hand', 'Bip001-L-UpperArm', 'Bip001-L-Hand')
retarget(a5, 1.468, 'Bip001-Neck', 'Bip001-Head', 'Bip001-R-UpperArm', 'Bip001-R-Hand')

for montage in (a2, a5):
    montage.modify()
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    for t0, t1, state, s, e in traces(montage):
        log('  final %s %.3f-%.3f %s-%s' % (montage.get_name(), t0, t1, s, e))
    for line in ML.describe_notifies(montage):
        if 'MeleeTrace' in line:
            log('    ' + line[:200])
log('END ok=%s' % ok_all)
