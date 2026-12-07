"""모션 전시 맵(#538)을 만들거나 다시 만든다: /Game/Knight/Dev/MotionGallery/L_MotionGallery
켜진 에디터 콘솔에서:  py "<프로젝트 폴더>/Tools/Editor/build_motion_gallery.py"

만드는 것
- 기본 평지(Template_Default)에 바닥을 넓히고, 게임 모드 BP_GM_KnightTest(플레이어 = BP_Knight).
- 전시 감독(Knight Motion Gallery Director) 하나: 동작마다 전시 나이트를 생성해 입력 순서를 반복한다.
  비슷한 동작끼리 묶는다: 같은 동작의 한손·양손을 바로 옆에(한손 왼쪽), 동작 사이는 넓게, 줄마다 묶음 간판.
- 설명판(한글 3줄: 동작 이름 / 재생된 애니메이션 / 키)은 감독이 플레이 때 나이트 처음 자리 위에 고정한다.
- 전시 나이트의 소리는 감독이 끈다('고른 동작만 재생'일 때만 켬). 화면 흔들림·히트 스톱도 내지 않는다.
- '방어' 줄: 가드 · 퍼펙트 가드 · 반격 1~3(무작위 3종을 한손·양손 각각 고정). 맨 뒤에 숨겨 둔 전용 잔열이 공격한 쪽이 되어
  한 바퀴마다 정면에서 한 대씩 친다 → 막기 이펙트, 패링 불꽃, 반격(정면으로 나간다).
- 플레이어용 허수아비 잔열(태그 GalleryPlayerDummy)은 공격 줄 '짧은 차지' 앞, 그 나이트들이 닿지 않을 만큼 떨어진 곳.
  흑관·잔향 허수아비도 플레이어 시작 자리 뒤(-X)에 좌우로 하나씩 놓는다(같은 태그, 전시 나이트가 닿지 않는 곳).
  감독이 몬스터 AI를 멈추고 체력을 채운다.
다시 돌리면 이 스크립트가 놓은 액터(태그 MotionGallery)를 지우고 새로 놓은 뒤 맵을 저장한다. 결과: 로그 MOTION_GALLERY

줄 구성은 ROWS를 고친다(줄마다 동작 묶음 사이 간격도 정한다). 단계 도우미: tap(태그, 누르는 시간), press/release(태그, 뒤 기다림), wait(초),
move(앞, 오른쪽, 시간, run=달리기, keep=다음 단계에도 이어 감), stop(), event(태그, 세기, 뒤 기다림, from_target),
hit(모션치, 뒤 기다림 — 가장 가까운 몬스터가 공격한 쪽이 되어 나이트 정면에서 친다), face(), wait_tag(태그, 최대 초).
키 줄은 자동(입력 순서로)이고, 피격 반응처럼 키가 없으면 key="..."로 적는다({InputTag.Guard} = 지금 할당된 키).
"""
import math
import unreal

MAP = "/Game/Knight/Dev/MotionGallery/L_MotionGallery"
TEMPLATE = "/Engine/Maps/Templates/Template_Default"
GM = "/Game/Knight/Blueprints/BP_GM_KnightTest.BP_GM_KnightTest_C"
KNIGHT = "/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"
JANYEOL = "/Game/Knight/Creatures/Janyeol/BP_Janyeol.BP_Janyeol_C"
HEUKGWAN = "/Game/Knight/Creatures/Heukgwan/BP_Heukgwan.BP_Heukgwan_C"
JANHYANG = "/Game/Knight/Creatures/Janhyang/BP_Janhyang.BP_Janhyang_C"
INPUT_CONFIG = "/Game/Knight/Input/DA_Knight_InputConfig.DA_Knight_InputConfig"
IMC = "/Game/Knight/Input/IMC_Knight_Combat.IMC_Knight_Combat"
FONT = "/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"
SOUND_CLASS = "/Game/Knight/Audio/Settings/SC_Knight_SFX"  # 예전 소리 구역 방식이 켰던 설정을 되돌린다
TAG = "MotionGallery"
PAIR = 380.0     # 같은 동작의 한손·양손 사이
GROUP = 1000.0   # 동작 묶음 사이(기본, 줄마다 바꿀 수 있다)
ROW = 1250.0     # 줄 사이(앞으로 7m 돌진해도 앞줄에 닿지 않게)
DUMMY_GAP = 1000.0  # 플레이어용 잔열 중심 ~ '짧은 차지' 나이트 사이. 9m면 한손 짧은 차지가 닿고 9.5m부터 안 닿아서(PIE 실측) 조금 더 멀게
# 흑관·잔향 허수아비: 플레이어 시작 자리(-900, 0) 뒤쪽 좌우. 잔향은 날개가 넓어 서로·플레이어 시작 자리와 넉넉히 띄운다.
EXTRA_DUMMIES = [(HEUKGWAN, unreal.Vector(-2600.0, -1600.0, 0.0), "MotionGallery_Heukgwan_Player"),
                 (JANHYANG, unreal.Vector(-3000.0, 2000.0, 0.0), "MotionGallery_Janhyang_Player")]
