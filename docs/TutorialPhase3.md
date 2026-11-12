# Tutorial Phase 3 — 튜토리얼 통과에 따른 정비 접근

> 후속 표시 변경(2026-11-12): 메인메뉴 정비의 검정 레이어/‘잠김’ 배지는 제거하고, 미해금 글자만 회색으로 표시한다. 아래는 최초 구현 기록이며, 접근 정책은 그대로다. 현재 표현과 검증은 `MaintenanceLockPresentation.md` 참조.

## 범위와 정책

UE 5.8.4 / `knightEditor Win64 Development`. Phase 1/2의 슬롯별 튜토리얼 상태와 완료·스킵 저장 트랜잭션을 그대로 사용한다. 새로운 정비 해금 저장값, 세이브 버전 변경, 카탈로그/맵 수정은 없다.

| 선택한 슬롯 | 튜토리얼에 따른 정비 접근 |
|---|---|
| 없음 / 안전하게 읽을 수 없는 슬롯 | 차단 |
| 신규 진행 기록 + Incomplete | 차단 |
| Completed | 허용 |
| Skipped | 허용 |
| NeedsTutorialProgressMigration() == true | 기존 접근 유지 |

기존 구버전 저장을 Completed/Skipped로 바꾸지 않는다. 정비는 여전히 MainMenu 흐름에서만 열 수 있고, 맵 이동/튜토리얼 결과 저장 중에는 열리지 않는다. 잔열 토벌에 따른 소켓 전용 잠금은 추가하지 않았다.

## 공통 검사와 실제 진입 경로

- `UknightProgressionSubsystem::IsMaintenanceUnlocked()` — 읽을 수 있는 활성 슬롯을 먼저 확인하고, `NeedsTutorialProgressMigration() || HasPassedTutorial()`로 튜토리얼 접근 정책을 조회한다. 저장 요청이나 진행도 변경이 없는 BlueprintPure 함수다.
- `UKnightGameFlowSubsystem::CanOpenMaintenance()` — 위 정책에 MainMenu, 이동 중 아님, 튜토리얼 결과 저장 중 아님을 결합한다.
- `UKnightMainMenuWidget` — 정비 메뉴 버튼/서브메뉴, I 소재 단축키, 직렬화된 Inventory 페이지, `ApplyPage(Maintenance)` 복원, 제작·강화·소켓 `OpenMaintenanceDestination`을 검사한다. 거절 시 기존 페이지와 카메라를 유지한다.
- `UKnightMaintenanceWidget::Open()` — 위젯을 직접 여는 호출도 검사한다. 허용된 화면의 슬롯 ID를 보관하며 `CanUseMaintenance()`가 실제 현재 슬롯과 일치하는지 재검사한다. 이는 런타임 화면 소유 정보이며 저장되는 해금 값이 아니다.
- 장비 복원/교체/강화 바로가기, 제작·판매·장착·해제·소켓·강화 확인 콜백도 `CanUseMaintenance()`를 사용한다. 게임플레이의 기존 비용·확률·장비 규칙과 직접 진행도 API는 변경하지 않았다.

## 표시와 수명 관리

정비 버튼은 숨기지 않는다. 현재 버튼 지오메트리에 맞춘 비입력 `MaintenanceTutorialLock` 레이어(순수 검정, 알파 0.30)와 바로 옆의 짧은 `잠김` 표시만 추가했다. 화면 전체나 다른 메뉴에는 적용하지 않는다. 실제 CommonUI 버튼은 비활성화하고 기존 채움 진행을 초기화한다. 해금되면 해당 레이어를 접고 기존 버튼 스타일과 입력을 복원한다.

진행도 변경, 슬롯 변경, 메인 메뉴 생성/재진입 및 이동 컨트롤 갱신에서 정책을 다시 읽는다. 슬롯을 바꾸면 기존 정비 화면을 닫고 카메라를 복귀시키며 외부 장비 액션, 확인창, 미리보기, 강화 연출과 전환 콜백을 정리한다. 이전 슬롯의 화면을 새 슬롯에 자동 복원하지 않는다. 잠긴 정비 버튼은 복귀 포커스 대상으로 선택하지 않는다.

Phase 2의 완료/스킵은 비동기 저장 성공 후에만 실제 진행도에 반영된다. 따라서 저장 대기·실패·중도 복귀 상태는 이 조회에서도 미완료로 남는다. 이번 변경은 완료·스킵 저장 파이프라인을 수정하지 않는다.

## 변경 파일

