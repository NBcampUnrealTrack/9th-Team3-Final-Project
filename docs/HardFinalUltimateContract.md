# 어려움 최후 궁극기 연동 규약

실제 카메라·찌르기·처형 연결 위치와 실행 결과는 [5단계 실연동 보고서](HardFinalUltimateIntegrationReport.md)에 정리했다.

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
| `FinishFinalUltimate()` | 잔향·흑관 어빌리티가 패턴을 끝냈을 때 | 없음 | 기존 다운 반응을 시작하고 `ExecutionReady`를 알린다. 접근 창은 다운 자세가 준비된 신호까지 닫혀 있다. |
| `BeginFinalExecution` | 잔향·흑관은 처형 입력 확정 후. **잔열은 3회차 유효한 코어 찌르기에서 즉시** | `bool bSkipKnockdown = false`. 잔열 3회차는 `true` | `Executing`을 한 번 알린다. 잔열은 `Active`에서 직접 전환하여 다운 대기·추가 상호작용 없이 처형 컷을 요청한다. |
| `AknightRaidGameMode::NotifyUltimateExecutionFinished` | 처형 컷 담당이 **최종 처형 컷의 정상 종료 이벤트**에서 카메라와 입력을 복원한 직후 호출 | `AknightMonsterCharacterBase* Boss`, `FGuid RequestId`. 해당 컷을 시작한 요청에서 받은 두 값 | 현재 런·보스·`Executing` 상태와 요청 ID를 검사한다. 승인하면 ID를 소비한 뒤 보스를 `Finished`로 전환하고 기존 사망·정산 경로를 호출한다. 반복·오래된 호출은 `false`를 반환한다. |

### 몬스터·카메라 연결 순서

1. 카메라 담당은 체력 0 전에 보스의 `OnFinalUltimateChanged`에 바인딩한다. `Preparing`으로 발동 컷을 시작하고, 입력 잠금과 카메라를 복원한 뒤 같은 보스로 `NotifyUltimateIntroFinished(Boss)`를 호출한다. 실패·포기 뒤의 콜백은 게임 모드가 거부한다.
2. 몬스터 담당은 실제 패턴 단계로 들어간 뒤 `Boss->StartFinalUltimateRound(Round)`를 호출한다. 잔열은 각 `BodyDrop` 시작에서 1·2·3을 보낸다. 잔향의 `Ascend`와 흑관의 `Absorb`는 각각 전체 패턴 시작인 1회차를 보낸다. 세부 공격 단계는 각 어빌리티의 기존 `OnStageChanged`를 사용한다.
3. 카메라·VFX의 회차 처리는 `GameMode.OnUltimateRoundChanged` 하나를 구독한다. 기존 보스의 `OnFinalUltimateChanged(Active, Round)`도 호환용으로 유지되므로 회차 연출에 두 이벤트를 함께 바인딩하면 중복된다.
4. 찌르기·처형 컷은 아래 `GameMode.OnUltimateInteractionRequested`에서 시작한다. 잔열 3회차의 요청에도 이미 `Executing`이므로 `BeginFinalExecution()`을 다시 호출하지 않는다.

`knight.Monster.FinalUltimate` 개발 미리보기는 컷 없이 발동 경로를 점검할 수 있다. 실제 어려움 출격은 `BP_Knight`의 `FinalUltimateCamera`가 준비 신호에서 발동 컷을 재생한다.

## 3단계 상호작용 호출 순서

