"""철산 피드백 반영(12/04): 조우 포효 교체, Attack1 흙먼지, Attack4 복귀, Attack5 연타 연결, 피격 모션 축소.

1. AM_Minotaur_Roar(조우 포효): 둘러보기(039) 대신 분노 포효와 같은 AN_Cheolsan_043_Spawn_Roar.
2. AM_Minotaur_Attack1: 왼주먹이 땅에 닿는 0.92초에 강한 지면 충격(LeapSlam 착지와 같은 흙먼지·파편·흔들림).
3. Attack4: 판정 뒤 0.3초 만에 어빌리티가 끝나 몽타주가 중간에 끊겼다 → 후딜 1.0초, 블렌드 아웃 0.4초.
4. Attack5: 018 → 019를 통째로 이어서 가운데 Idle 자세로 돌아갔다가 다시 시작했다. 018 1.10초에서 019 시작으로
   0.25초 동안 섞어 넘기는 AN_Cheolsan_Attack5_Combo를 만든다(018 1.25초와 019 0.05초 자세가 가장 가깝다). 두 타격 간격 1.96 → 0.98초.
5. 피격: 경직(HitStagger)은 011을 끝까지 틀어 몸이 약 1m 뒤로 밀렸고, 패링당함·부위 파괴(AM_Minotaur_Hit)는 넘어지는 009였다.
   - AN_Cheolsan_011_Dmg_Flinch: 011 앞 0.45초, 뒤로 밀리는 거리 30% → 경직.
   - AN_Cheolsan_011_Dmg_Stagger: 011 전체, 밀리는 거리 40% → AM_Minotaur_Hit.

5번 피격은 polish_cheolsan_feedback2.py가 KnockDown·KnockUp으로 다시 바꾼다. 이 파일을 다시 돌리면 그 파일도 이어서 돌린다.

다시 실행하면 같은 결과를 만든다(새 애니메이션은 지우고 다시 만들고, 몽타주는 이미 바뀐 경우 건너뛴다).
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
A = '/Game/Knight/Creatures/Cheolsan/Animations/'
AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanPolish| ' + str(s))
ROOT = 'Bip001'


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return ''


def bones_of(anim):
    return [str(b) for b in APE.get_bone_names(APE.get_reference_pose(anim.get_editor_property('skeleton')))]


def write_anim(target, source, length, sample):
    """source를 복제해 length초로 만들고, 매 프레임 sample(bone, t)이 돌려준 로컬 트랜스폼으로 채운다."""
    if EAL.does_asset_exist(target):
        EAL.delete_asset(target)
    anim = EAL.duplicate_asset(source.get_path_name().split('.')[0], target)
    fps = AL.get_num_frames(source) / source.get_play_length()
    count = int(round(length * fps))
    ctrl = anim.get_editor_property('controller')
    ctrl.open_bracket(unreal.Text('Cheolsan polish'), False)
    ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
    for bone in bones_of(source):
        keys = [sample(bone, i / fps) for i in range(count + 1)]
        ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
    ctrl.close_bracket(False)
    AL.remove_all_animation_notify_tracks(anim)
    EAL.save_loaded_asset(anim, only_if_is_dirty=False)
    log('%s frames=%d length=%.3f' % (anim.get_name(), AL.get_num_frames(anim), anim.get_play_length()))
    return anim


def pose(anim, bone, t):
    return AL.get_bone_pose_for_time(anim, bone, min(t, anim.get_play_length()), False)


def blend(a, b, alpha):
    return unreal.MathLibrary.t_lerp(a, b, alpha, unreal.LerpInterpolationMode.QUAT_INTERP)


ok_all = True

# --- 1. 조우 포효 ---
roar_anim = unreal.load_asset(A + 'AN_Cheolsan_043_Spawn_Roar')
roar = unreal.load_asset(R + 'Montages/AM_Minotaur_Roar')
if 'Spawn_Roar' not in prop_text(roar, 'SlotAnimTracks'):
    ok = ML.rebuild_montage_clips(roar, [roar_anim], [0.0], [roar_anim.get_play_length()], ['Default'], 'None')
    # 둘러보다 1.0초에 울부짖던 충격파를, 팔을 벌리며 포효하는 0.75초로 옮긴다.
    ML.retime_montage_notifies(roar, [0.0, 1.0, 3.75], [0.0, 0.75, roar_anim.get_play_length()])
    ok_all = ok_all and ok
    EAL.save_loaded_asset(roar, only_if_is_dirty=False)
log('Roar len=%.3f %s' % (roar.get_play_length(), ML.describe_notifies(roar)))

# --- 2. Attack1 흙먼지 ---
attack1 = unreal.load_asset(R + 'Montages/AM_Minotaur_Attack1')
impact_cls = unreal.load_class(None, '/Script/knight.knightAnimNotify_GroundImpact')
if not any('GroundImpact' in d for d in ML.describe_notifies(attack1)):
    leap = unreal.load_asset(R + 'Montages/AM_Minotaur_LeapSlam')
    template = unreal.find_object(None, leap.get_path_name() + ':knightAnimNotify_GroundImpact_0')
    track = str(AL.get_animation_notify_track_names(attack1)[0])
    notify = AL.add_animation_notify_event(attack1, track, 0.92, impact_cls)
    copied = 0
    for line in ML.dump_object_properties(template).splitlines():
        name, _, value = line.partition('=')
        if name in ('Bone', 'NotifyColor') or not value:
            continue
        copied += 1 if ML.import_object_property(notify, name, value) else 0
    ML.import_object_property(notify, 'Bone', 'Bip001-L-Hand')
    EAL.save_loaded_asset(attack1, only_if_is_dirty=False)
    log('Attack1 impact copied %d props: %s' % (copied, ML.dump_object_properties(notify).replace('\n', ' | ')[:900]))

# --- 3. Attack4 복귀 ---
ga4 = unreal.load_asset(R + 'Abilities/GA_Minotaur_Attack4')
ok_all = ML.import_object_property(unreal.get_default_object(ga4.generated_class()), 'RecoveryTime', '1.0') and ok_all
EAL.save_loaded_asset(ga4, only_if_is_dirty=False)
attack4 = unreal.load_asset(R + 'Montages/AM_Minotaur_Attack4')
ok_all = ML.import_object_property(attack4, 'BlendOut', '(BlendTime=0.400000,BlendOption=HermiteCubic)') and ok_all
EAL.save_loaded_asset(attack4, only_if_is_dirty=False)

# --- 4. Attack5 연타 ---
s18 = unreal.load_asset(A + 'QTE/AN_Cheolsan_018_QTE_AS_Attack01')
s19 = unreal.load_asset(A + 'QTE/AN_Cheolsan_019_QTE_AS_Attack02')
CUT, MIX = 1.10, 0.25  # 018을 CUT초까지 쓰고, 019 처음 MIX초와 겹쳐 섞는다.
anchor = pose(s18, ROOT, CUT)
start19 = pose(s19, ROOT, 0.0)


def s19_moved(bone, tau):
    """019 루트를 018 CUT초 위치·방향에서 이어 가게 옮긴다."""
    p = pose(s19, bone, tau)
    if bone != ROOT:
        return p
    return (p * start19.inverse()) * anchor


def combo(bone, t):
    if t <= CUT:
        return pose(s18, bone, t)
    tau = t - CUT
    if tau >= MIX:
        return s19_moved(bone, tau)
    x = tau / MIX
    return blend(pose(s18, bone, t), s19_moved(bone, tau), x * x * (3 - 2 * x))


combo_anim = write_anim(A + 'QTE/AN_Cheolsan_Attack5_Combo', s18, CUT + s19.get_play_length(), combo)
attack5 = unreal.load_asset(R + 'Montages/AM_Minotaur_Attack5')
if 'Attack5_Combo' not in prop_text(attack5, 'SlotAnimTracks'):
    old_len = attack5.get_play_length()
    ok = ML.rebuild_montage_clips(attack5, [combo_anim], [0.0], [combo_anim.get_play_length()], ['Default'], 'None')
    # 018 뒷부분(0.70~2.083)은 CUT까지로 줄이고, 019 구간은 (2.083 - CUT)만큼 당긴다.
    ML.retime_montage_notifies(attack5, [0.0, 0.70, s18.get_play_length(), old_len], [0.0, 0.70, CUT, combo_anim.get_play_length()])
    ok_all = ok_all and ok
    EAL.save_loaded_asset(attack5, only_if_is_dirty=False)
    shift = s18.get_play_length() - CUT
    ga5 = unreal.load_asset(R + 'Abilities/GA_Minotaur_Attack5')
    cdo5 = unreal.get_default_object(ga5.generated_class())
    for name in ('LungeStartTime', 'LungeEndTime'):
        value = float(prop_text(cdo5, name) or 0)
        ok_all = ML.import_object_property(cdo5, name, '%.6f' % (value - shift)) and ok_all
        log('Attack5 %s %.3f -> %.3f' % (name, value, value - shift))
    EAL.save_loaded_asset(ga5, only_if_is_dirty=False)
log('Attack5 len=%.3f %s' % (attack5.get_play_length(), ML.describe_notifies(attack5)))

# --- 5. 피격 ---
s11 = unreal.load_asset(A + 'AN_Cheolsan_011_Dmg_SmallBounce')
root0 = pose(s11, ROOT, 0.0)


def shortened(travel):
    def sample(bone, t):
        p = pose(s11, bone, t)
        if bone == ROOT:
            d = p.translation - root0.translation
            p.translation = root0.translation + unreal.Vector(d.x * travel, d.y * travel, d.z)
        return p
    return sample


flinch = write_anim(A + 'AN_Cheolsan_011_Dmg_Flinch', s11, 0.45, shortened(0.3))
stagger = write_anim(A + 'AN_Cheolsan_011_Dmg_Stagger', s11, s11.get_play_length(), shortened(0.4))

bp = unreal.load_asset(R + 'BP_Minotaur')
stag = unreal.find_object(None, bp.generated_class().get_path_name() + ':knightMonsterHitStagger_GEN_VARIABLE')
for side in ('Front', 'Back', 'Left', 'Right'):
    ok_all = ML.import_object_property(stag, side, '("%s")' % flinch.get_path_name()) and ok_all
EAL.save_loaded_asset(bp, only_if_is_dirty=False)

hit = unreal.load_asset(R + 'Montages/AM_Minotaur_Hit')
ok_all = ML.rebuild_montage_clips(hit, [stagger], [0.0], [stagger.get_play_length()], ['Default'], 'None') and ok_all
EAL.save_loaded_asset(hit, only_if_is_dirty=False)
log('Hit len=%.3f, stagger %s' % (hit.get_play_length(), prop_text(stag, 'Front')))
log('END ok=%s' % ok_all)

# 뒤 차수가 이 파일의 일부를 다시 바꾸므로 이어서 돌린다.
import os
import runpy
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'polish_cheolsan_feedback2.py'), run_name='__main__')
