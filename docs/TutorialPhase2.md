# 튜토리얼 2단계: 출격, 통과 저장, 로비 복귀

## 데이터와 맵 연결

| 항목 | 값 |
| --- | --- |
| 퀘스트 | `/Game/Knight/Data/Quests/DA_Quest_Tutorial` |
| QuestId / StageId | `Quest_0004` / `Stage_0004` |
| 기존 맵 | `/Game/Knight/Maps/L_Tutorial` |
| 스테이지 | `/Game/Knight/Data/Stage/DA_StageCatalog`의 `Stage_0004` |
| 퀘스트 등록/지도 배치 | `/Game/Knight/Data/Quests/DA_QuestCatalog` |
| 새 GameMode | `/Game/Knight/Blueprints/BP_GM_Tutorial` |
| GameMode 부모 | `/Script/knight.KnightTutorialGameMode` → 기존 `AknightGameMode` |

1단계의 퀘스트/스테이지를 활성화했다. 기존 지도 배경과 일반 구역 좌표는 변경하지 않았다. 튜토리얼 전용 구역은 지도 중앙 `(0, 0)`, 반경 14도에 등록하고 해당 구역의 퀘스트 마커를 연결했다. 이 구역은 신규 미완료 슬롯에서만 표시된다. 슬롯별 상태로 카탈로그를 수정하지 않는다.

`L_Tutorial`을 새로 만들지 않고 World Settings의 GameMode Override만 지정했다. 플레이어는 기존 Raid01의 `BP_Knight`, `BP_PC_Raid01`, `BP_KnightHUD`, PlayerState 설정을 재사용한다. GameMode 부모와 GameState는 보스 레이드의 것을 복사하지 않는다. 보스 스폰/레이드 타이머/결과 판정은 존재하지 않으며, 퀘스트 보상과 RaidDefinition은 비어 있다. 기존 맵에 목표나 완료 트리거를 추가하지 않았다.

## 슬롯별 표시와 출격 검사

공통 조회 `UknightProgressionSubsystem::RequiresTutorial()`:

- 선택된 읽기 가능한 슬롯이 있고, `NeedsTutorialProgressMigration()==false`이며 `Incomplete`일 때만 true.
- `Completed`/`Skipped`는 false이고 `HasPassedTutorial()==true`.
- 구버전 기록 부재는 false이다. `HasPassedTutorial()==false`와 혼동하지 않는다.

`UKnightQuestCatalog::IsQuestVisibleForProfile`과 `UKnightGameFlowSubsystem::GetStageDefinitions`가 같은 조회를 사용한다. MainMenu의 지도 구역, 추가 구역, 퀘스트 마커도 필터링한다. 실제 출격은 기존 `CanSelectQuest`와 `CanLaunchStage`에서 다시 검사하므로 과거 선택된 퀘스트나 직접 스테이지 요청으로 우회할 수 없다.

통과 후에는 기존 잔열 일반 `Quest_0001`을 선택할 수 있다. 잔향/흑관과 어려움 난이도의 기존 선행 조건은 유지한다. 구버전 슬롯은 원래 일반 지도와 접근 규칙을 유지하며 튜토리얼 통과 기록을 만들지 않는다. 프로필을 바꾸면 기존 프로필별 지도 상태 복원 경로로 마커와 선택을 다시 구성한다.

## 입장과 완료 연결점

현재 사용 경로: 신규 슬롯 → 로비 출격 → 지도 튜토리얼 선택 → 출격. 기존 `RequestStartQuest(Quest_0004)` → `Stage_0004.GameplayMap` 경로를 사용한다. 일반 레이드의 실행 컨텍스트나 보상 RunId는 생성하지 않는다.

향후 목표/레벨 이벤트에서는 GameInstance의 `KnightGameFlowSubsystem`을 가져와 BlueprintCallable **`CompleteTutorial()`**을 호출한다. 반환값 true는 저장 요청 접수이며, 저장 완료를 뜻하지 않는다. `IsTutorialOutcomePending()`과 저장 완료 알림, `GetTutorialProgress()`를 사용해 결과를 확인할 수 있다. 실제 학습 목표는 아직 없으므로 이번 검증은 이 함수 호출로 정상 완료를 시험한다.

