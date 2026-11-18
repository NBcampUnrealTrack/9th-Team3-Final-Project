# 일반 클리어 기반 퀘스트 해금 (2026-11-17)

## 실제 데이터 연결

| 퀘스트 | ID | 공유 스테이지 / 맵 | 필요한 저장된 완료 기록 |
|---|---|---|---|
| 잔열 일반 | Quest_0001 | Stage_0001 / L_Raid01 | 신규 슬롯은 튜토리얼 완료 또는 스킵 |
| 잔열 어려움 | Quest_Janyeol_Hard | Stage_0001 / L_Raid01 | Quest_0001 |
| 잔향 일반 | Quest_0002 | Stage_0002 / L_Raid02 | Quest_0001 |
| 잔향 어려움 | Quest_Janhyang_Hard | Stage_0002 / L_Raid02 | Quest_0002 |
| 흑관 일반 | Quest_0003 | Stage_0003 / L_Raid03 | Quest_0002 |
| 흑관 어려움 | Quest_Heukgwan_Hard | Stage_0003 / L_Raid03 | Quest_0003 |

튜토리얼은 기존 `Quest_0004 / Stage_0004 / L_Tutorial`을 유지한다. 새로운 진행 기록에서는 `RequiresTutorial()` 분기로 통과 전에는 튜토리얼만 선택/출격 가능하다. 튜토리얼 정보가 없는 구버전은 기존 튜토리얼 접근 정책을 유지하며, 일반/어려움 해금에는 해당 슬롯의 실제 완료 기록을 사용한다. 구버전의 완료 기록이나 튜토리얼 상태를 추가/초기화하지 않는다.

6개 토벌 퀘스트 모두 기존 `bRepeatable=true`다. 어려움 3개 에셋의 `PrerequisiteQuestIds`만 각자의 일반 퀘스트로 수정했다. 일반 3개는 이미 올바른 순서여서 저장하지 않았다. 파일명, QuestId, StageId, 맵, 몬스터, 난이도 배율, 소재/소켓 보상, 카탈로그와 지도 배치는 유지한다.

## 공통 처리

- `UKnightQuestCatalog::CanSelectQuest`: 선행 퀘스트 검사를 `HasPersistedQuestCompletion()`으로 변경. 메모리 정산 직후와 저장 실패/재시도 중에는 새 콘텐츠가 열리지 않는다.
- 지도 마커/상세/출격 버튼은 기존 `KnightOperationMapPresentation::Query`에서 위 검사를 사용하며, 실제 출격 `GameFlow::RequestStartQuest`도 같은 검사를 재실행한다. 클리어 표시 역시 저장된 완료 기록을 사용한다.
- `Progression::IsStageUnlocked`: `RequiredCompletedQuestId`가 있는 스테이지는 성공적으로 저장된 퀘스트 기록으로만 판정한다. 공유 스테이지의 `ClearCount`나 `UnlockedStages`로 우회하지 않는다. 퀘스트 조건이 없는 다른 기존 스테이지의 정책은 유지한다.
- 메인메뉴의 기존 저장 완료 콜백에서 성공 시 진행도 화면을 갱신한다. 열린 지도와 상세의 선택을 유지하면서 출격 가능 상태를 갱신한다. 슬롯 전환은 기존 프로필 변경 경로가 처리한다.
- 저장 시스템, 세이브 버전, 완료 정산/보상 처리, 튜토리얼 원자적 저장, 정비 접근과 잔열 일반 저장 후 소켓 접근 조건은 변경하지 않는다.
- `configure_hard_rewards.py` 재실행으로 옛 조건이 복원되지 않도록 해당 스크립트도 각 보스의 일반 ID를 지정한다. `configure_quest_unlocks.py`는 6개 실제 ID를 사전 검증하고 바뀐 선행 조건/반복 가능 설정만 저장한다.

## 검증 도구와 증거

작업 출력: `D:/Unproject/KnightValidation/QuestUnlock_20261117_171349`.

`knight.QuestUnlockCheck Rules|Live|Restore`는 WITH_EDITOR 전용이며 `QuestUnlockTest` 접두사 저장 네임스페이스와 별도 UserDir를 모두 요구한다. 실제 사용자 세이브에는 접근하지 않는다.

- Rules: 튜토리얼 미완료/스킵/완료 fixture, 실패/포기 정산, 3회 저장 실패 주입과 재시도, 실제 열린 지도 버튼 갱신, 어려움 기록/공유 맵 횟수만 가진 구버전, 일반 완료 기록만 가진 구버전, 슬롯 전환을 검사한다.
- Live: 튜토리얼만 완료 fixture로 시작한다. 이후 일반 퀘스트 3개의 완료 기록을 직접 넣지 않는다. 실제 `RequestStartQuest`로 각 맵에 진입하여 실패(`NotifyPlayerDefeated`), 포기(`AbandonRaid`), 보스에게 테스트용 치명 피해를 적용하는 순서를 실행한다. 치명 피해는 실제 보스 사망 → GameMode 완료 → RaidSubsystem 정산 → 비동기 저장 경로를 사용한다. 사람의 전투 플레이 검증과 구분한다.
- Restore: 별도 게임 프로세스에서 저장된 슬롯을 다시 로드하여 해금 행렬과 슬롯 간 분리를 검사한다.
- 캡처는 `-game -RenderOffscreen` 실제 렌더러를 사용한다. 물리 마우스/키보드/패드 조작이나 Computer Use 검증은 아니다.

## 변경 파일

