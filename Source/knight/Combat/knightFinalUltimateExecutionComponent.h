// 최후 궁극기 노심 찌르기·처형 연출
//
// 게임 모드가 승인한 상호작용(OnUltimateInteractionRequested)을 받아 나이트 쪽 연출을 재생하고, 상호작용 범위를 바닥에 표시한다.
//   1. 노심 찌르기(잔열 1~2회차): 옆면 컷 + 찌르기 몽타주 + 타격 순간 히트스톱·슬로모션. 끝나면 CoreStabReturnBlendTime 동안
//      플레이어 카메라로 돌아가고 게임 모드에 알린다.
//   2. 처형: 프로필(잔열·잔향·흑관·기본)의 MotionSteps·Impacts·Cuts를 시간표대로 재생한다.
//   3. 처형 여운: 시간표가 끝나면 게임 모드에 알려 보스를 쓰러뜨리고, 컷을 끊지 않고 여운 컷(Finale)으로 이어
//      쓰러지는 보스를 나이트 등 뒤에서 보여 준다. 여운 컷이 끝나면 쓰러진 보스를 바라보는 플레이어 카메라로 블렌드한다.
//   보스 반응: 처형은 피해를 주지 않아 평소 피격 반응이 없으므로, 프로필 BossReactions 시간표대로 보스에
//      방향별 덧셈 움찔(MonsterDefinition::HitFlinch를 평소보다 세게)과 피격 목소리를 건다. 마지막 일격은 BossPhysicsBone 아래(목·머리)를
//      물리로 쳐서 크게 꺾었다가 애니메이션으로 돌아온다(물리 애니메이션 모터로 원래 자세를 따라가게 한다).
//      처형이 끝나거나 취소되면 게임 모드에 알리기 전에 물리를 바로 돌려 놓는다(흑관 사망 래그돌과 겹치지 않게).
//   처형 자리: 프로필에 ExecutionSpotBone이 있으면 처형 대기 동안 그 부위 앞 한 자리에 바닥 표시를 띄우고, 그 원 안에서만
//      F를 받는다(게임 모드 GetAvailableUltimateInteraction이 GetExecutionSpot을 본다). 처형은 그 자리에서 바로 시작해
//      컷이 바뀌어도 순간이동이 거의 없다. 비우면 보스 주변 어디서든 F를 받고 가장 가까운 몸통에 붙는다.
//   가드 반격·힘겨루기: 프로필 BossMotions로 보스가 평소 공격 몽타주로 반격하고(HoldAtPosition에서 멈춰 누른다),
//      나이트는 MotionSteps의 가드 몽타주를 HoldAtPosition에서 멈춰 버틴다. Struggle 구간 동안 나이트가 밀렸다가 되찾고(KnightPushback),
//      떨리며(Tremble*), 멈춘 두 몽타주가 그 흐름대로 앞뒤로 흔들리고(MontageStrain), 칼과 보스 공격 부위가 맞물린 자리에서
//      불꽃이 튄다(Spark*). 끝나면 다음 스텝(밀쳐 내기·반격)과 Impacts의 슬로모션으로 마지막 일격을 잇는다.
// 조절(BP_Knight → FinalUltimateExecution): 보스별 프로필의 Finale(FinaleSeconds·FinaleShot·FinaleSlowMotion*),
//   처형 자리(ExecutionSpotBone·ExecutionSpotRadius), 보스 반응(BossReactions·BossHitVoice·BossFinalVoice·BossPhysicsBone),
//   노심 찌르기 CoreStab* 값.
//   여운 컷 구도 스타일은 knightFinalUltimateCameraComponent.cpp ResolveCinematicCutStyle의 "_Finale".
// 확인: 출력 로그 LogknightCombat의 "final ultimate execution" 줄("execution spot"·"boss reaction"·finale 포함),
//   LogknightCamera의 "Exec_*_Finale" 컷. 콘솔 knight.FinalUltimate.BossReaction 0으로 보스 반응만 끈다(비교용).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Camera/knightFinalUltimateCameraComponent.h"
#include "Raid/knightRaidTypes.h"
#include "knightFinalUltimateExecutionComponent.generated.h"

class ULineBatchComponent;
class UNiagaraComponent;
class APawn;
class UAnimMontage;
class UNiagaraSystem;
class USoundBase;
class USkeletalMeshComponent;
class UPhysicalAnimationComponent;
class UknightAbilitySystemComponent;
class UknightFinalUltimateCameraComponent;

/** 처형 컷씬 안의 개별 카메라 컷. */
USTRUCT(BlueprintType)
struct FknightExecutionCut
{
	GENERATED_BODY()

