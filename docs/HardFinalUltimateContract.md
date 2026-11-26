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
| `AknightRaidGameMode::NotifyUltimateIntroFinished` | 발동 컷 담당이 **카메라와 플레이어 조작 복원을 마친 뒤** 호출 | `AknightMonsterCharacterBase* Boss`. 발동 컷을 시작한 보스 인스턴스 | 현재 런과 `Preparing` 상태를 확인해 보스의 내부 `StartFinalUltimate()`를 호출한다. `Active` 상태와 `Round=0`을 알린 뒤 GAS의 `Event.Monster.FinalUltimate`로 첫 공격을 시작한다. 재호출 시 `false`를 반환한다. |
| `StartFinalUltimateRound` → `AknightRaidGameMode::NotifyUltimateRoundChanged` | 보스 어빌리티가 실제 패턴 시작 단계에 진입한 직후 | 어빌리티는 `int32 Round`, 몬스터는 게임 모드에 `Boss, Round` | 게임 모드는 현재 보스·런·`Active`, 몬스터가 확정한 값과 이전 전달 값 다음의 양수를 확인하고 `OnUltimateRoundChanged(Boss, Round)`를 한 번 방송한다. 카메라·VFX는 회차를 여기에서 구독한다. |
| `FinishFinalUltimate()` | 잔향·흑관 어빌리티가 패턴을 끝냈을 때 | 없음 | 기존 다운 반응을 시작하고 다운 확인 후 `ExecutionReady`를 알린다. 상호작용 담당은 이 시점부터 처형 입력을 받을 수 있다. |
| `BeginFinalExecution` | 잔향·흑관은 처형 입력 확정 후. **잔열은 3회차 유효한 코어 찌르기에서 즉시** | `bool bSkipKnockdown = false`. 잔열 3회차는 `true` | `Executing`을 한 번 알린다. 잔열은 `Active`에서 직접 전환하여 다운 대기·추가 상호작용 없이 처형 컷을 요청한다. |
| `CompleteFinalExecution` | 처형 컷 담당이 **처형 컷씬 종료 후** 호출 | `AActor* Executor` | `Executing`에서 한 번만 `Finished`로 전환하고 정상 사망·클리어·정산을 이어간다. 이미 처형 컷이 끝났으므로 일반 토벌 카메라를 다시 시작하지 않는다. |

### 몬스터·카메라 연결 순서

1. 카메라 담당은 체력 0 전에 보스의 `OnFinalUltimateChanged`에 바인딩한다. `Preparing`으로 발동 컷을 시작하고, 입력 잠금과 카메라를 복원한 뒤 같은 보스로 `NotifyUltimateIntroFinished(Boss)`를 호출한다. 실패·포기 뒤의 콜백은 게임 모드가 거부한다.
2. 몬스터 담당은 실제 패턴 단계로 들어간 뒤 `Boss->StartFinalUltimateRound(Round)`를 호출한다. 잔열은 각 `BodyDrop` 시작에서 1·2·3을 보낸다. 잔향의 `Ascend`와 흑관의 `Absorb`는 각각 전체 패턴 시작인 1회차를 보낸다. 세부 공격 단계는 각 어빌리티의 기존 `OnStageChanged`를 사용한다.
3. 카메라·VFX의 회차 처리는 `GameMode.OnUltimateRoundChanged` 하나를 구독한다. 기존 보스의 `OnFinalUltimateChanged(Active, Round)`도 호환용으로 유지되므로 회차 연출에 두 이벤트를 함께 바인딩하면 중복된다.
4. 잔열 3회차에서 `ConfirmCoreStab()`이 성공하면 이미 `Executing`이다. 후속 처형 담당은 이 이벤트에서 컷을 시작하고, 컷을 끝낸 뒤 `CompleteFinalExecution(Executor)`를 호출한다.

`knight.Monster.FinalUltimate` 개발 미리보기는 실제 발동 컷 없이 이 콜백을 실행할 수 있다. 이번 단계의 게임 모드 연동은 실제 카메라·VFX 에셋이나 상호작용 조작의 연결과 별개다.

## 제한 시간과 결과 기록