# 더 자주 반복: 감독이 한 바퀴 끝에 동작(몽타주)이 끝날 때까지 기다리므로(최대 2.5초), 동작마다 마지막 기다림을 줄여도 끊기지 않는다.
TAIL_SCALE = 0.5     # 동작 마지막 단계의 기다림 배율
LOOP_GAP = 0.7       # 동작이 끝난 뒤 처음 자리로 돌려 다시 시작할 때까지(초)
DEFENSE_LOOP_GAP = 1.2  # 방어 줄(맞는 동작이 있어 조금 더 쉼)
P, S, G, B, J = ("InputTag.Attack.Primary", "InputTag.Attack.Secondary", "InputTag.Guard", "InputTag.Boost", "InputTag.Jump")
K = "InputTag.Skill"  # 무기 스킬(E)
SKILL_GAP = 900.0  # 무기 스킬 나이트 사이: 스킬 땅 이펙트가 가로 15m라 3.8m면 옆 나이트가 불길에 덮이고 판정에도 맞았다(PIE)


def tap(tag, hold=0.08):
    return dict(Type="Tap", Tag=tag, Duration=hold)


def press(tag, after=0.0):
    return dict(Type="Press", Tag=tag, Duration=after)


def release(tag, after=0.0):
    return dict(Type="Release", Tag=tag, Duration=after)


def wait(seconds):
    return dict(Type="Wait", Duration=seconds)


def move(fwd, right, seconds, run=False, keep=False):
    return dict(Type="Move", MoveDirection=(fwd, right), Duration=seconds, bRun=run, bKeepMoving=keep)


def stop():
    return dict(Type="StopMove")


def event(tag, magnitude=0.0, after=0.0, from_target=True):
    return dict(Type="Event", Tag=tag, Magnitude=magnitude, Duration=after, bFromTarget=from_target)


def hit(motion_value=30.0, after=0.0):
    return dict(Type="HitFromTarget", Magnitude=motion_value, Duration=after)


def face():
    return dict(Type="FaceTarget")


def wait_tag(tag, timeout):
    """나이트에게 tag가 붙을 때까지(최대 timeout초) 기다린다."""
    return dict(Type="WaitForTag", Tag=tag, Duration=timeout)


def combo(hits):
    """콤보 창(Window.Combo)이 열릴 때마다 다음 타를 누른다. 누른 직후 지난 타의 창이 한 프레임 남아 있어서 잠깐 쉬고 기다린다."""
    steps = [tap(P)]
    for _ in range(hits - 1):
        steps += [wait(0.15), wait_tag("Window.Combo", 1.5), tap(P)]
    return steps + [wait(1.8)]


def roll(fwd, right):
    return [move(fwd, right, 0.12, keep=True), tap(B), stop(), wait(1.3)]


def short_tail(steps):
    """마지막 단계의 기다림(Duration)만 TAIL_SCALE배로."""
    steps = [dict(s) for s in steps]
    if steps:
        steps[-1]["Duration"] = steps[-1].get("Duration", 0.0) * TAIL_SCALE
    return steps


def motion(name, steps, key="", both=True, tags=(), one_handed_only=False):
    """both=False면 양손만, one_handed_only=True면 한손만 세운다."""
    return dict(name=name, steps=short_tail(steps), key=key, both=both and not one_handed_only, tags=list(tags),
                one_handed_only=one_handed_only)


def weapon_skill(name, weapon_path, one_handed):
    """무기 스킬(E) 한 번. 그 무기를 입혀(ShowcaseEquip) 세우고, 한 자세만 세워 SKILL_GAP 간격으로 떨어뜨린다.
    감독이 한 바퀴마다 무기 스킬 쿨다운을 지워서 쿨타임을 기다리지 않는다."""
    return motion("무기 스킬 (%s)" % name, [tap(K), wait(6.4)], tags=["ShowcaseEquip=%s" % weapon_path],
                  both=False, one_handed_only=one_handed)