	/** 처형 시작 후 이 컷으로 전환할 시점(게임 시간, 초). 0이면 시작과 동시에 사용. */
	UPROPERTY(EditAnywhere, Category="Cut", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 이 컷의 카메라 구도(BlendIn=0이면 이전 컷에서 즉시 하드컷 전환). */
	UPROPERTY(EditAnywhere, Category="Cut")
	FknightFinalUltimateShot Shot;
};

/** 처형 컷씬 안에서 순서대로 이어지는 나이트 동작 스텝(선제 연격 → 기합·차지 → 최후 일격). */
USTRUCT(BlueprintType)
struct FknightExecutionMotionStep
{
	GENERATED_BODY()

	/** 처형 시작 후 이 몽타주를 시작할 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 양손검(기본) 몽타주(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Motion")
	TObjectPtr<UAnimMontage> Montage2H;

	/** 한손검 자세 우선 몽타주(비어 있으면 Montage2H 사용). */
	UPROPERTY(EditAnywhere, Category="Motion")
	TObjectPtr<UAnimMontage> Montage1H;

	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0.1))
	float PlayRate = 1.f;

	/** 몽타주를 이 위치(몽타주 초)부터 재생한다. 반격 몽타주의 예비 동작을 건너뛰고 바로 휘두를 때 쓴다. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, Units="s"))
	float StartPosition = 0.f;

	/** 한손검 몽타주를 쓸 때의 시작 위치(몽타주 초). 음수면 StartPosition을 쓴다(한손·양손 타격 시각을 맞출 때). */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(Units="s"))
	float StartPosition1H = -1.f;

	/** 몽타주가 이 위치(몽타주 초)에 닿으면 다음 스텝이 시작될 때까지 그 자세로 멈춘다(가드로 막고 버티는 자세). 음수면 멈추지 않는다. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(Units="s"))
	float HoldAtPosition = -1.f;

	/** 스텝 시작 시 나이트 방향을 보스 쪽으로 다시 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Motion")
	bool bFaceBoss = true;
};

/** 처형 중 보스가 재생하는 몽타주 한 개(가드에 막히는 반격 공격·밀쳐져 휘청임 등). */
USTRUCT(BlueprintType)
struct FknightExecutionBossMotion
{
	GENERATED_BODY()

	/** 처형 시작 후 이 몽타주를 시작할 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 보스 몽타주(비어 있으면 생략). 평소 공격 몽타주를 그대로 쓴다(처형 중에는 공격 능력이 없어 피해를 주지 않는다). */
	UPROPERTY(EditAnywhere, Category="Boss Motion")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(ClampMin=0.1))
	float PlayRate = 1.f;

	/** 이 위치(몽타주 초)부터 재생한다. */
	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(ClampMin=0, Units="s"))
	float StartPosition = 0.f;

	/** 이 위치(몽타주 초)에 닿으면 다음 보스 몽타주가 시작될 때까지 멈춰 누른다(칼에 막힌 공격). 음수면 멈추지 않는다. */
	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(Units="s"))
	float HoldAtPosition = -1.f;

	/** 몽타주 루트 모션을 끄고 제자리에서 재생한다(돌진하는 공격이 나이트를 밀고 들어가지 않게). */
	UPROPERTY(EditAnywhere, Category="Boss Motion")
	bool bDisableRootMotion = true;
};

/** 가드로 막은 보스 공격과 칼이 맞물려 밀고 밀리는 힘겨루기 구간. */
USTRUCT(BlueprintType)
struct FknightExecutionStruggle
{
	GENERATED_BODY()

	/** 맞물리는 순간과 나이트가 밀쳐 내는 순간(처형 시작 기준 게임 시간, 초). 끝이 시작보다 작거나 같으면 힘겨루기가 없다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float EndTime = 0.f;

	/** 칼에 맞물리는 보스 부위(본·소켓 이름, 예: 입). 불꽃 위치와 나이트 자리를 이 부위 기준으로 잡는다. 비우면 칼 가운데에서 튀고 자리는 옮기지 않는다. */
	UPROPERTY(EditAnywhere, Category="Struggle")
	FName ContactBone;

