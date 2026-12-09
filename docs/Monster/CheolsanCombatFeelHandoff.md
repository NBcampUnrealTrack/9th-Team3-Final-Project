# 철산 전투 자연스러움 개선 인계 (2026-12-09)

철산 보스전 플레이 영상(`철산 분석.mp4`, 3분 25초)에 "어색하다", "퀄리티가 낮다"는 피드백을 받았다.
이 문서는 원인과 작업 순서를 정리한 것이다. 수치는 12/09 기준 에셋에서 직접 읽은 값이다.

## 범위와 제약

- 대상은 철산(`Content/Knight/Creatures/Minotaur`, 표시 이름 `철산`) 하나다. 다른 보스에 영향이 가면 안 된다.
- **바꾸지 않는다:** 외형, UI, 튜토리얼 흐름, 배경, 에셋 디자인.
- **바꾸는 것:** 공격 몽타주 노티파이·재생 속도, 공격 어빌리티 데이터, `DA_Minotaur`의 AI 수치, `BP_Minotaur`의 컴포넌트 값.
- 피격 움찔(맞은 뼈 젖히기, `HitFlinch.bBonePunch`)과 경직 애니 끄기는 `fix/monster/cheolsan-hit-flinch` 브랜치에서 이미 진행 중이다. 이 문서의 3번 작업은 그 브랜치와 겹치지 않게 히트스톱 값만 다룬다.

## 한눈에 보는 원인

| 순위 | 원인 | 영상에서 보이는 모습 |
|---|---|---|
| 1 | 예비 동작의 빠른 젖힘을 반속으로 늘리고, 정점은 1배속으로 지나간다(강약이 반대) | 슬로모션처럼 허우적대다가 툭 친다, 공격 뒤에는 멍하니 서 있다 |
| 2 | (확인 결과 문제 없음) 런지는 첫 판정 시점에 끝나고, 시작 회전은 판정 전에 끝난다 | - |
| 3 | 연계 없이 단발 공격 → 휴식 반복 | 같은 가로 휘두르기가 약 3초 간격으로 반복된다 (0:50~1:02 동안 4번) |
| 4 | 히트스톱이 약 0.1초로 짧다 | 때려도 보스가 반응하지 않는 것처럼 보인다 (0:44~0:48) |
| 5 | 너무 가까이 붙고, 돌진이 너무 멀리 나간다 | 보스 가슴 밑에서 싸우고, 돌진 뒤 안개 속에서 돌아오는 데 약 5초 걸린다 (2:38~2:44) |
| 6 | 제자리 회전 애니가 없다 | 옆으로 돌면 돌아보는 대신 뒤로 뛴다 (영상에서는 확인하지 못함) |

## 작업 1. 예비 동작 타이밍 다시 배치 (가장 먼저)

**바꾸기 전 상태:** 몽타주 앞부분의 `knightAnimNotifyState_PlayRate`는 클래스 기본값이 2라서 2배속처럼 보이지만, 철산 몽타주에 들어간 값은 모두 감속이다. 후딜은 1배속이고, 그 뒤에 `AttackRestTime` 2.0초(2페이즈 0.8초)를 쉰다.

| 공격 | 클래스 | 감속 구간(몽타주 시간) | 첫 판정(몽타주 시간) | 첫 판정까지 실제 시간 | 몽타주 길이 |
|---|---|---|---|---|---|
| Attack1 | MeleeAttack | 0~0.68 ×0.7 | 0.80 | 1.09초 | 2.46 |
| Attack2 | MeleeAttack | 0~0.36 ×0.5 | 0.48 | 0.84초 | 2.08 |
| Attack3 | MeleeAttack | 0~0.80 ×0.85, 0.80~0.83 ×0.15 | 1.25 (Melee Area) | 1.56초 | 2.88 |
| Attack4 | AreaAttack | 0~0.25 ×0.45 | `WindupTime` 0.7256초(실제 초) | 0.73초 | 1.67 |
| Attack5 | MeleeAttack | 0~0.36 ×0.5 | 0.48, 두 번째 1.47 | 0.84초, 1.83초 | 2.77 |

**원인 (손 뼈 궤적 측정):** 빠르게 젖히는 구간을 반속으로 늘리고, 원래 느린 정점은 1배속으로 지나간다. 강약이 반대라서 슬로모션처럼 허우적대다가 툭 친다.
- Attack2·5: 0.14~0.30 빠른 젖힘(손 900~1,600cm/s), 0.32~0.46 정점, 0.50부터 휘두름.
- Attack1: 0~0.70 천천히 들어 올림, 정점 0.66~0.72, 0.74~0.94 내려침.
- Attack4: 0.16~0.20 빠름, 0.24~0.36 정점, 0.40~0.48 타격.
- Attack3: 0~0.52 상승, 0.52~1.04 정지, 1.08~1.28 내려찍기. 이미 강약이 있어서 그대로 둔다.

