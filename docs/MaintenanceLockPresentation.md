# 메인메뉴 정비 잠금 표현 수정 — 2026-11-12

## 변경

- 메인메뉴에서 생성하던 `MaintenanceTutorialLock` 검정 사각형과 `MaintenanceLockLabel`의 ‘잠김’ 문구를 제거했다. 전용 위치 갱신과 옆 간격도 없어졌다.
- `UknightButtonBase::ConfigureDisabledLabelColor()`는 선택적으로 적용하는 비활성 글자색이다. 호출 대상은 **메인메뉴 Button_Maintenance 한 개**다. 엔진의 비활성 렌더 처리까지 포함하여 읽을 수 있는 어두운 회색으로 조정했다.
- 비활성 상태의 색상은 스타일/포커스 변경 때도 유지한다. 활성화되면 원래 CommonUI 글자 스타일과 기존 채움/강조선을 사용한다.
- 실제 버튼 비활성화, `IsMaintenanceUnlocked()` / `CanOpenMaintenance()` 및 단축키·직접 Open·화면 복원 검사를 유지했다. 소켓의 별도 잠금 배지와 정책도 변경하지 않았다.
- 메뉴 위치/간격, 클릭 영역, 왼쪽 전체 그라디언트, 카메라와 에셋 배치는 수정하지 않았다.

## 변경 파일

- `Source/knight/Menu/UI/KnightMainMenuWidget.{h,cpp}` — 사각형/문구와 위치 코드 제거, 정비 버튼에만 비활성 글자색 설정.
- `Source/knightUI/Widgets/knightButtonBase.{h,cpp}` — 기본 동작을 바꾸지 않는 선택적 비활성 글자색 지원.
- `Source/knightDev/Private/knightTutorialIntegrationCheck.cpp` — `MaintenanceInk` 실행 검사, 기존 잠금 배지 assertion 갱신.
- `Source/knightDev/Private/knightTutorialMaintenanceCheck.cpp` — 현재 잠금 표현에 맞춘 기존 검사 갱신.
- `docs/TutorialPhase3.md` — 최초 구현 설명과 현재 표현을 구분하는 후속 변경 안내.
- 본 문서.

## 검증

UE 5.8.4, `knightEditor Win64 Development`, 기존 Unity 설정 유지. `Build02.log` 종료 0 / Succeeded(19.94초). 변경한 Blueprint/맵 에셋은 없다.

실제 D3D `-game -RenderOffscreen` 게임의 1920×1080 화면에서 기존 격리 `TutorialPhase5A` 슬롯 1(미완료)과 2(저장된 Skipped)를 로드했다. 진행도는 직접 변경하지 않았다. 정상 완료/스킵을 결합하는 기존 접근 조건도 수정하지 않았다. 이번 검사는 튜토리얼 완료 경로 전체를 다시 실행한 검사가 아니다.

최종 `Ink1080Final`: **54 assertion 통과, 실패 0**, 프로세스 종료 0.

| 항목 | 결과 |
|---|---|
| 미해금 기본/호버/입력 후 | 사각형·문구 없음, 회색 유지, 채움 진행 0, 강조선 없음 |
| 클릭·I·Enter·패드 확인 시도 | 정비 진입/서브메뉴 생성 효과 없음, 페이지와 카메라 유지 |
| 직접 진입·화면 복원·공통 위젯 Open | 기존 차단 유지 |
| 해금 기본 상태 | 다른 정상 메뉴와 같은 기존 글자색, 투명한 기본 배경 |
| 해금 호버/키보드 포커스 | 기존 채움 효과 복원 |
| 해금 클릭·Enter·패드 확인 | 서브메뉴 정상 실행, 제작 화면 실제 진입/복귀 |
| 해금 → 미해금 재전환 | 이전 채움 제거, 회색 및 접근 차단 복원 |

입력은 Slate 마우스/키보드/게임패드 이벤트 주입이며 물리 장치를 손으로 조작하지 않았다. Computer Use도 사용하지 않았다. 첫 실행 `Ink1080` 역시 54 검사를 통과했지만 글자가 어두워 추가 조정했고, 최종 캡처는 `Ink1080Final`이다.

사용자 저장 파일 178개 SHA-256 동일, 기존 수정 중인 `Content/Knight/Maps/L_Tutorial.umap`도 작업 시작 때 해시와 동일하다. 패키징·커밋·푸시를 하지 않았다. `git diff --check` 통과.

## 실제 화면과 로그

결과 폴더: `D:\Unproject\KnightValidation\MaintenanceLockInk_20261112_211407`.

- [미해금 호버 — 강조 없이 회색만 표시](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Ink1080Final/02_Locked_Hover.png)
- [해금 기본 상태](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Ink1080Final/04_Unlocked_Idle.png)
- [해금 호버 — 기존 채움 복원](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Ink1080Final/05_Unlocked_Hover.png)
- [재잠금](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Ink1080Final/06_Relocked_AfterReturn.png)
- [검사 결과](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Ink1080Final/PASSED.txt), [실행 로그](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Ink1080Final.log), [빌드 로그](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Build02.log), [보존 검사](D:/Unproject/KnightValidation/MaintenanceLockInk_20261112_211407/Preservation.json).
