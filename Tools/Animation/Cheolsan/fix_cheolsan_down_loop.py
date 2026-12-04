"""철산 그로기 다운 몽타주에 Loop 구간을 되살린다(12/04 튜토리얼 검사).

2차 피드백(polish_cheolsan_feedback2.py)에서 AM_Minotaur_Down을 AN_Cheolsan_Down_KnockBack 한 클립(Default 구간 하나)으로
다시 만들면서 Loop 구간이 없어졌다. 튜토리얼은 다운 몽타주가 Loop 구간에 있을 때만 그로기 안내를 띄우므로
(UknightGameplayAbility_MonsterReaction::GetKnockdownPoseTimeRemaining) 안내가 한 번도 나오지 않았다.

같은 애니를 두 구간으로 나눈다.
- Default: 0 ~ FALL+MIX(넘어져 등이 바닥에 닿고 013 DownStay로 섞이는 데까지). 소리·땅 충격 노티파이는 모두 이 안에 있어 시간이 그대로다.
- Loop: 그 뒤 013 DownStay 한 주기. 자기 자신으로 이어져 GA_Minotaur_Down HoldTime 동안 엎드린 채 반복한다.
  AN_Cheolsan_Down_KnockBack의 뒷부분은 013을 주기 그대로 이어 붙인 것이라 한 주기를 잘라도 이음매는 원래와 같다.

다시 실행해도 같은 결과다. 실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
A = '/Game/Knight/Creatures/Cheolsan/Animations/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanDownLoop| ' + str(s))

FALL, MIX = 1.11, 0.2    # polish_cheolsan_feedback2.py와 같은 값

down_anim = unreal.load_asset(A + 'AN_Cheolsan_Down_KnockBack')
period = unreal.load_asset(A + 'AN_Cheolsan_013_DownStay').get_play_length()
loop_start = FALL + MIX
loop_end = loop_start + period
ok = loop_end <= down_anim.get_play_length() + 1e-4
if not ok:
    log('ERR Down_KnockBack %.3f is shorter than one DownStay loop %.3f~%.3f' % (down_anim.get_play_length(), loop_start, loop_end))
else:
    montage = unreal.load_asset(R + 'Montages/AM_Minotaur_Down')
    ok = ML.rebuild_montage_clips(montage, [down_anim, down_anim], [0.0, loop_start], [loop_start, loop_end], ['Default', 'Loop'], 'Loop')
    if ok:
        EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    log('Down sections Default 0~%.3f, Loop %.3f~%.3f (self loop) len=%.3f %s' % (
        loop_start, loop_start, loop_end, montage.get_play_length(), ML.describe_notifies(montage)))
log('END ok=%s' % ok)
