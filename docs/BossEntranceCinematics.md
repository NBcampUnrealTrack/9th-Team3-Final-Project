# 보스 등장 시네마틱

## 적용 구조

실제 `TargetMonsters[0]`를 사용하며 별도 보스는 생성하지 않는다. 튜토리얼 게임 모드에는 연결하지 않는다. 일반/어려움은 같은 RaidDefinition의 Entrance 프로필을 사용한다. **2026-11-18에는 자동 재생을 접근 감지 방식으로 변경했다. 현재 시작 조건·배치·검증은 [BossEntranceApproach.md](BossEntranceApproach.md)를 참조한다.** 아래 연출 제작 검증은 2026-11-17 당시 기록이며, 당시 어려움 출격 제한은 이후 어려움 구현에서 제거되었다.

현재 세션에는 Unreal MCP 도구가 제공되지 않아 Unreal Editor의 Python commandlet으로 에셋을 조회·복제·저장했다. 재생은 C++의 카메라/애니메이션/음향 트랙으로 구현했다. 미사용 Level Sequence나 맵에 중복 배치된 등장용 보스는 없다.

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
