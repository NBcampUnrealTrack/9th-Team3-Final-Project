# 보스 등장 — 접근 감지 시작

## 변경 범위

2026-11-18, `feat/start_scene1118`, UE 5.8.4. 로딩 완료 직후 자동 재생하던 시작 조건만 접근 감지로 변경한다. 기존 얼굴 2초 → 전진 3초 → 포효 2.5초 → 복귀 0.5초, 보스별 애니메이션/사운드/카메라 프로필은 보존한다. 튜토리얼, 난이도 능력치·보상·해금, 세이브 구조는 변경하지 않는다.

## 생명주기

- 로딩 중 실제 레이드 보스를 등록할 때 `FknightRaidBossHold`가 원래 상태를 보관한다. 본체·부착 액터와 부착 컴포넌트의 표시, 숨김 그림자, 소리, tick, 액터 충돌과 이동을 정지한다.
- 로딩 해제 후 `Approach` 단계: 플레이어 이동·공격·카메라·일시정지는 정상 동작한다. 보스만 AI·타깃 갱신·공격·피해·락온에서 제외되고 보스 HUD도 바인딩하지 않는다. 레이드 시계는 0으로 유지한다.
- 별도 레벨 액터 `AknightRaidIntroTrigger`의 Pawn overlap이 실제 플레이어 `AknightCharacter`의 캡슐과 소유 플레이어 컨트롤러를 확인한다. GameMode는 현재 단계·트리거·범위·컨트롤러를 다시 검사한다. 투사체나 다른 Pawn은 시작할 수 없다.
- 감지 구체를 먼저 해제한 뒤 기존 Director를 시작한다. 첫 포즈, 카메라 POV, HUD 숨김, 입력 차단이 준비된 동일 프레임에 보스를 공개한다. 보스 전투 충돌과 타깃 판정은 연출 동안 계속 차단한다.
- 정상 종료/스킵에서 원래 전투 위치와 보스 충돌·타깃·AI, 플레이어 입력·HUD·카메라를 복원한 뒤 레이드 시계를 시작한다. 재접근은 재생하지 않는다.
- 로비 복귀/EndPlay는 Director와 임시 상태를 정리한다. 재출격하면 새 GameMode와 트리거가 생성되어 다시 숨김 대기한다. 시청 기록은 저장하지 않는다.
- 시작 트리거/보스가 잘못 구성되면 자동 재생으로 우회하지 않고 로그를 남기고 로비로 돌아간다.

## 에디터 설정 / 맵

세 맵의 World Outliner에서 `BossEntrance_Approach`를 선택한다. Actor Location으로 감지 중심, `Knight | Boss Entrance > Detection Radius`로 반경을 조절한다. 감지 구체는 보스 액터에 부착하지 않았으며 보스 충돌을 꺼도 동작한다. 기존 PlayerStart와 보스 위치는 변경하지 않았다.

좌표·거리 단위는 cm이다.

| 맵 | 중심 X / Y / Z | 반경 | 기존 PlayerStart와 중심 거리 |
|---|---|---:|---:|
| `/Game/Knight/Maps/L_Raid01` | -332615.91 / -382445.30 / 520.37 | 2400 | 3565.40 |
| `/Game/Knight/Maps/L_Raid02` | 4280 / -2310 / 210 | 2400 | 6267.69 |
| `/Game/Knight/Maps/L_Raid03` | 11760 / -3370 / -5883.96 | 2400 | 3508.68 |

Unreal MCP는 이 세션에 연결되어 있지 않아 실제 Unreal Editor Python commandlet으로 배치하고 세 `.umap`을 저장했다. 새 시네마틱·보스 복제 에셋은 만들지 않았다.

## 코드 및 도구