**바꾼 값 (첫 판정 시간은 거의 그대로):** 젖힘은 1배속으로 두고, 공격하는 손이 가장 뒤로 젖혀진 순간(손이 앞으로 방향을 바꾸는 시점)에서 느리게 버틴 뒤 주먹을 내지른다. 감속 구간은 반드시 이 시점에서 끝나야 한다. 시점을 넘기면 주먹을 내지르다가 느려지는 것처럼 보인다(처음 잡은 0.30~0.44 구간이 그랬다).

| 공격 | 공격하는 손 / 방향 바뀌는 시점(몽타주 시간) | 배속 구간(나머지 ×1.0) | 첫 판정 실제 시간 | 런지(실제 초) |
|---|---|---|---|---|
| Attack1 | 오른손 0.66~0.74(왼손 0.66) | 0.52~0.68 ×0.4 | 1.09 → 1.04초 | 0.786~1.091 → 0.74~1.04 |
| Attack2 | 왼손 0.36 | 0.24~0.37 ×0.27, 0.37~0.48 ×1.2 | 0.84 → 0.813초 | 0.50~0.84 → 0.473~0.813 |
| Attack4 | 오른손 0.28 | 0~0.20 ×0.8, 0.20~0.29 ×0.25 | 0.7256 → 0.74초 (`WindupTime`) | 0.444~0.726 → 0.46~0.74 |
| Attack5 | 왼손 0.36 (두 번째 타격은 그대로) | 0.24~0.37 ×0.27, 0.37~0.48 ×1.2 | 0.84 → 0.813초, 두 번째 1.83 → 1.801초 | 1.577~1.827 → 1.551~1.801 |

- 측정: AnimPose로 손 뼈의 컴포넌트 공간 위치를 0.01초 간격으로 뽑고, 판정 구간의 최고 속도 방향과 반대로 움직이던 손이 같은 방향으로 바뀌는 시점을 찾았다.
- `BlendIn` 0.25 → 0.15초(Attack1·2·4·5). 1배속이 된 젖힘이 블렌드에 묻히지 않게 한다.
- Attack1 `BlendOut` 0.1 → 0.25초. 공격이 끝날 때 idle로 툭 돌아가지 않게 한다.
- `HeadAimStartTime`·`HeadAimEndTime`, Melee Trace 노티파이는 몽타주 시간이라 그대로 둔다.
- 튜토리얼 가드 수업 표시(`TutorialPausePoint`, `Point=GuardSwing`)는 옮겼다. 앞쪽 감속이 빠지면서 표시가 실제 시간으로 더 일찍 지나가, 플레이어가 아직 몸을 돌리기 전에 가드 범위 검사(`monster outside player guard arc`)에 걸려 수업이 건너뛰어졌다. 원래 실제 시각으로 되돌렸다.

| 몽타주 | GuardSwing 위치 | 실제 시각 | 첫 판정까지 |
|---|---|---|---|
| Attack1 | 0.50 → **0.598** | 0.715초(원래 0.714) | 0.326초 |
| Attack2·5 | 0.18 → **0.272** | 0.359초(원래 0.36) | 0.455초 |

  - Attack2의 `GuardWindup`(0.41)·`PerfectGuard`(0.44) 표시는 지금 코드에서 쓰지 않는다.
- **주의:** `DA_Recipe_Minotaur`의 Build는 PlayRate·MeleeTrace 노티파이를 지우고 레시피 값으로 다시 넣는다. 레시피는 12/04 이후 몽타주·GA와 값이 다르므로 Build하지 않는다.

**BackHop:** 뛰어오르기 전 웅크리는 동작(몽타주 0~0.367초, 골반이 0.20~0.30초에 가장 낮다)을 ×0.8로 늦춰 시인성을 높였다. 이동은 `TakeoffTime`(실제 초)부터 시작하므로 0.367 → 0.459초로 같이 늘렸다. `AirTime` 0.333초는 그대로다.

## 작업 2. 런지·시작 회전 시간 점검 (확인 결과 문제 없음)

