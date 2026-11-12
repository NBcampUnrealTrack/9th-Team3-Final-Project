# Tutorial Phase 5 — 진행·해금 통합 검증

## 환경과 범위

- 작업일: 2026-11-12. 프로젝트 `D:\Unproject\knight`, 브랜치 `feat/tuto_conect1112`. 시작 시 작업 트리는 깨끗했다.
- `TutorialPhase1.md`~`TutorialPhase4.md`, `PreIntegrationCleanup.md`와 실제 퀘스트/저장/접근 검사/UI를 대조했다. **4단계 소켓 해금은 이미 구현되어 있었으며 누락되지 않았다.**
- `.uproject` 엔진 연결은 `5.8`, 실제 엔진은 `D:\Unreal\UE_5.8`의 **UE 5.8.4, CL 58902052**. `knightEditor Win64 Development`, 기존 Unity/Adaptive Unity 설정을 유지했다.
- 실제 D3D 게임 실행(`UnrealEditor-Cmd -game -RenderOffscreen`)을 사용했다. NullRHI 결과를 화면 검증으로 취급하지 않았다. Computer Use, 물리 입력 장치 조작, Editor PIE, 패키징·커밋·푸시는 수행하지 않았다.
- 결과 루트: `D:\Unproject\KnightValidation\TutorialPhase5_20261112_181914`.
- 격리 UserDir: 위 루트의 `TutorialIntegrationTest`. 저장 네임스페이스: `TutorialPhase5A`. 사용자 저장을 테스트 fixture로 수정하지 않았다.
- 삭제 안내 위치 회귀만 별도의 빈 `TutorialPhase5B`(1080p) / `TutorialPhase5C`(1440p)를 사용했다.

## 실제 연결과 정책

| 용도 | 실제 데이터 연결 |
|---|---|
| 튜토리얼 | `/Game/Knight/Data/Quests/DA_Quest_Tutorial` → `Quest_0004` / `Stage_0004` → `/Game/Knight/Maps/L_Tutorial`, `BP_GM_Tutorial` |
| 첫 잔열 일반 | `/Game/Knight/Data/Quests/DA_Quest_Janyeol_Normal` → `Quest_0001` / `Stage_0001` → `/Game/Knight/Raids/DA_RaidStage01` → `/Game/Knight/Maps/L_Raid01` |
| 흑관 일반 | `/Game/Knight/Data/Quests/DA_Quest_Raid03_Normal` → **`Quest_0003`**, 공유 `Stage_0003` → `/Game/Knight/Maps/L_Raid03` |
| 흑관 어려움 | `/Game/Knight/Data/Quests/DA_Quest_Heukgwan_Hard` → **`Quest_Heukgwan_Hard`**, 동일 `Stage_0003`. 준비되지 않은 출격은 계속 차단 |
| 제거된 중복 | `Quest_Heukgwan_Normal`. 옛 기록은 세이브에 보존하되 현재 카탈로그 조회/지도 복원/출격 대상으로 사용하지 않음 |

정비는 Progression의 `IsMaintenanceUnlocked()`와 GameFlow의 `CanOpenMaintenance()`를 사용한다. 소켓은 그 위에 `IsSocketUnlocked()` / `CanOpenSockets()`를 추가하며, 신규 슬롯은 **현재 Quest_0001 완료 기록과 성공한 저장 스냅샷의 완료 기록**을 모두 요구한다. `NeedsTutorialProgressMigration()`인 구버전은 기존 정책을 유지한다. 사용자 소켓 변경 API에도 같은 검사가 있으며 내부 저장 복원은 잠금 때문에 장착을 지우지 않는다.

## 실행 방법과 증거의 범위

새 `knight.TutorialIntegrationCheck`는 `WITH_EDITOR` 검증 명령이다. `UserDir`와 실제 `ProjectSavedDir`에 `TutorialIntegrationTest`, namespace에 `TutorialPhase5` 접두사가 모두 있어야 실행된다. 게임 플레이용 강제 완료/해금 설정을 추가하지 않았다.

고정 슬롯 1·2·3은 빈 상태에서 **실제 저장 카드 클릭 → 최초 저장 → 로비**로 만들었다. 이 세 슬롯에는 튜토리얼 상태, 퀘스트 완료 기록, 소켓 개방 개수를 직접 넣지 않았다.

