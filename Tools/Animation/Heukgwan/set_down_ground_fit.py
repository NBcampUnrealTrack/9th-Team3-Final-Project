"""흑관 그로기 바닥 맞춤: 누워 있는 동안 몸통·머리 바디 아래면이 지면에 닿게 한다.

DA_Heukgwan DownRagdoll의 GroundFit 값을 맞춘다(여러 번 돌려도 같은 결과).
다리 배치 노드가 다운 커브(CreatureDownPhysics)만큼 골반을 기울이고 내린다. 발은 바닥 아래로 들어가지 않게 받친다.
피직스 에셋에 바디가 없는 뼈는 게임 로그에 "ground fit bone ... has no body"로 남는다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

DA = '/Game/Knight/Creatures/Heukgwan/Data/DA_Heukgwan'
BONES = ('pelvis', 'spine_01', 'spine_02', 'neck_01', 'head')
MAX_SINK = 300.0
MAX_RAISE = 150.0
MAX_TILT = 12.0
CLEARANCE = 0.0


def log(s):
    unreal.log_warning('DGF| ' + str(s))


da = unreal.load_asset(DA)
down = da.get_editor_property('down_ragdoll')
down.set_editor_property('ground_fit_bones', [unreal.Name(b) for b in BONES])
down.set_editor_property('ground_fit_max_sink', MAX_SINK)
down.set_editor_property('ground_fit_max_raise', MAX_RAISE)
down.set_editor_property('ground_fit_max_tilt', MAX_TILT)
down.set_editor_property('ground_fit_clearance', CLEARANCE)
da.set_editor_property('down_ragdoll', down)
unreal.EditorAssetLibrary.save_loaded_asset(da, False)
log('saved ' + da.get_editor_property('down_ragdoll').export_text()[:400])
