# 어려움 최후 궁극기 5단계 실연동 보고서

## 구현 기준

첨부 「어려움 난이도 최후 궁극기 콘티」 3~5쪽의 체력 0 → 발동 컷 → 플레이어 조작으로 궁극기 대응 → 처형 → 사망·클리어 흐름을 26쪽의 기존 모션 재사용 원칙, 27쪽 2번의 게임 모드·UI 책임, [공통 함수 규약](HardFinalUltimateContract.md)과 대조했다. 잔열은 두 차례 찌르기 뒤 세 번째 입력에서 바로 최종 처형을 시작한다. 잔향·흑관은 기존 다운 몽타주의 바닥 대기 자세에서 접근을 받는다. 공통 경고 띠는 범위에서 제외했다.

팀 카메라 브랜치 `origin/feat/core/camera@7cab5d61`에서 보스별 카메라 구도, 찌르기 컷, 3컷 처형 프로필과 `/Game/Knight/Blueprints/Character/BP_Knight`의 몽타주·효과·소리 설정을 가져왔다. 맵의 기존 보스 액터와 플레이어 컴포넌트에서 팀 브랜치의 네이티브 타임라인을 재생한다. 승인된 요청은 게임 모드에서 관리하고, 입력·HUD·범위선이 같은 승인 판정을 읽는다.

[발동 카메라](../Source/knight/Camera/knightFinalUltimateCameraComponent.cpp) · [처형과 바닥선](../Source/knight/Combat/knightFinalUltimateExecutionComponent.cpp) · [승인과 정산](../Source/knight/Raid/knightRaidGameMode.cpp) · [자동 실행 검증](../Source/knightDev/Private/knightFinalUltimateEntryCheck.cpp)

## 팀 담당별 연결