| 함수 또는 신호 | 호출 담당과 정확한 시점 | 인자 | 수신 후 동작 |
| --- | --- | --- | --- |
| `NotifyUltimateDownReady` | 잔향·흑관의 다운 몽타주가 바닥 대기 자세에 도달한 순간. 현재 게임 모드는 기존 다운 어빌리티의 `Loop` 진입을 읽어 호출한다. | `Boss`, `Round` | 현재 런·보스와 다운 태그를 확인한다. 이후 범위 안에서 처형을 받을 수 있다. 커스텀 몽타주를 연결할 경우에도 같은 자세에서 이 함수를 호출한다. |
| `GetAvailableUltimateInteraction` | HUD 갱신, 범위 표시 이펙트 갱신 또는 실제 `IA_Interact` 시작 시점 | `APawn* Player` | 상태·승인 중 여부·현재 조작 가능 여부·높이와 거리를 함께 확인한다. 잔열 노심은 기존 550cm, 다운 처형은 `max(250, TargetRadius) + UltimateExecutionReachMargin`이다. 기본 여유는 350cm다. `None`일 때 안내와 범위 표식을 내린다. |
| `TryRequestUltimateInteraction` | 기존 `InputTag.Interact` 어빌리티가 비용을 승인한 직후 | `APawn* Player` | 같은 범위와 상태를 재검사한다. 잔열 1·2회차는 다음 완료 신호를 기다린다. 잔열 3회차는 노심 확정의 기존 직접 처형 분기로 전환한다. 다운 승인도 즉시 `Executing`으로 전환한다. |
| `OnUltimateInteractionRequested` | 게임 모드가 승인과 중복 차단을 설정한 직후, 연출 담당이 구독 | `Boss`, `Round`, `EknightUltimateInteraction Interaction`, `FGuid RequestId` | `CoreStab`이면 찌르기 컷, `Execution`이면 최종 처형 컷을 시작한다. 잔열 3회차 HUD는 `찌르기`로 표시하고 컷 요청은 `Execution`으로 보낸다. 다른 보스는 `처형`으로 표시한다. |
| `NotifyUltimateCoreStabFinished` | 잔열 1·2회차 찌르기 컷이 끝나고 조작을 복원한 직후 | 요청에서 받은 `Boss`, `Round`, `RequestId` | 일치하는 요청을 한 번 소비한다. 입력 시 승인된 기존 노심 처리로 밀쳐내기를 실행하고, 기존 어빌리티가 밀쳐내기 종료 후 다음 회차를 시작한다. 컷이 플레이어 위치를 바꿔도 승인 토큰은 그대로 유효하다. |

HUD는 현재 `IA_Interact` 매핑을 읽고 기존 장치 전환과 키 변경 이벤트를 사용한다. `IMC_Knight_Combat`에 패드 방향키 아래를 추가했으며, 키보드의 기존 재설정 항목은 유지한다. 범위 표시 효과는 준비된 에셋에서 위 조회를 사용할 수 있다.

## 4단계 최종 처형과 결과 처리

1. 연출 담당은 `GameMode.OnUltimateInteractionRequested(Boss, Round, Interaction, RequestId)`를 구독한다. 재생 인스턴스마다 요청에서 받은 보스와 ID를 함께 보관한다.
2. 잔열 1·2회차의 `CoreStab` 컷이 끝나면 조작을 복원한 뒤 `NotifyUltimateCoreStabFinished(Boss, Round, RequestId)`를 호출한다. 기존 밀쳐내기가 끝나면 다음 회차가 시작된다.
3. 잔열 3회차와 잔향·흑관의 `Execution` 요청으로 시작한 컷의 **정상 종료**에서 카메라와 입력을 복원한 직후 `NotifyUltimateExecutionFinished(Boss, RequestId)`를 호출한다. Level Sequence는 해당 플레이어의 `OnFinished`, 몽타주는 해당 몽타주의 종료 이벤트에서 `bInterrupted == false`인 경우를 사용한다. 취소·중단·맵 정리 경로에서는 연출 자원과 입력만 정리한다. 종료 이벤트에는 그 재생 인스턴스에 저장된 요청 값을 사용한다.
4. 게임 모드는 승인한 플레이어를 처치 주체로 사용한다. 보스 내부의 `CompleteFinalExecution()`이 `Finished`를 확정한 뒤 기존 사망 이벤트를 발행한다. 이 이벤트로 결과 화면과 기존 슬롯 정산을 한 번 실행하며, 추가 일반 토벌 카메라는 시작하지 않는다.
5. 플레이어 사망·시간 초과·포기가 먼저 결과로 확정되면 두 종류의 요청 ID와 상호작용 상태를 정리한다. 해당 요청의 늦은 종료 콜백과 이전 출격의 ID는 `false`를 반환한다. 재출격에는 새 런 ID와 기록 시계를 사용한다.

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