다음 조건을 모두 만족해야 정상 완료/스킵이 접수된다.

- 현재 슬롯과 입장 시 슬롯이 동일하고 읽기 가능하다.
- 실제 월드가 `L_Tutorial`, 활성 스테이지가 `Stage_0004`, GameMode가 튜토리얼 전용이다.
- 신규 진행 데이터가 있는 미완료 슬롯이고 다른 저장/이동/튜토리얼 결과 처리 중이 아니다.

## 스킵 명령

런타임 콘솔 명령 **`Knight.SkipTutorial`**을 등록했다. 기존 백틱 명령 입력창에서도 같은 문자열을 Enter로 제출할 수 있다. 개발자 콘솔을 다시 켜지 않는다. 명령 입력창의 대소문자/공백 정규화를 그대로 사용한다. 별도 스킵 버튼 또는 재입장 UI는 추가하지 않았다.

정상 완료와 스킵은 `FinishTutorial(Outcome)` → `SaveTutorialOutcome` 공통 경로이며 저장값만 `Completed`/`Skipped`로 구분한다. 다른 맵, 활성 슬롯 없음, 구버전, 이미 통과한 슬롯, 중복 호출은 상태를 바꾸지 않는다.

## 저장과 복귀의 순서

기존 비동기 저장 파이프라인에서 현재 저장 객체를 복제한 스냅샷에만 결과를 먼저 반영한다. 저장 성공 전에는 실제 메모리 진행도도 미완료를 유지한다. 두 번의 기존 재시도가 모두 실패하면 스냅샷을 버리고 미완료 상태로 현재 맵에 남아 재시도할 수 있다.

저장이 성공하면 현재 슬롯의 `TutorialProgress`와 `CompletedQuestIds`의 `Quest_0004` 통과 기록만 확정한다. 스킵 여부는 enum으로 계속 구분한다. 이 기록은 일반 보스 토벌/스테이지 클리어 횟수를 증가시키지 않는다. 돈, 아이템, 부위 파괴, 최초 보스 보상, 잔열 완료 기록도 변경하지 않는다.

그 후 진행도 알림, 명령 입력창/일시정지 정리, 기존 `RequestOpenMainMenu()`를 실행한다. 로비 도착 시 기존 GameFlow가 실행 컨텍스트를 정리한다. 저장 중 중복 완료/스킵, 추가 맵 이동과 슬롯 전환은 거절한다. 통과 후 남은 선택으로 다시 출격하는 것도 차단한다.

중도 나가기는 기존 Esc 일시정지 메뉴의 포기/확인 경로를 사용한다. 튜토리얼에서는 미완료를 유지한다는 확인 문구를 표시하고 보스 패배 처리를 거치지 않고 로비로 돌아간다. 이후 다시 입장할 수 있다. 보스 레이드의 포기 처리는 기존 코드를 유지했다.

세이브 버전과 기본값은 1단계의 버전 10, `bHasTutorialProgressData=false` 클래스 기본값을 유지한다. 사용자 저장 파일 마이그레이션 정책이나 정비/소켓 접근 제한을 추가하지 않았다.

## 변경 파일

- 에셋: `Content/Knight/Data/Quests/DA_Quest_Tutorial.uasset`, `DA_QuestCatalog.uasset`, `Content/Knight/Data/Stage/DA_StageCatalog.uasset`, `Content/Knight/Maps/L_Tutorial.umap`, 신규 `Content/Knight/Blueprints/BP_GM_Tutorial.uasset`.
- 실행/입장/통과: `Source/knight/GameFlow/KnightGameFlowSubsystem.{h,cpp}`, 신규 `Source/knight/Tutorial/KnightTutorialGameMode.h`.
- 진행도/저장: `Source/knight/Progression/knightProgressionSubsystem.{h,cpp}`, `knightSaveSubsystem.{h,cpp}`.
- 퀘스트 검사: `Source/knight/Quest/KnightQuestData.{h,cpp}`, `KnightProgressionIds.h`.
- 지도/문구: `Source/knight/Menu/UI/KnightMainMenuWidget.{h,cpp}`, `KnightQuestMenuWidget.cpp`.
- 명령/중도 복귀: `Source/knight/Cheats/KnightCheatSubsystem.cpp`, `Source/knightUI/Screens/knightPauseMenu.cpp`.
- 검증: 신규 `Source/knightEditor/knightTutorialFlowSetupCommandlet.{h,cpp}`, 신규 `Source/knightDev/Private/knightTutorialFlowCheck.cpp`, `Source/knightDev/knightDev.Build.cs`, `Source/knightEditor/knightTutorialFoundationCheckCommandlet.cpp`.
- 기존 Foundation 검증의 데이터 활성화/신규 슬롯 접근 기대값은 2단계 동작으로 갱신했다. 과거 1단계 문서의 숨김/비활성 상태는 당시 구현 기록이다.