WEAPONS = [("단절", "/Game/Knight/Character/Knights/Weapons/Danjeol/DA_Weapon_Danjeol.DA_Weapon_Danjeol"),
           ("잔열", "/Game/Knight/Data/Equipment/Janyeol/DA_Equipment_Janyeol_Weapon.DA_Equipment_Janyeol_Weapon"),
           ("잔향", "/Game/Knight/Data/Equipment/Janhyang/DA_Equipment_Janhyang_Weapon.DA_Equipment_Janhyang_Weapon"),
           ("흑관", "/Game/Knight/Data/Equipment/Heukgwan/DA_Equipment_Heukgwan_Weapon.DA_Equipment_Heukgwan_Weapon")]


def release_candidate(n, anim):
    """한손 차지 해방 후보 비교(#970): HeavyAttack의 OneHandedChargeReleaseVariants n번째를 쓰는 한손 나이트(풀차지)."""
    return motion("해방 후보 %s" % anim, [press(S, 2.3), release(S, 3.2)], tags=["ChargeReleaseVariant=%d" % n],
                  one_handed_only=True)


GUARD_KEY = "{InputTag.Guard} 누른 채로 맞으면"
PARRY_KEY = "적 공격이 닿는 순간 {InputTag.Guard}"
COUNTER_KEY = "적 공격이 닿는 순간 {InputTag.Guard} → {InputTag.Attack.Primary}"


COUNTER_1H_COUNT = 2  # 한손 반격은 2종(#871 뛰어올라 내려찍기를 뺐다), 양손은 3종


def counter(n):
    """패링한 뒤 반격. 무작위 목록 중 n번째로 고정한다(나이트에 ShowcaseRandomIndex=n 태그를 붙인다).
    한손 목록에 없는 번째는 양손만 세운다(없는 번째를 고르면 무작위로 나와서)."""
    return motion("반격 %d" % (n + 1), [press(G, 0.05), hit(30.0, 0.15), release(G, 0.0), tap(P), wait(3.0)],
                  key=COUNTER_KEY, tags=["ShowcaseRandomIndex=%d" % n], both=n < COUNTER_1H_COUNT)


# (줄 간판, [동작], 동작 묶음 사이 간격) — 동작마다 한손·양손이 바로 옆에 선다.
ROWS = [
    ("공격", [
        motion("약공격 1~4타", combo(4), key="{InputTag.Attack.Primary} ×4 (콤보 창마다)"),
        motion("짧은 차지", [press(S, 0.35), release(S, 2.2)]),
        motion("풀차지", [press(S, 2.3), release(S, 2.6)]),
        motion("대쉬 공격", [move(1, 0, 1.2, run=True, keep=True), tap(P), stop(), wait(2.2)]),
    ], GROUP),
    # 무기 스킬: 무기 4종 x 한손·양손(한 자세씩 세워 SKILL_GAP 간격)
    ("공격 — 무기 스킬", [weapon_skill(n, path, one) for n, path in WEAPONS for one in (True, False)], SKILL_GAP),
    # 한손 차지 해방 후보(#970): 지금 한손 풀차지(양손 해방 모션)는 '공격' 줄에 있다.
    ("한손 해방 후보", [release_candidate(0, "01"), release_candidate(1, "02"), release_candidate(2, "03"),
                       release_candidate(3, "04 (양손 해방 + 한손 왼팔)")], 800.0),
    # 공격한 쪽은 맨 뒤에 숨겨 둔 전용 잔열이지만, 감독이 정면에서 친 것으로 넣어 나이트는 모두 앞(플레이어 쪽)을 본다.
    ("방어", [
        motion("가드 (막기)", [press(G, 0.4), hit(30.0, 1.2), release(G, 1.0)], key=GUARD_KEY),
        motion("퍼펙트 가드", [press(G, 0.05), hit(30.0, 1.0), release(G, 1.2)], key=PARRY_KEY),
        counter(0), counter(1), counter(2),
    ], 800.0),
    ("이동 · 회피", [
        motion("구르기 앞 · 뒤", roll(1, 0) + roll(-1, 0)),
        motion("구르기 왼쪽 · 오른쪽", roll(0, -1) + roll(0, 1)),
        motion("달리기", [move(1, 0, 1.8, run=True), wait(1.0)]),
    ], GROUP),
    ("공중", [
        motion("점프", [tap(J), wait(1.8)]),
        motion("낙하 공격", [tap(J), wait(0.35), tap(P), wait(2.0)]),
    ], 450.0),
    ("피격 반응", [
        motion("움찔", [event("Event.Damaged", 40.0, 1.8)], key="(맞으면 자동)"),
        motion("휘청 (패링 당함)", [event("Event.Parried", 0.0, 2.4)], key="(공격이 패링되면 자동)"),
        motion("기절 (그로기 0)", [event("Event.PoiseBroken", 40.0, 5.5)], key="(그로기가 다 깎이면 자동)"),
        motion("다운", [event("Event.KnockedDown", 0.0, 4.0)], key="(넘어뜨리는 공격에 맞으면 자동)"),
        motion("가드 브레이크", [press(G, 0.3), event("Event.GuardBroken", 0.0, 2.5), release(G, 0.5)],
               key="{InputTag.Guard} 누른 채로 무거운 공격에 맞으면"),
    ], GROUP),
]

