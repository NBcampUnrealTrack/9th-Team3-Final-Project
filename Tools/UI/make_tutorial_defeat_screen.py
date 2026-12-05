"""튜토리얼 패배 창 WBP_KnightTutorialDefeat를 만든다(없으면 생성, 있으면 트리를 다시 짠다).

부모: UknightTutorialDefeatScreen. 트리: knightUIEditorLibrary.build_tutorial_defeat
(블러 + 검은 막 + 레이드 결과창과 같은 보고 패널, "재시작하시겠습니까?", 재시작 / 로비로 돌아가기).
디자이너에서 손본 뒤 다시 돌리면 트리가 덮어써지니 주의한다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

DIR = '/Game/Knight/UI/Screens'
NAME = 'WBP_KnightTutorialDefeat'
STYLE = '/Game/Knight/UI/Style/'
log = lambda s: unreal.log_warning('DefeatUI| ' + str(s))

EAL = unreal.EditorAssetLibrary
parent = unreal.load_class(None, '/Script/knightUI.knightTutorialDefeatScreen')
path = DIR + '/' + NAME
wbp = unreal.load_asset(path) if EAL.does_asset_exist(path) else None
if not wbp:
    factory = unreal.WidgetBlueprintFactory()
    factory.set_editor_property('parent_class', parent)
    wbp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, DIR, unreal.WidgetBlueprint, factory)
    log('created %s' % path)

button = unreal.load_asset('/Game/Knight/UI/Common/WBP_KnightButton').generated_class()
style = lambda n: unreal.load_asset(STYLE + n).generated_class()
ok = unreal.knightUIEditorLibrary.build_tutorial_defeat(wbp, button, style('TS_Knight_Title'), style('TS_Knight_BodyDim'))
unreal.BlueprintEditorLibrary.compile_blueprint(wbp)
EAL.save_loaded_asset(wbp, only_if_is_dirty=False)
log('END ok=%s' % ok)