## 검증 실행 방법

빌드: UE 5.8.4의 `Build.bat knightEditor Win64 Development D:\Unproject\knight\knight.uproject -WaitMutex -NoHotReloadFromIDE`.

`-run=knightTutorialFlowSetup -Configure`는 위 다섯 에셋의 연결을 설정하고 BP를 컴파일한다. `-Configure` 없이 실행하면 읽기 검사만 수행한다.

실행 검증은 `UnrealEditor-Cmd.exe ... -game -RenderOffscreen`의 실제 게임 월드와 D3D 렌더러를 사용한다. `knight.TutorialFlowCheck <출력폴더>`는 별도 UserDir 이름에 `TutorialFlowTest`, SaveTestNamespace에 `TutorialPhase2` 접두사를 요구한다. 새로운 네임스페이스만 사용하고 테스트 시작 전에 실제 변경 전 실행 파일에서 만든 구버전 빈 저장 fixture를 해당 격리 Legacy 슬롯으로 복사한다. `... <출력폴더> Read`는 별도 프로세스에서 완료/스킵/미완료/구버전 상태를 읽는다.

테스트는 실제 출격 버튼의 Slate 클릭, W 키 이벤트 주입, 일시정지 메뉴/확인창, 정상 완료 API, 등록된 콘솔 명령을 사용한다. 입력과 캡처는 로딩 화면이 사라진 후 진행한다. 사용자 저장 파일을 초기화하거나 테스트 상태로 바꾸지 않는다. 실패 주입은 기존 WITH_EDITOR 검증 훅으로만 수행한다.

## 다음 단계에서 연결할 부분

- 확정될 실제 튜토리얼 학습 목표/레벨 이벤트 → `CompleteTutorial()`.
- 정비/소켓 잠금 정책은 별도 단계에서 연결한다. 이번에는 변경하지 않았다.
- 튜토리얼 재입장 정책/UI는 미구현이다. 통과 후 재출격은 차단한다.
- 일반 보스 퀘스트, 보상과 장비 시스템은 기존 경로를 유지한다.

## 실행 결과 — 2026-11-12

