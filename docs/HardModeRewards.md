# 어려움 모드와 보상 (2026-11-17)

작업 기준: main, `9e766c5c082c67c4a37eafe1ce82ca3686cdc9b4`, UE 5.8.4. 사용자 세이브 대신 별도 UserDir와 `HardRewardsTest*` 저장 네임스페이스 사용. 패키징·커밋·푸시 없음.

## 퀘스트와 전투

| 보스 | 일반 ID | 어려움 ID | 공유 스테이지 / 맵 |
|---|---|---|---|
| 잔열 | Quest_0001 | Quest_Janyeol_Hard | Stage_0001 / L_Raid01 |
| 잔향 | Quest_0002 | Quest_Janhyang_Hard | Stage_0002 / L_Raid02 |
| 흑관 | Quest_0003 | Quest_Heukgwan_Hard | Stage_0003 / L_Raid03 |

기존 어려움 에셋 3개를 활성화했다. 잔향 어려움의 누락된 StageId/BossDefinition을 일반과 연결했다. 일반과 같은 선행 퀘스트 및 스테이지 접근 검사를 거친다(잔향은 Quest_0001, 흑관은 Quest_0002). 튜토리얼·정비·첫 잔열 **일반** 클리어 기반 소켓 접근 검사는 변경하지 않았다.

보스의 기존 능력치 초기화 효과가 적용된 뒤 해당 런의 보스 인스턴스에만 MaxHealth, Health, AttackPower를 1.5배 적용한다. 기존 `bAbilitySystemInitialized` 가드 안에서 한 번만 실행한다. 실행 확인에서 잔열 AttackPower가 0이고 공격별 고정 피해를 사용하는 것을 확인하여, 공통 DamageExecution의 BaseDamage 항에도 해당 보스의 인스턴스 배율을 적용했다. 따라서 계산은 `BaseDamage × 1.5 + (이미 배율이 적용된 AttackPower) × MotionValue`이며 최종 결과에 배율을 다시 곱하지 않는다. 일반 데이터, 클래스, 맵, 메시, 어빌리티/패턴, 재생 속도는 변경하지 않는다. 별도 상태이상 효과의 고정 주기 피해는 수정하지 않는다.

## 소켓 배정

기존 소켓 데이터에는 보스 귀속 정보가 없었다. 실제 효과를 확인하여 아래와 같이 신규 배정했다. 경로 접두사는 `/Game/Knight/Items/Sockets/`이다.

| 어려움 | 소켓 에셋 | 실제 이름 / 효과 |
|---|---|---|
| 잔열 | DA_Socket_AttackEfficiency | 공격 효율 모듈 / 공격 스태미너 소모 -10% |
| 잔열 | DA_Socket_FullPower | 완전 출력 모듈 / 최대 체력일 때 공격력 +10% |
| 잔향 | DA_Socket_CoolantCycle | 냉각 순환 모듈 / 스태미너 회복 +10% |
| 잔향 | DA_Socket_ChargeAssist | 충전 보조 모듈 / 수리키트 충전 퍼펙트 가드 필요 횟수 -1 |
| 흑관 | DA_Socket_LoadReinforce | 적재 보강 모듈 / 적재 한도 +20% |
| 흑관 | DA_Socket_RepairExpansion | 수리 확장 모듈 / 수리키트 최대 보유량 +1 |

`UKnightQuestDefinition::HardSocketRewardPool`에서 변경 가능하다. 각 어려움의 서로 다른 2종 중 `RandHelper(2)`로 하나만 선택한다(각 50%, 매 클리어 1개). 개별 풀 크기/중복과 활성 어려움 간 중복을 출격·정산에서 검증하며, 전체 소켓 풀로 대체 추첨하지 않는다. 현재 6종을 중복·누락 없이 배정했다.

소켓은 기존 `ItemCounts[PrimaryAssetId]` 수량에 합산된다. 중복 획득은 소모나 자동 장착 없이 보유 수량 +1이며, 기존 동일 소켓 중복 장착 제한은 유지한다. 충전 보조의 옛 `EffectValue=0.2`는 현재 게임플레이에서 사용하지 않고 장착 개수만큼 필요 횟수를 줄이는 기존 동작을 유지한다.

## 소재 보상

아래 표는 세 보스 모두의 기존 보상 수치를 그대로 사용한다. 유일하게 없던 **어려움 기본 가죽·뼈**는 사용자 승인에 따라 일반의 수량을 재사용했다. 수량 범위 내에서는 기존 RandRange 규칙을 사용하고 보상 행마다 독립 추첨한다.