	/** 맞물리는 순간 나이트가 ContactBone에서 떨어져 설 수평 거리. 0이면 자리를 옮기지 않는다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="cm"))
	float ContactStandOff = 0.f;

	/** 맞물리기 전 이 시간 동안 그 자리로 미끄러진다(공격이 다가오는 만큼 받쳐 서는 발걸음). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float ApproachSeconds = 0.3f;

	/** 힘겨루기 동안 나이트가 밀려나는 최대 거리. PushPeakProgress에서 가장 깊고, 구간 끝에는 PushEndAmount만큼 되밀어 낸다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="cm"))
	float KnightPushback = 25.f;

	/** 나이트가 가장 깊이 밀리는 시점(구간 비율). 그 뒤로는 되밀어 내며 EndTime의 밀쳐 내기로 이어진다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0.05, ClampMax=0.95))
	float PushPeakProgress = 0.65f;

	/** 밀릴 때의 감속 지수(1이면 일정한 속도, 클수록 처음에 크게 밀리고 정점 근처에서 버틴다). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=1, ClampMax=6))
	float PushEaseExponent = 1.6f;

	/** 구간 끝에서 되밀어 낸 정도(KnightPushback 배율). 음수면 처음 자리보다 앞으로 밀고 나간다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=-1, ClampMax=1))
	float PushEndAmount = -0.25f;

	/** 되밀기 가속 지수(1이면 일정한 속도, 클수록 끝에 몰아서 밀어 낸다). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=1, ClampMax=6))
	float PushReturnEaseExponent = 2.0f;

	/** 버티며 떨리는 크기와 빠르기. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="cm"))
	float TrembleDistance = 2.5f;

	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="Hz"))
	float TrembleFrequency = 10.f;

	/** 멈춘 나이트·보스 몽타주를 밀고 밀리는 흐름에 맞춰 앞뒤로 흔드는 양(몽타주 초). 보스가 누를수록 두 몽타주가 앞으로 간다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float MontageStrain = 0.05f;

	/** MontageStrain에 떨림을 섞는 비율(0이면 밀렸다 되찾는 큰 흐름만, 1이면 떨림도 같은 크기로). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, ClampMax=1))
	float MontageTremble = 0.35f;

	/** 떨림 크기 배율: 밀리기 전과 가장 깊이 밀렸을 때(그 사이는 밀린 정도대로). 밀릴수록 더 크게 떨며 버틴다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0))
	float TrembleScaleStart = 0.75f;

	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0))
	float TrembleScalePeak = 1.3f;

	/** 맞물린 자리에서 SparkInterval마다 튀는 불꽃과 갈리는 소리(비어 있으면 생략), 그때마다 카메라 흔들림. */
	UPROPERTY(EditAnywhere, Category="Struggle|FX")
	TObjectPtr<UNiagaraSystem> SparkEffect;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0.01))
	float SparkEffectScale = 0.7f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX")
	TObjectPtr<USoundBase> SparkSound;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=2))
	float SparkVolume = 0.4f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0.05, Units="s"))
	float SparkInterval = 0.3f;

	/** 구간 끝에서의 불꽃 간격 배율. SparkInterval에서 이 배율까지 점점 좁혀 밀쳐 내기 직전 긴장을 끌어올린다. */
	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0.1, ClampMax=2))
	float SparkIntervalEndScale = 0.52f;

	/** 불꽃 간격과 크기를 무작위로 흔드는 비율(0이면 일정, 0.4면 ±40%). 같은 박자·크기로 튀면 깜빡이는 섬광처럼 보인다. */
	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=0.9))
	float SparkIntervalJitter = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=0.9))
	float SparkScaleJitter = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=2))
	float SparkShake = 0.18f;
};

/** 처형 컷씬 안의 개별 타격·차지 연출 이벤트(예비 타격·차지 점화·최후 대폭발). */
USTRUCT(BlueprintType)
struct FknightExecutionImpactEvent
{
	GENERATED_BODY()

