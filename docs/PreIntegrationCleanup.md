# 통합 전 정리: 저장 슬롯 삭제 / 흑관 탐색 흔적 정리

## 범위와 확인한 기준

- 작업일: 2026-11-12. 작업 경로 `D:\Unproject\knight`, 브랜치 `feat/tuto_conect1112`.
- `TutorialPhase1.md`~`TutorialPhase4.md`, `Raid03Setup.md` 및 실제 저장·퀘스트·정비·소켓 경로를 대조했다.
- `.uproject` 연결은 `5.8`, 실제 설치 엔진은 `D:\Unreal\UE_5.8`의 UE **5.8.4**. 검증 타깃은 `knightEditor Win64 Development`.
- 전체 통합 검사, 패키징, 커밋, 푸시는 수행하지 않았다. Computer Use 없이 격리 저장 경로의 실제 게임 렌더와 Slate 이벤트로 확인했다.

## 저장 슬롯 삭제

`UKnightSaveSlotCard`가 기존 480×520 카드 안에 작은 `삭제` 버튼을 추가한다. 저장이 있는 카드(읽기 실패 포함)에만 표시하며 카드 크기, 3슬롯 구성, 슬롯 번호를 유지한다. 삭제 버튼은 카드의 시작 이벤트와 별도 이벤트를 사용한다. 카드에서 아래 방향으로 삭제 버튼, 위 방향으로 카드로 이동할 수 있다.

`UKnightTitleMenuWidget`는 기존 `WBP_KnightConfirmModal`을 재사용하여 `저장 N 데이터를 삭제하시겠습니까? 삭제한 데이터는 복구할 수 없습니다.`와 `취소 / 삭제`를 표시한다. 기본 포커스는 취소다. 모달이 열린 동안 뒤쪽 카드와 시작/뒤로가기 입력을 차단하고, 닫힌 뒤 짧은 입력 유예 후 삭제 버튼 또는 빈 카드로 포커스를 복원한다. Esc와 패드 취소도 취소로 처리한다.

타이틀은 전역 viewport 위젯이고 기존 게임 모달 스택은 local-player 계층이라, 스택 모달이 타이틀 배경 뒤에 가려지는 것을 실제 캡처로 발견했다. `ShowAboveMenu()`가 **같은 공통 모달 클래스**를 타이틀 위 viewport 계층에 표시한다. 기존 게임 중 스택 모달 경로는 유지한다. `KnightMenuConfirmation` 브리지는 `knight` ↔ `knightUI` 순환 모듈 의존성을 만들지 않는다.

삭제는 `UknightSaveSubsystem::DeleteFixedSlot()` → `UGameplayStatics::DeleteGameInSlot()`만 사용한다.

- 고정 이름: 1번 `KnightProgress`, 2번 `KnightProgress_Slot2`, 3번 `KnightProgress_Slot3`. 테스트에서는 기존 `KnightSaveTestNamespace`를 적용한다.
- 타이틀 상태에서만 삭제 요청을 수락한다. 이동/진행 중 레이드/튜토리얼 저장 중에는 거절한다.
- 대상 슬롯의 비동기 저장이 이미 실행 중이면 그 쓰기 완료를 기다린 뒤 삭제한다. 대기 중 추가 저장·슬롯 변경·중복 삭제를 차단한다.
- 성공한 경우에만 활성 SaveGame, 선택 ID, 후속 저장, 복구 상태, 저장된 완료 조회 캐시와 해당 슬롯의 지도 탐색 문맥을 정리한다. 새 SaveGame을 자동 생성하지 않는다.
- 삭제 실패 시 파일·메모리·카드 표시를 보존한다. 삭제 성공 이벤트에서 카드와 최근 플레이 배지를 다시 계산한다.
- 빈 슬롯을 다시 누르면 기존 `SelectFixedSlot` → 최초 저장 성공 → 로비 이동 경로가 실행된다. `bHasTutorialProgressData=true`, 튜토리얼 `Incomplete`로 시작하므로 정비·소켓이 모두 잠긴다. 별도 해금 저장값을 추가하지 않았다.
- 다른 슬롯, 사용자 설정, 저장 폴더 전체는 삭제하지 않는다. 새 UI의 파일명/시간/정보 조회도 저장 서브시스템의 같은 이름 해석을 사용한다.