기존에는 `GameState.GetElapsedRaidTime()` 하나로 HUD의 `GetRemainingRaidTime()`과 결과의 `ElapsedTime`을 계산했다. 시간 초과 자체는 게임 모드의 별도 `TimeLimitTimer`가 판정한다. 이제 `FinishRaid()`는 `GetRecordedRaidTime()`으로 결과 시간을 채운다. 제한 시간과 HUD 카운트다운은 기존 시계로 계속 진행한다.

게임 모드는 어려움 체력 0을 가로채는 시점에 기록 시계만 멈춘다. 발동 컷 대기와 `Active` 본편이 제외된다. 현재 재개 지점은 `ExecutionReady` 또는 잔열의 `Executing`으로 처음 넘어가는 순간이다. 처형 대기와 컷까지 제외하기로 하면 `HandleUltimatePhaseChanged()`의 재개 조건을 조정하면 된다. 포기·실패·클리어는 해당 시점의 기록을 확정하고, 다음 출격은 새 GameState에서 시작한다.

## 1단계 검증

- UE 5.8.4 Windows Development Editor 빌드 통과.
- `knight.FinalUltimateEntryCheck`로 격리 슬롯에서 잔열 일반 `Quest_0001`과 어려움 `Quest_Janyeol_Hard`에 로비를 거쳐 출격했다. 같은 `Stage_0001`에서 런 난이도가 구분됐고, 테스트가 GAS 피해 속성에 막타를 넣었을 때 일반은 사망·퀘스트 완료·골드 지급을 처리했다.
- 어려움에서는 체력 0과 무적을 유지했다. 게임 모드 함수 재호출 2회와 체력 0 이벤트 재전달을 모두 소비했다. 발동 신호는 로그에서 1회였고, 대기 중 공격 이벤트·클리어·보상은 없었다. 이 경로의 검사 21개가 모두 통과했다.
- 별도 격리 슬롯에서 기존 `knight.PlayableTutorialCheck`의 `LethalGroggy` 경로를 실행했다. 자동 입력으로 실제 강공격을 맞혀 철산을 체력 0·탈진으로 전환했고, 일반 타격과 빗나간 스킬 뒤 무기 스킬이 명중했을 때만 사망 연출·토벌 결과·로비 복귀까지 진행했다. 최후 궁극기 발동 신호는 발생하지 않았다.
- 이번 어려움 실행 확인은 잔열의 준비 상태까지다. 잔향·흑관 출격, 발동 컷, 실제 궁극기 전투와 3회차 처형 컷 재생은 미검증이다.

## 2단계 검증

- UE 5.8.4 Windows Development Editor 빌드와 `knight.FinalUltimateEntryCheck` 43개 검사를 통과했다. 잔열 일반의 사망·완료·골드 정산을 확인한 뒤 같은 맵에 어려움으로 출격했다.
- 격리 슬롯에서 GAS 피해와 카메라 종료 콜백을 주입했다. 콜백 전에는 공격이 시작되지 않았고, 같은 콜백을 다시 호출해도 궁극기 공격 이벤트는 한 번이었다. 0·중복·앞선 회차는 전달되지 않았다.
- 잔열 어빌리티를 테스트에서 부여해 실제 `BodyDrop`과 노심 노출을 기다렸다. 입력 UI 대신 범위 조건을 충족한 플레이어로 코어 찌르기 함수를 호출했다. 게임 모드는 1·2·3회차를 각 한 번 전달했고 3회차에 즉시 처형 상태가 됐다.
- 발동 대기와 본편 동안 결과 기록은 정지, HUD 남은 시간은 진행했다. 처형 진입에서 기록을 재개했고, 중도 포기 결과에 제외 시간이 더해지지 않았다. 재출격에서 새 기록 시계가 진행하고 이전 인스턴스의 종료 콜백이 거부됐다.
- 철산 튜토리얼의 `LethalGroggy` 회귀 검사에서 기존 탈진·무기 스킬 마무리·결과·로비 복귀가 통과했다.
- 실제 발동·처형 컷 재생, 회차 신호를 구독할 카메라·VFX 에셋, 잔향·흑관의 실행은 미검증이다.