	/** 처형 시작 후 이 연출을 터뜨릴 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, Units="s"))
	float TriggerTime = 0.f;

	/** 히트스톱 길이(초). 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, Units="s"))
	float HitStop = 0.f;

	/** 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0.05, ClampMax=1))
	float SlowMotionDilation = 1.f;

	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, Units="s"))
	float SlowMotionSeconds = 0.f;

	/** 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, ClampMax=2))
	float ShakeIntensity = 0.f;

	/** 흰 섬광 알파(0이면 끔)와 페이드 길이(초). */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, ClampMax=1))
	float FlashAlpha = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0.05, Units="s"))
	float FlashDuration = 0.22f;

	/** 주 타격·차지 이펙트(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	TObjectPtr<UNiagaraSystem> Effect;

	UPROPERTY(EditAnywhere, Category="Impact|FX", meta=(ClampMin=0.01))
	float EffectScale = 1.5f;

	/** 보조 이펙트(지면 균열·물보라 등 2중 연출용, 비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	TObjectPtr<UNiagaraSystem> SecondaryEffect;

	UPROPERTY(EditAnywhere, Category="Impact|FX", meta=(ClampMin=0.01))
	float SecondaryEffectScale = 1.5f;

	/** 켜면 보스 타격 지점이 아니라 나이트 몸에서 이펙트를 띄운다(부스터 점화·차지용). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	bool bSpawnEffectOnPlayer = false;

	/**
	 * 켜면 칼날이 보스에 닿는 자리에서 이펙트를 띄운다. 힘겨루기 중에는 칼날과 맞물린 보스 부위(Struggle.ContactBone) 사이,
	 * 그 밖(강베기·반격 일섬)에는 칼날에 가장 가까운 보스 몸 표면(날이 파고드는 자리)이다. 끄면 타격 부위 표면 앞에서 띄운다.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	bool bSpawnEffectAtBladeContact = false;

	/** 이 순간 재생할 효과음(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	TObjectPtr<USoundBase> Sound;
};

/** 처형 타격에 맞춘 보스 반응 한 번(덧셈 움찔·피격 목소리·목과 머리 물리 꺾임). */
USTRUCT(BlueprintType)
struct FknightExecutionBossReaction
{
	GENERATED_BODY()

	/** 처형 시작 후 반응 시점(게임 시간, 초). 보통 Impacts의 타격 시각과 같게 둔다. */
	UPROPERTY(EditAnywhere, Category="Reaction", meta=(ClampMin=0, Units="s"))
	float TriggerTime = 0.f;

	/** 보스 MonsterDefinition HitFlinch(나이트가 있는 쪽의 방향별 덧셈 피격)를 얹는 세기(0~1). 평소 전투는 0.06~0.15. 0이면 움찔 없음. */
	UPROPERTY(EditAnywhere, Category="Reaction", meta=(ClampMin=0, ClampMax=1))
	float FlinchStrength = 0.45f;

	/** 움찔 애니메이션을 재생하는 길이(애니메이션 시간, 초). 히트스톱 동안은 멈췄다가 이어진다. */
	UPROPERTY(EditAnywhere, Category="Reaction", meta=(ClampMin=0.1, Units="s"))
	float FlinchSeconds = 0.6f;

	/** 피격 목소리를 낸다(프로필 BossHitVoice, bFinalBlow면 BossFinalVoice 우선). */
	UPROPERTY(EditAnywhere, Category="Reaction")
	bool bVoice = true;

	/** 마지막 일격: 목소리로 BossFinalVoice를 쓴다(비어 있으면 BossHitVoice). */
	UPROPERTY(EditAnywhere, Category="Reaction")
	bool bFinalBlow = false;

	/** 프로필 BossPhysicsBone 아래 바디(목·머리)를 나이트→부위 방향으로 치는 속도(cm/s). 0이면 물리 반응 없음. */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0, Units="cm/s"))
	float PhysicsKick = 0.f;

	/** 치는 방향의 위아래 성분(-1 내리찍기 ~ 1 올려치기, 수평 방향에 더한 뒤 정규화). */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=-1, ClampMax=1))
	float PhysicsKickUp = 0.f;

	/** 물리 포즈를 섞는 최대 세기(0~1). PhysicsSeconds의 앞 25%는 그대로, 뒤로는 애니메이션으로 부드럽게 돌아온다. */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0, ClampMax=1))
	float PhysicsBlend = 0.75f;

	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0.05, Units="s"))
	float PhysicsSeconds = 0.7f;

	/** 물리 바디가 애니메이션 자세로 돌아가려는 회전 힘(물리 애니메이션 OrientationStrength). 낮을수록 축 처진다. */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0))
	float PhysicsSpring = 600.f;
};

/** 보스 한 마리의 처형 컷씬 프로필(잔열·잔향·흑관·기본). */
USTRUCT(BlueprintType)
struct FknightFinalExecutionProfile
{
	GENERATED_BODY()

	/**
	 * 처형 자리 기준 부위(본 이름). 보스 중심에서 이 부위 쪽 바깥, 부위 표면 앞 한 자리에서만 F를 받고 그 자리에서 처형한다.
	 * 그 자리가 몸에 막히거나 뒤쪽(처형 컷 카메라 자리)이 벽에 막히면 부위 둘레로 30°씩(최대 120°) 돌려 트인 쪽을 고른다.
	 * 본에 피직스 바디가 없으면 가장 가까운 부모 본의 바디 표면을 쓴다. 비우면 보스 주변 어디서든 F를 받는다.
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Spot")
	FName ExecutionSpotBone;

	/** 처형 자리 반경. 이 원 안에 서야 F 안내가 뜨고 처형할 수 있다. */
	UPROPERTY(EditAnywhere, Category="Execution|Spot", meta=(ClampMin=40, Units="cm"))
	float ExecutionSpotRadius = 140.f;