# 방어 줄을 치는 전용 잔열: 맨 뒤 줄 뒤에 멀리 숨겨 둔다(공격한 쪽 역할만, 나이트는 정면에서 맞은 것으로 처리).
# 전투 판정에 공격한 쪽(어빌리티 시스템)이 있어야 해서 지우지 않고 화면에서만 숨긴다(충돌은 남겨 바닥에 서 있게).
VS_CENTER = unreal.Vector((len(ROWS) - 1) * ROW + 400.0 + 1800.0, 0.0, 0.0)


def tag_text(t):
    return '(TagName="%s")' % t


def step_text(s):
    parts = ["Type=%s" % s["Type"]]
    if s.get("Tag"):
        parts.append("Tag=%s" % tag_text(s["Tag"]))
    parts.append("Duration=%f" % s.get("Duration", 0.0))
    if "MoveDirection" in s:
        parts.append("MoveDirection=(X=%f,Y=%f)" % s["MoveDirection"])
    for k in ("bRun", "bKeepMoving", "bFromTarget"):
        if k in s:
            parts.append("%s=%s" % (k, "True" if s[k] else "False"))
    if "Magnitude" in s:
        parts.append("Magnitude=%f" % s["Magnitude"])
    return "(" + ",".join(parts) + ")"


def entry_text(title, key, x, y, yaw, one_handed, steps, gap=LOOP_GAP, tags=()):
    tag_list = ",".join('"%s"' % t for t in tags)
    return ('(Title="%s",KeyText="%s",Offset=(X=%f,Y=%f,Z=0.000000),Yaw=%f,bOneHanded=%s,SpawnTags=(%s),LoopGap=%f,Steps=(%s))'
            % (title, key, x, y, yaw, "True" if one_handed else "False", tag_list, gap, ",".join(step_text(s) for s in steps)))


entries, signs = [], []
dummy_y = []  # 공격 줄 '짧은 차지' 나이트들의 Y
for r, (row_name, motions, group) in enumerate(ROWS):
    widths = [(PAIR if m["both"] else 0.0) for m in motions]  # 한 자세만 세우는 동작은 폭 0
    total = sum(widths) + group * (len(motions) - 1)
    y = -total * 0.5
    x = r * ROW + 400.0
    signs.append('(Text="%s",Offset=(X=%f,Y=%f,Z=420.000000))' % (row_name, x, y - 650.0))
    for m, w in zip(motions, widths):
        stances = [True] if m.get("one_handed_only") else ([True, False] if m["both"] else [False])
        for k, one_handed in enumerate(stances):
            stance = "한손" if one_handed else "양손"
            gap = DEFENSE_LOOP_GAP if row_name == "방어" else LOOP_GAP
            entries.append(entry_text("%s %s" % (stance, m["name"]), m["key"], x, y + k * PAIR, 180.0, one_handed, m["steps"],
                                      gap, m["tags"]))
            if r == 0 and m["name"] == "짧은 차지":
                dummy_y.append(y + k * PAIR)
        y += w + group
# 플레이어용 잔열: '짧은 차지' 한손·양손 가운데 앞(나이트가 보는 -X 쪽)으로 DUMMY_GAP. 플레이어 시작 자리를 본다.
DUMMY = unreal.Vector(400.0 - DUMMY_GAP, sum(dummy_y) / max(len(dummy_y), 1), 0.0)
DUMMY_YAW = math.degrees(math.atan2(0.0 - DUMMY.y, -900.0 - DUMMY.x))

# --- 예전 소리 구역 방식이 켰던 사운드 클래스 설정을 되돌린다(이제 감독이 애니메이션 소리를 직접 끈다) ---
sc = unreal.load_asset(SOUND_CLASS)
props = sc.get_editor_property("properties")
sc_restored = bool(props.get_editor_property("apply_ambient_volumes"))
if sc_restored:
    sc.modify()
    props.set_editor_property("apply_ambient_volumes", False)
    sc.set_editor_property("properties", props)
    unreal.EditorAssetLibrary.save_loaded_asset(sc, False)