- 슬롯 1: 실제 튜토리얼 입장/중도 복귀/재입장 → **`CompleteTutorial()` 명시적 호출** → 정상 저장/로비 → 실제 잔열 맵 출격 → GameMode `NotifyObjectiveCompleted()` → 기존 RaidSubsystem 정산/저장 → 로비/소켓 UI.
- 슬롯 2: 별도 신규 생성 → 실제 튜토리얼 입장 → **등록된 `Knight.SkipTutorial` 명령** → 스킵 저장/로비. 정상 완료와 다른 `Skipped`로 유지.
- 슬롯 3: 신규 미완료 대조군. 다른 슬롯의 통과·토벌로 열리지 않는지 확인.
- 잔열 포기는 `AbandonRaid()`, 패배는 `NotifyPlayerDefeated()`, 성공은 `NotifyObjectiveCompleted()`를 실제 L_Raid01 GameMode에 호출했다. 실제 맵의 플레이어, 등록 보스, 선택 QuestId와 run context를 확인했다. **보스를 공격하여 죽이는 전투 검증은 아니다.**
- 정상 완료의 학습 목표는 아직 없으므로 목표 수행으로 완료했다고 주장하지 않는다. 완료 함수부터 저장·복귀까지의 실제 경로를 검증했다.
- 소켓 장착 테스트용으로 슬롯 1에 실제 두 소켓 정의의 보유 수량만 제공했다. 소켓을 얻는 드롭/제작 과정은 검증하지 않았다. 선택은 기존 선택 함수, 장착·교체·해제는 실제 버튼의 Slate 클릭을 사용했다.
- 별도 `Legacy` 프로필은 구버전 marker/version, 옛 Quest_Heukgwan_Normal 기록, 기존 정상 퀘스트 완료/장착 데이터를 **직접 넣은 fixture**다. 이 프로필의 흑관 선행 클리어를 실제 전투 결과로 계산하지 않는다.
- 마우스 클릭, W 이동, I/Enter/Esc, 패드 확인/취소/방향은 엔진의 Slate 이벤트로 주입했다. 슬롯 전환과 일부 선택/화면 복원은 기존 API를 직접 호출했다. 물리 마우스·키보드·게임패드를 손으로 조작한 검증과 구분한다.
- `DebugFailNextSaves(3)`는 기존 에디터 전용 실패 주입을 사용했다. 실제 비동기 저장 실패/재시도와 완료 처리의 순서를 검사하며 사용자 저장에는 적용하지 않았다.

## 발견한 문제와 수정

1440p 재실행에서 슬롯 3 → 2 → 1로 전환할 때 실제 진행/잠금은 올바른데 HANGAR 상단 이름이 계속 `저장 3`으로 남았다. `Text_ActiveProfile`을 `NativeConstruct()`에서만 설정하고 `OnActiveSlotChanged`에서 갱신하지 않는 것이 원인이었다.

`RefreshActiveProfileLabel()`을 공통화하여 최초 구성, 슬롯 변경 이벤트, Home 복원 뒤 호출한다. 그러나 getter 검사만 통과한 `Profiles01`/`Labels01`의 실제 렌더에는 정비 복귀 후 이전 슬롯 이름이 남았다. UE 5.8의 `UPanelSlot::ReleaseSlateResources`는 일반 위젯 자식의 Slate 연결을 해제하는데, 전환 코드의 `KeepSlateAlive`가 이전 트리를 붙들어 재부착 때 그대로 재사용했다. 그 결과 `UTextBlock::GetText()`는 새 속성을 반환해도 기존 `STextBlock`은 이전 내용을 그렸다.

정비·작전 지도 전환에서 Home 자식을 옮길 때 이 불필요한 이전 Slate 트리 참조를 제거했다. 기존 즉시 layout prepass는 유지하여 재구성 후 크기를 측정한다. 검사도 UMG 속성뿐 아니라 실제 렌더 대상 `STextBlock`의 문자열을 대조하도록 보강했다. 해금 규칙, 저장 형식, 거래, 카메라, 전환 시간과 에셋은 변경하지 않았다.

1080p 삭제 완료 캡처에서는 공통 `Text_Status`의 기존 하단 위치가 카드 페이지의 `Txt_SaveCardHints`와 겹쳤다. 저장 카드 페이지에서만 상태 안내를 원래 위치보다 56 Slate 단위 위에 표시하고, 다른 페이지에서는 원래 transform으로 복원한다. 카드·조작 안내·확인창의 크기/배치/입력은 바꾸지 않았다. 삭제 성공 문구가 남아 있는 실제 화면과 두 텍스트의 렌더 기하 간격을 별도 검사한다.