| 담당 | 에셋·설정 경로 | 이벤트 위치 | 함수와 인자 | 호출 직후 동작 |
| --- | --- | --- | --- | --- |
| 몬스터 | 잔열 `/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_BodyDrop` 및 `AM_Janyeol_Breath`. `UknightGameplayAbility_JanyeolCoreOverload` | 각 `BodyDrop` 시작 | `Boss->StartFinalUltimateRound(1/2/3)` → `NotifyUltimateRoundChanged(Boss, Round)` | 게임 모드가 실제 회차를 한 번 전달한다. 1·2회차 노심 찌르기 컷 이후 밀쳐내기와 다음 패턴으로 이어진다. |
| 몬스터 | 잔향 `/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_Roar` 및 `AM_Janhyang_Down`. `UknightGameplayAbility_JanhyangResonance` | `Ascend` 시작, `Fall` 종료 | `Boss->StartFinalUltimateRound(1)`, `Boss->FinishFinalUltimate()` | 공명 패턴 뒤 기존 다운 반응을 시작한다. 다운의 `Loop`에서 게임 모드가 `NotifyUltimateDownReady(Boss, 1)`를 적용한다. |
| 몬스터 | 흑관 `/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_CrystalAbsorb`, `AM_Heukgwan_BlinkBack`, `AM_Heukgwan_Down`. `UknightGameplayAbility_HeukgwanCrystalCollapse` | `Absorb` 시작, `FinishPattern()`의 붕괴 종료 | `Boss->StartFinalUltimateRound(1)`, `Boss->FinishFinalUltimate()` | 패턴 자원을 정리하고 다운 반응을 시작한다. `Loop`에서 실 접근 창을 연다. |
| 발동 카메라 | `/Game/Knight/Blueprints/Character/BP_Knight` → `FinalUltimateCamera` → `Janyeol / Janhyang / Heukgwan` | `OnFinalUltimateChanged(Boss, Preparing, 0)`에서 컷 시작. 네이티브 `FinishIntro()`에서 뷰 타깃·조작 복원 완료 | `GameMode->NotifyUltimateIntroFinished(Boss)` | 그때 첫 GAS 공격 이벤트가 발생한다. 회차 카메라 신호는 `OnUltimateRoundChanged(Boss, Round)`, 패턴 세부 구도는 각 어빌리티의 `OnStageChanged`에서 받는다. |
| 처형·찌르기 | `BP_Knight` → `FinalUltimateExecution` → `CoreStab` 및 보스별 `Execution` 프로필. 기존 `/Game/Knight/Abilities/v2` 한손·양손 몽타주를 참조 | `OnUltimateInteractionRequested(Boss, Round, Kind, RequestId)`에서 요청 저장. `FinishSequence()`에서 정상 재생을 끝내고 카메라·입력을 복원 | 찌르기 `NotifyUltimateCoreStabFinished(Boss, Round, RequestId)`; 최종 처형 `NotifyUltimateExecutionFinished(Boss, RequestId)` | 전자는 다음 패턴, 후자는 기존 죽음·정산·결과 위젯을 시작한다. 컷 중단·맵 정리는 완료를 호출하지 않는다. 향후 Level Sequence를 얹을 경우 해당 인스턴스의 `OnFinished`에 같은 두 인자를 연결한다. |
| 게임 모드·UI | `/Game/Knight/Data/Quests/DA_Quest_Janyeol_Hard`, `DA_Quest_Janhyang_Hard`, `DA_Quest_Heukgwan_Hard`, `/Game/Knight/Input/IMC_Knight_Combat` | 실제 어려움 퀘스트 체력 0, 기존 `IA_Interact`, `UknightHUDUltimatePrompt` 갱신 | `TryHandleBossLethalDamage(Boss)`, `GetAvailableUltimateInteraction(Player)`, `TryRequestUltimateInteraction(Player)` | 맵을 공유하는 일반 런과 구분한다. 어려움 패턴은 설정된 GAS 어빌리티를 우선하며 에셋에 등록되지 않은 경우 해당 보스의 기존 네이티브 패턴을 부여한다. HUD는 실제 키 매핑과 유효 범위를 읽는다. |
| VFX·사운드 | `BP_Knight` → `FinalUltimateExecution` → `CoreStabMarkerEffect / ExecutionMarkerEffect`. 각 컷 프로필의 `ImpactEffect / ImpactSound`. 잔향 기존 `/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicBreathCharge_Resonance`, 흑관 기존 `/Game/Knight/Creatures/Heukgwan/VFX/Systems` | HUD와 같은 승인 범위가 열릴 때 표식 갱신, 컷의 `ImpactDelay`에 `HandleSequenceImpact()` | `GetAvailableUltimateInteraction(Player)`과 `GetUltimateInteractionRadius(Kind)`. Niagara를 넣을 경우 `User.Radius`에 cm 반경 전달 | 기본 바닥선은 월드 지면에 투영된다. 최종 Niagara를 지정하면 그 에셋을 쓰며, 범위 이탈·컷 시작·실패 시 제거한다. 각 패턴의 기존 공격 효과는 해당 `OnStageChanged`를 따른다. |

## 기록 정책

체력 0부터 궁극기 본편까지 기록을 멈춘다. 잔향·흑관은 `ExecutionReady`, 잔열은 3회차 `Executing` 진입에서 기록을 다시 센다. 현재 정책은 이후 접근 대기와 컷을 포함한다. 레이드 제한 시간은 별도 시계로 계속 진행하며, 팀 합의 전에는 재개 시점을 유지한다.

## 실행 검증

UE 5.8.4 Win64 Development Editor 빌드, 어려움 통합 검사 259개, 철산 회귀가 통과했다. 로비의 퀘스트 출격 경로와 실제 렌더러를 사용한 1280×720 독립 게임에서 사용자 디렉터리와 슬롯을 분리했다. 자동 입력은 Enhanced Input 경로를 사용했다. 보스 체력 0 진입은 GAS 피해 속성으로 재현했고, 접근 위치는 테스트에서 이동시켰다. 성공과 지연 콜백 검사는 패턴을 끝까지 관찰할 수 있게 테스트 플레이어에만 무적을 적용했다. [빌드 로그](HardFinalUltimateEvidence/Build.txt)