| 소재 접미 ID / 명칭 | 일반 | 어려움 |
|---|---|---|
| Hide / 가죽 | 2~4개, 100% | 2~4개, 100% |
| Bone / 뼈 | 1~3개, 100% | 1~3개, 100% |
| ReinforcedHide / 강화된 가죽 | 1~2개, 75% | 2~3개, 100% |
| ReinforcedBone / 강화된 뼈 | 1개, 25% | 1~2개, 100% |
| HardenedMarrow / 경화 골수 | 미지급 | 1개, 30% |
| Essence / 정수 | 미지급 | 1개, 15% |

각 소재의 실제 경로는 `/Game/Knight/Items/Materials/{Boss}/DA_Material_{Boss}_{Suffix}`이며 보유 ID는 `Item:DA_Material_{Boss}_{Suffix}`다. Boss는 Janyeol(잔열), Janhyang(잔향), Heukgwan(흑관). 파일명과 실제 표시명이 다른 소재도 있으므로 아래 실제 표시명을 기준으로 보고한다. SourceMonster 참조를 확인했으며, ReinforcedHide/Bone은 `bHardModeExclusive=false`, HardenedMarrow/Essence는 `true`인 별도 소재다.

| 기존 ID 접미사 | 잔열의 실제 표시명 | 잔향의 실제 표시명 | 흑관의 실제 표시명 |
|---|---|---|---|
| Hide | 잔열의 가죽 | 잔향의 날개막 | 흑관의 비늘 |
| Bone | 잔열의 뼈 | 잔향의 뼈 | 흑관의 뼈 |
| ReinforcedHide | 잔열의 강화된 가죽 | 잔향의 강화된 날개막 | 흑관의 강화된 비늘 |
| ReinforcedBone | 잔열의 강화된 뼈 | 잔향의 강화된 뼈 | 흑관의 강화된 뼈 |
| HardenedMarrow | 잔열의 경화 골수 | 잔향의 경화 골수 | 흑관의 경화 골수 |
| Essence | 잔열의 정수 | 잔향의 정수 | 흑관의 정수 |
| IgnitionOrgan | 잔열의 발화기관 | 잔향의 공명기관 | 흑관의 역린 |
| Tailbone | 잔열의 꼬리뼈 | 잔향의 꼬리뼈 | 흑관의 꼬리뼈 |

기존 사용처도 확인했다. 잔열·잔향의 기본 소재는 몸통/팔/다리/무기 등에, 강화된 가죽/날개막은 머리 A/B, 강화된 뼈는 다리 B에 사용된다. 경화 골수는 팔 B(1), 몸통 B(2), 정수는 머리 B(1), 다리 B(1)에 사용된다. 발화기관/공명기관은 무기, 꼬리뼈는 팔 계열에 사용된다. 흑관은 현재 몸통·머리·무기 레시피가 연결돼 있고, 강화된 뼈·경화 골수·정수·꼬리뼈의 제작 레시피 사용처는 현재 데이터에서 찾지 못했다. 이 사용처를 임의로 추가하지 않았다. 기존 강화 비용의 소재 참조도 변경하지 않았다.

## 부위 파괴와 정산

| 보스 | 기관/역린 1개, 100% 조건 | 꼬리뼈 1개, 100% 조건 |
|---|---|---|
| 잔열 | Monster.Part.Janyeol.Head → 잔열의 발화기관 | Monster.Part.Janyeol.Tail |
| 잔향 | **Monster.Part.Janhyang.Chest → 잔향의 공명기관** | Monster.Part.Janhyang.Tail |
| 흑관 | Monster.Part.Heukgwan.Head → 흑관의 역린 | Monster.Part.Heukgwan.Tail |

일반·어려움 모두 위 조건으로 **정상 클리어할 때만** 기본 보상에 더한다. 잔향 머리는 실제로 파괴 불가이므로 기존 가슴 연결을 유지했다. 흑관 어려움의 누락 태그는 일반의 실제 머리·꼬리 연결로 보완했다. 몬스터 파괴 이벤트를 GameMode가 확인하여 태그를 한 번만 기록하는 기존 경로를 사용한다.