변경 파일:

- `Source/knight/Menu/UI/KnightMainMenuWidget.cpp`: 활성 슬롯 이름 갱신 수정.
- `Source/knight/Menu/UI/KnightMainMenuWidget.h`: 갱신 함수와 격리 검증 friend 선언.
- `Source/knight/Menu/UI/KnightMaintenanceWidget.h`: 격리 검증 friend 선언만 추가.
- `Source/knight/Menu/UI/KnightMaintenanceTransition.cpp`, `KnightOperationMapTransition.cpp`: Home 재부착 후 살아 있는 텍스트 연결을 복원하도록 이전 Slate 트리 보존 제거.
- `Source/knight/Menu/UI/KnightTitleMenuWidget.{h,cpp}`: 저장/삭제 피드백과 하단 키 안내의 겹침 수정, 다른 페이지의 원래 위치 복원.
- `Source/knightDev/Private/knightTutorialIntegrationCheck.cpp`: 재현 가능한 실제 맵/입력/저장/재실행 통합 검사.
- `docs/TutorialPhase5.md`: 본 보고서.

## 실행 결과

각 행은 별도 게임 프로세스다. `PASSED.txt`의 수는 assertion 수이며 독립적인 플레이 횟수가 아니다.

| 실행 | 해상도 | 결과 | 주요 범위 |
|---|---|---|---|
| `New01` | 1920×1080 | 138 검사 / 실패 0 | 고정 슬롯 실제 생성, 튜토리얼 입장/이동/중도 복귀, 완료·스킵 저장 실패와 복구, 지도/정비/소켓 차단, 슬롯 분리 |
| `Raid02` | 2560×1440 | 98 검사 / 실패 0 | 새 프로세스에서 3상태 복원, 실제 L_Raid01 포기/패배/완료 처리, 저장 실패 동안 소켓 차단, 성공 뒤 실제 UI 장착/교체/해제 |
| `Profiles01` | 2560×1440 | getter/흐름 50 검사 통과, 렌더 이름 실패 | 3→2→1 전환의 진행/권한은 정상이나 정비 복귀 후 이전 슬롯 이름이 남음. 후속 수정 대상으로 기록 |
| `Cleanup01` | 1920×1080 | 47 검사 / 실패 0 | 첫 클리어/장착 재실행 복원, 구버전/옛 ID, 실제 L_Raid03 입장/복귀, 모달 입력 분리, 활성 슬롯 async 저장 중 삭제 |
| `Recreate01` | 2560×1440 | 38 검사 / 실패 0 | 삭제 후 새 프로세스에서 빈 슬롯 확인, 실제 새 슬롯 생성, 미완료/재잠금/튜토리얼 전용 지도, 타 슬롯과 구버전 보존 |
| `Final01` | 1920×1080 | 17 검사 / 실패 0 | 재생성 슬롯을 다시 프로세스 재시작하여 미완료와 빈 완료 기록, 튜토리얼 전용 지도 확인 |
| `Delete1080` | 1920×1080 | 16 검사 / 실패 0 | 안내 위치 수정 뒤 취소/Esc/확정/연타, 삭제 상태 및 텍스트 간격, 다른 페이지 원래 위치 복원 |
| `Delete1440` | 2560×1440 | 16 검사 / 실패 0 | 같은 삭제 흐름과 안내 간격 회귀. 1080p 38px, 1440p 50.67px의 실제 텍스트 간격 확보 |
| `Labels01` | 2560×1440 | getter/흐름 57 검사 통과, 렌더 이름 실패 | 이벤트 갱신 순서만 바꿔도 이전 Slate 텍스트가 남는 것을 재확인. 실제 Slate 문자열 검사와 수명 수정으로 이어짐 |
| `Labels02` | 2560×1440 | 97 검사 / 실패 0 | 최종 코드로 정비·지도 반복 복귀, 2→1→2→3→2→1 슬롯 전환, 실제 Slate 문자열/잠금/지도와 렌더 이름 일치 |
| `Labels1080` | 1920×1080 | 97 검사 / 실패 0 | 같은 최종 코드의 반복 전환 회귀. 마지막 지도 복귀 뒤 저장 1/정비 잠금/전체 메뉴 문구 렌더 확인 |