	/** 전체 처형 컷씬 길이. 끝나고 조작을 복원한 뒤 게임 모드에 요청 ID를 전달한다. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.3, Units="s"))
	float Duration = 2.4f;

	/** 단일 임팩트 폴백 시점(Impacts 목록이 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float ImpactDelay = 0.85f;

	/** 단일 임팩트 폴백 히트스톱(초). 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float HitStop = 0.14f;

	/** 단일 임팩트 폴백 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.05, ClampMax=1))
	float SlowMotionDilation = 0.35f;

	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float SlowMotionSeconds = 0.45f;

	/** 단일 임팩트 폴백 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, ClampMax=2))
	float ShakeIntensity = 1.0f;

	/** 단일 임팩트 폴백 흰 섬광 알파(0이면 끔)와 페이드 길이(초). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, ClampMax=1))
	float FlashAlpha = 0.55f;

	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.05, Units="s"))
	float FlashDuration = 0.35f;

	/** 단일 몽타주 폴백(MotionSteps가 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TObjectPtr<UAnimMontage> Montage2H;

	/** 단일 몽타주 1H 폴백(MotionSteps가 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TObjectPtr<UAnimMontage> Montage1H;

	UPROPERTY(EditAnywhere, Category="Execution|Animation", meta=(ClampMin=0.1))
	float MontagePlayRate = 1.f;

	/** 순서대로 이어지는 연계 처형 동작 목록(비어 있으면 위 단일 Montage2H/1H 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TArray<FknightExecutionMotionStep> MotionSteps;

	/** 단일 임팩트 폴백 이펙트와 효과음(Impacts가 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	UPROPERTY(EditAnywhere, Category="Execution|FX", meta=(ClampMin=0.01))
	float ImpactEffectScale = 1.5f;

	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TObjectPtr<USoundBase> ImpactSound;

	/** 순서대로 발동되는 멀티 임팩트·차지 연출 목록(비어 있으면 위 단일 ImpactDelay/FX 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TArray<FknightExecutionImpactEvent> Impacts;

	/** 순서대로 전환되는 멀티컷 카메라 목록(비어 있으면 기본 ExecutionShot 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Camera")
	TArray<FknightExecutionCut> Cuts;

	/** 처형 타격에 맞춘 보스 반응 시간표(비어 있으면 반응 없음). */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	TArray<FknightExecutionBossReaction> BossReactions;

	/** 처형 중 보스가 재생하는 몽타주 시간표(가드에 막히는 반격·밀쳐져 휘청임). 비어 있으면 보스는 처형 대기 자세 그대로다. */
	UPROPERTY(EditAnywhere, Category="Execution|Struggle")
	TArray<FknightExecutionBossMotion> BossMotions;

	/** 가드로 막은 보스 공격과 밀고 밀리는 힘겨루기 구간(EndTime이 StartTime보다 크면 켜진다). */
	UPROPERTY(EditAnywhere, Category="Execution|Struggle")
	FknightExecutionStruggle Struggle;

	/** 보스 피격 목소리(맞은 부위에서 재생). 비어 있으면 목소리 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	TObjectPtr<USoundBase> BossHitVoice;

	/** 마지막 일격 목소리(비어 있으면 BossHitVoice). */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	TObjectPtr<USoundBase> BossFinalVoice;

	/** 물리로 꺾을 사슬의 맨 위 뼈(그 아래 피직스 바디가 모두 움직인다). 비우면 물리 반응을 끈다. */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	FName BossPhysicsBone;

	/** 처형 시간표가 끝난 뒤 쓰러지는 보스를 보여 주는 여운 컷 길이(게임 시간, 초). 0이면 여운 없이 플레이어 카메라로 돌아간다. */
	UPROPERTY(EditAnywhere, Category="Execution|Finale", meta=(ClampMin=0, Units="s"))
	float FinaleSeconds = 2.4f;

	/** 여운 컷 구도. Yaw 부호로 나이트의 어느 쪽 뒤에서 볼지, BlendOut으로 플레이어 카메라로 돌아가는 시간을 정한다. */
	UPROPERTY(EditAnywhere, Category="Execution|Finale")
	FknightFinalUltimateShot FinaleShot;

