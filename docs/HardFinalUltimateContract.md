# 어려움 최후 궁극기 연동 규약

## 출격 난이도와 체력 0

`UKnightGameFlowSubsystem::RequestStartQuest()`가 카탈로그에서 실제 선택 퀘스트를 검증한다. `BeginTravel()`은 그 퀘스트의 ID, 난이도, 스테이지, 보스 ID와 슬롯 ID를 `UknightRaidSubsystem::BeginRun()`에 넘긴다. 준비 분기는 여기 저장된 현재 `FKnightQuestRunContext`를 조회한다. 일반과 어려움은 맵과 보스 에셋을 공유할 수 있다.

`UknightCoreAttributeSet::PostGameplayEffectExecute()`가 피해를 체력에 반영하고 0에 도달하면 `OnOutOfHealth`를 보낸다. 레이드 몬스터는 `HandleOutOfHealth()`에서 사망 직전 게임 모드에 신호를 전달한다. 현재 어려움 퀘스트의 등록 대상 보스라면 체력 0에서 `Preparing`으로 전환한다. 이번 런에 퀘스트 문맥이 없는 직접 플레이, 일반 퀘스트와 레이드가 시작되기 전에는 기존 사망 경로를 사용한다. 철산은 별도 튜토리얼 게임 모드와 전용 컴포넌트에서 탈진과 무기 스킬 마무리를 처리한다.

기존 레이드의 `Die()` → `OnMonsterDefeated` → `HandleMonsterDefeated()` → `FinishRaid()` → `RecordResult()` 순서를 유지한다. `ProgressionSubsystem`이 기록을 받아 같은 런의 퀘스트와 슬롯을 기준으로 정산한다. 어려움 준비 중에는 같은 보스의 반복 체력 0을 소비하고, 레이드 성공 요청도 보류한다.

## 함수와 이벤트

| 함수 또는 신호 | 호출 담당과 시점 | 인자 | 수신 후 동작 |
| --- | --- | --- | --- |
| `AknightRaidGameMode::TryHandleBossLethalDamage` | 보스의 `HandleOutOfHealth()`에서 `Die()` 직전 | `AknightMonsterCharacterBase* Boss` | 어려움 런의 진행 중인 등록 대상 보스가 체력 0이면 준비한다. 처리 중인 보스의 반복 신호에도 `true`를 반환한다. `false`는 호출자가 기존 사망 처리를 계속한다는 뜻이다. |
| `OnFinalUltimateChanged`의 `Preparing` | 보스가 상태를 먼저 확정하고 일반 AI·공격·이동·피격 반응을 정리한 뒤 한 번 발행 | `Monster`, `Preparing`, `0` | 카메라 담당은 이 신호에서 발동 컷을 시작한다. 준비 중에는 보스가 체력 0과 무적을 유지한다. |
| `AknightMonsterCharacterBase::StartFinalUltimate()` | 발동 컷 담당이 **카메라와 플레이어 조작 복원을 마친 뒤** 호출 | 없음. 발동 컷을 시작한 같은 보스 인스턴스에서 호출 | `Preparing` → `Active`. `OnFinalUltimateChanged(Monster, Active, 0)`을 알린 뒤 GAS의 `Event.Monster.FinalUltimate`를 같은 보스에 보내 공격을 시작한다. 같은 콜백의 재호출은 거부한다. |
| `StartFinalUltimateRound` | 보스 어빌리티가 라운드를 시작할 때 | `int32 Round` | 현재 라운드의 바로 다음 양수만 받아 `OnFinalUltimateChanged(Monster, Active, Round)`에 전달한다. 기존 잔열 라운드에서 사용한다. |
| `FinishFinalUltimate()` | 잔향·흑관 어빌리티가 패턴을 끝냈을 때 | 없음 | 기존 다운 반응을 시작하고 다운 확인 후 `ExecutionReady`를 알린다. 상호작용 담당은 이 시점부터 처형 입력을 받을 수 있다. |
| `BeginFinalExecution` | 잔향·흑관은 처형 입력 확정 후. **잔열은 3회차 유효한 코어 찌르기에서 즉시** | `bool bSkipKnockdown = false`. 잔열 3회차는 `true` | `Executing`을 한 번 알린다. 잔열은 `Active`에서 직접 전환하여 다운 대기·추가 상호작용 없이 처형 컷을 요청한다. |
| `CompleteFinalExecution` | 처형 컷 담당이 **처형 컷씬 종료 후** 호출 | `AActor* Executor` | `Executing`에서 한 번만 `Finished`로 전환하고 정상 사망·클리어·정산을 이어간다. 이미 처형 컷이 끝났으므로 일반 토벌 카메라를 다시 시작하지 않는다. |

컷씬 담당은 대상 보스의 이벤트에 체력 0 도달 전에 바인딩하고, 종료 콜백은 처음 이벤트를 보낸 보스 인스턴스에 전달한다. 실패·포기·맵 이동으로 종료된 레이드의 콜백은 같은 보스를 다시 활성화하거나 클리어할 수 없다.

이번 단계에서 발동·처형 카메라, 상호작용 UI와 추가 타이머의 연결은 후속 작업이다. 연결 전에는 어려움이 `Preparing`에서 콜백을 기다린다.

## 1단계 검증

- UE 5.8.4 Windows Development Editor 빌드 통과.
- `knight.FinalUltimateEntryCheck`로 격리 슬롯에서 잔열 일반 `Quest_0001`과 어려움 `Quest_Janyeol_Hard`에 로비를 거쳐 출격했다. 같은 `Stage_0001`에서 런 난이도가 구분됐고, 테스트가 GAS 피해 속성에 막타를 넣었을 때 일반은 사망·퀘스트 완료·골드 지급을 처리했다.
- 어려움에서는 체력 0과 무적을 유지했다. 게임 모드 함수 재호출 2회와 체력 0 이벤트 재전달을 모두 소비했다. 발동 신호는 로그에서 1회였고, 대기 중 공격 이벤트·클리어·보상은 없었다. 이 경로의 검사 21개가 모두 통과했다.
- 별도 격리 슬롯에서 기존 `knight.PlayableTutorialCheck`의 `LethalGroggy` 경로를 실행했다. 자동 입력으로 실제 강공격을 맞혀 철산을 체력 0·탈진으로 전환했고, 일반 타격과 빗나간 스킬 뒤 무기 스킬이 명중했을 때만 사망 연출·토벌 결과·로비 복귀까지 진행했다. 최후 궁극기 발동 신호는 발생하지 않았다.
- 이번 어려움 실행 확인은 잔열의 준비 상태까지다. 잔향·흑관 출격, 발동 컷, 실제 궁극기 전투와 3회차 처형 컷 재생은 미검증이다.