- `Content/Knight/Data/Quests/DA_Quest_Janyeol_Hard.uasset`
- `Content/Knight/Data/Quests/DA_Quest_Janhyang_Hard.uasset`
- `Content/Knight/Data/Quests/DA_Quest_Heukgwan_Hard.uasset`
- `Source/knight/Quest/KnightQuestData.cpp`
- `Source/knight/Progression/knightProgressionSubsystem.cpp`
- `Source/knight/Menu/UI/KnightOperationMapPresentation.cpp`
- `Source/knight/Menu/UI/KnightMainMenuWidget.cpp`
- `Tools/Editor/configure_quest_unlocks.py` (신규), `configure_hard_rewards.py`
- `Source/knightDev/Private/knightQuestUnlockCheck.cpp` (신규 격리 검증)
- 기존 검증의 어려움 선행 조건 기대값 갱신: `knightHardRewardsCheck.cpp`, `knightPreIntegrationCleanupCheck.cpp`, `knightRaid03MapCheck.cpp`. 이 파일의 예전 전체 시나리오를 이번에 전부 실행했다는 뜻은 아니다.
- 이 문서.

## 실행 결과

- UE 5.8.4, `knightEditor Win64 Development`, 기존 Unity/Adaptive Unity 설정. `Build3.log` 빌드/링크 성공, 종료 코드 0.
- `Rules/Rules.txt`: 161개 검사 통과, 실패 0. 저장 실패 중 UI/출격/소켓 차단, 저장 성공 후 즉시 갱신, 기존 기록/공유 맵 우회 방지, 슬롯 전환 통과.
- 에셋 실제 로딩/수정: `Assets4.log`, 종료 코드 0. 일반 3개는 수정 불필요, 어려움 3개만 저장. 세 RaidDefinition의 실제 조건은 각각 없음 / Quest_0001 / Quest_0002였고 공유 스테이지 횟수 조건은 없었다.
- 초기 신규 테스트 UserDir에서 에셋 레지스트리 초기화가 지연되어 해당 작업이 시작한 보조 프로세스만 중단하고 로그를 보존했다. 같은 체크아웃의 재생성 가능한 레지스트리 캐시를 격리 폴더에 복사하여 재실행했다. 사용자 설정/세이브나 프로젝트의 캐시는 삭제하지 않았다.
- 첫 빌드에서 검증 코드의 문자열 연결 오류와 실행 중 보조 프로세스 DLL 점유가 있었다. 문자열을 수정하고 해당 프로세스를 정리한 뒤 성공한 빌드로 검증했다.

- `Live/Live.txt`: **322개 검사 통과, 실패 0**, 프로세스 종료 코드 0. `Quest_0001 → Quest_0002 → Quest_0003` 실제 맵 입장, 각 1회 실패/포기/성공으로 총 9회 출격했다. 성공은 실제 대상의 GAS Damage 속성에 테스트 치명 피해를 넣어 사망 이벤트를 발생시켰다. 세 일반 완료 기록을 직접 주입하지 않았으며 어려움 완료 기록은 끝까지 없었다.
- `Restore/Restore.txt`: **70개 검사 통과, 실패 0**, 새 프로세스 종료 코드 0. Live/Skipped/FailedSave/HardOnly/LegacyNormals/Other 6개 격리 슬롯의 저장된 상태를 다시 읽었다. 완료/스킵 구분, 슬롯별 해금과 구버전 정책을 유지했다. 2560×1440 게임 실행에서 API 상태를 검사했으며 이 모드는 별도 지도 캡처를 생성하지 않았다.
- 합계 **553개 검사, 실패 0**. `Preservation.json`의 기존 저장/사용자 설정 **194개 SHA-256 일치**, 새 보호 대상 파일 0개. `DiffCheck.exit.txt`는 0이다.
- 각 정상 클리어 직후 **저장 콜백 이전**에는 다음 해금이 차단되고, 저장 성공 후에는 해당 어려움/다음 일반이 함께 허용되는 행렬 검사를 실행했다. 입장만 했을 때, 실패·포기 후에는 이전 행렬을 유지했다.
- 잠긴 퀘스트의 `RequestStartQuest` 및 다음 공유 스테이지의 직접 진입은 거절되고 맵 이동이 시작되지 않았다. 6개 퀘스트의 반복 가능 데이터와 완료 후 선택 가능 상태를 검사했다. 이번 순차 실행에서 어려움 전투를 다시 플레이한 것은 아니다.

### 렌더 캡처 (1920×1080)

- `Rules/Rules_SaveFailed_Locked.png` / `Rules/Rules_Saved_Unlocked.png`: 같은 잔향 일반 선택 상태에서 저장 실패 시 잠금, 저장 성공 후 출격 버튼 복원.
- `Live/Live_BeforeNormal1.png` / `Live/Live_AfterNormal1.png`: 잔열 어려움 잠금 → 잔열 어려움과 잔향 일반 해금.
- `Live/Live_BeforeNormal2.png` / `Live/Live_AfterNormal2.png`: 잔향 어려움 잠금 → 잔향 어려움과 흑관 일반 해금.
- `Live/Live_BeforeNormal3.png` / `Live/Live_AfterNormal3.png`: 흑관 어려움 잠금 → 해금.

첫 Rules 잠금 캡처에서 돌아가기 버튼 글자가 누락되고 후속 캡처에서 복원되는 현상이 보였다. 기존 문구 초기화 문제가 해결됐다고 단정하지 않는다. 이번 변경은 퀘스트 해금이며 해당 UI 스타일/생성 구조는 수정하지 않았다.

실행 로그에는 시작 시 엔진 자체 UnifiedError 테스트 진단, 커서 로드 및 CommonUI viewport 경고가 남아 있다. 해금 검사 실패와 구분한다. 물리 입력 장치/수동 전투 플레이, 패키징 환경은 미검증이다. Computer Use, 전체 패키징, 커밋, 푸시는 실행하지 않았다.