- 런지는 바꾸기 전에도 첫 판정 시점에 정확히 끝났다(위 표). `LungeStartTime`·`LungeEndTime`은 발동부터 잰 실제 초이고, 값도 실제 초로 맞게 들어가 있었다.
- `StartTurnMaxTime` 0.55초는 첫 판정(0.73초 이상)보다 짧아서, 휘두르는 도중 몸을 트는 일은 없다.
- 남은 점: MeleeAttack 런지는 월드 시간으로 기다리고, 몽타주는 몬스터 시간(히트스톱)으로 흐른다. 예비 동작 중에 맞아 히트스톱이 걸리면 그만큼 런지가 애니보다 앞선다. 작업 3에서 히트스톱을 늘린 뒤 같이 본다.
- 확인 방법: `knight.Monster.DrawAttacks 1`을 켜고 L_Tutorial 자유전투에서 슬로우(`slomo 0.3`)로 본다.

## 작업 3. 히트스톱 (철산만)

**현재 상태:** 모든 보스 BP에 `UknightMonsterHitStopComponent`(`HitStop`)가 붙어 있다. `BP_Minotaur`는 기본값을 그대로 쓴다.
- `TargetDurationScale` 1.3: 플레이어 히트스톱(기본 0.08초) × 1.3 = 약 0.1초.
- `ShakeAmplitudeRatio` 0.06, `ShakeMaxAmplitude` 30cm, `ShakeFrequency` 30Hz, `HitStopTimeDilation` 0.02.

**방향:** 코드 수정 없이 `BP_Minotaur`의 HitStop 컴포넌트 값만 바꾼다. 다른 보스에는 영향이 없다.
- `TargetDurationScale` 1.3 → 1.8~2.0 (약 0.15초).
- 떨림이 약하면 `ShakeAmplitudeRatio`를 0.06 → 0.08~0.1로 올린다.
- 플레이어 쪽 멈춤 시간은 그대로다(멈춤은 양쪽에 따로 걸린다).

**주의:**
- 보스가 멈춘 시간만큼 보스 공격도 늦어진다. 공격 시각은 몬스터 시간으로 재므로 판정은 어긋나지 않지만, 연타를 맞을 때 패턴 간격이 늘어나는지 본다.
- MeleeAttack 런지는 월드 시간으로 기다린다. 예비 동작 중에 맞으면 멈춘 만큼 런지가 애니보다 앞선다.

**적용:** `TargetDurationScale` 1.3 → **1.8**(약 0.14초), `ShakeAmplitudeRatio` 0.06 → **0.08**.

## 작업 4. 단발 반복 줄이기

**현재 상태:** 모든 공격의 `FollowUpAttacks`와 `AfterAttackMoves`가 비어 있다. 그래서 공격 하나 → 휴식 2초가 일정한 박자로 반복된다. `bAvoidRepeatingLastAttack`은 켜져 있지만, 튜토리얼 허용 태그(`State.Monster.Tutorial.Allow.*`) 때문에 후보가 적으면 같은 공격이 반복된다.

**적용:** `GA_Minotaur_Attack2`의 `FollowUpAttacks`에 `GA_Minotaur_Attack4`, `FollowUpChance` **0.4**. 가로 휘두르기 뒤 40% 확률로 바로 내려찍기가 이어지고, 두 번째 공격이 끝난 뒤에 쉰다.
- 연계 후보도 튜토리얼 허용 태그를 본다. 가드 수업 전에는 Attack1·2·5만 허용된다(`AKnightTutorialGameMode`). 가이드 레슨 중에는 허용 태그가 비어 있다.
- 철산은 `L_Tutorial`에만 나온다. 튜토리얼은 공격이 끝나는 순간 다음 공격을 휴식 시간 동안 막는데(`UknightTutorialMonsterComponent::StartAttackRest`), 처음에는 연계 공격도 여기에 막혀 Attack2 → Attack4가 나오지 않았다. 연계는 앞 공격의 일부로 보고 휴식 차단에서 뺐다. StateTree가 연계를 발동하는 동안만 `AknightMonsterCharacterBase::IsActivatingFollowUp`이 켜지고, `UknightGameplayAbility_MonsterAttack::CanActivateAbility`가 이때는 `State.Monster.AttackRest`를 보지 않는다. 연계가 끝나면 휴식이 다시 시작된다.

**하지 못한 것:**
- `AfterAttackMoves`에 BackHop 넣기: `AfterAttackMoves`는 `UknightGameplayAbility_MonsterAttack` 자식만 받는데, `GA_Minotaur_BackHop`은 `UknightGameplayAbility_MonsterBackHop`(MonsterAttack이 아님)이다. 대신 쉬기 시작할 때 BackHop을 쓰게 했다(작업 7).
- 휴식 시간 무작위 폭은 작업 7에서 넣었다.

