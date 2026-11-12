# Tutorial Phase 4 — 첫 잔열 일반 토벌 후 소켓 접근

## 정책과 저장

Phase 3의 `IsMaintenanceUnlocked()` / `CanOpenMaintenance()` 위에 소켓 전용 조건을 추가한다. 튜토리얼 데이터, 학습 목표, 재입장, 제작 해금, 강화 보정, 장비/미리보기와 소켓 개수·효과 규칙은 변경하지 않는다.

| 현재 슬롯 | 정비 | 소켓 |
|---|---|---|
| 활성/읽기 가능한 슬롯 없음 | 차단 | 차단 |
| 신규 Incomplete | 차단 | 차단 |
| Completed 또는 Skipped, 첫 잔열 일반 클리어 없음 | 허용 | 차단 |
| 통과 + 첫 잔열 일반 클리어 저장 성공 | 허용 | 허용 |
| 튜토리얼 기록 마이그레이션 필요 | 기존 접근 유지 | 기존 접근 유지 |

연결 대상은 `/Game/Knight/Data/Quests/DA_Quest_Janyeol_Normal`의 `Quest_0001`, `Stage_0001`이다. 런타임 검증에서 실제 QuestCatalog 등록 객체, Normal 난이도, Janyeol BossId, 선행 퀘스트 부재, RaidDefinition의 TargetMonster 일치, `/Game/Knight/Maps/L_Raid01` 참조를 함께 검사한다. 이름 문자열 포함 여부, 장비/소재 보유, FirstDefeatedBossIds, 소켓 개수만으로 해금하지 않는다. 기존 별칭 `Quest_Janyeol_Normal`은 프로젝트의 기존 ID 정규화를 유지한다.

`UknightProgressionSubsystem::IsSocketUnlocked()`는 정비 정책을 먼저 확인하고, 구버전이면 기존 접근을 유지한다. 새 진행 기록이면 현재 완료 기록과 `UknightSaveSubsystem::HasPersistedQuestCompletion(Quest_0001)`을 모두 확인한다. 별도 소켓 해금 저장값이나 세이브 버전 변경은 없다.

기존 보스 정산은 완료 기록/보상을 메모리에 먼저 넣은 뒤 비동기 저장한다. 따라서 SaveSubsystem은 로드한 파일 또는 **성공한 불변 저장 스냅샷의 CompletedQuestIds**를 런타임 조회용으로 보관한다. 실패한 저장/재시도 중에는 새로운 완료 기록을 공개하지 않으며, 뒤늦은 이전 스냅샷의 성공으로 더 새로운 메모리 기록을 성공 처리하지 않는다. 로드/슬롯 전환/초기화 시 이 조회용 집합을 해당 슬롯 기준으로 교체한다. 세이브 파일에는 기존 완료 기록만 저장한다. 실패한 레이드 정산을 메모리에 유지하고 재저장을 요구하는 기존 복구 정책도 유지한다.

## 진입, 표시, 변경 API

- `UKnightGameFlowSubsystem::CanOpenSockets()`는 `CanOpenMaintenance()`와 `IsSocketUnlocked()`를 결합한다. 전투/맵 이동/튜토리얼 결과 저장 중이라는 기존 제약을 유지한다.
- `UKnightMainMenuWidget::OpenMaintenanceDestination(Sockets)`는 페이지/카메라 변경 전에 검사한다. `ApplyPage(Maintenance)`의 남은 소켓 목적지 복원도 검사한다.
- `UKnightMaintenanceWidget::Open(Sockets)`는 현재 화면을 닫거나 재구성하기 전에 거절한다. `CanUseMaintenance()`, `SetCategory(3)`, `CanEditSocketProfile()` 및 기존 UI 요청/확인 콜백에서도 같은 정책을 적용한다. 별도 소켓 단축키는 현재 등록되어 있지 않으며, 기존 I키 소재 경로는 정비 조건만 유지한다.
- 정비의 제작/강화/소켓 메뉴에서 소켓의 기존 크기/위치/프레임을 유지한다. 소켓 버튼에만 알파 0.30 검정 레이어와 `잠김` 배지를 표시한다. 레이어는 입력하지 않으며 실제 버튼을 비활성화한다. 툴팁만 `잔열 토벌 후 해금`이다. 진행도, 슬롯 변경, 저장 성공, 서브메뉴 재진입 시 갱신한다. 기존 메인 메뉴의 청색 서브메뉴와 정비 화면 내부의 주황색 테마를 바꾸지 않는다.
- `UknightProgressionSubsystem::EquipSocketItem()` / `UnequipSocketItem()`의 첫 부분에서 사용자 변경을 차단한다. 교체도 같은 Equip 경로다. UI를 거치지 않는 Blueprint/API/기존 에디터 검증 명령 호출에도 적용한다.
- 내부 저장 로드, `GetEquippedSocketItem`, `GetSocketAssignments`, 효과 조회에는 잠금으로 인한 삭제/해제를 추가하지 않는다. 기존 장착과 효과는 그대로 복원한다. 소켓 개수·중복 제한·보유 수량·저장 중 변경 제한은 기존 검사에 남아 있다.