- UE **5.8.4**, 연결 이름 `5.8`, `knightEditor Win64 Development` 빌드 성공. 최종 `Build06.log`, 종료 코드 0. 기존 Unity 설정을 유지했다.
- 새 `BP_GM_Tutorial` 컴파일 및 저장 성공. 기존 일반 퀘스트 3개의 데이터 유효성 검사도 통과했다.
- 실제 게임 실행 검사 **64개 통과**, 실패 0 (`Runtime02.log`, `Captures02/PASSED.txt`). 정상 출격 버튼을 클릭해 L_Tutorial로 이동했고, 플레이어 생성/소유와 주입된 W 입력에 따른 실제 위치 변화를 확인했다. 몬스터 수 0, 활성 보스 실행/보상 RunId 없음, 자동 승패 없음.
- 명시적 `CompleteTutorial()` 호출 → 저장 실패 3회 주입 → 미완료 유지/현재 맵 유지 → 재시도 성공 → 로비 복귀 → 지도에서 제거를 확인했다. 실제 학습 목표를 완료한 검증은 아니다.
- 등록된 **`Knight.SkipTutorial` 콘솔 명령** → `Skipped` 저장 → 로비 복귀 → 일반 지도 전환을 확인했다. 정상 완료와 스킵 각각의 재출격 차단, 중복 호출/잘못된 맵/슬롯 전환 차단을 확인했다.
- 기존 일시정지 메뉴의 나가기 버튼 클릭과 확인창의 Confirm 호출로 중도 복귀했다. 미완료 유지와 재입장, 로비 일시정지 해제를 확인했다.
- 별도 프로세스 재실행 검사 **25개 통과**, 실패 0 (`Restart.log`, `Restart/PASSED.txt`). 완료/스킵/중도 복귀/구버전 슬롯의 독립 상태와 출격 조건이 유지됐다.
- Foundation의 데이터/저장 회귀 검사 **Seed 61개 + 별도 Read 50개 통과**, 실패 0. 실제 구버전 필드 부재 fixture와 이력이 있는 버전 9 fixture의 돈 12,345, 잔열 완료, 소켓 수 2를 유지했고 구버전 튜토리얼 자동 완료가 없었다.
- 사용자 세이브 **178개 SHA-256 일치**, 변경 0 (`Preservation.json`). `git diff --check` 통과.
- Computer Use, 전체 패키징, 커밋, 푸시는 수행하지 않았다.

결과 폴더: `D:\Builds\Knight\Checks\TutorialPhase2_20261112_151700`.

### 실제 렌더 캡처

모두 게임의 D3D 렌더 캡처이며 시안이나 합성 이미지가 아니다. 최종 검증 해상도는 1920×1080이다.

- `Restart/07_Restart_IncompleteMap.png`: 재실행한 미완료 슬롯, 튜토리얼만 표시, 출격/돌아가기 문구 확인.
- `Captures02/02_Tutorial_Player.png`: L_Tutorial의 실제 플레이어와 기존 맵/HUD.
- `Captures02/03_Completed_NormalMap.png`: 정상 완료 후 튜토리얼 제거, 잔열 일반 선택, 이후 퀘스트 잠금.
- `Captures02/04_Skipped_NormalMap.png`: 스킵 후 일반 지도.
- `Captures02/05_Aborted_TutorialOnly.png`: 중도 복귀 후 튜토리얼 유지.
- `Captures02/06_Legacy_NormalMap.png`: 구버전 슬롯의 기존 지도 유지.

초기 실행 `Runtime01`은 로딩 화면 종료 전에 입력/캡처를 보내 이동/나가기 검사가 실패하여 완료 검사로 채택하지 않았다. 검증 도구가 실제 LoadingScreenManager 종료를 기다리도록 수정한 뒤 Runtime02에서 전부 통과했다. 일부 초기 지도 캡처에는 공용 버튼 문구가 누락되어 별도 재실행 캡처와 실제 텍스트/색/불투명도/배치를 추가 확인했다. 최종 검토용 지도는 `Restart/07_Restart_IncompleteMap.png`를 사용한다. 이 간헐적 초기 캡처 누락의 원인을 특정하거나 공용 버튼 디자인을 변경한 것은 아니다.

### 검증 한계와 로그 진단

- 실제 월드의 자동화된 Slate 클릭/키 입력과 렌더 검증이다. 사람이 마우스/패드로 조작한 검증, Editor PIE, 패키징된 실행 파일 검증은 하지 않았다.
- 기본 이동은 W 입력으로 확인했다. 전체 전투/이동 액션과 아직 없는 학습 목표는 검증 대상이 아니다.
- 스킵은 실제 콘솔 명령 등록 경로로 검증했다. 백틱 입력창에서 직접 타이핑하는 경로는 이번에 별도로 조작 검증하지 않았다.
- 일반 보스 데이터 유효성과 기존 해금 조건은 확인했으나 모든 기존 레이드 전투를 재실행하지 않았다.
- `-game` 실행 로그에는 엔진 실험적 Toolset 플러그인의 Python 초기화 오류와 기존 프로젝트 설정 경고가 있다. 프로세스 실행과 위 검사들은 완료됐다. 이 작업에서 해당 도구 플러그인이나 엔진 코드는 수정하지 않았다.