## 3단계 검증

- UE 5.8.4 Windows Development Editor 빌드 통과. 일반·어려움 잔열 65개, 어려움 잔향 25개, 어려움 흑관 25개 검사를 각각 격리 슬롯에서 통과했다.
- 입력은 물리 장치 대신 `APlayerController::InputKey`를 통해 실제 Enhanced Input과 `GA_Knight_Interact`로 주입했다. 표시 장치는 Slate 입력 경로에서 전환했고, 노심·다운 범위 진입과 이탈은 플레이어 위치를 옮겨 재현했다.
- 잔열의 실제 어빌리티가 세 회차의 노심을 열었다. `F`, 패드 방향키 아래, 기존 설정 API로 재지정한 `K`를 순서대로 사용했다. 범위 이탈·재진입, 범위 밖 입력 차단, 승인 직후 숨김, 연타 차단, 토큰이 틀린 컷 종료 거부, 3회차 즉시 처형 요청, 재출격 시 초기화가 통과했다. 발동 컷 종료와 1·2회차 찌르기 컷 종료는 테스트 콜백이다.
- 잔향과 흑관은 어려움으로 출격한 뒤 테스트가 궁극기 종료를 호출해 실제 다운 반응을 시작했다. 두 보스 모두 별도의 다운 준비 신호 주입 없이 실제 몽타주의 `Loop`에서 처형을 열었다. 각각 `F`와 패드 방향키 아래로 승인했고, 최종 처형 요청만으로 클리어 또는 보상이 발생하지 않음을 확인했다.
- 연출 담당의 실제 찌르기·처형 컷, 물리 입력 장치, 연결된 범위 표시 VFX의 화면은 미검증이다.

## 4단계 검증

- UE 5.8.4 Windows Development Editor 빌드 통과. `knight.FinalUltimateEntryCheck`를 별도 사용자 디렉터리와 세이브 네임스페이스에서 실행했다.
- 잔열 76개 검사 통과. 일반 사망과 정산을 거쳐 어려움으로 출격했다. 어려움의 실제 노심 패턴에서 1·2회차 완료가 다음 패턴을 열었으며, 보상·퀘스트 완료·결과 이벤트는 발생하지 않았다. 3회차는 다운 대기 없이 처형을 요청했다. 재출격의 새 보스에게 이전 ID를 넘겨도 거부됐고, 안내와 기록 시계가 초기 상태였다.
- 잔향·흑관 각 34개 검사 통과. 발동 컷 종료와 궁극기 패턴 종료를 개발 신호로 보냈고, 다운 몽타주의 실제 `Loop`에서 상호작용이 열렸다. 세 보스 모두 승인만으로 정산하지 않았으며, 올바른 처형 종료 ID를 받은 뒤에 결과 위젯 하나가 열렸다. 기존 기록 시계와 결과 시간이 일치했고, 골드·아이템은 결과와 같은 수량으로 저장 파일에 한 번 반영됐다.
- 빈 ID, 다른 ID, 잘못된 종류의 콜백과 중복 완료가 거부됐다. 보스 사망 중 들어오는 재진입 실패와 이후 중복 사망·목표 완료 신호도 확정된 성공을 바꾸지 못했다.
- 잔향 어려움에서 플레이어 사망 28개, 시간 초과 27개, 포기 27개 검사가 통과했다. 각각 실제 GAS 사망, 프로세스에서만 24초로 줄인 기존 레이드 제한 시간, 기존 포기 함수로 실패를 확정했다. 같은 보스와 유효했던 ID를 바로 다시 전달해도 실패 사유가 유지됐으며 골드·아이템·클리어 횟수는 늘지 않았다.
- 카메라·처형 담당의 실제 컷씬은 미검증이다. 상호작용은 Enhanced Input에 테스트 입력을 보냈고, 컷씬 종료는 위 규약과 같은 함수에 개발 콜백을 보냈다.
- 빌드와 실행 로그는 `D:/Unproject/KnightValidation/FinalUltimateSettlement_20261126`의 `Build.log`와 각 `Raid_*/Game.log`에 있다.