최종 Slate 수명 수정 후 `Labels02`/`Labels1080`에서 정비 복귀 및 지도 복귀 뒤의 저장 번호와 잠금 상태가 실제 렌더에서도 일치했다.

| 검증 기준/예외 | 결과와 근거 |
|---|---|
| 신규 미완료 | 통과. 지도에는 튜토리얼만 있고 일반 퀘스트/Stage 직접 출격도 차단. 정비와 소켓 잠금 |
| 정상 완료 | 통과. Completed + Quest_0004만 기록, 보스 토벌 횟수 없음. 튜토리얼 숨김, 잔열 일반 선택, 정비 허용/소켓 차단 |
| 스킵 | 통과. Skipped로 구분 저장, 같은 지도 정책. 스킵만으로 소켓이 열리지 않음 |
| 첫 잔열 일반 클리어 | 통과. 실제 GameMode 결과 → 정산 → 저장 성공으로 Stage_0001 클리어 1회, 소켓 해금 |
| 미완료 정비 버튼/I/Enter/패드/직접/복원 | 통과. 현재 페이지·카메라 유지. 하위 Crafting/Enhancement/Sockets Open도 차단 |
| 튜토리얼 자동 승패 없음 | 통과. 실제 전용 GameMode/플레이어, 보스 0, raid run 없음. 입장·대기만으로 상태 변경 없음 |
| 중도 복귀/재입장 | 통과. 실제 일시정지 메뉴의 나가기/공통 확인 → 로비, 미완료/잠금 유지 후 재입장 |
| 완료·스킵 저장 실패 | 통과. 각각 3회 실패/재시도 후에도 튜토리얼에 머물고 미완료. 성공 재시도 후에만 통과·복귀 |
| 잘못된 맵/활성 슬롯 없음/중복 호출 | 통과. 명령과 함수의 잘못된 호출 거절, 저장 중 중복 완료·스킵·슬롯 변경·여행 차단 |
| 통과 후 재출격 | 통과. 기존 선택 Quest_0004 및 Stage_0004 직접 요청 모두 거절 |
| 잔열 포기·패배 | 통과. 실제 맵 GameMode 경로 이후 Quest_0001 완료/소켓 해금 없음 |
| 잔열 클리어 저장 실패 | 통과. 메모리 정산 후라도 성공 스냅샷이 없으면 잠금. 재저장 성공 뒤 해금 |
| 잠긴 소켓 직접 변경 | 통과. 장착/교체/해제 거절, 돈·보유 수량·장착 배열 동일 |
| 해금 후 소켓 변경 | 통과. 실제 UI 장착→교체→해제→재장착, 돈/보유 수량 유지. 프로세스 재시작 후 장착 복원 |
| 슬롯 전환/재실행 | 통과. 완료·스킵·미완료, 소켓 권한/장착이 각 슬롯에서 분리. 열린 소켓 화면의 이전 슬롯 참조도 정리 |
| 구버전 | 통과. 별도 fixture를 기존 로더로 읽고 기존 지도/정비/소켓 접근, 완료 기록과 장착 데이터 유지. 임의 통과 처리 없음 |
| 삭제 취소/Esc/패드 취소 | 통과. 파일 바이트 동일, 모달 뒤 카드 클릭과 직접 남은 선택 콜백 차단 |
| 삭제 확정/연타 | 통과. 실제 진행 중 비동기 쓰기와 예약 저장을 둔 상태에서 대상 삭제. 중복 삭제와 슬롯 전환 차단 |
| 대상만 삭제/재생성 방지 | 통과. 1번만 제거, 2·3번 바이트 동일. 활성 메모리 없음, 후속 RequestSave와 프로세스 재실행에도 복원되지 않음 |
| 삭제 슬롯 신규 생성 | 통과. 같은 1번 카드에서 실제 최초 저장/로비. 옛 완료/스킵/StageRecords/FirstDefeatedBossIds/AppliedRaidRuns/소켓 장착 없음 |
| 흑관 정리 | 통과. Quest_0003와 Quest_Heukgwan_Hard 두 개, Stage_0003/L_Raid03 공유. 일반 실제 맵/플레이어/run context 일치, 어려움 차단은 정상 |
| 옛 탐색/중복 ID 복원 | 통과. 옛 기록은 로딩 가능하지만 카탈로그/지도/남은 선택/직접 출격에서 제거 ID를 거절 |
| 초기·재진입 버튼 문구 | 캡처/텍스트 조회에서 누락 재현 안 됨. 근본 원인 해결로 단정하지 않음 |
| 물리 입력 장치/실제 보스 처치/패키지 | 미검증. Slate 이벤트와 결과 함수 호출 범위로만 해석 |

