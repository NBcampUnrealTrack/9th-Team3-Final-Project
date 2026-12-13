"""잔열 점프 돌진(GA_Janyeol_JumpRush)을 준비 → 짧은 도약 → 급제동 세 몽타주로 다시 짠다(#886).

기존: 몽타주 하나에 달리기 → 도약 → 물기 → 착지. 준비 동작 없이 바로 달리고, 체공 1.1초에 3460cm를 398cm 높이로 낮고 길게 날았다.
거리는 도약 배율(0.4~1.5)로 맞춰서 가까우면 낮은 깡충 뛰기, 멀면 순간이동처럼 보였고, 착지 뒤에는 200cm 미끄러진 채 서 있었다.

1. AM_Janyeol_JumpRush_Windup: Charge_Start_V2Run 0~1.0초(0.6초 웅크림 → 박차고 나감). 입에 불이 모이고(BreathCharge·불빛·들숨),
   발 구름 흙먼지와 박차는 순간 흔들림은 돌진(AM_Janyeol_Charge) Start 구간의 것을 같은 시각에 복사한다.
2. AM_Janyeol_JumpRush: 달리기(0~2.0)는 1.45배 빠르게, 이륙 직전 딛기 감속(2.0~2.25)은 0.4배 → 0.7배, 도약(2.25~3.28)은 1.8배로 체공 약 0.58초.
   이륙 순간 땅 폭발(BodyDrop 이륙 묶음 복사), 공중에서 입 불꼬리(NS_Janyeol_Mouth_Trail).
3. AM_Janyeol_JumpRush_Land: Charge_Stop_V2Run 전체(급제동). 착지 충격(BodyDrop 착지 묶음 복사, 흔들림 1.0), 그을린 미끄럼 자국
   (SideRoll의 GroundDrag 복사), 돌진 Stop 구간의 발 구름·소리.
4. GA_Janyeol_JumpRush: 준비·착지 몽타주 연결, 사거리 1900~4000cm. 도약 거리 1400cm·높이 300cm·지나치는 거리 475cm는 C++ 기본값.

다시 실행해도 같은 결과다(새 몽타주는 다시 짜고, 본 몽타주는 이 스크립트가 넣는 노티파이만 지웠다가 다시 넣는다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

J = '/Game/Knight/Creatures/Janyeol/'
AL = unreal.AnimationLibrary
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('JanyeolJumpRush| ' + str(s))
K = '/Script/knight.'
RATE = unreal.load_class(None, K + 'knightAnimNotifyState_PlayRate')
GROUND_FX = unreal.load_class(None, K + 'knightAnimNotify_SpawnGroundFX')
IMPACT = unreal.load_class(None, K + 'knightAnimNotify_GroundImpact')
DRAG = unreal.load_class(None, K + 'knightAnimNotifyState_GroundDrag')
TIMED_NS = unreal.AnimNotifyState_TimedNiagaraEffect
SOUND = unreal.AnimNotify_PlaySound
ok_all = True

# 본 몽타주 시각(몽타주 초)
RUN_RATE = 1.45
TAKEOFF = 2.25
LEAP_END = 3.28        # 착지(3.30) 직전에 끝내 착지 몽타주로 넘어갈 때 배율 구간이 열린 채 남지 않게 한다
LEAP_RATE = 1.8
PLANT_RATE = 0.7      # 이륙 직전 딛기. 원래 0.4배(실제 0.63초)는 1.45배 달리기 뒤라 멈칫하는 것처럼 보여 0.36초로 줄였다
WINDUP_END = 1.0
SECTION_TIME_IN_CHARGE_STOP = 2.229   # AM_Janyeol_Charge의 Stop 섹션 시작


def notifies_of(montage):
    """(클래스 이름, 시작, 길이, 객체) 목록."""
    out = []
    for d in ML.describe_notifies(montage):
        parts = d.split()
        obj = unreal.find_object(None, '%s:%s' % (montage.get_path_name(), parts[-1]))
        out.append((parts[0], float(parts[1]), float(parts[2]), obj))
    return out


def find(montage, cls_name, time, tol=0.011):
    return [n for n in notifies_of(montage) if n[0] == cls_name and abs(n[1] - time) < tol]


def copy_props(src, dst, skip=('NotifyColor',)):
    for line in ML.dump_object_properties(src).splitlines():
        name, _, value = line.partition('=')
        if name in skip or not value:
            continue
        ML.import_object_property(dst, name, value)


def add_copy(montage, track, src, time, duration=None):
    """src 노티파이(상태)를 같은 설정으로 montage의 time에 하나 더 넣는다."""
    global ok_all
    if src is None:
        log('ERR missing template for %s at %.3f' % (track, time))
        ok_all = False
        return None
    cls = src.get_class()
    if duration is not None:
        new = AL.add_animation_notify_state_event(montage, track, time, duration, cls)
    else:
        new = AL.add_animation_notify_event(montage, track, time, cls)
    copy_props(src, new)
    return new


def add_rate(montage, track, start, end, rate):
    state = AL.add_animation_notify_state_event(montage, track, start, end - start, RATE)
    state.set_editor_property('play_rate', rate)


def fresh_montage(path, template_path, seq, start, end):
    if not EAL.does_asset_exist(path):
        EAL.duplicate_asset(template_path, path)
    m = unreal.load_asset(path)
    global ok_all
    ok_all = ML.rebuild_montage_clips(m, [seq], [start], [end], ['Default'], 'None') and ok_all
    AL.remove_all_animation_notify_tracks(m)
    return m


charge = unreal.load_asset(J + 'Montages/AM_Janyeol_Charge')
breath = unreal.load_asset(J + 'Montages/AM_Janyeol_Breath')
body_drop = unreal.load_asset(J + 'Montages/AM_Janyeol_BodyDrop')
side_roll = unreal.load_asset(J + 'Montages/AM_Janyeol_SideRollL')
main_path = J + 'Montages/AM_Janyeol_JumpRush'
main = unreal.load_asset(main_path)

# --- 1. 준비 ---
windup = fresh_montage(J + 'Montages/AM_Janyeol_JumpRush_Windup', main_path,
                       unreal.load_asset(J + 'Animations/Attacks/Charge/AN_Janyeol_Charge_Start_V2Run'), 0.0, WINDUP_END)
for track in ('Fire', 'Sound', 'Ground'):
    AL.add_animation_notify_track(windup, track, unreal.LinearColor(1, .5, .2, 1))
breath_charge = [n for n in notifies_of(breath) if n[0] == 'AnimNotifyState_TimedNiagaraEffect' and abs(n[1] - 0.45) < 0.01][0][3]
fire_light = find(breath, 'knightAnimNotifyState_FireLight', 0.45)[0][3]
inhale = find(breath, 'AnimNotify_PlaySound', 0.45)[0][3]
add_copy(windup, 'Fire', breath_charge, 0.0, 0.8)
add_copy(windup, 'Fire', fire_light, 0.0, 0.8)
add_copy(windup, 'Sound', inhale, 0.0)
# 돌진 Start 구간: 앞발 긁기(0.43)·뒷발(0.50) 흙먼지, 입 연기(0.50), 출발 소리(0.627), 박차는 앞발 흔들림(0.64)
for cls_name, t in (('knightAnimNotify_GroundImpact', 0.43), ('AnimNotify_PlaySound', 0.43), ('knightAnimNotify_GroundImpact', 0.50),
                    ('AnimNotify_PlaySound', 0.627), ('knightAnimNotify_GroundImpact', 0.64)):
    src = find(charge, cls_name, t)
    add_copy(windup, 'Ground' if 'Impact' in cls_name else 'Sound', src[0][3] if src else None, t)
smoke = find(charge, 'AnimNotifyState_TimedNiagaraEffect', 0.50)
add_copy(windup, 'Fire', smoke[0][3] if smoke else None, 0.50, 0.3)
ML.import_object_property(windup, 'BlendOut', '(BlendTime=0.200000,BlendOption=HermiteCubic)')
EAL.save_loaded_asset(windup, only_if_is_dirty=False)
log('windup len=%.3f %s' % (windup.get_play_length(), ML.describe_notifies(windup)))

# --- 2. 본 몽타주 ---
leap_sound = find(main, 'AnimNotify_PlaySound', 2.138)
for cls in (RATE, GROUND_FX, IMPACT, TIMED_NS):
    ML.remove_notifies_of_class(main, cls)
tracks = [str(t) for t in AL.get_animation_notify_track_names(main)]
for track in ('Rate', 'Leap'):
    if track not in tracks:
        AL.add_animation_notify_track(main, track, unreal.LinearColor(.3, .8, 1, 1))
add_rate(main, 'Rate', 0.0, 2.0, RUN_RATE)
add_rate(main, 'Rate', 2.0, TAKEOFF, PLANT_RATE)
add_rate(main, 'Rate', TAKEOFF, LEAP_END, LEAP_RATE)
for _, t, _, obj in [n for n in notifies_of(body_drop) if abs(n[1] - 0.03) < 0.005 and n[0] in ('knightAnimNotify_SpawnGroundFX', 'knightAnimNotify_GroundImpact')]:
    add_copy(main, 'Leap', obj, TAKEOFF)
trail = AL.add_animation_notify_state_event(main, 'Leap', TAKEOFF, LEAP_END - TAKEOFF, TIMED_NS)
trail.set_editor_property('template', unreal.load_asset(J + 'VFX/Systems/NS_Janyeol_Mouth_Trail'))
ML.import_object_property(trail, 'SocketName', 'mouth')
EAL.save_loaded_asset(main, only_if_is_dirty=False)
log('main len=%.3f leap sound kept=%s %s' % (main.get_play_length(), bool(leap_sound), ML.describe_notifies(main)))

# --- 3. 착지·급제동 ---
stop_seq = unreal.load_asset(J + 'Animations/Attacks/Charge/AN_Janyeol_Charge_Stop_V2Run')
land = fresh_montage(J + 'Montages/AM_Janyeol_JumpRush_Land', main_path, stop_seq, 0.0, stop_seq.get_play_length())
for track in ('Impact', 'Drag', 'Sound'):
    AL.add_animation_notify_track(land, track, unreal.LinearColor(1, .3, .1, 1))
for cls_name, _, _, obj in [n for n in notifies_of(body_drop) if abs(n[1] - 0.66) < 0.005 and n[0] in ('knightAnimNotify_SpawnGroundFX', 'knightAnimNotify_GroundImpact')]:
    template_name = ML.dump_object_properties(obj)
    if 'Shockwave_Large' in template_name:
        continue    # 큰 충격파는 몸통 덮치기의 것. 미끄러지며 내려앉는 착지에는 흙먼지·불꽃만.
    new = add_copy(land, 'Impact', obj, 0.0)
    if cls_name == 'knightAnimNotify_GroundImpact':
        new.set_editor_property('shake_scale', 1.0)
for _, t, _, obj in [n for n in notifies_of(body_drop) if n[0] == 'AnimNotify_PlaySound' and abs(n[1] - 0.53) < 0.005]:
    add_copy(land, 'Sound', obj, 0.0)          # SC_Janyeol_Slam_Impact
drag = find(side_roll, 'knightAnimNotifyState_GroundDrag', 0.20)
add_copy(land, 'Drag', drag[0][3] if drag else None, 0.0, 0.8)
for cls_name, t in (('knightAnimNotify_GroundImpact', 2.362), ('AnimNotify_PlaySound', 2.629)):
    src = find(charge, cls_name, t)
    add_copy(land, 'Impact' if 'Impact' in cls_name else 'Sound', src[0][3] if src else None, t - SECTION_TIME_IN_CHARGE_STOP)
ML.import_object_property(land, 'BlendIn', '(BlendTime=0.120000,BlendOption=HermiteCubic)')
EAL.save_loaded_asset(land, only_if_is_dirty=False)
log('land len=%.3f %s' % (land.get_play_length(), ML.describe_notifies(land)))

# --- 4. GA ---
ga = unreal.load_asset(J + 'Abilities/GA_Janyeol_JumpRush')
cdo = unreal.get_default_object(ga.generated_class())
ok_all = ML.import_object_property(cdo, 'WindupMontage', windup.get_path_name()) and ok_all
ok_all = ML.import_object_property(cdo, 'LandMontage', land.get_path_name()) and ok_all
sel = [l for l in ML.dump_object_properties(cdo).splitlines() if l.startswith('Selection=')][0][len('Selection='):]
import re
sel = re.sub(r'MinRange=[0-9.]+', 'MinRange=1900.000000', sel)
sel = re.sub(r'MaxRange=[0-9.]+', 'MaxRange=4000.000000', sel)
ok_all = ML.import_object_property(cdo, 'Selection', sel) and ok_all
EAL.save_loaded_asset(ga, only_if_is_dirty=False)
for l in ML.dump_object_properties(cdo).splitlines():
    if l.split('=')[0] in ('WindupMontage', 'LandMontage', 'Selection', 'LeapDistance', 'LeapHeight', 'PassDistance', 'RecoveryTime'):
        log('GA ' + l)
log('DONE ok=%s' % ok_all)
