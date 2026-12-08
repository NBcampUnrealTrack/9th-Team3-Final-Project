"""흑관 결정 폭발 경직: 플레이어가 기폭한 결정에 맞으면 2초 피격 경직 + 포효.

만드는 것(이미 있으면 값만 다시 맞춘다. 여러 번 돌려도 같은 결과):
  - AM_Heukgwan_CrystalBlastHit: AM_Heukgwan_Hit(AN_Heukgwan_Reaction_HitHeavy 1.833초) 복제, 2초에 맞게 RateScale, 포효 소리 노티파이
  - GA_Heukgwan_CrystalBlastStagger: GA_Heukgwan_BreakFlinch 복제, Event.Monster.CrystalBlastStagger로 켜짐, 유지 2초
  - AS_Heukgwan에 위 어빌리티 등록
  - 공중 공격(AirBreath·WindLeap·WindLeapRock)에 State.Monster.NoFlinch: 공중에서 경직하면 몸이 땅으로 떨어진다

그로기 우선: 폭발이 Poise를 0으로 만들면 다운(GA_Heukgwan_Down)이 먼저 켜지고, 코드가 경직 이벤트를 보내지 않는다.
경직 반응은 다른 반응(State.Monster.Reacting)·탈진·슈퍼아머·NoFlinch·다운 중이면 켜지지 않는다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

ROOT = '/Game/Knight/Creatures/Heukgwan/'
STAGGER_TIME = 2.0
ROAR_SOUND = ROOT + 'Sounds/S_Heukgwan_Roar_Encounter'
ROAR_TIME = 0.12
ROAR_VOLUME = 1.0

AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary


def log(s):
    unreal.log_warning('CBS| ' + str(s))


ok_all = True

# --- 1. 몽타주 ---
src_montage = ROOT + 'Montages/AM_Heukgwan_Hit'
montage_path = ROOT + 'Montages/AM_Heukgwan_CrystalBlastHit'
if not EAL.does_asset_exist(montage_path):
    EAL.duplicate_asset(src_montage, montage_path)
montage = unreal.load_asset(montage_path)
anim_len = montage.get_play_length()
montage.set_editor_property('rate_scale', anim_len / STAGGER_TIME)
sound_cls = unreal.load_class(None, '/Script/Engine.AnimNotify_PlaySound')
roar = unreal.load_asset(ROAR_SOUND)
roar_time = ROAR_TIME * anim_len / STAGGER_TIME
ML.remove_notifies_at(montage, sound_cls, roar_time, 0.01)
track = str(AL.get_animation_notify_track_names(montage)[0])
notify = AL.add_animation_notify_event(montage, track, roar_time, sound_cls)
notify.set_editor_property('sound', roar)
notify.set_editor_property('volume_multiplier', ROAR_VOLUME)
notify.set_editor_property('follow', True)
notify.set_editor_property('attach_name', 'head')
EAL.save_loaded_asset(montage, only_if_is_dirty=False)
log('montage len %.3f rate %.4f -> %.3f s, %s' % (anim_len, montage.get_editor_property('rate_scale'),
    anim_len / montage.get_editor_property('rate_scale'), ML.describe_notifies(montage)))

# --- 2. 반응 어빌리티 ---
ga_path = ROOT + 'Abilities/GA_Heukgwan_CrystalBlastStagger'
if not EAL.does_asset_exist(ga_path):
    EAL.duplicate_asset(ROOT + 'Abilities/GA_Heukgwan_BreakFlinch', ga_path)
ga = unreal.load_asset(ga_path)
cdo = unreal.get_default_object(ga.generated_class())
for name, value in (
        ('AbilityTriggers', '((TriggerTag=(TagName="Event.Monster.CrystalBlastStagger"),TriggerSource=GameplayEvent))'),
        ('HoldMontage', '"/Script/Engine.AnimMontage\'%s.AM_Heukgwan_CrystalBlastHit\'"' % montage_path),
        ('HoldTime', '%.3f' % STAGGER_TIME),
        ('RecoverTime', '0.0'),
        ('ActivationBlockedTags', '(GameplayTags=((TagName="State.Dead"),(TagName="State.Monster.NoFlinch"),(TagName="State.SuperArmor"),'
                                  '(TagName="State.HitReact.Knockdown"),(TagName="State.Monster.Reacting"),(TagName="State.Monster.Exhausted")))'),
):
    ok_all = ML.import_object_property(cdo, name, value) and ok_all
EAL.save_loaded_asset(ga, only_if_is_dirty=False)
log('GA ' + ' | '.join(l for l in ML.dump_object_properties(cdo).splitlines()
                       if l.startswith(('AbilityTriggers', 'HoldMontage', 'HoldTime', 'RecoverTime', 'ActivationBlockedTags', 'StateTag'))))

# --- 3. 어빌리티 세트 ---
ability_set = unreal.load_asset(ROOT + 'Data/AS_Heukgwan')
entries = list(ability_set.get_editor_property('granted_gameplay_abilities'))
ga_class = ga.generated_class()
if not any(e.get_editor_property('ability') == ga_class for e in entries):
    entry = type(entries[0])()
    entry.import_text('(Ability="/Script/Engine.BlueprintGeneratedClass\'%s.GA_Heukgwan_CrystalBlastStagger_C\'",AbilityLevel=1)' % ga_path)
    entries.append(entry)
    ability_set.set_editor_property('granted_gameplay_abilities', entries)
    EAL.save_loaded_asset(ability_set, only_if_is_dirty=False)
log('set has stagger: %s (%d abilities)' % (any(e.get_editor_property('ability') == ga_class
    for e in ability_set.get_editor_property('granted_gameplay_abilities')), len(ability_set.get_editor_property('granted_gameplay_abilities'))))

# --- 4. 공중 공격은 경직하지 않는다 ---
# AirBreath·WindLeap은 비행 높이가 애니메이션 포즈에만 있다(액터는 땅에 있음). 피격 몽타주가 덮으면 몸이 0.3초 만에
# 땅으로 떨어진다(AirBreath 골반 1006 → 257, WindLeap 605 → 511). State.Monster.NoFlinch는 패링·부위 파괴·결정 폭발 경직만
# 막고(반응 GA의 ActivationBlockedTags) 그로기 다운은 막지 않는다. 두 공격 모두 패링되지 않는 공격이라 잃는 반응이 없다.
NO_FLINCH = '(TagName="State.Monster.NoFlinch")'
for name in ('GA_Heukgwan_AirBreath', 'GA_Heukgwan_WindLeap', 'GA_Heukgwan_WindLeapRock'):
    asset = unreal.load_asset(ROOT + 'Abilities/' + name)
    cdo = unreal.get_default_object(asset.generated_class())
    owned = cdo.get_editor_property('activation_owned_tags').export_text()
    if NO_FLINCH not in owned:
        # "(GameplayTags=((TagName="A"),(TagName="B")))" -> '(TagName="A"),(TagName="B")'
        inner = owned[owned.index('((') + 1:-2] if '((' in owned else ''
        tags = (inner + ',' if inner else '') + NO_FLINCH
        ok_all = ML.import_object_property(cdo, 'ActivationOwnedTags', '(GameplayTags=(%s))' % tags) and ok_all
        EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    log('%s owned %s' % (name, cdo.get_editor_property('activation_owned_tags').export_text()))

log('END ok=%s' % ok_all)