	/** 여운 컷이 시작될 때(보스가 쓰러지기 시작할 때) 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Execution|Finale", meta=(ClampMin=0.05, ClampMax=1))
	float FinaleSlowMotionDilation = 0.6f;

	UPROPERTY(EditAnywhere, Category="Execution|Finale", meta=(ClampMin=0, Units="s"))
	float FinaleSlowMotionSeconds = 0.5f;
};

/** 처형 자리 계산 결과(코드 전용). */
struct FknightExecutionSpot
{
	/** 칠 부위의 표면 점. */
	FVector Contact = FVector::ZeroVector;
	/** 부위에서 나이트 쪽으로 향하는 수평 방향. */
	FVector Outward = FVector::ForwardVector;
	/** 바닥 표시·F 판정 중심(나이트 캡슐 중심 높이). 보스 캡슐·몸과 겹쳐 걸어 들어갈 수 없으면 바깥으로 밀려 있다. */
	FVector Marker = FVector::ZeroVector;
	FName Bone;
	/** F 판정 반경. 0이면 이 보스에는 처형 자리가 없다. */
	float Radius = 0.f;
};

UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightFinalUltimateExecutionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightFinalUltimateExecutionComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	bool IsSequenceActive() const { return SequenceMode != EknightUltimateInteraction::None; }
	bool IsRangeMarkerVisible() const { return bRangeMarkerVisible; }