# --- 맵 열기/만들기 ---
LES = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if unreal.EditorAssetLibrary.does_asset_exist(MAP):
    LES.load_level(MAP)
else:
    LES.new_level_from_template(MAP, TEMPLATE)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
for a in EAS.get_all_level_actors():
    if TAG in [str(t) for t in a.tags] or isinstance(a, unreal.PlayerStart):
        EAS.destroy_actor(a)
world.get_world_settings().set_editor_property("default_game_mode", unreal.load_class(None, GM))
floor_done = False
for a in EAS.get_all_level_actors():
    if isinstance(a, unreal.StaticMeshActor) and "Floor" in a.get_actor_label():
        a.set_actor_scale3d(unreal.Vector(40.0, 40.0, 1.0))
        a.set_actor_location(unreal.Vector(2500.0, 0.0, 0.0), False, False)
        # 바닥 이펙트·데칼(SpawnGroundFX·SpawnGroundDecal)은 고정 물체(WorldStatic) 바닥을 찾는다. 템플릿 바닥은 WorldDynamic이라 안 보였다.
        a.get_component_by_class(unreal.StaticMeshComponent).set_collision_profile_name("BlockAll")
        floor_done = True

lib = unreal.knightMontageEditLibrary


def spawn(cls, loc, yaw, label):
    a = EAS.spawn_actor_from_class(cls, loc, unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    a.set_actor_label(label)
    a.tags = [unreal.Name(TAG)]
    return a


spawn(unreal.PlayerStart, unreal.Vector(-900.0, 0.0, 120.0), 0.0, "MotionGallery_PlayerStart")
dummy = spawn(unreal.load_class(None, JANYEOL), DUMMY + unreal.Vector(0.0, 0.0, 250.0), DUMMY_YAW, "MotionGallery_Janyeol_Player")
dummy.tags = [unreal.Name(TAG), unreal.Name("GalleryPlayerDummy")]  # 감독이 전시 표시를 붙이지 않는다(게임과 같은 손맛)
# 흑관·잔향 허수아비: 플레이어 시작 자리를 보게 세운다. 같은 태그라 전시 나이트를 치는 쪽으로도 뽑히지 않는다.
for cls_path, loc, label in EXTRA_DUMMIES:
    yaw = math.degrees(math.atan2(0.0 - loc.y, -900.0 - loc.x))
    extra = spawn(unreal.load_class(None, cls_path), loc + unreal.Vector(0.0, 0.0, 300.0), yaw, label)
    extra.tags = [unreal.Name(TAG), unreal.Name("GalleryPlayerDummy")]
vs = spawn(unreal.load_class(None, JANYEOL), VS_CENTER + unreal.Vector(0.0, 0.0, 250.0), 180.0, "MotionGallery_Janyeol_Hidden")
vs.set_actor_hidden_in_game(True)
vs.set_is_temporarily_hidden_in_editor(True)  # 에디터 화면에서도 숨긴다(이번 세션만, 아웃라이너 눈 아이콘으로 다시 보임)
director = spawn(unreal.knightMotionGalleryDirector, unreal.Vector(0.0, 0.0, 0.0), 0.0, "MotionGallery_Director")
ok = [lib.import_object_property(director, "KnightClass", '"%s"' % KNIGHT),
      lib.import_object_property(director, "InputConfig", '"%s"' % INPUT_CONFIG),
      lib.import_object_property(director, "MappingContexts", '("%s")' % IMC),
      lib.import_object_property(director, "LabelFont", '"%s"' % FONT),
      lib.import_object_property(director, "Entries", "(" + ",".join(entries) + ")"),
      lib.import_object_property(director, "Signs", "(" + ",".join(signs) + ")"),
      # 밀어내기 시험·양손 콤보 비교는 끝나서 비운다(감독 기능은 남겨 둠)
      lib.import_object_property(director, "PushTestMontages", "()"),
      lib.import_object_property(director, "PlayerComboVariantNames", "()")]
saved = unreal.EditorLoadingAndSavingUtils.save_current_level()
unreal.log_warning("MOTION_GALLERY entries=%d signs=%d director_ok=%s floor=%s sound_class_restored=%s saved=%s dummy=%s" % (
    len(entries), len(signs), ok, floor_done, sc_restored, saved, DUMMY))