- `Source/knight/Progression/knightProgressionSubsystem.{h,cpp}`
- `Source/knight/GameFlow/KnightGameFlowSubsystem.{h,cpp}`
- `Source/knight/Menu/UI/KnightMainMenuWidget.{h,cpp}`
- `Source/knight/Menu/UI/KnightMaintenanceWidget.{h,cpp}`
- `Source/knight/Menu/UI/KnightMaintenanceCraftResult.cpp`
- `Source/knightDev/Private/knightTutorialFlowCheck.cpp` — 기존 실제 튜토리얼 흐름 검증에 정비 정책/저장 실패 검사 추가.
- `Source/knightDev/Private/knightTutorialMaintenanceCheck.cpp` — 격리 슬롯 전용 실제 게임/Slate 입력/렌더 검증.
- `docs/TutorialPhase3.md`

에셋 파일은 변경하지 않는다. 기존 위젯과 튜토리얼 퀘스트·맵을 사용한다.

## 검증 방법

출력 루트: `D:\Builds\Knight\Checks\TutorialPhase3_20261112_155736`.

`UnrealEditor-Cmd.exe -game -RenderOffscreen`와 실제 D3D 렌더러를 사용한다. `TutorialFlowTest` UserDir 및 `TutorialPhase3` 접두사의 별도 저장 네임스페이스를 필수로 요구한다. 실제 사용자 저장을 선택하거나 초기화하지 않는다.

1. `knight.TutorialFlowCheck <출력>/Flow02`: 신규 프로필의 실제 튜토리얼 출격, 명시적 정상 완료 함수, 실패 주입/재시도, 등록된 Knight.SkipTutorial, 중도 복귀 및 구버전 저장 경로. 상태별 정비 정책을 함께 확인한다.
2. 별도 프로세스의 `knight.TutorialMaintenanceCheck <출력>/UI`: 앞서 실제 저장된 Completed/Skipped/Aborted/Legacy 프로필을 다시 로드한다. 잠긴 클릭/I/Enter/패드 확인, 직접 열기/화면 복원, 정상 진입과 하위 화면/복귀, 슬롯 전환 및 첫 진입/재진입 캡처를 검사한다.

입력은 Slate 이벤트 주입이며 Computer Use 또는 사람이 실제 장치로 조작하는 검증이 아니다. 실제 튜토리얼 목표는 아직 없으므로 정상 완료는 공통 함수 호출 검증이다. 전체 패키징·커밋·푸시는 수행하지 않는다.

## 실행 결과

- UE **5.8.4**, `knightEditor Win64 Development` 빌드 성공. 최종 로그 `Build05.log`, 종료 코드 0. 기존 Unity 설정 유지. 위젯 에셋은 수정하지 않았으며 실제 게임에서 기존 WBP들을 로드하여 검증했다.
- 실제 튜토리얼 게임 흐름 검사 **70개 통과 / 실패 0**: `Flow02/PASSED.txt`, `Flow02.log`. 실제 L_Tutorial 입장/기본 이동, 정상 완료 함수 호출, 저장 실패 3회 후 미완료·정비 잠금 유지, 재시도 성공, Knight.SkipTutorial, 중도 복귀·재입장 및 구버전 저장 유지.
- 별도 프로세스 정비 접근/화면 검사 **101개 통과 / 실패 0**: `UI02/PASSED.txt`, `UI02.log`. 미완료 슬롯의 정비 버튼, 주입된 I/Enter/패드 확인, 직접 제작·강화·소켓 Open, Inventory 소재 경로 및 페이지 복원을 차단했다. 거절 전후 카메라 위치도 동일했다.
- 저장된 Completed/Skipped 각각을 재시작 후 로드해 정비 접근이 허용되는 것을 확인했다. 제작, 장비 5슬롯, 소재, 강화 화면 진입과 장착 무기 강화 바로가기/ESC 복귀를 확인했다. 화면 이동에 따른 돈·아이템 변경은 없었다.
- 정비를 연 상태에서 미완료 슬롯으로 전환하면 즉시 홈으로 돌아오고 기존 정비/연출/확인창 참조를 정리했다. 허용 슬롯 간 전환, 구버전 → 미완료 전환도 검사했다. 구버전은 튜토리얼 통과 기록을 만들지 않고 실제 제작 화면에 진입했다.
- 주입된 마우스 클릭, 키보드 Enter/I/ESC, 게임패드 확인 키 이벤트로 허용/거절 경로를 검사했다. 마지막에는 포인터와 포커스를 다른 곳으로 옮겨 정비 버튼의 채움 진행이 0이고 투명 기본 상태로 복원되는 것을 확인했다.
- 사용자 저장 파일 **178개 SHA-256 일치**, 변경 0: `Preservation.json`. `git diff --check` 종료 코드 0 (`DiffCheck.exit.txt`).

### 실제 렌더 캡처 (1920×1080)

출력 루트의 `UI02` 폴더에 있다. 모두 D3D로 렌더한 실제 게임 화면이다.

