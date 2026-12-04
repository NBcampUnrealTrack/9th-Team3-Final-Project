"""철산 돌진 공격 정리(12/04): 돌진 뒤 점프하던 분노 도약(GA_Minotaur_LeapSlam)을 빼고, 순수 돌진(GA_Minotaur_Ram)으로 구르기를 가르친다.

- AS_Minotaur·DA_Recipe_Minotaur에서 LeapSlam 부여를 뺀다(에셋은 남긴다).
- Ram: 가드할 수 없고 구르기로만 피하는 공격 경고(Warning bEnabled·bRollOnly, 머리 기준), 튜토리얼 분노 첫 공격(bRollLesson),
  돌진 판정이 켜지는 순간 뿔 끝(Horn_L/Horn_R 소켓)이 잠깐 붉게 번쩍이고, 돌진하는 동안 바람막(M_Monster_ChargeWindShell 타원 구:
  머리 앞 충격파 + 몸 옆을 스치는 가는 바람줄). 바람막 머티리얼은 Tools/Monster/make_charge_wind_shell_material.py로 먼저 만든다.
- 스켈레톤에 Horn_L/Horn_R 소켓을 머리 뼈 기준으로 더한다(기준 포즈에서 머리 중심 기준 좌우 HORN_SIDE, 위 HORN_UP, 앞 HORN_FWD).

다시 실행해도 같은 결과다.
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
APE = unreal.AnimPoseExtensions
log = lambda s: unreal.log_warning('CheolsanCharge| ' + str(s))
HEAD = 'Bip001-Head'
# 메쉬 단위(배율 2.2 전) 머리 중심 기준 뿔 끝 위치. 컴포넌트 공간: X 앞, Y 오른쪽, Z 위.
HORN_FWD, HORN_SIDE, HORN_UP = 6.0, 42.0, 14.0


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return ''


ok_all = True

# --- 도약 빼기 ---
leap_name = 'GA_Minotaur_LeapSlam'
ability_set = unreal.load_asset(R + 'Data/AS_Minotaur')
granted = prop_text(ability_set, 'GrantedGameplayAbilities')
if leap_name in granted:
    inner = granted[1:-1]
    items, depth, cur = [], 0, ''
    for ch in inner:
        depth += ch == '('
        depth -= ch == ')'
        if ch == ',' and depth == 0:
            items.append(cur)
            cur = ''
        else:
            cur += ch
    items.append(cur)
    kept = [i for i in items if leap_name not in i]
    ok_all = ML.import_object_property(ability_set, 'GrantedGameplayAbilities', '(%s)' % ','.join(kept)) and ok_all
    EAL.save_loaded_asset(ability_set, only_if_is_dirty=False)
recipe = unreal.load_asset(R + 'DA_Recipe_Minotaur')
extra = prop_text(recipe, 'ExtraAbilities')
if leap_name in extra:
    kept = [i for i in extra[1:-1].split(',') if leap_name not in i]
    ok_all = ML.import_object_property(recipe, 'ExtraAbilities', '(%s)' % ','.join(kept)) and ok_all
    EAL.save_loaded_asset(recipe, only_if_is_dirty=False)
log('granted leap: %s, recipe leap: %s' % (leap_name in prop_text(ability_set, 'GrantedGameplayAbilities'), leap_name in prop_text(recipe, 'ExtraAbilities')))

# --- 뿔 소켓 ---
mesh = unreal.load_asset('/Game/Knight/Creatures/Cheolsan/Mesh/SK_Cheolsan')
skeleton = mesh.get_editor_property('skeleton')
ref = APE.get_reference_pose(skeleton)
head = APE.get_bone_pose(ref, HEAD, unreal.AnimPoseSpaces.WORLD)
for name, side in (('Horn_L', -HORN_SIDE), ('Horn_R', HORN_SIDE)):
    tip = head.translation + unreal.Vector(HORN_FWD, side, HORN_UP)
    local = head.inverse_transform_location(tip)
    ok_all = ML.add_skeleton_socket(skeleton, name, HEAD, local, unreal.Rotator(0, 0, 0)) and ok_all
    log('%s local %s' % (name, local))
EAL.save_loaded_asset(skeleton, only_if_is_dirty=False)

# --- 돌진 ---
ram = unreal.load_asset(R + 'Abilities/GA_Minotaur_Ram')
cdo = unreal.get_default_object(ram.generated_class())
values = {
    'Warning': '(bEnabled=True,bParryable=False,Socket="Bip001-Head",Offset=(X=0,Y=0,Z=0),EmberScale=2.0,bRollOnly=True)',
    'HornSockets': '("Horn_L","Horn_R")',
    'HornGlowMaterial': "/Script/Engine.Material'/Game/Knight/Creatures/Shared/Effects/M_Monster_ParryGlow.M_Monster_ParryGlow'",
    # 바람 먼지(NS_Minotaur_ChargeWind)는 흰 알갱이가 굵어 바람막의 가는 바람줄과 어울리지 않아 돌진에서는 뺀다.
    'DashEffect': 'None',
    'DashEffectSocket': 'Bip001-Spine1',
    'DashEffectOffset': '(X=60,Y=0,Z=0)',
    'DashEffectScale': '2.2',
    'bRollLesson': 'True',
    'HornGlowSize': '70',
    'DashShellMesh': "/Script/Engine.StaticMesh'/Engine/BasicShapes/Sphere.Sphere'",
    'DashShellMaterial': "/Script/Engine.Material'/Game/Knight/Creatures/Shared/Effects/M_Monster_ChargeWindShell.M_Monster_ChargeWindShell'",
    'DashShellScale': '(X=6.0,Y=4.2,Z=4.2)',
    'DashShellIntensity': '1.5',
}
for name, value in values.items():
    ok = ML.import_object_property(cdo, name, value)
    ok_all = ok and ok_all
    log('%s=%s -> %s' % (name, ok, prop_text(cdo, name)[:200]))
EAL.save_loaded_asset(ram, only_if_is_dirty=False)
log('END ok=%s' % ok_all)
