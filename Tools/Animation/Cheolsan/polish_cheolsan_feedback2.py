"""철산 피드백 2차 반영(12/04): 피격·그로기 모션, Attack3 이동 거리, 포효 길이.

1. 피격: 1차에서 만든 011_Dmg_Flinch/Stagger는 011(SmallBounce)의 낮게 웅크린 구간이라(골반 높이 17~46, 서 있을 때 77)
   맞을 때마다 주저앉듯 보였다. 경직(HitStagger 4방향)과 패링당함·부위 파괴(AM_Minotaur_Hit)를 009 KnockDown·010 KnockUp으로 바꾼다.
   둘 다 몸이 뒤로 약 150(배율 2.2면 3.3m) 밀리므로 수평 이동을 30%로 줄인 _Short 애니를 만든다. 경직은 둘을 번갈아 쓴다.
2. 그로기 100(Poise 깨짐 → GA_Minotaur_Down): 서서 비틀거리던 Paralyze 대신 KnockBack으로 넘어져 누워 있다가 일어난다.
   AN_Cheolsan_Down_KnockBack = 008 KnockBack 1.11초(바닥에 누운 순간, 골반 높이 19)까지 + 013 DownStay(골반 19.5) 반복을
   0.2초 섞어 이어 붙인 5.2초. 뒤로 밀리는 거리는 35%. 일어나기(AM_Minotaur_GetUp)는 044 StandUp.
3. Attack3: 이동 동작이 없는데 1.0~1.4초에 루트로 약 3.8m 미끄러지고 코드 돌진(최대 4m)까지 더해졌다.
   루트 수평 이동 40%인 AN_Cheolsan_003_Attack03_Short로 바꾸고, LungeMaxDistance 400 → 150.
   (원본 003은 돌진(Ram) 몽타주가 그대로 쓴다. 돌진은 애니 루트 모션을 무시한다.)
4. 포효: 조우 포효(AM_Minotaur_Roar)는 재생 시간 2배(배속 0.6 → 0.3, HoldTime 3.75 → 7.0).
   분노 포효(AM_Minotaur_EnrageStart)는 배속 0.3에 HoldTime 2.083이라 앞 30%만 나오고 끊겼다 → 043_Spawn_Roar 그대로(배속 1.0).

다시 실행해도 같은 결과다(새 애니는 지우고 다시 만들고, 몽타주 시각 옮기기는 아직 안 바뀐 경우만 한다).
새로 만든 애니는 stiffen_cheolsan_feet.py를 다시 돌려 발목을 다듬는다.
실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일> -EnablePlugins=PythonScriptPlugin -unattended -nullrhi
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
A = '/Game/Knight/Creatures/Cheolsan/Animations/'
AL = unreal.AnimationLibrary
APE = unreal.AnimPoseExtensions
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanPolish2| ' + str(s))
ROOT = 'Bip001'
ok_all = True


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return ''


def set_prop(obj, name, value):
    global ok_all
    ok = ML.import_object_property(obj, name, value)
    ok_all = ok_all and ok
    log('%s.%s = %s -> %s' % (obj.get_name(), name, value, ok))


def bones_of(anim):
    return [str(b) for b in APE.get_bone_names(APE.get_reference_pose(anim.get_editor_property('skeleton')))]


def pose(anim, bone, t):
    return AL.get_bone_pose_for_time(anim, bone, max(0.0, min(t, anim.get_play_length())), False)


def blend(a, b, alpha):
    return unreal.MathLibrary.t_lerp(a, b, alpha, unreal.LerpInterpolationMode.QUAT_INTERP)


def write_anim(target, source, length, sample):
    """source를 복제해 length초로 만들고, 매 프레임 sample(bone, t)이 돌려준 로컬 트랜스폼으로 채운다."""
    if EAL.does_asset_exist(target):
        EAL.delete_asset(target)
    anim = EAL.duplicate_asset(source.get_path_name().split('.')[0], target)
    fps = AL.get_num_frames(source) / source.get_play_length()
    count = int(round(length * fps))
    ctrl = anim.get_editor_property('controller')
    ctrl.open_bracket(unreal.Text('Cheolsan polish 2'), False)
    ctrl.set_number_of_frames(unreal.FrameNumber(count), False)
    for bone in bones_of(source):
        keys = [sample(bone, i / fps) for i in range(count + 1)]
        ctrl.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys], False)
    ctrl.close_bracket(False)
    AL.remove_all_animation_notify_tracks(anim)
    EAL.save_loaded_asset(anim, only_if_is_dirty=False)
    log('%s frames=%d length=%.3f' % (anim.get_name(), AL.get_num_frames(anim), anim.get_play_length()))
    return anim


def less_travel(source, travel):
    """루트의 수평 이동을 travel 비율로 줄인다(높이·회전은 그대로)."""
    root0 = pose(source, ROOT, 0.0)

    def sample(bone, t):
        p = pose(source, bone, t)
        if bone == ROOT:
            d = p.translation - root0.translation
            p.translation = root0.translation + unreal.Vector(d.x * travel, d.y * travel, d.z)
        return p
    return sample


def first_clip(montage):
    segs = montage.get_editor_property('slot_anim_tracks')[0].get_editor_property('anim_track').get_editor_property('anim_segments')
    return segs[0].get_editor_property('anim_reference').get_name() if segs else ''


def save(asset):
    EAL.save_loaded_asset(asset, only_if_is_dirty=False)


# --- 1. 피격 ---
knock_down = write_anim(A + 'AN_Cheolsan_009_Dmg_KnockDown_Short', unreal.load_asset(A + 'AN_Cheolsan_009_Dmg_KnockDown'), 1.208,
                        less_travel(unreal.load_asset(A + 'AN_Cheolsan_009_Dmg_KnockDown'), 0.3))
knock_up = write_anim(A + 'AN_Cheolsan_010_Dmg_KnockUp_Short', unreal.load_asset(A + 'AN_Cheolsan_010_Dmg_KnockUp'), 1.208,
                      less_travel(unreal.load_asset(A + 'AN_Cheolsan_010_Dmg_KnockUp'), 0.3))
bp = unreal.load_asset(R + 'BP_Minotaur')
stag = unreal.find_object(None, bp.generated_class().get_path_name() + ':knightMonsterHitStagger_GEN_VARIABLE')
for side in ('Front', 'Back', 'Left', 'Right'):
    set_prop(stag, side, '("%s","%s")' % (knock_down.get_path_name(), knock_up.get_path_name()))
save(bp)
hit = unreal.load_asset(R + 'Montages/AM_Minotaur_Hit')
ok_all = ML.rebuild_montage_clips(hit, [knock_down], [0.0], [knock_down.get_play_length()], ['Default'], 'None') and ok_all
save(hit)
log('Hit = %s len %.3f' % (first_clip(hit), hit.get_play_length()))

# --- 2. 그로기 100 ---
s08 = unreal.load_asset(A + 'AN_Cheolsan_008_Dmg_KnockBack')
s13 = unreal.load_asset(A + 'AN_Cheolsan_013_DownStay')
FALL, MIX, DOWN_LEN = 1.11, 0.2, 5.2
fall = less_travel(s08, 0.35)
anchor = fall(ROOT, FALL)
start13 = pose(s13, ROOT, 0.0)
loop13 = s13.get_play_length()


def stay(bone, tau):
    p = pose(s13, bone, tau % loop13)
    if bone != ROOT:
        return p
    return (p * start13.inverse()) * anchor


def down(bone, t):
    if t <= FALL:
        return fall(bone, t)
    tau = t - FALL
    if tau >= MIX:
        return stay(bone, tau)
    x = tau / MIX
    return blend(fall(bone, t), stay(bone, tau), x * x * (3 - 2 * x))


down_anim = write_anim(A + 'AN_Cheolsan_Down_KnockBack', s08, DOWN_LEN, down)
down_montage = unreal.load_asset(R + 'Montages/AM_Minotaur_Down')
if 'Down_KnockBack' not in first_clip(down_montage):
    old_len = down_montage.get_play_length()
    rebuilt = ML.rebuild_montage_clips(down_montage, [down_anim], [0.0], [down_anim.get_play_length()], ['Default'], 'None')
    ok_all = ok_all and rebuilt
    if rebuilt:
        # 쓰러지는 소리 0.848 → 0.55, 땅 충격 1.55·1.68(Paralyze에서 무릎 꿇음) → 0.85·0.95(KnockBack에서 등이 바닥에 닿음).
        ML.retime_montage_notifies(down_montage, [0.0, 0.848, 1.55, 1.683, old_len], [0.0, 0.55, 0.85, 0.95, down_anim.get_play_length()])
        save(down_montage)
log('Down = %s len %.3f %s' % (first_clip(down_montage), down_montage.get_play_length(), ML.describe_notifies(down_montage)))

stand = unreal.load_asset(A + 'AN_Cheolsan_044_StandUp')
getup = unreal.load_asset(R + 'Montages/AM_Minotaur_GetUp')
if 'StandUp' not in first_clip(getup):
    old_len = getup.get_play_length()
    ok_all = ML.rebuild_montage_clips(getup, [stand], [0.0], [stand.get_play_length()], ['Default'], 'None') and ok_all
    ML.retime_montage_notifies(getup, [0.0, old_len], [0.0, stand.get_play_length()])
    save(getup)
ga_down = unreal.load_asset(R + 'Abilities/GA_Minotaur_Down')
set_prop(unreal.get_default_object(ga_down.generated_class()), 'RecoverTime', '%.3f' % stand.get_play_length())
save(ga_down)
log('GetUp = %s len %.3f' % (first_clip(getup), getup.get_play_length()))

# --- 3. Attack3 ---
s03 = unreal.load_asset(A + 'AN_Cheolsan_003_Attack03')
short03 = write_anim(A + 'AN_Cheolsan_003_Attack03_Short', s03, s03.get_play_length(), less_travel(s03, 0.4))
attack3 = unreal.load_asset(R + 'Montages/AM_Minotaur_Attack3')
if 'Attack03_Short' not in first_clip(attack3):
    ok_all = ML.rebuild_montage_clips(attack3, [short03], [0.0], [short03.get_play_length()], ['Default'], 'None') and ok_all
    save(attack3)
ga3 = unreal.load_asset(R + 'Abilities/GA_Minotaur_Attack3')
set_prop(unreal.get_default_object(ga3.generated_class()), 'LungeMaxDistance', '150.0')
save(ga3)
log('Attack3 = %s %s' % (first_clip(attack3), ML.describe_notifies(attack3)[:3]))

# --- 4. 포효 ---
roar = unreal.load_asset(R + 'Montages/AM_Minotaur_Roar')
roar.set_editor_property('rate_scale', 0.3)
save(roar)
ga_engage = unreal.load_asset(R + 'Abilities/GA_Minotaur_EngageRoar')
set_prop(unreal.get_default_object(ga_engage.generated_class()), 'HoldTime', '7.0')
save(ga_engage)
enrage = unreal.load_asset(R + 'Montages/AM_Minotaur_EnrageStart')
enrage.set_editor_property('rate_scale', 1.0)
save(enrage)
ga_enrage = unreal.load_asset(R + 'Abilities/GA_Minotaur_EnrageRoar')
set_prop(unreal.get_default_object(ga_enrage.generated_class()), 'HoldTime', '%.3f' % enrage.get_play_length())
save(ga_enrage)
log('Roar rate %.2f / Enrage rate %.2f len %.3f' % (roar.get_editor_property('rate_scale'), enrage.get_editor_property('rate_scale'), enrage.get_play_length()))

# 1차에서 만든 웅크린 피격 애니는 더 쓰지 않는다.
for old in ('AN_Cheolsan_011_Dmg_Flinch', 'AN_Cheolsan_011_Dmg_Stagger'):
    if EAL.does_asset_exist(A + old):
        refs = unreal.AssetRegistryHelpers.get_asset_registry().get_referencers(A + old, unreal.AssetRegistryDependencyOptions())
        log('%s referencers %s' % (old, refs))
        if not refs:
            EAL.delete_asset(A + old)
            log('deleted ' + old)
log('END ok=%s' % ok_all)

# 위 다운 몽타주는 Default 구간 하나라 튜토리얼 그로기 안내(Loop 구간 필요)가 나오지 않는다. 이어서 Loop 구간을 나눈다.
import os
import runpy
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fix_cheolsan_down_loop.py'), run_name='__main__')