## 작업 5. 간격과 돌진

- `ChaseStopDistance` 227cm → **280cm**. 지금은 플레이어가 보스 가슴 밑까지 들어간다.
  - 추격(`ST_Monster_Default`의 Chase, MoveTo)은 `ChaseStopDistance`에 두 몸 반지름을 더한 거리에서 멈춘다. 멈추는 거리 = `ChaseStopDistance` + 플레이어 반지름 42 + 철산 반지름 90 × 1.1(`MinAgentRadiusPct`) ≈ `ChaseStopDistance` + 141cm. 공격 사거리(`MaxRange`)는 몸 중심 사이 2D 거리다.
  - 처음에 340cm로 올렸더니 멈추는 거리가 약 481cm가 되어 Attack1·2·4 `MaxRange` 440cm 밖에서 섰다. 그 자리에서는 쓸 공격이 없어 Strike가 실패하고, 추격은 이미 도착한 상태라 움직이지 않는다. 플레이어가 440cm 안으로 들어올 때까지 제자리에 서 있었다(BackHop으로 물러난 뒤에 특히 잘 보였다).
  - 280cm면 멈추는 거리가 약 421cm로 440cm 안이다. 원래(227cm)는 약 368cm였다.
  - Attack5 `MaxRange`(346.7cm)는 원래도 멈추는 거리보다 짧았다. Attack5는 플레이어가 더 다가왔을 때만 나온다.
- 돌진 거리는 `타깃까지 거리 + OvershootDistance`를 `MinDashDistance`~`MaxDashDistance`로 자른 값이다. 멀리 나가는 원인은 `OvershootDistance` 1100cm였다(최대 사거리 1100cm에서 2200cm를 달린다).
  - `OvershootDistance` 1100 → **500cm**, `MaxDashDistance` 2800 → **1600cm**. 플레이어 뒤로 5m 정도만 지나간다. 걷는 속도(`MaxWalkSpeed` 155)가 느려서 멀리 나가면 돌아오는 시간이 그대로 빈 시간이 된다.
- 쉬는 동안 정면만 보고 서 있는 문제는 작업 7에서 다룬다.

## 작업 6. 회전

- 철산에는 회전 몽타주를 쓰지 않는다(`AN_Minotaur_Turn180` 포함). `TurnLeftMontage`·`TurnRightMontage`는 비워 둔다.
- 플레이어가 60° 바깥, 550cm 안에 0.3초 이상 있으면 몸을 돌리는 대신 BackHop을 한다.

**적용:** `SideGlareBackHopCooldown` 3.5 → **6초**. BackHop 빈도만 줄였다.

## 작업 7. 쉬는 동안의 행동

**문제:** 공격이 끝나면 매번 2초 동안 제자리에 서 있었다. 따라오다 멈추고, 치고, 서 있는 박자가 그대로 반복돼서 살아 있는 상대로 보이지 않는다.

**쓸 수 있는 애니메이션:** 철산(`SK_Cheolsan`)에는 앞으로 걷기·달리기·대기·BackHop·포효만 있고 옆걸음·뒷걸음이 없다. `AN_Minotaur_WalkL/R/B`는 예전 미노타우로스 스켈레톤용이라 쓸 수 없다. 그래서 옆걸음 대신 앞으로 걸어서 둘레를 돌고(흑관과 같은 방식), 물러나기는 BackHop으로 한다.

**바꾼 것(코드):**
- `UknightMonsterDefinition`에 휴식 관련 값을 넣었다. 모두 기본 0이라 다른 몬스터는 그대로다.
  - `AttackRestTimeMax`, `Phase2AttackRestTimeMax`: 최소~최대 사이에서 쉬는 시간을 매번 새로 고른다.
  - `RestBackHopChance`, `RestBackHopMaxDistance`: 쉬기 시작할 때 이 확률로 BackHop. 측면 응시 BackHop과 쿨다운(`SideGlareBackHopCooldown`)·뒤쪽 여유를 같이 쓴다.
  - `RestMoveChance`, `RestMoveTags`: BackHop을 고르지 않았을 때 이 확률로 이동 행동(둘레 걷기)을 쓴다.
- `FknightStateTreeRestTask`(Knight Rest)가 들어올 때 한 번 굴려서 BackHop / 둘레 걷기 / 서 있기 중 하나를 한다.
  - 둘레 걷기가 끝나면 남은 시간을 서서 보내지 않고 바로 다음 공격으로 넘어간다. 걷고 나면 플레이어가 옆에 있으므로 Face Target이 걸으면서 돌아선다.
  - 가드 수업 전(정면 맞춤 구간)에는 쉬는 동안의 행동을 하지 않는다.