클리어 소재와 소켓 추첨은 Progression의 기존 단일 정산에서 이루어진다. RunId 지급 기록을 검사한 뒤 보상을 계획·수량 합산하고 기존 저장 경로로 기록한다. 기체 파괴나 시간 초과 시 실제로 파괴한 부위의 보상과 보스 체력 감소율에 비례한 골드를 지급한다. 골드는 해당 난이도의 클리어 골드에 감소율을 곱해 정수로 반올림한다. 클리어 전용 소재·소켓과 최초 토벌 보상은 성공 때 지급한다. 임무를 포기하면 보상이 없다. `FknightRaidResult`의 `ClearRewardsEarned` / `PartBreakRewardsEarned`는 표시용 구분이며, 실제 인벤토리는 기존 `Rewards` 합산과 동일하다. 결과 창에는 ‘클리어 보상’과 ‘부위 파괴 보너스’를 구분하고, 기존 보상 스크롤을 사용한다.

`show me the money`는 기존 돈 999,999와 소재 각 99개에 모든 소켓 각 1개를 더한다. 인벤토리 갱신·저장 통지를 한 번 실행한다. 퀘스트 완료나 장착 상태는 변경하지 않는다.

## 검증 기록

로그/캡처 루트: `D:/Unproject/KnightValidation/HardRewards_20261117_161532`.

- `Build1.log`: UE 5.8.4 `knightEditor Win64 Development` 빌드/링크 성공, exit 0. 정상 Unity/AdaptiveUnity 구성 유지.
- `AssetApply.log`: 기존 어려움 DataAsset 3개 저장 성공. 새 BP 위젯은 만들지 않음.
- `Rewards.log` / `Rewards.txt`: 일반·어려움 각 보스당 100회, 총 600회 클리어 정산 API 검사. 38 assertions / 0 failures. 매 어려움 1개, 풀 밖 지급 없음, 소재 범위/확정 지급, 부위별 지급, 실패·포기, 중복 결과 통지 차단, 실제 치트 명령을 확인했다.
- 표본 소켓 지급 횟수: 잔열 공격 효율44/완전 출력56, 잔향 충전 보조51/냉각 순환49, 흑관 수리 확장46/적재 보강54. 50%는 코드의 균등 2종 추첨 규칙이며, 표본 빈도와 구분한다.
- `Restore.log` / `Restore.txt`: 새 프로세스로 저장 슬롯을 불러와 소켓 6종 수량, 돈, 612개 결과 영수증이 정확하게 유지됨. 10 assertions / 0 failures.
- `Build4.log`: 최종 Editor 빌드/링크 성공, exit 0. `Build3.log`의 검증 코드 지역 변수 이름 충돌(C4456)은 수정했다.
- `DamageMath.log`, `DamageMath/`: 기존 `Knight.Combat.DamageMath` 자동화 성공, exit 0.
- `Combat3/Combat.log`, `Combat3/Combat.txt`: 실제 MainMenu → RequestStartQuest → L_Raid01/02/03 → 로비 이동을 보스마다 일반·어려움·어려움 재도전으로 총 9회 실행. 84 assertions / 0 failures, exit 0. 실제 부위 피해를 두 번 호출해 중복 기록을 차단하고, 테스트용 GAS 치명 피해로 **실제 보스 사망 → GameMode 정산** 경로를 실행했다. 일반은 부위 파괴 후 포기, 어려움 첫 회는 클리어, 재도전은 부위 파괴 후 패배를 호출했다. 패배/포기는 인벤토리·돈 불변을 확인했다.

| 실제 맵 보스 | 일반 최대 체력 | 어려움 / 재도전 최대 체력 | 동일 GAS 고정 피해 입력의 결과(일반 → 어려움 / 재도전) | 이동 속도(동일) |
|---|---:|---:|---|---:|
| 잔열 | 8,500 | 12,750 / 12,750 | 100 → 150 / 150 | 800 |
| 잔향 | 6,000 | 9,000 / 9,000 | 100 → 150 / 150 | 1,200 |
| 흑관 | 9,000 | 13,500 / 13,500 | 100 → 150 / 150 | 450 |

세 보스의 AttackPower 기본값은 0이었다. 위 피해 비교는 보스 자신의 ASC를 소스로 한 동일 GAS 피해 입력을 사용한 제어 검사이며, 수동 근접 타격이나 모든 패턴을 실전 플레이한 검사가 아니다. 클래스 경로도 일반·어려움·재도전에서 동일함을 확인했다. 초기 검증 도구는 맵 언로드 후 UClass 포인터 주소를 비교하여 잘못 실패했으므로, 안정적인 클래스 경로 비교로 수정했다.

