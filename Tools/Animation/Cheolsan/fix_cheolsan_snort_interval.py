"""철산(Minotaur) 콧김 Cue가 쉬는 시간 없이 0.9초마다 반복되던 것을 고친다(12/04).

예전 구조 Looping → Concatenator(Delay, 소리)에서는 Concatenator가 소리를 내지 않는 입력(자식 없는 Delay)을
바로 건너뛰어 콧김이 끊김 없이 이어 붙었다. SetSoundCueRepeatDelay가 Looping → Delay → 소리로 고쳐 짠다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import unreal

CUE = '/Game/Knight/Creatures/Minotaur/Sounds/SC_Minotaur_Snort'
DELAY_MIN, DELAY_MAX = 15.0, 25.0

log = lambda s: unreal.log_warning('SnortFix| ' + str(s))
lib = unreal.knightMonsterRecipeLibrary
cue = unreal.load_asset(CUE)
log('before %s' % lib.describe_sound_cue(cue))
if lib.set_sound_cue_repeat_delay(cue, DELAY_MIN, DELAY_MAX):
    unreal.EditorAssetLibrary.save_loaded_asset(cue, only_if_is_dirty=False)
    log('after %s' % lib.describe_sound_cue(cue))
    log('END')
else:
    log('ERR')