## 빌드·에셋 검사·보존

- 최종 코드 빌드: **`Build07.log` / 종료 0 / Succeeded**, 72.92초. 기존 Unity 설정을 끄지 않았다.
- 읽기 전용 `knightTutorialFlowSetup`: `knightTutorialFlowSetup02.log`, 종료 0, 9개 PASS. 원래 튜토리얼 맵/전용 GameMode, 단일 마커, 보스 없는 데이터와 일반 퀘스트 구성을 검사했다. `-Configure`를 사용하지 않았다.
- 읽기 전용 `knightPreIntegrationCleanup`: `knightPreIntegrationCleanup02.log`, 종료 0, 12개 PASS. 흑관 두 항목/맵/비활성 어려움/옛 항목 부재와 TitleMenu·SaveSlotCard·ConfirmModal Blueprint 컴파일을 확인했다. `-Apply`를 사용하지 않았다. 에셋을 다시 저장하지 않았다.
- 기존 사용자 저장 178개의 SHA-256이 모두 일치했고, 같은 저장 경로에 추가/누락된 파일도 없었다. `UserSavesBefore.json`, `PreservationFinal.json`, `SaveInventoryFinal.json`에 근거를 남겼다. 격리 슬롯의 실제 삭제는 엔진 SaveSubsystem 경로만 사용했다.
- `git diff --check` 종료 0. 에셋·맵·사용자 설정 변경 없음. 기존 두 파일의 CRLF→LF 안내는 공백 오류가 아니다.

빌드 명령:

```powershell
& 'D:\Unreal\UE_5.8\Engine\Build\BatchFiles\Build.bat' knightEditor Win64 Development 'D:\Unproject\knight\knight.uproject' -WaitMutex -NoHotReloadFromIDE
```

실행 명령 예시(모드별 전체 명령은 결과 루트의 `<실행이름>.command.txt`):

```text
UnrealEditor-Cmd.exe "D:\Unproject\knight\knight.uproject" /Game/Knight/Maps/L_Title
 -game -RenderOffscreen -windowed -ResX=1920 -ResY=1080 -ForceRes
 -unattended -nosplash -nop4 -AssetGatherAll=false
 -UserDir="D:\Unproject\KnightValidation\TutorialPhase5_20261112_181914\TutorialIntegrationTest"
 -KnightSaveTestNamespace=TutorialPhase5A
 -ExecCmds="knight.TutorialIntegrationCheck D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/New01 New"
 -abslog="D:\Unproject\KnightValidation\TutorialPhase5_20261112_181914\New01.log"
```

재현 순서는 빈 전용 namespace에서 `New → Raid → Profiles → Cleanup → Recreate → Final → Labels`이다. 이미 사용한 namespace로 `New`를 덮어 실행하지 않는다. `DeleteVisual`은 별도의 빈 namespace를 사용한다. 외부 `Run.ps1`도 기존 결과 디렉터리가 있으면 덮어쓰기를 거절한다.

## 주요 실제 렌더 캡처

모두 엔진의 `FScreenshotRequest`로 생성한 실제 게임 화면이며 시안/합성 이미지가 아니다.

| 화면 | 1080p | 1440p |
|---|---|---|
| 신규 정비 잠금 | [New01](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/New01/01_New_MaintenanceLocked.png) | [Profiles01](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Profiles01/01_Profile3_Locked_1440.png) |
| 튜토리얼 전용 지도 | [New01](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/New01/02_New_TutorialMap.png) | [재생성 슬롯](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Recreate01/04_Recreated_TutorialMap_1440.png) |
| 정비 허용·소켓 잠금 | [정상 완료](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/New01/06_Completed_SocketLocked.png) | [스킵 슬롯](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Profiles01/02_Profile2_Skipped_1440.png) |
| 첫 잔열 후 소켓 해금 | [재실행](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Cleanup01/01_Restart_SocketUnlocked_1080.png) | [첫 토벌 저장 후](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Raid02/08_SocketUnlocked_1440.png) |
| 삭제 확인창 | [1080p](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Delete1080/01_DeleteConfirmation.png) | [1440p](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Recreate01/02_DeleteConfirmation_1440.png) |
| 삭제 뒤 빈 카드/안내 | [1080p 겹침 수정 후](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Delete1080/02_DeleteFeedback_Clear.png) | [1440p 겹침 수정 후](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Delete1440/02_DeleteFeedback_Clear.png) |

