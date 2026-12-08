"""흑관 분노 가루 오라 오염 게이지(#1183): HUD 링 위젯과 데이터 값.

만드는 것(이미 있으면 값만 다시 맞춘다. 여러 번 돌려도 같은 결과):
  - WBP_HUDAuraContamination: UknightHUDAuraContamination 블루프린트(자식 위젯 없음, NativePaint로 그림)
  - WBP_HUDLayout: MonsterReadout 바로 뒤에 화면 전체 크기로 AuraContamination 추가(조준점 오른쪽 아래에 그려짐)
  - GE_Heukgwan_DustAura: bAnnounceBurnWarning 끔(가루 오라에서 "기체 표면 과열" 화상 경고가 나오지 않게)
  - DA_Heukgwan: EnragedAuraFillTime 5초, 처음 오염될 때 띄우는 [AI] 자막

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

HUD = '/Game/Knight/UI/HUD/'
HEUKGWAN = '/Game/Knight/Creatures/Heukgwan/'
FILL_TIME = 5.0
HINT = '오염 감지. 오염 범위에서 벗어나십시오.'

EAL = unreal.EditorAssetLibrary
UI = unreal.knightUIEditorLibrary
ML = unreal.knightMontageEditLibrary


def log(s):
    unreal.log_warning('AURA| ' + str(s))


ok_all = True

# --- 1. 링 위젯 ---
widget_path = HUD + 'WBP_HUDAuraContamination'
if not EAL.does_asset_exist(widget_path):
    factory = unreal.WidgetBlueprintFactory()
    factory.set_editor_property('parent_class', unreal.knightHUDAuraContamination)
    unreal.AssetToolsHelpers.get_asset_tools().create_asset('WBP_HUDAuraContamination', HUD.rstrip('/'), unreal.WidgetBlueprint, factory)
widget = unreal.load_asset(widget_path)
unreal.BlueprintEditorLibrary.compile_blueprint(widget)
EAL.save_loaded_asset(widget, only_if_is_dirty=False)
log('widget %s parent ok: %s' % (widget_path, widget is not None))

# --- 2. HUD 레이아웃 ---
layout = unreal.load_asset(HUD + 'WBP_HUDLayout')
inserted = UI.insert_full_screen_widget(layout, widget.generated_class(), 'AuraContamination', 'MonsterReadout')
log('layout insert: %s (False면 이미 있음)' % inserted)
if inserted:
    unreal.BlueprintEditorLibrary.compile_blueprint(layout)
    EAL.save_loaded_asset(layout, only_if_is_dirty=False)

# --- 3. 가루 오라 효과: 화상 경고 끔 ---
ge = unreal.load_asset(HEUKGWAN + 'Effects/GE_Heukgwan_DustAura')
ge_cdo = unreal.get_default_object(ge.generated_class())
ok_all = ML.import_object_property(ge_cdo, 'bAnnounceBurnWarning', 'False') and ok_all
EAL.save_loaded_asset(ge, only_if_is_dirty=False)
log('GE announce_burn_warning=%s' % ge_cdo.get_editor_property('announce_burn_warning'))
log('GE ' +' | '.join(l for l in ML.dump_object_properties(ge_cdo).splitlines()
                       if l.startswith(('bAnnounceBurnWarning', 'DurationPolicy', 'DurationMagnitude', 'Period', 'Modifiers', 'Executions'))))

# --- 4. 흑관 정의 ---
definition = unreal.load_asset(HEUKGWAN + 'Data/DA_Heukgwan')
definition.set_editor_property('enraged_aura_fill_time', FILL_TIME)
definition.set_editor_property('enraged_aura_contamination_hint', unreal.Text(HINT))
EAL.save_loaded_asset(definition, only_if_is_dirty=False)
log('DA fill %.1f, interval %.2f, radius %.0f, hint "%s"' % (
    definition.get_editor_property('enraged_aura_fill_time'), definition.get_editor_property('enraged_aura_interval'),
    definition.get_editor_property('enraged_aura_radius'), definition.get_editor_property('enraged_aura_contamination_hint')))

log('END ok=%s' % ok_all)