- `Source/knight/Raid/knightRaidIntroTrigger.{h,cpp}`: 독립적인 에디터 배치 감지 구체.
- `Source/knight/Raid/knightRaidBossHold.{h,cpp}`: 원래 보스·부착물 상태 보관, 숨김, 시뮬레이션과 표시·충돌의 단계별 복원.
- `Source/knight/Raid/knightRaidGameMode.{h,cpp}`, `knightRaidTypes.h`: 접근 대기/재생/전투와 취소 정리.
- `Source/knight/Raid/knightRaidIntroDirector.cpp`: 이동 관성 제거, 첫 카메라 POV를 공개 전에 갱신. 하드 컷 시 렌더러의 이전 카메라 temporal history를 초기화한다.
- `Source/knight/AI/knightBossAIController.cpp`, `Monster/knightMonsterTargetingComponent.cpp`, `Monster/knightMonsterCharacterBase.cpp`: 숨겨진 레이드 보스의 AI·타깃·피격 차단.
- `Source/knight/AbilitySystem/Abilities/knightGameplayAbility.cpp`, `Attributes/knightCoreAttributeSet.cpp`: 대기 중 플레이어의 조작은 유지하면서 보스의 공격·직접 GAS 피해를 차단.
- `Source/knightUI/Foundation/knightUISubsystem.cpp`: 보스 상태 UI 노출 시점.
- `Source/knightUI/ViewModels/knightVM_BossStatus.cpp`: Unbind에서 캐시된 표시 값도 초기화. 첫 실행 검사에서 재출격 후 `bHasMonster`가 남는 결함을 확인하여 수정했다.
- `Tools/Editor/audit_boss_approach.py`, `place_boss_approach.py`: 실제 배치 조회·검증·저장.
- `Source/knightDev/Private/knightBossIntroCheck.cpp`, `Tools/Editor/check_boss_intro.ps1`: 명시적으로 격리된 UserDir/저장 네임스페이스에서만 실행하는 실제 출격 검사.

## 검증 기록

산출물 루트: `D:/Unproject/KnightValidation/BossApproach_20261118_140936/`.

테스트는 선행 퀘스트 완료 기록을 **격리 프로필**에 준비한다. 출격은 실제 GameFlow, 접근은 기존 PlayerStart에서 `AddMovementInput`을 주입한 캐릭터 이동과 실제 overlap이다. 재진입 검사만 테스트 위치 이동을 사용한다. Esc/패드는 Controller InputKey에 주입한다. 물리 장치 수동 조작과 구분한다.

`JanyeolRegression1080/Report.txt`: **181 checks / 0 failures**. 정상 종료, Esc/패드 취소 스킵, 소비된 범위 재진입, 연출 중 이동, 접근 대기 중 이동, 재출격을 6회 연속 검사했다. 첫 시도에서 발견한 재출격 HUD 캐시 결함은 `Unbind()`에서 실제 FieldNotify 값까지 초기화하여 해결했고 이 실행에서 회귀 검증했다.

`Build9.log` / `Build9.exit.txt`: 최종 코드의 `knightEditor Win64 Development`, UE 5.8.4, MSVC 14.44.35225 / Windows SDK 10.0.26100.0, 기본 Unity/Adaptive Unity 구성으로 컴파일·링크 성공(exit 0). 엔진 코드는 수정하지 않았다.

```powershell
D:/Unreal/UE_5.8/Engine/Build/BatchFiles/Build.bat knightEditor Win64 Development D:/Unproject/knight/knight.uproject -WaitMutex -NoHotReloadFromIDE
```

`TriggerPlacement.log`: 세 맵 모두 Map Check 오류/경고 0. `TriggerPlacement.json`에 실제 저장된 액터 경로·좌표·PlayerStart 거리 기록.

`BossMatrix/Report.txt`: **365 checks / 0 failures**. 잔향·흑관 일반, 잔열·잔향·흑관 어려움 각각 정상 종료와 Esc 스킵으로 실제 입장했다. 일반은 1920×1080, 어려움은 2560×1440에서 렌더링했다. 마지막에는 별도 신규 튜토리얼 슬롯으로 실제 `L_Tutorial`에 입장하여 시네마틱/레이드 GameMode 없음, 조작 가능, 미완료 유지도 확인했다.