- `Combat3/HardResult_0.png`, `HardResult_1.png`, `HardResult_2.png`: 잔열·잔향·흑관의 실제 1920×1080 결과 화면, 기본 보상 표시.
- `Combat3/HardResultParts_0.png`, `HardResultParts_1.png`, `HardResultParts_2.png`: 같은 위젯의 보상 스크롤을 이동하여 지급 소켓과 ‘부위 파괴 보너스’, 발화기관/공명기관/역린 표시를 확인했다. 스크롤 이동은 검증 도구의 위젯 API 호출이다.
- `Protected.before.json` / `Protected.after.json`: 기존 사용자 세이브·GameUserSettings 49개 SHA-256 동일. 새 저장 파일은 격리 경로에만 생성됐다.
- `git diff --check`: 통과. 정상 몬스터·소재·소켓 원본, 공유 맵·레이드, 레시피 에셋은 변경하지 않았다.

빌드 명령:

```powershell
& D:/Unreal/UE_5.8/Engine/Build/BatchFiles/Build.bat knightEditor Win64 Development D:/Unproject/knight/knight.uproject -WaitMutex -NoHotReloadFromIDE
```

실행 검증 명령의 핵심 옵션: `-game -RenderOffscreen -unattended -UserDir=<로그 루트>/HardRewardsTest -KnightSaveTestNamespace=HardRewardsTestCombat3 -HardRewardsOut=<로그 루트>/Combat3 -ExecCmds="r.SetRes 1920x1080w,knight.HardRewardsCheck Combat"`. `Rewards`와 `Restore` 모드는 같은 네임스페이스로 별도 프로세스에서 실행한다. 동일 테스트 슬롯에 다시 Seed하지 말고 새 네임스페이스를 사용한다.

남은 미검증: 물리 마우스/키보드/패드 조작, 보스 모든 공격 패턴의 장시간 수동 전투, 완성 패키지, 기존 튜토리얼 전체 통합 검사 재실행. 이번에는 관련 기존 검사들의 ‘어려움 미완성’ 기대값만 준비 완료 상태에 맞췄다. 초기 `Combat.log`는 포기 직후 결과가 비워지는 검증 도구 대기 문제로 중단했고, 최종 근거는 `Combat3`다. 엔진의 기존 Toolset Python 초기화 오류와 플러그인 의존성 경고는 로그에 남지만 최종 빌드와 위 검증은 정상 완료됐다.

검사 도구는 `WITH_EDITOR` 및 명시적인 테스트 UserDir/저장 네임스페이스 가드 안에서만 작동한다. 정상 완료 기록을 넣는 검사는 API 정산 검사이고, 별도 Combat 검사는 실제 출격·맵 이동·부위 파괴 이벤트·보스 사망 경로를 호출한다. 물리 입력을 사용한 수동 전투와 패키징 환경 검증은 이번에 수행하지 않는다.

## 변경 파일

- `Content/Knight/Data/Quests/DA_Quest_Janyeol_Hard.uasset`
- `Content/Knight/Data/Quests/DA_Quest_Janhyang_Hard.uasset`
- `Content/Knight/Data/Quests/DA_Quest_Heukgwan_Hard.uasset`
- `Source/knight/Quest/KnightQuestData.h/.cpp`: 데이터 풀/검증/어려움 출격 허용
- `Source/knight/Monster/knightMonsterCharacterBase.h/.cpp`: 보스 인스턴스 능력치 배율
- `Source/knight/AbilitySystem/Executions/knightDamageExecution.cpp`: 기존 고정 피해 공격에도 배율을 한 번 적용
- `Source/knight/Progression/knightProgressionSubsystem.h/.cpp`: 단일 소켓 추첨·정산 구분·치트 지급
- `Source/knight/Raid/knightRaidTypes.h`: 표시용 보상 구분
- `Source/knight/Cheats/KnightCheatSubsystem.cpp`: 소켓 지급 피드백
- `Source/knight/Menu/UI/KnightQuestMenuWidget.cpp`: 퀘스트의 보스별 소켓 보상 표시
- `Source/knightUI/Screens/knightRaidResultScreen.cpp`: 기본/부위 보상 구분
- `Source/knightDev/Private/knightHardRewardsCheck.cpp`: 격리 검증 도구
- `Source/knightDev/Private/knightCheatCheck.cpp`: 기존 치트 검사 기대값 갱신
- `Source/knightDev/Private/knightTutorialIntegrationCheck.cpp`: 준비 완료된 흑관 어려움 선택 기대값 갱신
- `Source/knightDev/Private/knightPreIntegrationCleanupCheck.cpp`, `knightRaid03MapCheck.cpp`: 같은 어려움 준비 상태 기대값 갱신
- `Tools/Editor/configure_hard_rewards.py`: 에셋 설정 재현 도구
- `docs/HardModeRewards.md`: 실제 데이터·구현·검증 기록