### 보스별 실제 연출과 결과

| 출격 | 확인한 동작 | 증거 |
| --- | --- | --- |
| 잔열 어려움 `Quest_Janyeol_Hard` | 발동 컷 복원 → 실제 `BodyDrop` 1·2회차 → 노심 찌르기 컷 정상 종료 → 밀쳐내기와 다음 패턴. 두 회차에서 지급·클리어 없음. 3회차 입력 → 즉시 3컷 처형 → 결과 위젯 하나 → 2,000골드와 아이템 한 번 저장. 재출격 시 이전 ID 거부 및 카메라·조작·UI·기록 초기화. | [로그](HardFinalUltimateEvidence/Janyeol.txt) · [발동](HardFinalUltimateEvidence/Janyeol-Intro.webp) · [1회차](HardFinalUltimateEvidence/Janyeol-Stab1.webp) · [2회차](HardFinalUltimateEvidence/Janyeol-Stab2.webp) · [3회차](HardFinalUltimateEvidence/Janyeol-Stab3.webp) · [처형](HardFinalUltimateEvidence/Janyeol-Execution.webp) · [결과](HardFinalUltimateEvidence/Janyeol-Result.webp) |
| 잔향 어려움 `Quest_Janhyang_Hard` | 발동 컷 복원 → 실제 공명·마지막 패턴·추락 → 다운 `Loop` → F 안내와 바닥선 → 실제 3컷 처형 → 결과 위젯 하나 → 2,000골드와 아이템 한 번 저장. | [로그](HardFinalUltimateEvidence/Janhyang.txt) · [발동](HardFinalUltimateEvidence/Janhyang-Intro.webp) · [접근](HardFinalUltimateEvidence/Janhyang-Approach.webp) · [처형](HardFinalUltimateEvidence/Janhyang-Execution.webp) · [결과](HardFinalUltimateEvidence/Janhyang-Result.webp) |
| 흑관 어려움 `Quest_Heukgwan_Hard` | 발동 컷 복원 → 실제 흡수·브레스·결정 창·폭발·붕괴 → 다운 `Loop` → 패드 방향키 아래 안내와 바닥선 → 실제 3컷 처형 → 결과 위젯 하나 → 2,000골드와 아이템 한 번 저장. | [로그](HardFinalUltimateEvidence/Heukgwan.txt) · [발동](HardFinalUltimateEvidence/Heukgwan-Intro.webp) · [접근](HardFinalUltimateEvidence/Heukgwan-Approach.webp) · [처형](HardFinalUltimateEvidence/Heukgwan-Execution.webp) · [결과](HardFinalUltimateEvidence/Heukgwan-Result.webp) |

세 보스 모두 `intro restored view=1 move=1 look=1` 뒤 첫 공격과 1회차를 기록했다. 범위 밖 입력과 승인 연타는 차단됐고, 바닥선과 키 안내는 이탈·컷 진입 때 숨었다. 실제 처리 결과의 시간과 골드·아이템은 저장 파일과 대조했다. 결과 캡처는 위젯 등장 초반 프레임이다.

잔열은 각 회차에 F, 패드 방향키 아래, 설정 API로 재지정한 K를 순서대로 사용했다. 실제 물리 장치는 이번 자동 실행에서 사용하지 않았다.

로그에서 `kind=1`은 찌르기, `kind=2`는 최종 처형이다. 최종 완료 함수에는 회차 인자가 없어 처형 완료 줄의 내부 찌르기 회차는 0으로 찍힌다. 실제 처형 회차는 같은 ID의 승인 줄에서 확인한다.

### 일반과 철산 회귀