## 변경 파일

- `Source/knight/Quest/KnightProgressionIds.h`
- `Source/knight/Progression/knightProgressionSubsystem.{h,cpp}`
- `Source/knight/Progression/knightSaveSubsystem.{h,cpp}`
- `Source/knight/GameFlow/KnightGameFlowSubsystem.{h,cpp}`
- `Source/knight/Menu/UI/KnightMainMenuWidget.{h,cpp}`
- `Source/knight/Menu/UI/KnightMaintenanceWidget.{h,cpp}`
- `Source/knightDev/Private/knightTutorialSocketCheck.cpp`
- `Source/knightDev/Private/knightTutorialMaintenanceCheck.cpp` — 3단계 회귀 검사의 소켓 기대값을 4단계 정책으로 변경.
- 이 문서. 기존 에셋/카탈로그/맵 파일은 수정하지 않는다.

## 검증 방식

`knight.TutorialSocketCheck <출력폴더> [Read]`는 WITH_EDITOR에서만 등록한다. `TutorialFlowTest`를 포함하는 별도 UserDir와 `TutorialPhase4` 접두사 저장 네임스페이스를 모두 요구한다. 사용자 저장에 접근하지 않는다.

- 3단계의 실제 완료/스킵/중도 귀환 흐름으로 저장된 격리 fixture와 실제 구버전 빈 세이브를 복사해 사용한다. 테스트용 소켓 보유/장착/돈은 격리 fixture에 직접 설정한다.
- 실패·포기·다른 퀘스트 결과와 저장 실패/재시도는 기존 RaidSubsystem → Progression 정산을 실행한다. 이 검사는 전투를 수행하는 테스트가 아니다.
- 별도 Queued 프로필의 하드/일반 완료는 `RecordQuestCompleted()`로 직접 넣는 테스트다. 하드만 완료했을 때 잠금 유지, 오래된 저장 성공 뒤 최신 완료 저장이 실패했을 때 잠금 유지, 재시도 성공 후 해금을 확인한다. 실제 퀘스트 플레이로 완료한 것으로 해석하지 않는다.
- 별도 프로필에서는 실제 `RequestStartQuest`로 L_Raid01에 입장한 뒤 `NotifyObjectiveCompleted()`로 GameMode 완료 → 정산 → 저장 → 로비 복귀를 실행한다. 실제 보스를 공격해 처치한 검증과 구분한다.
- 실제 D3D `-game -RenderOffscreen` 렌더러와 Slate 마우스/Enter/게임패드 확인 이벤트를 사용한다. Computer Use나 물리 입력 장치 조작은 아니다.
- `Read`는 별도 프로세스에서 저장 상태와 기존 장착을 다시 로드한다.

## 실행 결과 (2026-11-12)

출력 루트: `D:\Builds\Knight\Checks\TutorialPhase4_20261112_163514`.

- 엔진 연결 `5.8`, 실제 설치 **UE 5.8.4**. 기존 Unity 설정으로 `knightEditor Win64 Development` 빌드 성공(종료 코드 0). 최종 로그 `Build05.log`.
- `Runtime03/PASSED.txt`: **113개, 실패 0**. 격리 네임스페이스 `TutorialPhase4C`, 실제 렌더 1920×1080.
- `Read/PASSED.txt`: **27개, 실패 0**. 새 프로세스에서 2560×1440으로 실행하여 미완료/완료/스킵/해금/구버전/저장 복구 프로필을 다시 로드했다.
- 기존 `TutorialMaintenanceCheck` 회귀: `Regression/PASSED.txt` **101개, 실패 0**. 별도 `TutorialPhase3Regression` 복사 슬롯으로 정비의 클릭/I/Enter/패드 이벤트, 제작·장비·소재·강화 진입, 강화 바로가기의 Back 복원, 슬롯 전환/구버전 접근을 확인했다. `Regression.log`와 `.command.txt`에 전체 실행을 남겼다.
- `Regression/01_First_Locked.png`, `10_Home_Reentry.png`에서 최초/재진입 메뉴 문구가 보였다. 초기 버튼 문구 누락은 이번 실행에서 재현되지 않았으며, 근본 수정 완료로 단정하지 않는다.
- 사용자 저장 **178개**의 작업 전후 SHA-256이 전부 일치했다(`Preservation.json`). `git diff --check` 종료 코드 0. 기존 에셋·맵·세이브 파일 변경 없음.
- 등록 에셋의 실제 연결: `DA_Quest_Janyeol_Normal` → `Quest_0001` / `Stage_0001` → `/Game/Knight/Raids/DA_RaidStage01` → `/Game/Knight/Maps/L_Raid01`. 실제 TargetMonster 참조와 Janyeol/Normal을 확인했다.
- 잠긴 클릭/Enter/패드 확인 이벤트와 직접 화면 열기는 페이지/카메라를 바꾸지 않았다. 잠긴 장착/교체/해제 API도 돈·보유 수량·장착 및 복원 효과를 변경하지 않았다.
- 튜토리얼 완료/스킵 상태에서 제작·장비·소재·강화는 열리고 소켓만 잠겼다. 실패/포기/다른 퀘스트 정산 및 하드 완료 기록만으로는 열리지 않았다.
- 첫 일반 클리어 저장 실패(3회 재시도 포함) 동안 잠금 유지, 저장 복구 성공 후 해금, 이전 스냅샷 성공과 최신 완료 저장 실패가 겹치는 경우의 잠금 유지가 통과했다.
- 해금 후 실제 소켓 UI 버튼의 Slate 클릭으로 장착 → 다른 소켓으로 교체 → 해제를 실행했다. 이전 소켓 보유 수량, 돈, 다른 칸의 장착 상태와 효과 계산을 보존했다. 동일 소켓 중복 금지 규칙도 유지됐다.
- 실제 L_Raid01 입장, 플레이어/등록 보스/GameMode 확인, 명시적 `NotifyObjectiveCompleted()` 호출, 기존 정산·저장과 로비 복귀, 복귀 후 소켓 해금을 실행했다. **실제 전투로 보스를 처치한 검증은 아니다.**