## 흑관 데이터 정리: 이전 문서와 실제 데이터의 차이

이전 문서의 탐색용 `DA_Quest_Raid03_Normal / Quest_0003`는 현재 이미 **흑관 일반 토벌**로 전환되어 있었다. `bMapExplorationOnly=false`, 실제 Heukgwan 몬스터/보상, 잔향 일반 선행 조건 `Quest_0002`를 갖고 있으며 제작 해금과 도감도 `Quest_0003`를 사용한다.

반면 `DA_Quest_Heukgwan_Normal / Quest_Heukgwan_Normal`은 스테이지·몬스터 참조가 비어 있고 비활성인 중복 일반 항목이었다. 사용자에게 이 차이를 확인했고, **현재 일반 Quest_0003 유지**를 승인받았다.

| 처리 | 퀘스트 / 에셋 | 스테이지와 맵 |
|---|---|---|
| 유지 | `Quest_0003` — `/Game/Knight/Data/Quests/DA_Quest_Raid03_Normal` | `Stage_0003` → `/Game/Knight/Maps/L_Raid03` |
| 유지 | `Quest_Heukgwan_Hard` — `/Game/Knight/Data/Quests/DA_Quest_Heukgwan_Hard` | 동일 `Stage_0003`과 실제 몬스터 참조를 연결. 기존 비활성 출격 정책 유지 |
| 제거 | `Quest_Heukgwan_Normal` — `/Game/Knight/Data/Quests/DA_Quest_Heukgwan_Normal` | 기존 StageId 없음. 카탈로그·마커에서 제거 후 미참조 에셋 삭제 |

`Region_Heukgwan`에는 이제 일반/어려움 두 마커만 있다. 현재 일반 `Quest_0003`을 원래 일반 마커 위치 `(-18, +6)`로 옮기고, 오른쪽의 옛 탐색 위치 `(+18, +6)`는 제거했다. 지도 구역과 배경은 바꾸지 않았다.

**삭제한 스테이지 ID는 없다.** `Stage_0003`, `/Game/Knight/Raids/DA_RaidStage03`, `L_Raid03`, GameMode, 몬스터·재료·보상은 공유 데이터라 보존했다. 별도 개발용 `Stage_03` 및 튜토리얼/잔열/잔향도 유지했다.

삭제 에셋의 디스크 참조는 카탈로그 한 곳뿐임을 Asset Registry로 확인했다. 카탈로그 저장 후 참조 정보를 갱신하고 엔진 에셋 삭제 도구로 제거했다. 제거된 ID에 다른 퀘스트를 연결하는 alias는 만들지 않았다. 기존 완료 기록은 수정하지 않으며 카탈로그 lookup·지도 복원·선택·출격에서 미등록 ID를 거절한다. `Quest_0003` 기록은 현재 일반 퀘스트 기록으로 기존 정책을 그대로 따른다.

## 변경 파일

- `Source/knight/Progression/knightSaveSubsystem.h/.cpp`: 고정 슬롯 삭제, 비동기 저장과의 순서 보장, 메모리 정리, 파일명 조회.
- `Source/knight/Menu/UI/KnightSaveSlotCard.h/.cpp`: occupied 카드의 삭제 버튼과 별도 입력.
- `Source/knight/Menu/UI/KnightTitleMenuWidget.h/.cpp`: 확인창/취소/실패/성공 갱신, 입력 및 포커스 관리.
- `Source/knight/Menu/UI/KnightMenuConfirmation.h/.cpp`, `Source/knightUI/knightUI.cpp`: 공통 모달 연결.
- `Source/knightUI/Screens/knightConfirmModal.h/.cpp`: 전역 메뉴 위 표시와 패드 취소, 모달 입력 차단.
- `Source/knight/Menu/UI/KnightQuestMenuWidget.cpp`: 탐색을 선택하라는 잔존 안내를 일반 퀘스트 선택 안내로 정리.
- `Content/Knight/Data/Quests/DA_QuestCatalog.uasset`, `DA_Quest_Heukgwan_Hard.uasset`: 중복 등록/마커 정리 및 어려움의 맵 참조.
- 삭제: `Content/Knight/Data/Quests/DA_Quest_Heukgwan_Normal.uasset`.
- `Source/knightEditor/knightPreIntegrationCleanupCommandlet.h/.cpp`: 참조 감사, 좁은 데이터 정리, 관련 위젯 컴파일 검사.
- `Source/knightDev/Private/knightPreIntegrationCleanupCheck.cpp`: 격리 프로필에서 실제 저장/렌더/입력 검사. `WITH_EDITOR`, 전용 UserDir 및 namespace가 모두 필요하다.