- 잔열 일반 `Quest_0001`은 같은 맵에서 기존 GAS 사망·정산을 거쳐 보상 1,000골드를 지급했다. 최후 궁극기로 들어가지 않았다. [일반 출격 로그](HardFinalUltimateEvidence/Janyeol.txt)
- 철산 튜토리얼은 실제 입력으로 체력 0까지 전투했다. 일반 타격과 빗나간 무기 스킬 뒤 탈진을 유지했고, 실제 무기 스킬 명중 뒤 기존 사망 몽타주·결과 위젯·1,000골드 지급·확인 후 로비 복귀가 이어졌다. 최후 궁극기 카메라 로그가 발생하지 않았다. [튜토리얼 로그](HardFinalUltimateEvidence/Tutorial.txt) · [결과 캡처](HardFinalUltimateEvidence/Tutorial-Result.webp)

### 실패와 재출격

- 무적 없이 실행한 잔향 어려움에서 실제 대공명 피해로 플레이어가 사망했다. 실패 정산 골드와 아이템은 0이었고 로비로 돌아갔다. 이 실행은 유효한 처형 요청이 발급되기 전에 끝났다. [대공명 사망 로그](HardFinalUltimateEvidence/JanhyangNaturalDeath.txt)
- 별도 잔향 출격에서 실제 처형 컷이 시작된 뒤 테스트가 치명적인 GAS 피해를 넣었다. 사망으로 컷과 범위가 정리됐고, 방금 승인됐던 ID를 다시 보내도 실패가 유지됐다. [컷 도중 사망 로그](HardFinalUltimateEvidence/JanhyangCutDeath.txt)
- 프로세스 내 제한 시간을 75초로 줄여 실제 레이드 타이머가 컷 도중 만료되게 했다. 시간 초과가 컷을 취소하고 카메라와 조작을 돌려줬다. 지연된 완료 콜백은 실패를 바꾸지 못했다. [시간 초과 로그](HardFinalUltimateEvidence/JanhyangTimeUp.txt)
- 실제 처형 컷 도중 기존 `AbandonRaid()`를 호출했다. 컷·범위가 정리되고 보상 없이 로비로 돌아갔다. 직전에 승인됐던 ID를 넘겨도 포기 결과가 유지됐다. [포기 로그](HardFinalUltimateEvidence/JanhyangAbandon.txt)
- 사망·시간 초과·포기 검사 모두 로비에서 같은 어려움 퀘스트에 다시 출격했다. 새 런에서 플레이어 카메라와 조작이 정상이고 HUD에 이전 안내가 남지 않았으며, 새 기록 시계가 제한 시간 시계와 함께 진행했다. 새 보스에 이전 요청 ID를 전달해도 거부됐다.

## 남은 팀 검수

| 담당 | 확인할 항목 |
| --- | --- |
| 카메라·처형 | 보스별 네이티브 컷을 실연동했다. 이후 별도 Level Sequence로 넘길 경우 같은 승인 이벤트와 정상 종료 콜백을 사용한다. 흑관 근거리 캡처에는 몸체가 일부 구도를 가리는 경우가 있어 진입 방향별 샷과 양손·한손 몽타주 변형을 확인할 수 있다. |
| VFX·사운드 | 공통 바닥선과 기존 타격 효과·사운드 연결을 사용했다. 최종 범위 Niagara 에셋은 `CoreStabMarkerEffect / ExecutionMarkerEffect`에 연결한다. 발동의 보스별 색보정과 공통 경고 띠, 처형 대기의 별도 BGM 믹스는 이번 실연동에서 작업하지 않았다. 효과음의 청감과 타격음 프레임은 미검증이다. |
| 몬스터·기획 | 실제 패턴의 시작과 끝은 확인했다. 성공 자동화는 무적을 사용해 각 공격의 회피·퍼펙트 가드·패링 성립까지 수동 검증하지 않았다. 처형 대기·컷의 시간 포함 여부는 현재 기록 정책을 기준으로 유지했다. |

전체 원본 로그와 PNG는 로컬 `D:/Unproject/KnightValidation/FinalUltimateIntegration_20261126`에 있다. 이 보고서에 연결된 텍스트는 실제 로그 발췌이며, WEBP는 게임 캡처를 문서 크기에 맞게 압축한 사본이다.