- 튜토리얼 휴식 차단을 `BlockAbilitiesWithTags(Ability.Attack)`에서 `State.Monster.AttackRest` 태그로 바꿨다. 공격은 그대로 막고, 이동 행동(`Ability.Move`)과 연계 공격(작업 4)은 쓸 수 있다(`UknightGameplayAbility_MonsterAttack::CanActivateAbility`). 휴식 시간이 무작위면 최소값만 막고 나머지는 StateTree가 기다린다.
- 튜토리얼은 이동 행동을 공격으로 세지 않는다(휴식을 다시 시작하거나 수업 판정에 쓰지 않는다).

**적용값(철산):**

| 항목 | 값 |
|---|---|
| `AttackRestTime` ~ `AttackRestTimeMax` | 2.0 고정 → **1.2 ~ 2.5초** |
| `Phase2AttackRestTime` ~ `Phase2AttackRestTimeMax` | 0.8 고정 → **0.8 ~ 1.4초** |
| `RestBackHopChance` / `RestBackHopMaxDistance` | **0.2** / **400cm** |
| `RestMoveChance` / `RestMoveTags` | **0.45** / `Ability.Move.Strafe` |

- 새 어빌리티 `GA_Minotaur_Pace`(`UknightGameplayAbility_MonsterStrafe`, `bWalkAround`): 1.8초 동안 130cm/s로 둘레를 걷는다. `Selection` 250~700cm, `bOnlyAsFollowUp`(공격·간 보기 상태에서는 뽑지 않고 휴식에서만 쓴다). `AS_Minotaur`에 넣었다.
- 결과적으로 공격 뒤에는 대략 BackHop 20%, 둘레 걷기 36%, 서 있기 44%다. BackHop은 쿨다운·거리·뒤쪽 여유가 안 맞으면 서 있기로 바뀐다.
- 위협 동작은 넣지 않았다. 짧게 쓸 수 있는 애니메이션이 없다(포효 몽타주는 2~4.6초이고 충격파 노티파이가 붙어 있다).

## 확인 방법

- **PIE:** `L_Tutorial`의 가이드 레슨(퍼펙트가드·패링 안내)과 자유전투 끝까지.
- **자동화 테스트:** `Knight.Tutorial.Monster.FreePracticeLastStand`, `Knight.Tutorial.Monster.GuidedPracticeProtection`.
- **반격 창:** 11/20 기준 다음 공격까지 2.7초 안팎, 양손 약공격이 0.7초 먼저 적중했다(`Saved/Audit/Cheolsan-Gaps-2026-11-20/PR-Cheolsan-CounterWindow.md`). 작업 1·4 뒤에도 반격할 틈이 남아 있는지 같은 방식으로 잰다.
- **비교 영상:** 같은 구간(0:44~0:50, 0:50~1:02, 2:36~2:46)을 바꾸기 전과 후로 녹화해서 비교한다.

## 참고 파일

- 몽타주: `Content/Knight/Creatures/Minotaur/Montages/AM_Minotaur_Attack1~5`, `AM_Minotaur_Ram`
- 어빌리티: `Content/Knight/Creatures/Minotaur/Abilities/GA_Minotaur_Attack1~5`, `GA_Minotaur_Ram`, `GA_Minotaur_BackHop`, `GA_Minotaur_Pace`
- 데이터: `Content/Knight/Creatures/Minotaur/Data/DA_Minotaur`, `BP_Minotaur`
- 코드:
  - `Source/knight/AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h`: 런지 시간 기준
  - `knightGameplayAbility_MonsterAreaAttack.h`: `WindupTime`
  - `knightGameplayAbility_MonsterAttack.h`: `FollowUpAttacks`, `AfterAttackMoves`
  - `Source/knight/Monster/knightMonsterHitStopComponent.h`
  - `Source/knight/Tutorial/knightTutorialMonsterComponent.cpp`: 튜토리얼 휴식
  - `Source/knight/AI/knightMonsterStateTreeNodes.cpp`: Knight Rest(쉬는 동안의 행동)
  - `knightGameplayAbility_MonsterStrafe.h`: 둘레 걷기(`bWalkAround`)
- 에셋 값 확인: pythonscript 커맨드렛에서 `knightMontageEditLibrary.dump_object_properties`로 몽타주와 GA CDO를 덤프한다.