## 검증 기록

출력 루트: `D:\Unproject\KnightValidation\PreIntegrationCleanup_20261112_172530`.

초기 외부 로그 경로 `D:\Builds`가 작업 중 사라져 새 출력 루트를 사용했다. 프로젝트 수정은 보존되었고, 새 경로에서 빌드 로그와 격리 실행 결과를 다시 남겼다.

| 검사 | 결과 / 근거 |
|---|---|
| Editor C++ 빌드 | UE 5.8.4 / `knightEditor Win64 Development`, 최종 `Build06.log`, 종료 코드 0, 컴파일·링크 성공. 정상 Unity 설정 유지 |
| 좁은 에셋 정리 | `AssetsApply02.log`, 종료 코드 0. 미참조 중복 에셋 삭제, 공유 데이터 보존, 카탈로그 2항목/2마커 확인 |
| 관련 위젯 컴파일 | `WBP_KnightTitleMenu`, `WBP_KnightSaveSlotCard`, `WBP_KnightConfirmModal` 엔진 로드와 컴파일 통과. 레이아웃 에셋을 재생성하지 않음 |
| 실제 게임 렌더/입력 | `Runtime04/PASSED.txt`: **23개 검사, 실패 0**. 1920×1080, `-game -RenderOffscreen`, NullRHI 아님 |
| 프로세스 종료 후 재실행 | `Read/PASSED.txt`: **15개 검사, 실패 0**. 같은 격리 namespace, 2560×1440 |
| 사용자 세이브 보존 | 프로젝트 및 LocalAppData의 기존 `.sav` **178개**, 경로·SHA-256 비교 변경 0 |
| 공백/패치 검사 | `git diff --check` 통과 |

빌드 명령:

```powershell
& 'D:\Unreal\UE_5.8\Engine\Build\BatchFiles\Build.bat' knightEditor Win64 Development 'D:\Unproject\knight\knight.uproject' -WaitMutex -NoHotReloadFromIDE
```

실행 명령 전체는 출력 루트의 `Runtime04.command.txt`, `Read.command.txt`에 있다. 격리 UserDir는 `...\PreIntegrationTest`, 최종 테스트 namespace는 `PreIntegrationD`다. 테스트 픽스처 이외 사용자 저장에는 쓰기 API를 호출하지 않았다.

### 실제 확인 내용