추가 근거: [실제 L_Tutorial](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/New01/03_TutorialEntered.png), [실제 L_Raid01](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Raid02/07_Janyeol_Completion.png), [소켓 교체 후](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Raid02/09_SocketEquipped_1440.png), [흑관 일반/어려움 두 마커](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Cleanup01/02_Heukgwan_NormalHard.png), [실제 L_Raid03](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Cleanup01/03_Heukgwan_Entered.png).

수정 후 재검증: [1440p 정비 복귀 후 저장 1](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Labels02/02_Slot1_AfterReturn.png), [지도 복귀 후 저장 2](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Labels02/06_Slot2_AfterMap.png), [지도 반복 복귀 후 저장 1](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Labels02/08_Slot1_AfterMap.png), [1080p 최종 복귀](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Labels1080/08_Slot1_AfterMap.png), [최종 튜토리얼 지도](D:/Unproject/KnightValidation/TutorialPhase5_20261112_181914/Labels02/05_Slot3_Map.png).

확인창 문구/버튼, 튜토리얼 단일 마커, 정비·소켓 잠금 배지와 해금 시 제거를 두 해상도에서 확인했다. 이번에 본 최초/재진입 메뉴 문구는 표시되었으나, 이전 문구 누락의 원인 해결을 증명하는 결과는 아니다. 캡처된 상태 이외의 모든 애니메이션 프레임이나 모든 UI의 잘림을 검사했다고 주장하지 않는다.

## 중간 실패/진단과 한계

- 초기 `Build01.log`는 새 검사 코드가 비공개 UI에 접근하는 문제로 실패했다. 검증 friend 선언을 추가한 뒤 Build02 이후 컴파일/링크가 성공했다. 엔진 오류를 억제하지 않았다.
- `Raid01`은 테스트의 단일 Enter가 타이틀 인트로에 소비되어 시작 카드까지 진행하지 못한 준비 실행이다. 해당 격리 프로세스를 종료하고 실제 인트로/프롬프트 종료를 기다리는 방식으로 도우미를 수정했다. 이후 `Raid02`가 전체 흐름을 통과했다. 이를 게임 진행 기능 실패나 버튼 문구 누락 재현으로 세지 않는다.
- 첫 콜드 L_Tutorial 로딩은 약 244초였다. 초기 에셋 검사와 디스크 읽기가 겹친 실행은 중단하고, 이후 전용 검사 재실행은 정상 종료했다. 이 로딩 시간을 맵 진행 로직 오류로 단정하지 않는다.
- 런타임 시작 시 기존 `LogAutomationTest: Condition failed` 15건과 엔진 실험적 StateTreeToolset 등의 Python 초기화 진단이 남아 있다. 이번 전용 검사보다 앞선 엔진 초기화 로그이며 이 작업에서 원인을 수리한 것은 아니다. 로그 전체가 무오류라는 뜻으로 PASS를 해석하지 않는다.
- UBT에는 기존 Tripo3DUEBridge/Interchange 의존성 경고가 있다. 최종 컴파일·링크 오류는 없다. 의도적으로 주입한 저장 실패 및 금지된 출격 거절 로그는 검사의 일부다.
- 물리 장치, 실제 보스 전투 승리, 실제 학습 목표, 패키징 실행은 미검증이다. 기존 제작/강화 거래 전체나 장비 드래그를 새로 검증한 것도 아니다.

## 남은 작업

- 실제 튜토리얼 학습 목표/이벤트 제작 후 `CompleteTutorial()` 연결 및 플레이 검증.
- 흑관 어려움 콘텐츠 준비와 활성화 후 실제 토벌/보상 검증.
- 최종 패키징·배포 구성에서 같은 흐름 재검증.
- 물리 마우스·키보드·패드, 실제 보스 전투 처치 검증. 이번 통합 검증의 범위와 혼동하지 않는다.

**진행·해금 기능 검증과 튜토리얼 콘텐츠 완성은 별개다. 튜토리얼 맵/진행 연결이 동작해도 학습 콘텐츠는 아직 완성되지 않았다.**
