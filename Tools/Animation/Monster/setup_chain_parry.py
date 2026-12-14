"""
연속 패링 패턴(#1170 후속): 앞 타는 패링해도 공격이 끊기지 않고, 마지막 타를 패링하면 경직이 난다.

- 잔열 ComboLRSlam: 한 몽타주 안의 3타(왼발 0.75, 오른발 2.00, 양발 내려찍기 3.68).
  앞 두 타의 판정 구간에 bParryContinues를 켠다. 마지막 내려찍기는 그대로(패링하면 경직).
- 흑관 ClawCombo → Bite: ClawCombo가 패링당하면 경직 대신 Bite로 바로 잇는다(ParriedFollowUpAttacks).
- 잔향 Bite → WingStrike: Bite가 패링당하면 경직 대신 WingStrike로 바로 잇는다(기존 연계 방향 그대로).
- 앞 타를 모두 패링하고 마지막 타까지 패링하면 패링 경직을 늘린다(딜 타임 보상). 경직 모션도 느리게 틀어
  모션이 끝난 뒤 그냥 서 있는 시간이 평소와 비슷하게 남게 한다.
  평소 유지 시간(모션 길이): 잔열 1.33초(0.83), 흑관 1.83초(1.83), 잔향 1.70초(0.83).
- 앞 타가 패링당하면 플레이어가 밀려난 만큼 보스가 다시 밀고 들어온다(ChainParryAdvance*). 패링 순간보다 가까이 붙지 않는다.
  전진 시작은 패링 히트스톱과 플레이어가 밀려나는 시간이 끝난 뒤(그 전에 재면 벌어진 거리가 없다).
  잔열은 다음 타(타 간격 1.25·1.68초) 전에, 흑관은 Bite(패링 0.54초 뒤 시작, 판정은 그 0.70초 뒤) 초반에,
  잔향은 WingStrike(패링 1.47초 뒤 시작) 직전에 들어온다.

다시 실행해도 같은 결과다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
TRACE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_MeleeTrace')
log = lambda s: unreal.log_warning('ChainParry| ' + str(s))
ok_all = True

# 몽타주 → 패링해도 이어지는 판정 구간의 시작 시각(초)
CHAIN_TRACES = {
    '/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_ComboLRSlam': [0.75, 2.00],
}

# 어빌리티 → 패링당하면 바로 잇는 공격
PARRIED_FOLLOW_UPS = {
    '/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_ClawCombo': ['/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_Bite.GA_Heukgwan_Bite_C'],
    '/Game/Knight/Creatures/Janhyang/Abilities/GA_Janhyang_Bite': ['/Game/Knight/Creatures/Janhyang/Abilities/GA_Janhyang_WingStrike.GA_Janhyang_WingStrike_C'],
}

# 앞 타 공격 → (최대 전진 거리 cm, 패링부터 전진 시작까지 초, 전진 시간 초)
CHAIN_ADVANCE = {
    '/Game/Knight/Creatures/Janyeol/Abilities/GA_Janyeol_ComboLRSlam': (150.0, 0.6, 0.3),
    '/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_ClawCombo': (200.0, 0.5, 0.3),
    '/Game/Knight/Creatures/Janhyang/Abilities/GA_Janhyang_Bite': (250.0, 0.9, 0.35),
}

# 패링 반응 → (마무리 때 더하는 유지 시간, 마무리 때 유지 몽타주 속도)
CHAIN_FINISH = {
    '/Game/Knight/Creatures/Janyeol/Abilities/GA_Janyeol_Parried': (1.0, 0.5),
    '/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_Parried': (1.2, 0.6),
    '/Game/Knight/Creatures/Janhyang/Abilities/GA_Janhyang_Parried': (1.0, 0.5),
}

for path, starts in CHAIN_TRACES.items():
    montage = unreal.load_asset(path)
    changed = 0
    for ev in AL.get_animation_notify_events(montage):
        state = ev.get_editor_property('notify_state_class')
        if not state or state.get_class() != TRACE:
            continue
        time = AL.get_anim_notify_event_trigger_time(ev)
        flag = any(abs(time - start) < 0.02 for start in starts)
        if ML.import_object_property(state, 'TraceParams', '(bParryContinues=%s)' % flag):
            changed += 1 if flag else 0
        else:
            ok_all = False
            log('ERR %s trace %.2f' % (path, time))
    montage.modify()
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    log('%s chain traces %d' % (path.split('/')[-1], changed))

for path, follow_ups in PARRIED_FOLLOW_UPS.items():
    asset = unreal.load_asset(path)
    cdo = unreal.get_default_object(asset.generated_class())
    text = '(%s)' % ','.join('"/Script/Engine.BlueprintGeneratedClass\'%s\'"' % f for f in follow_ups)
    ok = ML.import_object_property(cdo, 'ParriedFollowUpAttacks', text)
    ok_all = ok_all and ok
    cdo.modify()
    EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    names = [c.get_name() for c in cdo.get_editor_property('parried_follow_up_attacks')]
    log('%s parried follow-ups %s %s' % (path.split('/')[-1], names, ok))

for path, (extra, rate) in CHAIN_FINISH.items():
    asset = unreal.load_asset(path)
    cdo = unreal.get_default_object(asset.generated_class())
    cdo.set_editor_property('chain_finish_extra_hold_time', extra)
    cdo.set_editor_property('chain_finish_hold_play_rate', rate)
    cdo.modify()
    ok = EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    ok_all = ok_all and ok
    log('%s chain finish +%.2fs rate %.2f (hold %.2f) %s' % (path.split('/')[-1], cdo.get_editor_property('chain_finish_extra_hold_time'),
        cdo.get_editor_property('chain_finish_hold_play_rate'), cdo.get_editor_property('hold_time'), ok))

for path, (distance, delay, duration) in CHAIN_ADVANCE.items():
    asset = unreal.load_asset(path)
    cdo = unreal.get_default_object(asset.generated_class())
    cdo.set_editor_property('chain_parry_advance_max_distance', distance)
    cdo.set_editor_property('chain_parry_advance_delay', delay)
    cdo.set_editor_property('chain_parry_advance_duration', duration)
    cdo.modify()
    ok = EAL.save_loaded_asset(asset, only_if_is_dirty=False)
    ok_all = ok_all and ok
    log('%s chain advance %.0fcm after %.2fs over %.2fs %s' % (path.split('/')[-1], cdo.get_editor_property('chain_parry_advance_max_distance'),
        cdo.get_editor_property('chain_parry_advance_delay'), cdo.get_editor_property('chain_parry_advance_duration'), ok))

log('END ok=%s' % ok_all)