| 파일 | 확인 내용 |
|---|---|
| `01_First_Locked.png`, `02_Locked_After_Input.png` | 첫 진입의 정비 잠금, 입력 거절 후 유지 |
| `03_Completed_Unlocked.png` | 정상 완료 저장을 읽은 뒤 잠금 제거 |
| `08_Switched_Locked.png` | 열린 정비에서 미완료 슬롯으로 전환 후 재잠금 |
| `09_Skipped_Unlocked.png` | 스킵 저장을 읽은 뒤 잠금 제거 |
| `10_Home_Reentry.png`, `14_Unlocked_Idle.png` | 메뉴 재진입, 기존 포커스 채움과 투명 기본 상태 복원 |
| `04_Completed_Crafting.png`, `05_Equipment.png`, `06_Enhancement.png`, `07_Materials.png` | 해금 후 기존 하위 화면 및 제작 목록의 기존 보스 해금 조건 |
| `11_Legacy_Crafting.png` | 구버전 저장의 기존 정비 접근 |
| `12_Map_FirstEntry.png`, `13_Map_Reentry.png` | 튜토리얼 지도 첫 진입/재진입, 출격/돌아가기 문구 |

격리 fixture는 Completed/Skipped/Aborted/Legacy라는 이름을 사용하여 사용자의 고정 1~3 슬롯과 분리했다. 따라서 기존 상단 프로필 표시는 고정 슬롯 번호가 없어 `저장 파일 없음`으로 표시된다. 실제 `HasSelectedSlot()`은 참이며 별도 저장을 로드한 상태임을 검사했다. 이 테스트 전용 이름을 실제 플레이 화면이나 저장 형식에 추가하지 않았다.

### 초기 버튼 문구 재확인 및 실행 중 발견한 사항

첫 진입과 재진입의 HANGAR 5개 버튼, 출격 지도의 출격/ESC 문구를 실제 캡처로 확인했다. `UI02.log`에는 첫 진입/재진입 텍스트·색·불투명도·크기도 남겼다. 이번 최종 실행에서는 문구 누락이 재현되지 않았다. **Phase 2에서 보고한 간헐적 현상의 원인을 수정했거나 완전히 해결했다고 판단하지 않는다.**

초기 `UI01` 검사(90개 통과) 캡처에서는 좁은 정비 버튼 안의 잠김 문구가 원래 글자와 겹쳤다. 최종 구현은 검정 30% 처리만 버튼 영역에 유지하고 잠김 문구를 오른쪽 12 Slate 단위 간격으로 분리했다. `UI02`에서는 겹침 없는 배치도 검사했다. 캡처 직후 같은 프레임에 다음 화면으로 이동하지 않도록 검증 도구의 촬영 후 동작을 분리했다.

초기 `Flow` 실행은 격리 에셋 캐시 폴더를 충분히 복사하지 않아 첫 맵 로딩 중 진행이 지연되어 중단했다. 기존 캐시를 해당 격리 폴더에 복사하고 새 테스트 네임스페이스 `TutorialPhase3B`로 재실행한 `Flow02`만 완료 검증 결과로 채택했다. 프로젝트 캐시나 사용자 데이터를 삭제하지 않았다.

게임 실행 로그에는 기존 Phase 2 로그에도 있는 시작 시점의 `LogAutomationTest: Condition failed` 15건과 실험적 엔진 Toolset Python 초기화 오류가 있다. 이번 전용 검사 70/101개의 실패가 아니며, 해당 시작 로그 전체를 무오류라고 주장하지 않는다. 이 범위에서 엔진 플러그인을 수정하지 않았다.

### 검증 한계와 다음 단계

- 실제 게임 월드와 렌더링을 사용했지만 입력은 자동화된 Slate 이벤트다. 사람이 직접 마우스/키보드/물리 패드를 조작한 검증과 Editor PIE는 수행하지 않았다.
- 정상 완료는 실제 목표가 아니라 `CompleteTutorial()` 호출로 검증했다. 실제 학습 목표/레벨 이벤트 연결은 추후 작업이다.
- 해금 후 화면 진입·장비 선택·강화 바로가기·복귀·무소모를 확인했다. 모든 종류의 제작/강화/장착 거래, 강화 실패 보정의 전체 확률 시험, 메시 드래그 회귀를 이번 단계에서 다시 수행한 것은 아니다. 해당 게임플레이 구현은 변경하지 않았다.
- 소켓의 잔열 최초 토벌 조건은 다음 단계에서 추가할 부분이다. 이번에는 모든 정비 하위 화면에 튜토리얼 조건만 공통 적용했다.
- 전체 패키징, 커밋, 푸시, Computer Use는 수행하지 않았다.