빌드 명령:

```powershell
& 'D:\Unreal\UE_5.8\Engine\Build\BatchFiles\Build.bat' knightEditor Win64 Development 'D:\Unproject\knight\knight.uproject' -WaitMutex -NoHotReloadFromIDE
```

각 실제 실행의 전체 인수는 출력 루트의 `Runtime03.command.txt`, `Read.command.txt`에, 로그는 `Runtime03.log`, `Read.log`에 남겼다. 에셋 파일 변경은 없고, 실행 중 기존 위젯 클래스와 실제 퀘스트/스테이지/맵을 엔진으로 로드했다.

### 실제 캡처

- 잠금: `Runtime03/02_Completed_SocketLocked.png`, `03_Skipped_SocketLocked.png`.
- 저장 실패 시 잠금: `Runtime03/04_FailedSave_StillLocked.png`.
- 저장 성공 시 해금: `Runtime03/05_FirstClear_Unlocked.png`.
- 소켓 화면/교체: `Runtime03/06_SocketScreen.png`, `07_Replaced.png`.
- 슬롯 전환 재잠금: `Runtime03/08_SlotSwitch_LockedAgain.png`.
- 구버전 접근: `Runtime03/09_Legacy_Access.png`.
- 실제 잔열 맵 입장/완료 복귀: `Runtime03/10_ActualRaid_Entered.png`, `11_ActualRaid_Return_Unlocked.png`.
- 재실행 1440p: `Read/Read_Unlocked.png`.

캡처에서 소켓 항목에만 검은 음영과 `잠김`이 표시되고 해금 후 제거되며, 주변 메뉴 위치와 정비 내부 주황색 테마가 유지되는 것을 확인했다. 격리 이름 슬롯은 고정 슬롯 1~3에 속하지 않으므로 기존 헤더가 `저장 파일 없음`으로 표시한다. 이는 활성 테스트 프로필이 없다는 뜻이 아니며, 실제 슬롯 선택/저장 여부는 별도 검사했다.

### 진단과 검증 한계

초기 Runtime01의 한 실패는 이미 0번 칸에 장착한 중복 금지 소켓을 1번 칸에도 장착하려던 테스트 설정이었다. 기존 규칙을 바꾸지 않고 서로 다른 소켓으로 테스트를 수정했다. 이후 Runtime02 102개, 최종 Runtime03 113개가 모두 통과했다. 전체 로그와 초기 결과도 보존했다.

실행 시작 로그에는 이전 2/3단계에도 있던 `LogAutomationTest: Condition failed` 15건과 실험적 엔진 Toolset Python 초기화 오류가 있다. 의도적으로 주입한 저장 실패 로그도 있다. 전용 검사 실패와 구분하며, 엔진 플러그인은 수정하지 않았다.

Computer Use, 물리 마우스/키보드/패드 조작, Editor PIE, 실제 보스 전투 처치, 패키지 실행은 검증하지 않았다. 입력 검사는 실제 게임 창을 제어하지 않는 Slate 이벤트 주입이다. 전체 제작·강화·드래그 기능을 다시 거래/조작한 검사는 아니며 해당 구현은 변경하지 않았다. 학습 목표, 재입장, 전체 패키징·커밋·푸시는 수행하지 않았다.
