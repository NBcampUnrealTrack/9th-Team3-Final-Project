# 튜토리얼 1단계: 데이터와 슬롯 상태

이 단계는 데이터와 조회 기반만 제공한다. 지도 노출, 실제 출격, 학습 목표, 완료/스킵 명령, 재입장 정책, 정비/소켓 잠금은 구현하지 않는다.

## 데이터 연결

| 구분 | 값 |
| --- | --- |
| 퀘스트 에셋 | `/Game/Knight/Data/Quests/DA_Quest_Tutorial` |
| QuestId / 표시 이름 | `Quest_0004` / `튜토리얼` |
| 목표 유형 | `EKnightQuestObjective::Tutorial` (학습 목표는 아직 없음) |
| StageId | `Stage_0004` |
| 스테이지 데이터 | `/Game/Knight/Data/Stage/DA_StageCatalog`의 `Stages` 항목 |
| 기존 맵 | `/Game/Knight/Maps/L_Tutorial.L_Tutorial` |
| 퀘스트 카탈로그 | `/Game/Knight/Data/Quests/DA_QuestCatalog` |

스테이지는 기존 프로젝트처럼 카탈로그 구조체 항목으로 등록한다. 별도의 보스용 RaidDefinition이나 GameMode를 만들지 않으며 기존 맵과 World Settings도 저장/변경하지 않는다. 현재 `L_Tutorial`의 GameMode Override는 비어 있으며 실제 입장 단계에서 이를 확인해 연결해야 한다. 보스, 보상, 선행 퀘스트, 추가 소켓 보상은 모두 비어 있거나 0이다.

Quest/Stage의 `bContentEnabled=false`, Stage의 `bShowOnMap=false`, `MapPlacements` 미등록으로 준비 데이터만 보관한다. `bAllowMapExploration`도 꺼져 있다. Tutorial 유형은 기존 보스 출격/정산으로 우회할 수 없다. 다음 단계에서 플래그만 켜는 것이 아니라 튜토리얼 전용 실행 경로를 기존 GameFlow에 연결해야 한다. 반복 가능 여부는 실행이 차단된 기본값일 뿐, 재입장 정책으로 채택한 것이 아니다.

## 기존 흐름과 다음 연결 지점

- `KnightMainMenuWidget::RebuildMapMarkers` → `GetStageDefinitions`의 지도 영역과 QuestCatalog의 `MapPlacements`로 퀘스트 표시를 구성한다. 다음 단계에서 신규 슬롯의 튜토리얼 전용 표시/통과 후 숨김을 연결한다.
- `KnightQuestMenuWidget::HandleLaunchClicked` → `KnightGameFlowSubsystem::RequestStartQuest` → `CanSelectQuest` → `RequestStartStageInternal`이 선택한 퀘스트의 StageId와 GameplayMap으로 이동한다. 현 보스 실행 컨텍스트는 BossId가 필수이므로 튜토리얼에 가짜 BossId를 넣지 않는다.
- 보스 GameMode의 실제 결과 → `knightRaidSubsystem::RecordResult` → `knightProgressionSubsystem::HandleRaidResult`가 완료/보상을 한 저장 스냅샷에 반영한다. 튜토리얼은 이 보스 결과 또는 `RecordQuestCompleted`로 완료하지 않는다.
- 향후 정상 완료/스킵은 명시적 검증 후 아래 슬롯 상태만 갱신하고, 기존 `CommitChange`/`RequestSave`와 알림을 사용해야 한다. 입장, 빈 보스 목록, 실패, 포기로는 통과시키지 않는다.
- `KnightMainMenuWidget::OpenMaintenanceDestination`과 `KnightMaintenanceWidget::Open`이 정비/강화/소켓 진입점이다. 이번 단계에는 잠금을 추가하지 않았다.
- 첫 잔열 일반 퀘스트의 실제 ID는 `Quest_0001`이다. 소켓 UI 해금은 다음 단계에서 `IsQuestCompleted`와 연결한다. 기존 `UnlockedSharedSocketSlots`(장착 가능한 소켓 개수)와 화면 진입 허용은 별개다.

## 슬롯별 상태와 조회

`UknightSaveGame` 버전 10에 `TutorialProgress`와 `bHasTutorialProgressData`를 저장한다. 기존 `UknightSaveSubsystem`의 슬롯/비동기 스냅샷 저장을 그대로 사용하며 별도 파일은 만들지 않는다.

- 신규 슬롯: `Incomplete`, `bHasTutorialProgressData=true`.
- 세 가지 상태: `Incomplete` / `Completed` / `Skipped`.
- `UknightProgressionSubsystem::GetTutorialProgress()`는 현재 선택된 읽기 가능한 슬롯의 상태를 반환한다. 선택된 슬롯이 없으면 `Incomplete`.
- `HasPassedTutorial()`은 명시적인 `Completed` 또는 `Skipped`만 참이다. 미결정 구버전 슬롯은 거짓이다.
- `NeedsTutorialProgressMigration()`은 구버전 기록 부재를 알려 준다. 슬롯 선택 여부는 기존 `HasSelectedSlot()`으로 별도 조회한다.
- 조회는 저장, 보상, 진행도 변경을 요청하지 않는다. 슬롯 상태를 캐싱하지 않으므로 다른 슬롯으로 전환하면 해당 슬롯을 즉시 조회한다.

## 구버전 호환성과 미결정 정책