	/** 이 보스의 처형 자리(바닥 표시·F 판정 중심과 반경). 프로필에 처형 자리가 없거나 설 바닥을 못 찾으면 false. */
	bool GetExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player, FVector& OutLocation, float& OutRadius) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 노심 찌르기 바닥 표시 이펙트(비어 있으면 공통 바닥선을 사용한다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> CoreStabMarkerEffect;

	/** 처형 대기 바닥 표시 이펙트(비어 있으면 공통 바닥선을 사용한다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> ExecutionMarkerEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(ClampMin=0.01))
	float MarkerEffectScale = 1.f;

	/** 잔열 1~2회차 노심 찌르기 연출 길이. 끝나고 조작을 복원한 뒤 게임 모드에 요청 ID를 전달한다. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1, Units="s"))
	float CoreStabDuration = 1.0f;

	/** 찌르기 시작 후 검이 노심에 박히는 시점(히트스톱·슬로모션·섬광·흔들림·이펙트·사운드 타이밍). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabImpactDelay = 0.45f;

	/** 검이 박히는 순간 짧은 멈칫(히트스톱). 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabHitStop = 0.08f;

	/** 검이 박히는 순간 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.05, ClampMax=1))
	float CoreStabSlowMotionDilation = 0.55f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabSlowMotionSeconds = 0.18f;

	/** 검이 박히는 순간 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=2))
	float CoreStabShake = 0.55f;

	/** 검이 박히는 순간 짧은 섬광 알파(0이면 끔). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=1))
	float CoreStabFlashAlpha = 0.28f;

	/** ConfirmCoreStab 직후 밀려남 초반까지 무적을 유지하는 여유 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabInvulnerableGrace = 0.5f;

	/** 찌르기 컷이 끝나고 플레이어 카메라로 돌아가는 시간. 바로 밀려남을 피해야 하므로 짧게 둔다(0이면 즉시). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=1, Units="s"))
	float CoreStabReturnBlendTime = 0.25f;

	/** 잔열 노심 찌르기 옆면 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	FknightFinalUltimateShot CoreStabShot;

	/** 잔열 노심 찌르기 양손검(기본) 몽타주(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage;

	/** 잔열 노심 찌르기 한손검 자세 우선 몽타주(비어 있으면 CoreStabMontage 사용). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage1H;

	/**
	 * 찌르기 컷에서 플레이어 동작을 바꾸지 않는다(잔열은 노심을 강하게 친 공격이 컷을 연다). 켜면 찌르기 몽타주·잔열 앞 정렬·멈춤을 건너뛰고
	 * 휘두르던 공격 애니메이션이 그대로 이어지며, 카메라·슬로모션·충격만 더한다. 끄면 예전처럼 찌르기 동작으로 맞춘다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Final Ultimate|Core Stab")
	bool bCoreStabKeepsPlayerAttack = true;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1))
	float CoreStabMontagePlayRate = 1.f;

	/** 잔열 노심 찌르기 임팩트 이펙트와 효과음(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UNiagaraSystem> CoreStabImpactEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.01))
	float CoreStabImpactEffectScale = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<USoundBase> CoreStabImpactSound;

	/** 잔열 3회차 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile JanyeolExecution;

	/** 잔향 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile JanhyangExecution;

	/** 흑관 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile HeukgwanExecution;

	/** 위 세 보스에 해당하지 않을 때 쓰는 기본 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile DefaultExecution;

	/** 프로필의 Cuts가 비어 있을 때 대신 쓰는 기본 처형 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution")
	FknightFinalUltimateShot ExecutionShot;

private:
	UFUNCTION()
	void HandleInteractionRequested(AknightMonsterCharacterBase* Monster, int32 Round, EknightUltimateInteraction Interaction, FGuid RequestId);

	UFUNCTION()
	void HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase);

	void UpdateRangeMarker(APawn* Player);
	void HideRangeMarker();
	void StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round);
	void StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player);
	void AdvanceExecutionTimeline(double Elapsed);
	void AdvanceExecutionMotion(double Elapsed);
	void AdvanceExecutionImpacts(double Elapsed);
	void AdvanceExecutionCut(double Elapsed);
	void AdvanceBossReactions(double Elapsed);
	void AdvanceBossMotions(double Elapsed);
	/** 힘겨루기 구간의 나이트 자리·몽타주 흔들림·불꽃. 구간 밖에서는 흔들림을 0으로 둔다. */
	void AdvanceStruggle(double Elapsed);
	/** 멈춰 둔 나이트·보스 몽타주를 HoldAtPosition(+힘겨루기 흔들림)에 붙잡는다. */
	void UpdateMontageHolds();
	/** 멈춰 둔 몽타주를 풀고(취소된 때) 나이트·보스가 그 자세로 굳지 않게 한다. */
	void ReleaseMontageHolds(bool bStopMontages);
	/** 칼날이 보스에 닿는 자리(힘겨루기 중에는 맞물린 Struggle.ContactBone과 날 사이, 그 밖에는 날에 가장 가까운 보스 몸 표면). 칼을 못 찾으면 false. */
	bool GetBladeContactPoint(FVector& OutPoint) const;
	void PlayBossReaction(AknightMonsterCharacterBase& Monster, const APawn& Player, const FknightExecutionBossReaction& Reaction, int32 Index);
	void StartBossPhysicsKick(AknightMonsterCharacterBase& Monster, const APawn& Player, const FknightExecutionBossReaction& Reaction, FName Bone);
	void UpdateBossPhysicsKick();
	/** 물리 꺾임을 바로 끊고 보스 메시의 충돌·물리 설정을 원래대로 돌린다. */
	void StopBossPhysicsKick();
	void TriggerImpactFeedback(float HitStop, float SlowDilation, float SlowSeconds, float Shake, float FlashAlpha, float FlashDuration,
		UNiagaraSystem* Effect, float EffectScale, UNiagaraSystem* SecondaryEffect, float SecondaryEffectScale, bool bOnPlayer,
		USoundBase* Sound, const TCHAR* Label, bool bAtBladeContact = false);
	void HandleSequenceImpact();
	void FinishSequence();
	/** 연출 상태를 정리한다. ShotBlendOut이 0 이상이면 그 시간 동안 플레이어 카메라로 돌아가고, 음수면 컷을 그대로 둔다(여운 컷이 이어받을 때). */
	void CancelSequence(const TCHAR* Reason, float ShotBlendOut = 0.f);
	/** 처형이 끝난 직후 쓰러지는 보스를 보여 주는 여운 컷. 받아들여지지 않았으면 여운 없이 돌아간다. */
	void PlayExecutionFinale(AknightMonsterCharacterBase* Monster, APawn* Player, const FknightFinalExecutionProfile& Profile,
		FName ProfileName, bool bAccepted);

	void ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput);
	void ClearPlayerProtection();
	void ClearInvulnerableLater();

	const FknightFinalExecutionProfile& SelectExecutionProfile(const AknightMonsterCharacterBase& Monster, FName& OutProfileName) const;
	bool IsPlayerTwoHanded(const APawn& Player) const;
	void EnsureWeaponInHand(APawn& Player) const;
	UAnimMontage* SelectStanceMontage(const APawn& Player, UAnimMontage* Montage2H, UAnimMontage* Montage1H) const;
	void AlignPlayerToStrikeSurface(AknightMonsterCharacterBase& Monster, APawn& Player, bool bCoreStab);
	bool ResolveExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player, FknightExecutionSpot& OutSpot) const;
	/** 부위 표면에서 바깥으로 StandOff만큼 떨어진, 벽을 넘지 않는 바닥 위 나이트 위치. 바닥을 못 찾으면 bOutGrounded가 false. */
	FVector ResolveGroundedStand(const AknightMonsterCharacterBase& Monster, const APawn& Player, const FVector& Contact,
		const FVector& OutwardDir, float StandOff, float ReferenceZ, bool* bOutGrounded = nullptr) const;
	void UpdateExecutionWarpTarget(APawn& Player, const FVector& TargetLocation, const FRotator& TargetRotation) const;
	void ClearExecutionWarpTarget(APawn* Player) const;
	void SpawnImpactFX(const AknightMonsterCharacterBase& Monster, const APawn& Player, UNiagaraSystem* Effect, float Scale,
		UNiagaraSystem* SecondaryEffect, float SecondaryScale, bool bOnPlayer, USoundBase* Sound, bool bAtBladeContact = false) const;
	void PlayCameraFlash(const APawn& Player, float Alpha, float Duration) const;
	void FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const;
	void PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate, float StartPosition = 0.f) const;

	UknightAbilitySystemComponent* GetOwnerASC() const;
	UknightFinalUltimateCameraComponent* GetUltimateCamera() const;

	UPROPERTY(Transient)
	TObjectPtr<ULineBatchComponent> RangeLines;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RangeEffect;
	FVector MarkerCenter = FVector::ZeroVector;
	EknightUltimateInteraction MarkerKind = EknightUltimateInteraction::None;
	bool bRangeMarkerVisible = false;

	TWeakObjectPtr<AknightMonsterCharacterBase> SequenceBoss;
	TWeakObjectPtr<APawn> SequencePlayer;
	EknightUltimateInteraction SequenceMode = EknightUltimateInteraction::None;
	FGuid SequenceRequestId;
	int32 SequenceStabRound = 0;
	double SequenceStartTime = 0.0;
	double SequenceEndTime = 0.0;
	const FknightFinalExecutionProfile* ActiveExecutionProfile = nullptr;
	FName ActiveExecutionProfileName;
	int32 ActiveCutIndex = INDEX_NONE;
	int32 ActiveMotionStepIndex = INDEX_NONE;
	TArray<bool> TriggeredImpactFlags;
	TArray<bool> TriggeredBossReactionFlags;

	/** 가드 반격·힘겨루기 상태. 멈춘 몽타주는 재생 속도 0으로 두고 매 틱 위치를 붙잡는다. */
	int32 ActiveBossMotionIndex = INDEX_NONE;
	TWeakObjectPtr<UAnimMontage> ActiveMotionMontage;
	TWeakObjectPtr<UAnimMontage> ActiveBossMontage;
	float MotionHoldPosition = -1.f;
	float BossHoldPosition = -1.f;
	bool bMotionHolding = false;
	bool bBossMotionHolding = false;
	/** 힘겨루기 흐름 값(보스가 누를수록 +). 멈춘 몽타주 위치에 MontageStrain을 곱해 더한다. */
	float StrugglePress = 0.f;
	FVector StruggleAnchor = FVector::ZeroVector;
	FVector StruggleOutward = FVector::ZeroVector;
	FVector StruggleApproachFrom = FVector::ZeroVector;
	bool bStruggleApproaching = false;
	bool bStruggleAnchored = false;
	bool bStruggleFinished = false;
	double NextStruggleSparkTime = 0.0;

	/** 마지막 일격 물리 꺾임 상태. 물리 애니메이션 컴포넌트는 보스에 잠깐 붙였다가 끝나면 없앤다. */
	TWeakObjectPtr<USkeletalMeshComponent> KickMesh;
	UPROPERTY(Transient)
	TObjectPtr<UPhysicalAnimationComponent> KickPhysicalAnimation;
	FName KickBone;
	double KickStartTime = 0.0;
	float KickSeconds = 0.f;
	float KickBlend = 0.f;
	TEnumAsByte<ECollisionEnabled::Type> KickOldCollision = ECollisionEnabled::NoCollision;
	TEnumAsByte<ECollisionResponse> KickOldPawnResponse = ECR_Ignore;
	bool bKickActive = false;

	FVector StrikeSurfacePoint = FVector::ZeroVector;
	FVector StrikeStandLocation = FVector::ZeroVector;
	bool bHasStrikeSurface = false;

	/** 처형 자리는 처형 대기 중인 보스·자세(한손·양손)마다 한 번 계산해 두어 바닥 표시와 실제 처형 위치가 같게 한다. */
	mutable FknightExecutionSpot CachedExecutionSpot;
	mutable TWeakObjectPtr<const AknightMonsterCharacterBase> CachedExecutionSpotBoss;
	mutable bool bCachedExecutionSpotTwoHanded = false;

	FTimerHandle ImpactTimer;
	FTimerHandle SequenceTimer;
	FTimerHandle InvulnerableGraceTimer;

	bool bInvulnerableApplied = false;
	bool bInputBlockedApplied = false;
};