| 항목 | 결과 / 근거 |
|---|---|
| 접근 전 대기 | 실제 PlayerStart에서 자유 이동, 보스/부착물 숨김, 충돌/피해/타깃/AI 차단, 보스 HUD 없음, 시계 정지 확인 |
| 트리거 독립성 | 보스 충돌을 끈 상태에서 실제 캐릭터 이동으로 진입. 비플레이어 Character와 Pawn 채널의 모의 투사체 overlap은 무시 |
| 첫 진입/중복 진입 | 실제 overlap으로 시작. 활성 연출 재호출 및 종료 후 범위 재진입은 재생하지 않음 |
| 정상 종료/스킵 | 원래 보스 위치, 충돌/타깃/AI, 카메라/HUD/입력 복구, 검은 띠 제거, 이후에만 시계 증가 |
| 재도전/중간 이동 | 대기 중·연출 중 로비 복귀 및 6회 연속 재출격에서 상태 잔류 없음 |
| 난이도 | 실제 등장 전후 체력 보존. 잔열 8500/12750, 잔향 6000/9000, 흑관 9000/13500. 공격력·보상 데이터 미수정 |
| 튜토리얼 | 실제 맵 입장 후 접근 연출 및 조작 차단 없음 |

**남은 시각적 문제:** 잔열의 첫 공개 렌더 프레임에 표면이 갈색 단색처럼 보이고 다음 프레임부터 정상 재질이 나타난다. 직전 일반 플레이 화면에는 보스가 없고 첫 공개 시 카메라/포즈는 맞지만, 재질의 첫 프레임 표현은 해결되지 않았다. 원인은 확정하지 않았다. `CameraCut1440`의 현재 최종 코드 경로는 **71 checks / 0 failures**이나 이는 기능 검사 통과이며 해당 시각적 문제의 해결을 의미하지 않는다.

추가 진단 실행 `FinalMatrix/Report.txt`도 **365 checks / 0 failures**였다. LOD 강제 설정, 최초 공개 렌더 동기화 실험에서도 이 현상은 남아 효과 없는 변경은 제거했다. 최종 코드에는 강제 LOD나 렌더 스레드 동기화가 없다. 최종 코드 재빌드는 위 `Build9`로 확인했다.

### 실제 렌더 캡처

- `BossApproach_Final.mp4`: 잔열 어려움의 접근 대기 → 실제 이동/범위 진입 → 정상 시네마틱 종료 → 전투 시작. `FinalMatrix/Quest_Janyeol_Hard/FrameTimes.csv`의 게임 시간으로 연결한 무음 영상(2560×1440 캡처를 1920×1080으로 출력). 렌더 동기화 진단 실행의 영상으로, 진단 변경 제거 전후 위 첫 프레임 현상은 동일했다.
- `FinalMatrix/Quest_Janyeol_Hard/Frame_0044.png`, `Frame_0045.png`, `Frame_0046.png`: 공개 직전 / 갈색 첫 공개 / 정상 재질 프레임 비교.
- `JanyeolRegression1080/`, `BossMatrix/`, `CameraCut1440/`, `FinalMatrix/`: 각 실행의 `Report.txt`, 런타임 로그와 보스별 캡처.
- `DiffCheck.txt`, `DiffCheck.exit.txt`: 최종 `git diff --check` 결과(exit 0).

보존 확인: `ProtectedBefore.json` / `ProtectedAfter.json`의 기존 사용자·검증 저장 파일 **45개 모두 SHA-256 동일**. 테스트 저장은 외부 `BossIntroTest/Saved/SaveGames/`에만 작성했다. Editor commandlet이 `Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`의 에디터 자동 메타데이터를 갱신했으며, 프로젝트 `Config/` 설정은 수정하지 않았다.

### 검증 한계

- 실제 게임 프로세스의 렌더링과 주입 입력을 검사했다. 물리 마우스/키보드/게임패드 수동 조작은 수행하지 않았다. Computer Use는 사용하지 않았다.
- 렌더 캡처는 `-game -RenderOffscreen` 실행이며 패키지 실행 검증은 아니다. 패키징/커밋/푸시 없음.
- 이번 검사는 `-nosound`로 실행했다. 기존 포효 사운드와 프로필 참조는 보존했지만 실제 청취는 미검증이다.
- 보상 정산 전체·실제 공격 피해량 재측정은 이번 시작 조건 변경의 검사 범위가 아니다.
- 런타임 로그의 엔진 초기화 구간에는 `LogAutomationTest: Error: Condition failed` 15건과 기존 CommonUI 진단이 있다. 위 통과 수치는 명시적인 `BossIntroCheck` 결과이며, 전체 로그가 오류/경고 없는 상태라는 뜻은 아니다. 원문 로그를 보존했다.