기존 SaveVersion 1~9와 `CompletedQuestIds`, `StageRecords`, `FirstDefeatedBossIds`, `UnlockedSharedSocketSlots`, `TotalPlayTime`이 있다. 완료 기록/플레이 시간만으로는 새 슬롯과 진행 없는 오래된 슬롯을 확실하게 구분할 수 없으므로 저장 버전과 새 전용 데이터 표시를 함께 사용한다. 실제 변경 전 실행 파일로 만든 빈 세이브에는 기본값인 SaveVersion조차 직렬화되지 않았다. 로드 시 현재 클래스 기본값이 들어오므로 버전만으로 판정하면 구버전을 신규로 오인할 수 있다.

`bHasTutorialProgressData`의 클래스 기본값은 반드시 false로 유지한다. 새 슬롯 생성 경로에서만 true로 설정하여 저장 파일에 명시적으로 남긴다. 버전 10 미만 또는 이 표시가 없는 세이브를 읽으면 튜토리얼 값은 `Incomplete` 기본값, 기록 존재 표시는 false로 둔다. 다른 진행 기록은 기존 마이그레이션 규칙대로 유지한다. 이 구분은 버전 10으로 다시 저장해도 유지된다. `NeedsTutorialProgressMigration()`은 이 기록 부재 상태를 반환한다. **이것은 완료/스킵 또는 접근 권한 결정이 아니다.** 기존 저장 데이터를 자동 완료 처리하지 않고, 정비/소켓을 잠그지도 않는다.

후속 정책 후보는 (1) 튜토리얼 완료 기록과 별개로 기존 기능 접근을 보존하거나, (2) 기존 플레이어에게 선택 가능한 안내/스킵 절차를 제공하는 방식이다. 어느 쪽도 이번 단계에서 적용하지 않는다. 이후 UI 접근 조건에 `!HasPassedTutorial()`만 사용하면 구버전 이용자를 잘못 잠글 수 있으므로 반드시 기록 부재 상태를 함께 처리해야 한다.

## 검증 도구

`knightTutorialFoundationCheck` 에디터 커맨드릿을 사용한다. `-CreateAssets`는 경로와 ID가 미사용일 때만 데이터를 생성하며 기존 에셋을 덮어쓰지 않는다. 일반 실행은 데이터 로딩과 격리 저장 테스트, `-Read`는 별도 프로세스에서 저장 결과를 다시 검증한다.

저장 테스트는 `-UserDir=...TutorialFoundationTest... -KnightSaveTestNamespace=TutorialPhase1`을 모두 요구한다. 세 가지 고정 슬롯 상태, 쿼리 무변경성, 변경 전 실행 파일에서 만든 구버전 필드 부재 세이브, 이력이 있는 버전 9 테스트 데이터, 재저장 후 구버전 표시 유지, 보스 결과를 통한 튜토리얼 정산 차단을 검사한다. 테스트용 상태 주입은 에디터 커맨드릿 안에만 있으며 게임의 완료/스킵 명령이 아니다.

## 변경 파일

- 신규: `Content/Knight/Data/Quests/DA_Quest_Tutorial.uasset`
- 수정: `Content/Knight/Data/Quests/DA_QuestCatalog.uasset`, `Content/Knight/Data/Stage/DA_StageCatalog.uasset`
- 목표 유형/검증: `Source/knight/Quest/KnightQuestData.h`, `.cpp`
- 스테이지 준비 상태/출격 차단: `Source/knight/GameFlow/KnightStageCatalog.h`, `KnightGameFlowSubsystem.cpp`
- 슬롯 저장/조회: `Source/knight/Progression/KnightTutorialProgress.h`, `knightSaveGame.h`, `knightSaveSubsystem.cpp`, `knightProgressionSubsystem.h`, `.cpp`
- 에디터 검증: `Source/knightEditor/knightTutorialFoundationCheckCommandlet.h`, `.cpp`
- 문서: `docs/TutorialPhase1.md`

## 이번 실행 결과 (2026-11-12)

- UE 5.8.4, `knightEditor Win64 Development` 빌드 성공. `.uproject` 연결 이름은 `5.8`이다.
- 격리 Seed 검사 61개, 별도 프로세스 Read 검사 50개 모두 통과했다.
- 실제 변경 전 바이너리의 필드 부재 세이브와 명시적 버전 9 이력 테스트 데이터를 사용했다. 과거 모든 저장 버전의 실제 파일을 검증한 것은 아니다.
- 기존 퀘스트 정의, 지도 배치, 기존 스테이지의 이름/ID/맵/레이드 연결이 그대로임을 엔진 로드 전후 데이터 비교로 확인했다.
- 사용자 세이브 178개와 `L_Tutorial.umap`의 SHA-256이 작업 전후 일치했다. `git diff --check` 통과.
- 로그: `D:\Builds\Knight\Checks\TutorialFoundation_20261112_145005\`의 `Build03.log`, `CreateAssets.log`, `Seed02.log`, `Read.log`, `AuditAfter.log`, `Preservation.json`.
- NullRHI 커맨드릿의 데이터/저장 검증이다. 실제 플레이/PIE, 지도 표시, 입장, 학습 목표, 완료·스킵 UI, 정비·소켓 접근 제한은 검증하지 않았으며 이번 구현 범위에도 포함되지 않는다. Computer Use, 패키징, 커밋, 푸시는 수행하지 않았다.
