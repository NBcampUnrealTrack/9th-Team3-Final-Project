"""락온 데미지 계기(#1201): HUD 위젯을 만들고 레이아웃에 넣는다.

만드는 것(이미 있으면 그대로 둔다. 여러 번 돌려도 같은 결과):
  - WBP_HUDImpactReadout: UknightHUDImpactReadout 블루프린트(자식 위젯 없음, NativePaint로 그림)
  - WBP_HUDLayout: MonsterReadout 바로 뒤에 화면 전체 크기로 ImpactReadout 추가(락온 이름판 아래에 그려짐)

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

HUD = '/Game/Knight/UI/HUD/'

EAL = unreal.EditorAssetLibrary
UI = unreal.knightUIEditorLibrary


def log(s):
    unreal.log_warning('IMPACT| ' + str(s))


widget_path = HUD + 'WBP_HUDImpactReadout'
if not EAL.does_asset_exist(widget_path):
    factory = unreal.WidgetBlueprintFactory()
    factory.set_editor_property('parent_class', unreal.knightHUDImpactReadout)
    unreal.AssetToolsHelpers.get_asset_tools().create_asset('WBP_HUDImpactReadout', HUD.rstrip('/'), unreal.WidgetBlueprint, factory)
widget = unreal.load_asset(widget_path)
unreal.BlueprintEditorLibrary.compile_blueprint(widget)
EAL.save_loaded_asset(widget, only_if_is_dirty=False)
log('widget %s ok: %s' % (widget_path, widget is not None))

layout = unreal.load_asset(HUD + 'WBP_HUDLayout')
inserted = UI.insert_full_screen_widget(layout, widget.generated_class(), 'ImpactReadout', 'MonsterReadout')
log('layout insert: %s (False면 이미 있음)' % inserted)
if inserted:
    unreal.BlueprintEditorLibrary.compile_blueprint(layout)
    EAL.save_loaded_asset(layout, only_if_is_dirty=False)

log('END')