- 삭제 버튼 클릭은 활성 슬롯/선택 카드를 바꾸거나 로비를 열지 않았다. 확인창 밖 카드 클릭 및 남은 직접 선택 콜백도 차단됐다.
- 마우스 취소, 키보드 Down→Enter 및 Esc 취소, 패드 확인/방향 이동/취소를 실제 Slate 경로로 실행했다. 취소 후 세 슬롯의 저장 바이트가 모두 같았다.
- 키보드·패드로 확인창의 취소에서 삭제로 이동 가능했다. 패드 확정 뒤 Enter 연타가 삭제를 반복하거나 게임을 시작하지 않았다. 이전 실행 `Runtime03`에서는 키보드 Enter 확정도 통과했다.
- 의도적으로 삭제 실패를 주입한 경우 파일·보유 데이터·occupied 카드가 유지되며 실패 문구가 표시됐다. 실패 주입은 `WITH_EDITOR` 검사 전용이며 실제 게임 설정으로 남지 않는다.
- 실제 비동기 저장 + 예약 후속 저장이 있는 활성 1번 슬롯을 삭제했다. 쓰기 완료 후 1번 파일/메모리/조회 캐시/지도 복원 문맥이 지워졌고, 이후 저장 요청에도 파일이 재생성되지 않았다. 2·3번은 바이트 단위로 같았다.
- 비활성 3번 삭제 후 2번만 남고 최근 플레이 배지가 2번으로 갱신됐다. 번호를 바꾸지 않았다.
- 프로세스를 종료하고 다시 실행했을 때 1·3번은 여전히 비어 있고 2번은 동일했다. 1번 카드 클릭으로 실제 신규 저장과 로비 진입을 실행했다. 튜토리얼 미완료/마이그레이션 불필요/정비 잠금/소켓 잠금, 지도에 튜토리얼만 표시되는 것을 확인했다.
- 구버전 픽스처에는 `Quest_0003`, 제거된 `Quest_Heukgwan_Normal`, `Stage_0003` 기록을 넣었다. 기존 기록과 구버전 접근 정책을 유지한 채 로드·지도 진입이 됐다. 제거 ID의 선택과 직접 출격은 거절됐다.
- 흑관 일반/어려움 두 항목이 실제 지도에 표시되고 모두 `Stage_0003` → `L_Raid03`을 해석했다. 일반의 기존 선행 조건/보상은 보존했고 준비되지 않은 어려움은 계속 비활성이다.

### 캡처

- `Runtime04/01_DeleteButtons.png`: 기존 3카드와 작은 삭제 버튼.
- `Runtime04/02_CommonDeleteConfirmation.png`: 실제 공통 확인창과 뒤쪽 입력 차단.
- `Runtime04/03_DeleteFailure.png`: 삭제 실패 시 occupied 카드 유지.
- `Runtime04/04_ActiveSlotDeleted.png`, `05_OnlySlot2Remains.png`: 대상 슬롯만 빈 카드로 전환.
- `Read/Read_EmptySlots_2560.png`: 재실행 후 1·3번 빈 상태, 2번의 최근 플레이 표시.
- `Read/Read_NewSlot_TutorialOnly.png`: 재생성한 신규 슬롯의 튜토리얼 전용 지도.
- `Read/Read_Heukgwan_NormalHard.png`: 기존 기록이 있는 슬롯의 흑관 일반/어려움 두 마커.

실제 캡처에서 1080p/1440p 카드 배치, 확인창 문구·버튼, 빈 슬롯의 삭제 버튼 숨김, 흑관 탐색 마커 부재를 확인했다.

### 중간 진단과 한계

초기 `Runtime01`에서 모달이 타이틀 뒤에 가려지는 문제를 확인해 전역 메뉴 표시 경로를 수정했다. `Runtime02`에서 중첩 버튼의 방향키 포커스가 카드 시작으로 이어지는 문제를 수정했고, 그 실행의 테스트 도우미는 예상 밖 화면 이동 후 null 카드 접근으로 종료되었다. 도우미도 실패 즉시 종료하도록 보완했다. 수정 후 `Runtime03` 21개, 방향 이동까지 확대한 최종 `Runtime04` 23개와 `Read` 15개가 통과했다. 초기 에셋 삭제는 저장 직후의 참조 캐시 때문에 거절되어, 갱신 후 재실행에서 삭제 성공을 확인했다.

로그에는 기존 엔진 실험적 Toolset Python 초기화 오류와 시작 시 `LogAutomationTest` 진단이 있다. 제거 ID의 직접 출격 거절 로그는 의도적인 음성 검사다. 이들을 최종 전용 검사의 실패와 혼동하지 않는다.

Computer Use, 물리 마우스·키보드·컨트롤러 조작, Editor PIE, 패키지 실행은 수행하지 않았다. 입력 검사는 실제 렌더링 게임의 Slate 이벤트 주입이며 물리 장치별 테스트를 대체하지 않는다. 흑관 실제 전투 출격/보상 정산과 전체 제작·강화·소켓 거래는 이번 범위에서 재검증하지 않았다.
