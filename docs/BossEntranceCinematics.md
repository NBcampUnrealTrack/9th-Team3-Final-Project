# 보스 등장 시네마틱

## 전투 컷씬 목록과 연출 기준

2026-12-03 기준으로 레이드 등장 프로필은 `/Game/Knight/Cinematics/Intros/`에 있다. `/Game/Knight/Raids/DA_RaidStage01`부터 `03`까지가 각 프로필을 참조하며, 같은 보스의 일반·어려움은 등장 연출을 공유한다. 아래는 제작 데이터와 재생 코드에서 확인한 흐름이다. [이슈 #1048](https://github.com/NBcampUnrealTrack/9th-Team3-Final-Project/issues/1048) · [공통 피드백 #1045](https://github.com/NBcampUnrealTrack/9th-Team3-Final-Project/issues/1045)

| 장면 | 재생 조건과 구도 | 음향·충격·전환 기준 |
| --- | --- | --- |
| 잔열 등장 · `L_Raid01` · `DA_Intro_Janyeol` | **9.05초**. 입장 직후 낮은 사선에서 1.80초 동안 앞발과 골갑을 함께 담는다. 한 걸음이 끝날 때 어깨에서 턱으로 이동한 뒤, 화염이 사그라들면 플레이어와의 거리를 보여준다. | 약 3.28초에 앞발 접지와 흙먼지. 4.63초에 머리 소켓에서 기존 브레스 입자를 준비하고, 4.95초에 점화음, 5.40초에 열린 턱과 포효음·단일 흔들림을 맞춘다. |
| 잔향 등장 · `L_Raid02` · `DA_Intro_Janhyang` | **7.35초**. 입장 직후 진행 방향을 비워 둔 낮은 수면 샷에서 시작한다. 잔향이 2.20초 동안 프레임을 가로지르면 카메라가 한 박자 늦게 따라가고, 몸을 플레이어에게 돌린 뒤 전투 시점으로 복귀한다. | 날개가 내려오는 `AN_Janhyang_V2_026_run`의 0.583초 포즈를 사용한다. 2.46초에 왼쪽 날개 끝이 닿는 수면에 물보라와 파문을 내고, 4.10초에 대면음을 낸다. 복귀 블렌드까지 플레이어 카메라 매니저의 수면 높이 보정을 적용한다. |
| 흑관 등장 · `L_Raid03` · `DA_Intro_Heukgwan` | **14.98초**. 플레이어가 앞으로 걸어 조우하면 계단 아래에서 0.70초 정적과 한 번의 꽈리 동작을 담는다. 5.70초 수직 이륙 후 정점에서 전진 하강으로 이어지고, 8.65초에 플레이어 어깨 너머의 빈 착지 공간을 먼저 보여준다. | 예상 접지 10.30초. 실제 발바닥과 바닥을 검사한 프레임에 기존 착지음·먼지와 한 번의 짧은 흔들림을 재생한다. 충격이 끝나면 나이트 머리 높이에서 고정된 흑관 상체를 조준해 포효를 담는다. |
| 철산 등장 · `L_Tutorial` | 터널 출구에서 발걸음(`AN_Minotaur_WalkF`)을 낮게 보여준 뒤 0.48초 동안 얼굴·상체로 올라가 `AM_Minotaur_Roar`로 연결한다. | 발소리와 포효음은 원본 애니메이션의 사운드 노티파이를 따른다. 진입과 복귀 때 각각 0.21초 동안 화면을 어둡게 하고, 완전히 검은 프레임에서 시점을 바꾼 뒤 0.21초 동안 다시 밝힌다. [철산 등장 코드](../Source/knight/Tutorial/KnightTutorialEntrance.cpp) |
| 토벌 종료 · 레이드 3종·철산 | 실제 사망 후 슬로모션과 보스별 샷 → 플레이어 카메라 복귀 → 충격 → 배너·결과 순서다. 철산은 무기 스킬 마무리 뒤 같은 연출을 호출하며 장애물을 피하는 샷을 고른다. | `FinishPresentation`의 음향·충격 설정과 실제 낙하·접지 경로를 사용한다. 잔향은 수면 근처 샷과 복귀 경로를 함께 본다. [토벌 종료 코드](../Source/knight/Raid/knightRaidFinishPresentation.cpp) · [철산 종료 호출](../Source/knight/Tutorial/KnightTutorialGameMode.cpp) |
| 어려움 최후 궁극기 · 발동·찌르기·처형 | 발동 컷에서 카메라와 조작을 복원한 뒤 첫 패턴으로 넘긴다. 잔열의 노심 찌르기와 세 보스의 최종 처형은 승인된 상호작용에 맞는 샷을 사용한다. | 찌르기는 `NotifyUltimateCoreStabFinished(Boss, Round, RequestId)`, 최종 처형은 `NotifyUltimateExecutionFinished(Boss, RequestId)`로 끝난다. 연출 전환이 패턴이나 정산을 두 번 호출하지 않아야 한다. [발동 카메라](../Source/knight/Camera/knightFinalUltimateCameraComponent.cpp) · [찌르기·처형](../Source/knight/Combat/knightFinalUltimateExecutionComponent.cpp) |

### 3개 등장 컷의 재생 에셋

각 프로필은 `/Game/Knight/Cinematics/Intros/DA_Intro_<Boss>`에 있다. 아래의 전용 애니메이션은 같은 폴더의 에셋이다.

| 프로필 | 실제 재생 애니메이션 | 이펙트·게임 사운드 |
| --- | --- | --- |
| `Janyeol` | `AN_Intro_Janyeol_Idle`, `AN_Intro_Janyeol_Walk`, `AN_Intro_Janyeol_Roar`. 포효는 `AN_Janyeol_V2_001_alarm`의 턱이 열리는 구간을 사용한다. | `/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_Breath`, `/Game/Knight/Creatures/Shared/Effects/NS_Monster_GroundDust`. `/Game/Knight/Creatures/Janyeol/Sounds/`의 `SC_Janyeol_Footstep`, `S_Janyeol_Breath_Fire_Loop`, `S_Janyeol_Roar_Engage`. |
| `Janhyang` | `AN_Intro_Janhyang_Idle`, `/Game/Knight/Creatures/Janhyang/Animations/Locomotion/AN_Janhyang_V2_026_run`, `AN_Intro_Janhyang_Roar`. | `/Game/Knight/Environment/Water/Splash/Systems/PSN_WaterLight_Surface`와 수면 파문 서브시스템. `/Game/Knight/Creatures/Janhyang/Sounds/`의 `S_Janhyang_Glide_Dive_Whoosh`, `S_Janhyang_Roar_Encounter`. |
| `Heukgwan` | `AN_Intro_Heukgwan_Opening`, `AN_Intro_Heukgwan_JumpLanding`, `AN_Intro_Heukgwan_Roar`, `/Game/Knight/Creatures/Heukgwan/Animations/AN_Heukgwan_BattleReady`. 시작 꽈리는 `/Game/Knight/Creatures/Heukgwan/Animations/RootMotion/AN_Heukgwan_Equip_RM`, 도약·착지는 `/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly`에서 선별한 포즈를 사용한다. | `/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_WingGustDust`. `/Game/Knight/Creatures/Heukgwan/Sounds/`의 `S_Heukgwan_Landing_Thud`, `S_Heukgwan_Roar_Encounter`. |

흑관 프로필의 `ApproachSpawnDistance`는 350cm다. 격납고에서 흑관에 출격하면 맵의 기존 조우 볼륨 바깥에 있는 배틀존의 걸을 수 있는 바닥을 찾아 플레이어를 생성한다. 걸어서 컷을 시작한 위치에서 착지와 포효를 보게 된다. 다른 프로필의 기본값 0은 레벨의 PlayerStart를 사용한다.

### Standalone 검증과 재현

격리한 슬롯에서 로비 출격을 거쳐 실제 일반·어려움 퀘스트를 각각 열었다. 정상 재생과 실제 게임 입력 경로로 전달한 ESC 홀드를 따로 검사했다. 영상은 일반 난이도에서 최종 게임 화면과 엔진의 스테레오 마스터 출력을 1920×1080, 게임 시간 30fps로 함께 기록했다. 조우 전부터 전투 복귀 후 첫 이동까지 연속 프레임을 사용했다. 검증 자료는 `D:/Builds/Knight/ThreeBossEntrance1203/` 아래에 있다.

| 보스 | 확인한 장면과 전투 인계 |
| --- | --- |
| 잔열 | 앞발 접지와 먼지, 턱 아래에서 전방으로 나가는 브레스를 확인했다. 화염과 반복음이 모두 활성인 상태에서 ESC를 홀드했다. 복귀 시 두 컴포넌트가 정리됐고, W를 계속 누른 경우에도 새 이동 입력까지 캐릭터가 정지했다. |
| 잔향 | 날개 끝의 수면 접촉과 파문, 플레이어를 향해 몸을 돌리는 마지막 샷을 확인했다. 정상 복귀까지 222개 표본에서 카메라와 해당 위치 최대 파고 사이의 최소 여유는 89cm였다. 물보라 도중 스킵한 뒤 전투 카메라와 HUD를 확인했다. |
| 흑관 | 30fps 측면 검사에서 수직 이륙 초반 수평 이동은 0cm, 정점 전후 프레임당 최대 방향 변화는 0.79°였다. 첫 발이 닿은 10.30초 프레임에 발바닥과 지형의 높이가 일치하고 착지음이 시작됐다. 비행 중과 접지 직후에 따로 스킵해 플레이어 카메라, HUD, 입력, 보스 AI와 레이드 시계가 복구되는 것을 확인했다. |

흑관의 첫 촬영 위치는 계단 모서리에 가려 카메라가 한 프레임 사이에 약 28m 이동했다. `CloseOffset.Z`를 −1050cm에서 −350cm로 올린 최종 촬영에서 첫 3.5초 동안 렌즈의 이동은 0cm였다. 포즈 기록은 꽈리 → 도약·착지 → 포효 → `BattleReady` 순서였다. 착지음의 원본 파형을 마스터 녹음과 대조해, 흑관 배포 영상에는 화면 캡처와 오디오 녹음 사이의 73ms 차이를 보정했다.

변경한 바이너리 에셋은 위의 등장 프로필 3개다. 공통 코드는 `Source/knight/Raid/`의 `knightRaidIntroDefinition.h`, `knightRaidIntroDirector.{h,cpp}`, `knightRaidGameMode.{h,cpp}`와 `Source/knight/knightPlayerController.cpp`에 있다. 보스별 샷과 큐는 같은 Raid 폴더의 `knightRaidIntroDirectorJanyeol.cpp`, `knightRaidIntroDirectorJanhyang.cpp`, `knightRaidIntroDirectorHeukgwan.cpp`에 있다. 에디터 제작값은 `Tools/Editor/build_boss_intros.py`, `heukgwan_intro_gaze.py`, `janhyang_intro_waterpass.py`에 반영했다. 포효 타이밍에 맞춰 `Source/knight/Tests/knightEntranceHapticsTest.cpp`도 갱신했다.

**동일 조건에서 비교할 지점**

- 잔열은 렌즈를 지면 가까이 두고, 소켓에서 전방 아래로 뻗는 브레스를 옆으로 읽을 수 있게 머리 옆으로 이동한다. 스킵 시 등장씬이 만든 화염·먼지·반복음은 복귀 블렌드 시작에 정리한다. [잔열 샷과 큐](../Source/knight/Raid/knightRaidIntroDirectorJanyeol.cpp)
- 토벌 슬로모션은 사망 처리가 호출되기 전에 걸린 로딩 시간을 제외한다. 카메라가 첫 토벌 샷을 받는 시점부터 프로필의 슬로모션 시간을 재며, 일시정지 중에는 시계도 멈춘다.
- 철산과 잔열의 전진·포효를 정상 속도로 비교한다. 카메라가 피사체 움직임을 조금 늦게 따라가며, 진입과 복귀에서 짧은 페이드나 렌즈 변화가 시점 전환을 이어주는지 확인한다. 포효 강조는 소리가 실리는 순간에 짧게 끝나야 입과 상체 동작을 읽을 수 있다. [등장 디렉터](../Source/knight/Raid/knightRaidIntroDirector.cpp) · [프로필 제작값](../Tools/Editor/build_boss_intros.py)
- 회귀 확인은 이미 병합된 Cine Camera 전환, 잔향 토벌 카메라의 수면 높이 보정, 흑관의 경사지 접지를 포함한다. 정상 종료와 스킵 뒤 같은 플레이어 시점·조작·HUD로 돌아오고 카메라 효과가 남지 않는지 본다. [PR #1061](https://github.com/NBcampUnrealTrack/9th-Team3-Final-Project/pull/1061) · [PR #1068](https://github.com/NBcampUnrealTrack/9th-Team3-Final-Project/pull/1068) · [PR #1074](https://github.com/NBcampUnrealTrack/9th-Team3-Final-Project/pull/1074)

### 등장 중 주변 환경의 반응

| 보스 | 컷에서 볼 지점 | 구현과 조절 위치 |
| --- | --- | --- |
| 잔열 | 3.28초 앞발이 모래를 밀고, 4.35초부터 턱 안이 달아오른다. 4.95초 점화음에 이어 5.40초에 턱 아래 골갑과 앞발 사이 바닥이 가장 밝다. 빛은 5.81초에 꺼지고 먼저 방출한 불티가 잠시 남는다. | `DA_Intro_Janyeol`의 `StepDust`, `RoarFlame`, `RoarHeat`. 턱과 지면의 두 광원은 최대 520cd와 365cd이며, 위치와 밝기 곡선은 `UpdateJanyeolFirelight`에서 포효 포즈 시간으로 계산한다. |
| 잔향 | 2.46초에 왼쪽 날개가 물을 스친다. 접점에서는 얇은 물보라가 올라오고 물방울은 이동 반대 방향으로 튄다. 카메라는 횡단을 따라가다 날개가 지나간 수면을 한 번 더 보여준다. | `DA_Intro_Janhyang`의 `WaterPassSplash`, `WaterWakeMaterial`. 실제 수면의 월드 좌표에 물결을 고정하고 파고를 다시 샘플링한다. 등장 전용 셰이더의 `SecondsFromContact`가 물결의 확산과 소멸을 제어한다. |
| 흑관 | 계단에서 5.70초에 이륙한다. 첫 발이 닿는 약 10.30초에 착지음과 기존 셰이크가 한 번 실행된다. 발에서 시작한 분진이 플레이어 쪽으로 퍼진 뒤, 어깨 너머에서 포효를 보여준다. | `DA_Intro_Heukgwan`의 `PerchDust`, `LandingDust`, `LandingDrift`, `LandingGroundMaterial`. 발에서 플레이어까지 실거리를 사용한다. 지면 충격파 속도는 2,350cm/s, 분진 발생 지점은 그 거리의 17%, 57%, 97%다. |

새 에셋은 `/Game/Knight/Cinematics/Intros/NS_Intro_Janyeol_FootSand`, `/Game/Knight/Cinematics/Intros/FX/M_Intro_Janhyang_Wake`, `/Game/Knight/Cinematics/Intros/M_Intro_Heukgwan_LandingFront`다. 세 보스 모두 같은 폴더의 기존 `DA_Intro_*` 프로필에서 효과를 연결한다. 복귀 블렌드 시작 시 디렉터가 자신이 만든 효과를 수거하고, 컷 카메라의 색보정 가중치와 검은 띠를 함께 내린다.

## 2026-11-17 초기 제작 기록

아래 설정값과 실행 결과는 초기 제작 시점의 기록이다. 당시 일반·어려움은 같은 RaidDefinition의 Entrance 프로필을 참조했고, 레이드 게임 모드는 실제 `TargetMonsters[0]`를 사용했다. 다음 날의 접근 감지 구현과 당시 배치는 [접근형 등장 제작 기록](BossEntranceApproach.md)에 남아 있다.

당시 Unreal Editor의 Python commandlet으로 에셋을 조회·복제·저장했다. 재생은 C++의 카메라·애니메이션·음향 트랙으로 구현했다.

### 시간과 설정

- 기본 8초: 얼굴 2초 → 전진 3초 → 포효 2.5초 → 플레이어 카메라 복귀 0.5초.
- 애니메이션 구간 전환은 0.22초 SmoothStep pose blend, 카메라 돌리는 SmoothStep, 플레이어 시점 복귀는 Cubic.
- 2.39:1 불투명 검은 띠: 0.3초 동안 높이가 부드럽게 나타나고 복귀 0.5초 동안 사라진다. 원본 영상의 종횡비는 바꾸지 않는다.
- 프로필에서 시간, 걸음 주기/주기당 이동거리, 머리 본, 촬영 위치/초점/FOV, 포효 트림/속도/음향 지연, 흔들림, 임시 보조광을 조정할 수 있다.
- 맵의 자동노출은 보존한다. Highlight Gain은 카메라에만 적용되는 색상 gain이며 전투 시점에는 남지 않는다.
- 잔향의 임시 보조광은 차가운 색의 스포트라이트(클로즈업 기준 200 lumen, 내부 22°/외부 32°)다. 돌리 거리의 제곱에 비례해 밝기를 보정하고 복귀 0.5초 동안 0으로 줄인 뒤 제거한다. 잔열·흑관은 보조광을 사용하지 않는다.
- 이동 끝점은 맵에 배치된 보스의 원래 전투 Transform이다. 뒤쪽 지형이 막히면 이동거리와 애니메이션 주기 수를 함께 줄인다. 카메라는 지형에 sphere sweep을 수행한다.

## 에셋

`/Game/Knight/Cinematics/Intros/`:

- `DA_Intro_Janyeol`, `DA_Intro_Janhyang`, `DA_Intro_Heukgwan`
- 각 보스의 `AN_Intro_<Boss>_Idle`, `_Walk`, `_Roar` (총 9개)

연결한 기존 에셋: `/Game/Knight/Raids/DA_RaidStage01`, `02`, `03`의 Entrance 참조만 추가.

| 보스 | 기존 애니메이션 원본 (Creatures/<Boss>/ 기준) | 포효 음향 |
|---|---|---|
| 잔열 | `Animations/V2/AN_Janyeol_V2_015_idle`, `Animations/V2/AN_Janyeol_V2_030_walk_forward`, `Animations/V2/AN_Janyeol_V2_001_alarm` | `Sounds/S_Janyeol_Roar_Engage` |
| 잔향 | `Animations/States/AN_Janhyang_V2_023_idle`, `Animations/Locomotion/AN_Janhyang_V2_045_walk_forward`, `Animations/Attacks/AN_Janhyang_V2_017_sonic_wave` | `Sounds/S_Janhyang_Roar_Encounter` |
| 흑관 | `Animations/AN_Heukgwan_Stand`, `Animations/Locomotion/AN_Heukgwan_Walk_Stride`, `Animations/RootMotion/AN_Heukgwan_Equip_RM` | `Sounds/S_Heukgwan_Roar_Encounter` |

원본 전투 애니메이션을 수정하지 않고 전용 복사본에서 root translation을 잠근다. 재생은 명시적 pose sampling이므로 원본의 공격·이동·피해 notify가 발생하지 않는다. 포효 음향은 별도 트랙에서 한 번만 재생한다. 이후 기존 AI의 첫 교전 포효가 중복 재생되지 않도록 실제 보스의 교전 상태를 인계한다.

잔향은 기존 소닉웨이브의 포효 자세, 흑관은 기존 Equip_RM의 포효 구간을 재사용했다. 전용 새 모션을 제작한 것은 아니다. 세 보스 모두 실제 스켈레톤에 맞는 애니메이션과 기존 포효 사운드가 연결되어 있으며 누락 참조는 없다.

| 프로필 | 주기당 이동 / 주기 수 | 포효 원본 구간 / 재생 배율 | 포효 시작 후 음향 지연 |
|---|---|---|---|
| 잔열 | 864cm / 1.5회 요청 (현재 맵 뒤쪽 지형 검사로 약 1.02회로 축소) | 5.3~7.5417초 / 약 0.8967 | 0.25초 |
| 잔향 | 142cm / 2회 | 0~3.75초 / 1.5 | 0.6초 |
| 흑관 | 770cm / 1회 | 5.8~8.3초 / 1 | 0.45초 |

카메라 좌표는 머리 기준/액터 전방 축 기준 cm이며, 해상도에 관계없이 동일하다. FOV는 모두 45°다.

| 보스 | 근접 / 전진 끝 / 포효 오프셋 | 초점 보정 | Highlight Gain |
|---|---|---|---|
| 잔열 | (1500,850,150) / (2600,1100,250) / (2500,1000,-60) | (120,0,-60) | -1 stop |
| 잔향 | (900,500,80) / (1900,700,180) / (1850,650,-60) | (0,0,0) | 0 |
| 흑관 | (1900,650,150) / (2400,700,240) / (2300,650,-60) | (220,0,-80) | 0 |

이동거리는 원본 보행의 발 이동 샘플을 실제 메시 배율로 환산해 맞췄다. 지형 때문에 거리가 줄어들면 애니메이션도 같은 비율로 줄인다. 모든 불규칙 지형에서의 접지를 보장하는 새 IK 시스템은 추가하지 않았다.

### 렌더 검토에서 수정한 문제

- 초기 참조 자세의 머리 높이를 사용하던 카메라: 로딩 화면 뒤에서 실제 대기 자세로 다시 초기화.
- 잔향 야간 맵의 노출이 카메라 기본값으로 덮이는 문제: 맵 노출 보존, 얼굴을 향하는 거리 보정 임시 스포트라이트 사용.
- 수동 샘플링한 자세가 렌더 스레드에 반영되지 않거나 첫 진입 LOD가 낮게 고정되는 문제: 렌더 갱신을 명시하고 메시 컴포넌트의 LOD·클로스 tick 유지. 전투 AnimBP 대신 notify 없는 전용 인스턴스를 사용한다.
- 가까운 얼굴이 원거리 초점 설정으로 흐려지는 문제: 시네마틱 카메라만 머리 초점 / f16 / 모션블러 0.1. 플레이어 카메라와 사용자 설정은 수정하지 않는다.
- 잔열의 눈·턱 잘림 및 흑관의 포효 준비 동작이 길게 보이는 문제: 보스별 카메라 위치/초점과 포효 트림 조정.
- 첫 잔열 클로즈업에서 저해상도 텍스처가 늦게 올라오는 문제: 기존 로딩 준비 검사 전에 실제 보스 메시/텍스처를 prestream. 첫 렌더 프레임에서 확인했다.

## 전투와 정리

- AI StateTree/타깃 갱신, 플레이어 이동·시점·공격, 피해/경직, 레이드 시작/완료 처리를 공통 진입 검사로 차단한다. 초기 능력치 설정용 OnSpawn ability는 유지한다.
- 세계 시간은 멈추지 않는다. Explore 진입과 레이드 타이머는 시네마틱 종료 후 시작한다.
- 전체 전투 HUD를 숨기고 일시정지/설정 진입을 차단한다.
- Esc, Gamepad FaceButtonRight, 기존 메뉴 입력 SpecialRight를 소비한다. 눌린 키의 release와 반복 입력도 소비하여 일시정지로 전달하지 않는다.
- 건너뛰기도 원래 전투 위치에 보스를 놓고 같은 0.5초 복귀를 거친다.
- 종료/이동/EndPlay에서 애니메이션 클래스, 이동 모드, 입력 ignore count, 추가한 ASC 태그, 카메라, HUD, 검은 띠, 임시 조명/음향을 정리한다.
- 필수 보스가 없는 기존 맵 테스트 모드는 시네마틱 접근 차단에서 제외한다.

## 검증 도구

- `Tools/Editor/audit_boss_intro.py`, `audit_boss_intro_poses.py`: 원본 에셋/골격/발 이동 확인.
- `Tools/Editor/build_boss_intros.py`: 전용 에셋 생성 및 레이드 참조 저장.
- `Tools/Editor/check_boss_intro.ps1`: 실제 GameFlow 출격 → 실제 레이드 → 종료/스킵 → 로비 → 재도전.
- `knight.BossIntroCheck Quest_0001 Check|Video|Regression`: WITH_EDITOR 전용. 명시적인 BossIntroTest UserDir와 저장 네임스페이스 없이는 동작하지 않는다.

자동 검사에서는 격리 슬롯의 선행 퀘스트 기록을 준비했다. 보스 스폰/카메라/AI/피해/맵 이동은 실제 실행 경로이며, 스킵은 컨트롤러 InputKey에 주입한 입력이다. 물리 키보드·패드 수동 조작으로 표현하지 않는다.

검증 산출물: `D:/Unproject/KnightValidation/BossIntro_20261117_192606/`.

### 코드 변경 위치

- `Source/knight/Raid/knightRaidIntroDefinition.h`: 에디터 조절용 프로필.
- `knightRaidIntroDirector.{h,cpp}`, `knightRaidIntroAnimInstance.{h,cpp}`, `knightRaidIntroLetterbox.{h,cpp}`: 재생/포즈/검은 띠.
- `knightRaidDefinition.h`, `knightRaidGameMode.{h,cpp}`, `knightRaidGameState.h`: 레이드 생명주기와 HUD 알림.
- `Source/knight/AI/knightBossAIController.cpp`, `Monster/knightMonsterTargetingComponent.cpp`, `Monster/knightMonsterCharacterBase.{h,cpp}`: AI 차단과 교전 인계.
- `AbilitySystem/Abilities/knightGameplayAbility.cpp`, `AbilitySystem/Attributes/knightCoreAttributeSet.cpp`: 실제 공격/피해 차단.
- `Source/knight/knightPlayerController.{h,cpp}`: 입력 차단/스킵.
- `Source/knightUI/Foundation/knightHUD.{h,cpp}`, `Screens/knightPauseMenu.cpp`: HUD 숨김/복원과 메뉴 차단.
- `Source/knightDev/Private/knightBossIntroCheck.cpp`: 격리된 실제 맵 검증.

## 실행 결과와 한계

UE 5.8.4 / `knightEditor Win64 Development` / MSVC 14.44 / Windows SDK 10.0.26100.0.
최종 코드 빌드: `Build16.log`, 종료 코드 0, `Result: Succeeded`. 기존 Unity/Adaptive Build 설정을 유지했다.

```powershell
& D:/Unreal/UE_5.8/Engine/Build/BatchFiles/Build.bat knightEditor Win64 Development D:/Unproject/knight/knight.uproject -WaitMutex -NoHotReloadFromIDE
```

에디터 에셋 저장: `Author9.log` / `Authored.json`. 원본 조사: `Audit/Index.json`, `Audit/Poses.json`.
새 위젯 Blueprint는 없으며 네이티브 위젯/코드는 위 Editor 빌드로 컴파일했다. DataAsset과 애니메이션은 실제 에디터에서 저장하고 게임 실행에서 로드했다.

### 최종 1080p 영상

아래는 실제 레이드의 렌더 프레임을 15fps로 연결한 **무음 영상**이다. 30Hz 고정 시뮬레이션으로 캡처했으며, 끝에 전투 복귀 화면을 1초 유지했다. 음향은 별도의 일반 시간 실행에서 컴포넌트 재생 여부를 검사했다.

- [잔열 영상](D:/Unproject/KnightValidation/BossIntro_20261117_192606/Janyeol_final.mp4) — `Janyeol1080_v3`, 37 검사 / 실패 0.
- [잔향 영상](D:/Unproject/KnightValidation/BossIntro_20261117_192606/Janhyang_final.mp4) — `Janhyang1080_v2`, 37 검사 / 실패 0.
- [흑관 영상](D:/Unproject/KnightValidation/BossIntro_20261117_192606/Heukgwan_final.mp4) — `Heukgwan1080_v3`, 37 검사 / 실패 0.

각 실행 폴더의 `Runtime.log`, `Report.txt`, `Arguments.txt`, `FrameTimes.csv`가 재현 근거다. 초기 튜닝 실패 캡처도 같은 상위 폴더에 보존했으므로 위 최종 실행 이름으로 구분해야 한다.

### 최종 해상도/회귀 결과

| 실행 폴더 | 해상도 | 경로 | 검사 / 실패 |
|---|---|---|---|
| Janyeol1080_v3 | 1920×1080 | 정상 종료, Esc 스킵, 재도전, 영상 | 37 / 0 |
| Janhyang1080_v2 | 1920×1080 | 정상 종료, Esc 스킵, 재도전, 영상 | 37 / 0 |
| Heukgwan1080_v3 | 1920×1080 | 정상 종료, Esc 스킵, 재도전, 영상 | 37 / 0 |
| Janyeol1440_v3 | 2560×1440 | 정상 종료, Esc 반복, 중도 맵 이동, 패드 취소 주입, 음향 | 69 / 0 |
| Janhyang1440_release | 2560×1440 | 정상 종료, Esc 스킵, 재도전, 음향 | 38 / 0 |
| Heukgwan1440_release | 2560×1440 | 정상 종료, Esc 스킵, 재도전, 음향 | 38 / 0 |

합계 **256 검사 / 실패 0**. 위 검사는 중복 실행을 포함한 총 assertion 수이며 256개 독립 기능이라는 뜻은 아니다.
1080p 세 영상과 1440p 세 캡처에서 위/아래 순수 검정 영역을 측정했다: 각각 138px/138px, 184px/184px, 실제 영상비 약 2.388:1. 전투 복귀 캡처에서 해당 검은 띠가 사라짐도 검사했다.

집계 및 미디어 검사: [FinalResults.json](D:/Unproject/KnightValidation/BossIntro_20261117_192606/FinalResults.json).
전체 변경 파일 목록(43개, 에셋 포함): [ChangedFiles.txt](D:/Unproject/KnightValidation/BossIntro_20261117_192606/ChangedFiles.txt).
`git diff --check` 종료 코드 0, 신규 텍스트 파일 13개도 `git diff --no-index --check`로 공백 오류 없음: [DiffCheck.json](D:/Unproject/KnightValidation/BossIntro_20261117_192606/DiffCheck.json).

### 대표 캡처

![잔열 클로즈업](D:/Unproject/KnightValidation/BossIntro_20261117_192606/Janyeol1080_v3/Frame_0010.png)
![잔향 포효](D:/Unproject/KnightValidation/BossIntro_20261117_192606/Janhyang1080_v2/Frame_0090.png)
![흑관 포효](D:/Unproject/KnightValidation/BossIntro_20261117_192606/Heukgwan1080_v3/Frame_0095.png)

### 검증 범위

- 실제 GameFlow의 Quest_0001/0002/0003 → Stage_0001/0002/0003 → 기존 레이드 맵으로 입장했다. 실제 전투 액터 한 개만 존재하고 초기 체력(잔열 8500, 잔향 6000, 흑관 9000)이 연출 종료와 스킵으로 변하지 않음을 검사했다.
- 실제 GAS Damage를 보스/플레이어에게 적용해 연출 중 피해가 차단됨을 확인했다. 월드는 비정지 상태이며 레이드 타이머는 0, AI와 플레이어 이동/시점은 차단된다.
- 직접 레이드 시작/일시정지/설정 진입 차단, 종료 후 카메라/HUD/입력/AI 복원, 검은 띠 제거, 원래 전투 위치 복귀를 검사했다.
- Esc 반복/해제 및 Gamepad FaceButtonRight는 컨트롤러에 주입했다. 물리 키보드/패드의 수동 조작은 하지 않았다. 재생 중 로비 이동과 재도전에서 남은 검은 띠/일시정지가 없는지도 검사했다.
- 튜토리얼 제외는 별도 `AKnightTutorialGameMode : AknightGameMode` 상속과 에셋 참조를 확인한 코드/데이터 검증이다. 이번에 튜토리얼 플레이 전체를 반복 실행하지는 않았다.
- 원본 보스/아이템/퀘스트/설정 에셋은 변경하지 않았다. RaidStage 에셋의 Entrance 참조만 연결했다. 어려움은 현재 체크아웃의 기존 `HardNotRouted` 차단 때문에 실출격/능력치/보상 실행 검증을 하지 못했다. 동일 RaidDefinition을 사용하는 경로는 같은 Entrance를 읽는다.
- 실제 음향 장치 초기화와 지정 시간의 포효 AudioComponent 재생을 확인했다. 스피커로 들으며 입 모양/음량을 수동 비교한 검증은 하지 않았다.
- 캡처에서 전진/포효/복귀와 얼굴 구도를 검토했다. 모든 지형에서의 발 접지, 다양한 사용자의 그래픽 설정/주사율, 패키징 실행까지 검증한 것은 아니다.
- 기존 플러그인 의존성 경고와 `-game`의 실험적 Python ToolsetRegistry 오류는 로그에 남는다. 이번 C++ 컴파일/링크 실패나 시네마틱 실행 실패는 아니다.
- 실제 사용자 세이브 대신 `BossIntroTest` UserDir / `BossIntroTestA` 네임스페이스의 격리 슬롯만 썼다. 보호 대상 194개 세이브/설정 파일의 해시는 모두 유지됐다. 패키징·커밋·푸시는 수행하지 않았다.
