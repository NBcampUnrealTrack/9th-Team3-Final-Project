#include "Combat/knightFinalUltimateExecutionComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/LineBatchComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightPartsComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "MotionWarpingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	TAutoConsoleVariable<int32> CVarExecutionBossReaction(TEXT("knight.FinalUltimate.BossReaction"), 1,
		TEXT("1 = the boss flinches, cries out and (final blow) snaps its neck chain by physics on each execution strike, 0 = off (for comparison)."),
		ECVF_Cheat);

	FknightExecutionBossReaction MakeBossReaction(float TriggerTime, float FlinchStrength, float FlinchSeconds, bool bFinalBlow = false,
		float PhysicsKick = 0.f, float PhysicsKickUp = 0.f, float PhysicsBlend = 0.75f, float PhysicsSeconds = 0.7f)
	{
		FknightExecutionBossReaction Reaction;
		Reaction.TriggerTime = TriggerTime;
		Reaction.FlinchStrength = FlinchStrength;
		Reaction.FlinchSeconds = FlinchSeconds;
		Reaction.bFinalBlow = bFinalBlow;
		Reaction.PhysicsKick = PhysicsKick;
		Reaction.PhysicsKickUp = PhysicsKickUp;
		Reaction.PhysicsBlend = PhysicsBlend;
		Reaction.PhysicsSeconds = PhysicsSeconds;
		return Reaction;
	}

	FknightFinalUltimateShot MakeDefaultShot(float Yaw, float DistanceScale, float HeightScale, float AimHeightScale, float FieldOfView,
		float FollowTime, float BlendIn, float BlendOut, bool bAlignToPlayerAxis = false, float AimPlayerWeight = 0.f, float DriftIn = 0.f)
	{
		FknightFinalUltimateShot Shot;
		Shot.Yaw = Yaw;
		Shot.DistanceScale = DistanceScale;
		Shot.HeightScale = HeightScale;
		Shot.AimHeightScale = AimHeightScale;
		Shot.FieldOfView = FieldOfView;
		Shot.FollowTime = FollowTime;
		Shot.BlendIn = BlendIn;
		Shot.BlendOut = BlendOut;
		Shot.bBlockInput = true;
		Shot.bAlignToPlayerAxis = bAlignToPlayerAxis;
		Shot.AimPlayerWeight = AimPlayerWeight;
		Shot.DriftIn = DriftIn;
		return Shot;
	}

	FknightExecutionCut MakeCut(float StartTime, const FknightFinalUltimateShot& Shot)
	{
		FknightExecutionCut Cut;
		Cut.StartTime = StartTime;
		Cut.Shot = Shot;
		return Cut;
	}

	FknightExecutionMotionStep MakeMotionStep(float StartTime, float PlayRate)
	{
		FknightExecutionMotionStep Step;
		Step.StartTime = StartTime;
		Step.PlayRate = PlayRate;
		Step.bFaceBoss = true;
		return Step;
	}

	FknightExecutionImpactEvent MakeImpactEvent(float TriggerTime, float HitStop, float SlowDilation, float SlowSeconds, float Shake,
		float FlashAlpha, float FlashDuration, float EffectScale = 1.5f, float SecondaryScale = 1.5f, bool bOnPlayer = false)
	{
		FknightExecutionImpactEvent Event;
		Event.TriggerTime = TriggerTime;
		Event.HitStop = HitStop;
		Event.SlowMotionDilation = SlowDilation;
		Event.SlowMotionSeconds = SlowSeconds;
		Event.ShakeIntensity = Shake;
		Event.FlashAlpha = FlashAlpha;
		Event.FlashDuration = FlashDuration;
		Event.EffectScale = EffectScale;
		Event.SecondaryEffectScale = SecondaryScale;
		Event.bSpawnEffectOnPlayer = bOnPlayer;
		return Event;
	}
}

UknightFinalUltimateExecutionComponent::UknightFinalUltimateExecutionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 옆에서 보스와 나이트를 함께 잡는 노심 찌르기 컷, 기본 처형 컷(BP_Knight → FinalUltimateExecution에서 조절).
	CoreStabDuration = 1.10f;
	CoreStabImpactDelay = 0.46f;
	CoreStabHitStop = 0.09f;
	CoreStabSlowMotionDilation = 0.50f;
	CoreStabSlowMotionSeconds = 0.22f;
	CoreStabShake = 0.65f;
	CoreStabFlashAlpha = 0.22f;
	CoreStabMontagePlayRate = 1.15f;
	CoreStabImpactEffectScale = 1.55f;
	CoreStabShot = MakeDefaultShot(38.f, 1.48f, -0.02f, -0.22f, 50.f, 0.22f, 0.16f, 0.35f, true, 0.65f, 0.14f);
	ExecutionShot = MakeDefaultShot(-55.f, 1.9f, 0.2f, 0.f, 54.f, 0.35f, 0.22f, 0.4f, true, 0.4f, 0.1f);

	// 잔열 3회차 처형 3막 5컷: 2연속 강베기(Heavy_2 → Heavy_3) → 초근접 과열 기합(Charge_Loop) → 공중 도약 노심 강하(LeapStrike) → 크레인 아웃 와이드.
	// 처형 자리: 세 보스 모두 머리 앞. 서서 헐떡이는 잔열은 정면, 쓰러진 잔향·흑관은 머리가 놓인 쪽 바깥이 된다.
	JanyeolExecution.ExecutionSpotBone = TEXT("head");
	JanyeolExecution.Duration = 3.95f;
	JanyeolExecution.ImpactDelay = 2.83f;
	JanyeolExecution.MontagePlayRate = 0.82f;
	JanyeolExecution.HitStop = 0.20f;
	JanyeolExecution.SlowMotionDilation = 0.20f;
	JanyeolExecution.SlowMotionSeconds = 0.75f;
	JanyeolExecution.ShakeIntensity = 1.40f;
	JanyeolExecution.FlashAlpha = 0.36f;
	JanyeolExecution.FlashDuration = 0.24f;
	JanyeolExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.72f, 0.85f),
		MakeMotionStep(2.32f, 0.82f)
	};
	JanyeolExecution.Impacts = {
		MakeImpactEvent(0.46f, 0.07f, 0.65f, 0.16f, 0.52f, 0.12f, 0.14f, 1.40f, 1.f, false),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.72f, 0.16f, 0.15f, 1.50f, 1.f, false),
		MakeImpactEvent(1.86f, 0.f, 0.55f, 0.34f, 0.32f, 0.12f, 0.16f, 0.90f, 1.f, true),
		MakeImpactEvent(2.83f, 0.20f, 0.20f, 0.75f, 1.40f, 0.36f, 0.24f, 2.2f, 1.9f, false)
	};
	JanyeolExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(48.f, 1.65f, 0.08f, -0.14f, 54.f, 0.22f, 0.16f, 0.3f, true, 0.52f, 0.14f)),
		MakeCut(0.88f, MakeDefaultShot(38.f, 1.52f, 0.04f, -0.18f, 50.f, 0.2f, 0.f, 0.3f, true, 0.68f, 0.14f)),
		MakeCut(1.72f, MakeDefaultShot(26.f, 1.32f, -0.06f, -0.18f, 48.f, 0.22f, 0.f, 0.3f, true, 0.82f, 0.12f)),
		MakeCut(2.66f, MakeDefaultShot(-28.f, 1.82f, 0.06f, -0.24f, 48.f, 0.2f, 0.f, 0.3f, true, 0.65f, 0.12f)),
		MakeCut(3.38f, MakeDefaultShot(26.f, 2.25f, 0.28f, -0.02f, 58.f, 0.35f, 0.f, 0.4f, true, 0.26f, -0.1f))
	};
	// 보스 반응: 두 강베기에 움찔·신음, 공중 도약 강하에는 목·머리를 아래로 찍어 꺾는다(차지는 나이트 쪽 연출이라 반응 없음).
	// 서 있는 잔열의 정면 피격 애니(behit_back)는 상체를 크게 일으켜(세기 0.45에 머리가 약 2.6m 솟는다) 강베기는 약하게 둬서
	// 근접 컷에서 머리가 화면 밖으로 나가지 않게 하고, 마지막 일격만 크게 일어서게 둔다.
	JanyeolExecution.BossPhysicsBone = TEXT("neck_02");
	JanyeolExecution.BossReactions = {
		MakeBossReaction(0.46f, 0.20f, 0.55f),
		MakeBossReaction(1.36f, 0.28f, 0.65f),
		MakeBossReaction(2.83f, 0.85f, 0.90f, true, 950.f, -0.55f, 0.80f, 0.75f)
	};
	// 여운: 크레인 아웃과 같은 쪽 뒤에서 낮게, 노심이 꺼지며 주저앉는 잔열을 올려다본다.
	JanyeolExecution.FinaleSeconds = 2.4f;
	JanyeolExecution.FinaleShot = MakeDefaultShot(26.f, 2.0f, 0.1f, 0.25f, 54.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanyeolExecution.FinaleSlowMotionDilation = 0.6f;
	JanyeolExecution.FinaleSlowMotionSeconds = 0.5f;

	// 잔향 처형 3막 5컷: 수면 2연속 강베기(Heavy_2 → Heavy_3) → 초근접 호흡 차지(Charge_Loop) → 최후 공명 발도 일섬(Charge_Release) → 수면 하이 와이드.
	// 첫 컷은 플레이어 카메라에서 바로 끊고 들어가 수면 로우앵글 돌리 줌으로 나이트를 등장시킨다(구도는 카메라 컴포넌트 "Exec_Janhyang_Cut1").
	JanhyangExecution.ExecutionSpotBone = TEXT("head");
	JanhyangExecution.Duration = 3.95f;
	JanhyangExecution.ImpactDelay = 2.98f;
	JanhyangExecution.MontagePlayRate = 0.76f;
	JanhyangExecution.HitStop = 0.20f;
	JanhyangExecution.SlowMotionDilation = 0.20f;
	JanhyangExecution.SlowMotionSeconds = 0.74f;
	JanhyangExecution.ShakeIntensity = 1.35f;
	JanhyangExecution.FlashAlpha = 0.34f;
	JanhyangExecution.FlashDuration = 0.24f;
	JanhyangExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.72f, 0.85f),
		MakeMotionStep(2.26f, 0.76f)
	};
	JanhyangExecution.Impacts = {
		MakeImpactEvent(0.46f, 0.07f, 0.65f, 0.16f, 0.52f, 0.12f, 0.13f, 1.40f, 1.f, false),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.78f, 0.18f, 0.16f, 1.65f, 1.65f, false),
		MakeImpactEvent(1.86f, 0.f, 0.55f, 0.32f, 0.26f, 0.10f, 0.15f, 0.85f, 1.f, true),
		MakeImpactEvent(2.98f, 0.20f, 0.20f, 0.74f, 1.35f, 0.34f, 0.24f, 2.1f, 2.1f, false)
	};
	JanhyangExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-24.f, 1.55f, -0.05f, -0.1f, 42.f, 0.2f, 0.f, 0.3f, true, 0.5f, 0.30f)),
		MakeCut(0.88f, MakeDefaultShot(42.f, 1.3f, 0.1f, -0.08f, 50.f, 0.2f, 0.f, 0.3f, true, 0.55f, 0.14f)),
		MakeCut(1.72f, MakeDefaultShot(-28.f, 1.25f, 0.05f, -0.1f, 48.f, 0.22f, 0.f, 0.3f, true, 0.72f, 0.12f)),
		MakeCut(2.84f, MakeDefaultShot(34.f, 1.25f, 0.15f, -0.05f, 48.f, 0.2f, 0.f, 0.3f, true, 0.52f, 0.12f)),
		MakeCut(3.42f, MakeDefaultShot(-24.f, 2.2f, 0.58f, -0.15f, 58.f, 0.35f, 0.f, 0.4f, true, 0.24f, -0.08f))
	};
	// 보스 반응: 두 강베기에 움찔·비명, 발도 일섬에는 목·머리를 옆으로 쳐 날려 꺾는다(목 바디가 하나라 neck_01부터).
	JanhyangExecution.BossPhysicsBone = TEXT("neck_01");
	JanhyangExecution.BossReactions = {
		MakeBossReaction(0.46f, 0.45f, 0.55f),
		MakeBossReaction(1.36f, 0.60f, 0.65f),
		MakeBossReaction(2.98f, 0.85f, 0.90f, true, 900.f, 0.15f, 0.80f, 0.75f)
	};
	// 여운: 수면 하이 와이드와 같은 쪽 뒤에서, 물에 쓰러지는 잔향을 보여 준다.
	JanhyangExecution.FinaleSeconds = 2.4f;
	JanhyangExecution.FinaleShot = MakeDefaultShot(-24.f, 2.0f, 0.1f, 0.2f, 56.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanhyangExecution.FinaleSlowMotionDilation = 0.6f;
	JanhyangExecution.FinaleSlowMotionSeconds = 0.5f;

	// 흑관 처형 3막 5컷: 외갑 강타 1타(Heavy_2) → 초근접 과부하 기합(Charge_Loop) → 최후 대지 분쇄 스매시(HeavySmash) → 붕괴 전신 와이드.
	HeukgwanExecution.ExecutionSpotBone = TEXT("head");
	HeukgwanExecution.Duration = 3.70f;
	HeukgwanExecution.ImpactDelay = 2.45f;
	HeukgwanExecution.MontagePlayRate = 0.72f;
	HeukgwanExecution.HitStop = 0.22f;
	HeukgwanExecution.SlowMotionDilation = 0.20f;
	HeukgwanExecution.SlowMotionSeconds = 0.76f;
	HeukgwanExecution.ShakeIntensity = 1.50f;
	HeukgwanExecution.FlashAlpha = 0.36f;
	HeukgwanExecution.FlashDuration = 0.24f;
	HeukgwanExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.92f),
		MakeMotionStep(0.94f, 0.85f),
		MakeMotionStep(1.56f, 0.72f)
	};
	HeukgwanExecution.Impacts = {
		MakeImpactEvent(0.47f, 0.08f, 0.62f, 0.16f, 0.65f, 0.14f, 0.14f, 1.55f, 1.f, false),
		MakeImpactEvent(1.12f, 0.f, 0.55f, 0.34f, 0.34f, 0.11f, 0.15f, 0.90f, 1.f, true),
		MakeImpactEvent(2.45f, 0.22f, 0.20f, 0.76f, 1.50f, 0.36f, 0.24f, 2.2f, 2.0f, false)
	};
	HeukgwanExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(36.f, 2.15f, -0.22f, -0.42f, 56.f, 0.25f, 0.22f, 0.3f, true, 0.42f, 0.12f)),
		MakeCut(0.44f, MakeDefaultShot(-38.f, 1.92f, -0.26f, -0.46f, 50.f, 0.2f, 0.f, 0.3f, true, 0.52f, 0.12f)),
		MakeCut(0.94f, MakeDefaultShot(22.f, 1.52f, -0.36f, -0.52f, 46.f, 0.25f, 0.f, 0.3f, true, 0.88f, 0.12f)),
		MakeCut(2.32f, MakeDefaultShot(-26.f, 1.88f, -0.24f, -0.48f, 48.f, 0.2f, 0.f, 0.3f, true, 0.5f, 0.12f)),
		MakeCut(3.10f, MakeDefaultShot(22.f, 2.55f, 0.1f, -0.35f, 60.f, 0.35f, 0.f, 0.4f, true, 0.24f, -0.1f))
	};
	// 보스 반응: 외갑 강타에 움찔·신음, 대지 분쇄 스매시에는 목·머리를 바닥으로 내리찍는다(사망 래그돌과 같은 neck_02 사슬).
	HeukgwanExecution.BossPhysicsBone = TEXT("neck_02");
	HeukgwanExecution.BossReactions = {
		MakeBossReaction(0.47f, 0.55f, 0.65f),
		MakeBossReaction(2.45f, 0.85f, 0.90f, true, 1000.f, -0.70f, 0.80f, 0.75f)
	};
	// 여운: 큰 몸이 무너지는 데 시간이 걸려 조금 길게, 시야각을 넓혀 날개까지 담는다.
	HeukgwanExecution.FinaleSeconds = 2.6f;
	HeukgwanExecution.FinaleShot = MakeDefaultShot(22.f, 2.2f, 0.1f, 0.35f, 60.f, 0.5f, 0.f, 1.2f, true, 0.f, 0.05f);
	HeukgwanExecution.FinaleSlowMotionDilation = 0.6f;
	HeukgwanExecution.FinaleSlowMotionSeconds = 0.5f;

	// 기본 처형 프로필(새 보스·예외 보스용 2컷).
	DefaultExecution.Duration = 2.2f;
	DefaultExecution.ImpactDelay = 0.85f;
	DefaultExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-55.f, 1.6f, 0.15f, 0.f, 54.f, 0.25f, 0.2f, 0.3f, true, 0.45f, 0.12f)),
		MakeCut(0.8f, MakeDefaultShot(45.f, 1.25f, 0.1f, 0.f, 46.f, 0.25f, 0.f, 0.4f, true, 0.5f, 0.1f))
	};
	DefaultExecution.FinaleSeconds = 2.0f;
	DefaultExecution.FinaleShot = MakeDefaultShot(30.f, 2.0f, 0.1f, 0.2f, 56.f, 0.5f, 0.f, 1.0f, true, 0.f, 0.05f);
}

void UknightFinalUltimateExecutionComponent::BeginPlay()
{
	Super::BeginPlay();
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
	{
		Raid->OnUltimateInteractionRequested.AddUniqueDynamic(this, &ThisClass::HandleInteractionRequested);
		if (auto* State = GetWorld()->GetGameState<AknightRaidGameState>())
			State->OnRaidPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandleRaidPhaseChanged);
		SetComponentTickEnabled(true);
	}
}

void UknightFinalUltimateExecutionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelSequence(TEXT("end play"));
	HideRangeMarker();
	if (auto* World = GetWorld())
	{
		if (auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>())
			Raid->OnUltimateInteractionRequested.RemoveDynamic(this, &ThisClass::HandleInteractionRequested);
		if (auto* State = World->GetGameState<AknightRaidGameState>())
			State->OnRaidPhaseChanged.RemoveDynamic(this, &ThisClass::HandleRaidPhaseChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UknightFinalUltimateExecutionComponent::HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase)
{
	if (NewPhase == EknightRaidPhase::Success || NewPhase == EknightRaidPhase::Failed || NewPhase == EknightRaidPhase::Returning)
	{
		CancelSequence(TEXT("raid ended"));
		HideRangeMarker();
	}
}

void UknightFinalUltimateExecutionComponent::HandleInteractionRequested(AknightMonsterCharacterBase* Monster, int32 Round,
	EknightUltimateInteraction Interaction, FGuid RequestId)
{
	auto* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled() || !Monster || !RequestId.IsValid() || IsSequenceActive()) return;

	HideRangeMarker();
	SequenceRequestId = RequestId;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: approved request %s round=%d kind=%d"),
		*RequestId.ToString(), Round, static_cast<int32>(Interaction));
	if (Interaction == EknightUltimateInteraction::CoreStab)
		StartCoreStabSequence(*Monster, *Player, Round);
	else if (Interaction == EknightUltimateInteraction::Execution)
		StartExecutionSequence(*Monster, *Player);
}

void UknightFinalUltimateExecutionComponent::HideRangeMarker()
{
	if (!bRangeMarkerVisible) return;
	bRangeMarkerVisible = false;
	MarkerKind = EknightUltimateInteraction::None;
	if (RangeLines) RangeLines->Flush();
	if (RangeEffect) RangeEffect->DeactivateImmediate();
}

void UknightFinalUltimateExecutionComponent::UpdateRangeMarker(APawn* Player)
{
	auto* World = GetWorld();
	const auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>();
	const auto* Monster = Raid ? Raid->GetUltimateBoss() : nullptr;
	auto Kind = Monster ? Raid->GetAvailableUltimateInteraction(Player) : EknightUltimateInteraction::None;
	// 처형 자리가 있는 보스는 자리 밖에 있어도 처형 대기 동안 그 자리를 바닥에 보여 준다(F는 그 원 안에서만).
	FVector SpotLocation = FVector::ZeroVector;
	float SpotRadius = 0.f;
	const bool bSpot = Monster && Raid->IsUltimateExecutionOffered() && GetExecutionSpot(*Monster, *Player, SpotLocation, SpotRadius);
	if (bSpot)
	{
		Kind = EknightUltimateInteraction::Execution;
	}
	if (Kind == EknightUltimateInteraction::None)
	{
		HideRangeMarker();
		return;
	}

	const FVector Center = bSpot ? SpotLocation - FVector::UpVector * Player->GetSimpleCollisionHalfHeight()
		: Monster->GetActorLocation() - FVector::UpVector * Monster->GetSimpleCollisionHalfHeight();
	const bool bNewMarker = Kind != MarkerKind;
	if (!bNewMarker && Center.Equals(MarkerCenter, 8.)) return;
	if (bNewMarker) HideRangeMarker();
	MarkerCenter = Center;
	MarkerKind = Kind;
	bRangeMarkerVisible = true;
	const float Radius = bSpot ? SpotRadius : Raid->GetUltimateInteractionRadius(Kind);
	FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(KnightUltimateMarker), false, Monster);
	GroundQuery.AddIgnoredActor(Player);
	const FCollisionObjectQueryParams GroundObjects(ECC_WorldStatic);
	const auto TraceGround = [World, &GroundObjects, &GroundQuery](const FVector& Point, FVector& OutGround)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Point + FVector(0, 0, 300), Point - FVector(0, 0, 950),
			GroundObjects, GroundQuery)) return false;
		OutGround = Hit.ImpactPoint + FVector(0, 0, 4);
		return true;
	};

	if (auto* Effect = Kind == EknightUltimateInteraction::CoreStab ? CoreStabMarkerEffect.Get() : ExecutionMarkerEffect.Get())
	{
		if (!RangeEffect)
		{
			RangeEffect = NewObject<UNiagaraComponent>(GetOwner());
			RangeEffect->SetAutoActivate(false);
			RangeEffect->RegisterComponent();
		}
		FVector Ground = Center;
		TraceGround(Center, Ground);
		RangeEffect->SetWorldLocation(Ground);
		RangeEffect->SetWorldScale3D(FVector(MarkerEffectScale));
		if (bNewMarker)
		{
			RangeEffect->SetAsset(Effect);
			RangeEffect->SetVariableFloat(TEXT("User.Radius"), Radius);
			RangeEffect->Activate(true);
		}
		return;
	}

	if (!RangeLines)
	{
		RangeLines = NewObject<ULineBatchComponent>(GetOwner());
		RangeLines->RegisterComponent();
	}
	RangeLines->Flush();
	constexpr int32 Segments = 48;
	TArray<FBatchedLine, TInlineAllocator<Segments>> Lines;
	FVector Previous;
	bool bPreviousOnGround = false;
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		float Sin, Cos;
		FMath::SinCos(&Sin, &Cos, 2.f * PI * Index / Segments);
		FVector Contact;
		const bool bOnGround = TraceGround(Center + FVector(Cos * Radius, Sin * Radius, 0), Contact);
		if (bPreviousOnGround && bOnGround)
			Lines.Emplace(Previous, Contact, FLinearColor(.82f, .45f, .17f), -1.f, 3.f, SDPG_World);
		bPreviousOnGround = bOnGround;
		if (bOnGround) Previous = Contact;
	}
	RangeLines->DrawLines(Lines);
}

void UknightFinalUltimateExecutionComponent::StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightUltimateInteraction::CoreStab;
	SequenceStabRound = Round;
	ActiveExecutionProfile = nullptr;
	ActiveExecutionProfileName = NAME_None;
	ActiveCutIndex = INDEX_NONE;
	ActiveMotionStepIndex = INDEX_NONE;
	TriggeredImpactFlags.Reset();
	SequenceStartTime = World->GetTimeSeconds();
	SequenceEndTime = SequenceStartTime + CoreStabDuration;

	if (!bCoreStabKeepsPlayerAttack)
	{
		if (ACharacter* const Character = Cast<ACharacter>(&Player))
		{
			if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
			{
				Movement->StopMovementImmediately();
			}
		}
		EnsureWeaponInHand(Player);
		AlignPlayerToStrikeSurface(Monster, Player, true);
	}
	ApplyPlayerProtection(true, true);
	// 휘두른 공격을 그대로 보여 줄 때는 몽타주를 바꾸지 않는다(카메라·슬로모션·충격만).
	if (!bCoreStabKeepsPlayerAttack)
	{
		PlayMontageSafe(Player, SelectStanceMontage(Player, CoreStabMontage, CoreStabMontage1H), CoreStabMontagePlayRate);
	}

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		// 슬로모션 중 카메라가 먼저 꺼지지 않게 여유 시간을 주고 FinishCoreStabSequence에서 정확히 종료한다.
		UltimateCamera->PlayExternalShot(&Monster, CoreStabShot, CoreStabDuration + 2.f, TEXT("CoreStab"));
	}

	const float ImpactDelay = FMath::Clamp(CoreStabImpactDelay, 0.f, FMath::Max(0.f, CoreStabDuration - 0.05f));
	const bool bHasImpact = CoreStabHitStop > 0.f || CoreStabShake > 0.f || CoreStabFlashAlpha > 0.f
		|| CoreStabSlowMotionSeconds > 0.f || CoreStabImpactEffect != nullptr || CoreStabImpactSound != nullptr;
	if (bHasImpact)
	{
		if (ImpactDelay > 0.f)
		{
			World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
		}
		else
		{
			HandleSequenceImpact();
		}
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishSequence, CoreStabDuration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: core stab start on %s (round %d, %.2fs)"), *Monster.GetName(), Round, CoreStabDuration);
}

void UknightFinalUltimateExecutionComponent::StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	FName ProfileName = NAME_None;
	const FknightFinalExecutionProfile& Profile = SelectExecutionProfile(Monster, ProfileName);

	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightUltimateInteraction::Execution;
	SequenceStabRound = 0;
	ActiveExecutionProfile = &Profile;
	ActiveExecutionProfileName = ProfileName;
	ActiveCutIndex = INDEX_NONE;
	ActiveMotionStepIndex = INDEX_NONE;
	TriggeredImpactFlags.Init(false, Profile.Impacts.Num());
	TriggeredBossReactionFlags.Init(false, Profile.BossReactions.Num());
	StopBossPhysicsKick();
	SequenceStartTime = World->GetTimeSeconds();
	SequenceEndTime = SequenceStartTime + Profile.Duration;

	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	EnsureWeaponInHand(Player);
	AlignPlayerToStrikeSurface(Monster, Player, false);
	ApplyPlayerProtection(true, true);
	if (Profile.MotionSteps.IsEmpty())
	{
		PlayMontageSafe(Player, SelectStanceMontage(Player, Profile.Montage2H, Profile.Montage1H), Profile.MontagePlayRate);
	}
	AdvanceExecutionTimeline(0.0);

	if (Profile.Impacts.IsEmpty())
	{
		const float ImpactDelay = FMath::Clamp(Profile.ImpactDelay, 0.f, FMath::Max(0.f, Profile.Duration - 0.05f));
		const bool bHasImpact = Profile.HitStop > 0.f || Profile.ShakeIntensity > 0.f || Profile.FlashAlpha > 0.f
			|| Profile.SlowMotionSeconds > 0.f || Profile.ImpactEffect != nullptr || Profile.ImpactSound != nullptr;
		if (bHasImpact)
		{
			if (ImpactDelay > 0.f)
			{
				World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
			}
			else
			{
				HandleSequenceImpact();
			}
		}
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishSequence, Profile.Duration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution start on %s [profile %s, %d steps, %d impacts, %d cuts, %.2fs]"),
		*Monster.GetName(), *ProfileName.ToString(), Profile.MotionSteps.Num(), Profile.Impacts.Num(), Profile.Cuts.Num(), Profile.Duration);
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionTimeline(double Elapsed)
{
	AdvanceExecutionMotion(Elapsed);
	AdvanceExecutionImpacts(Elapsed);
	AdvanceBossReactions(Elapsed);
	AdvanceExecutionCut(Elapsed);
}

void UknightFinalUltimateExecutionComponent::AdvanceBossReactions(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->BossReactions.IsEmpty())
	{
		return;
	}
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (!Player || !Monster)
	{
		return;
	}
	const TArray<FknightExecutionBossReaction>& Reactions = ActiveExecutionProfile->BossReactions;
	if (TriggeredBossReactionFlags.Num() != Reactions.Num())
	{
		TriggeredBossReactionFlags.Init(false, Reactions.Num());
	}
	for (int32 Index = 0; Index < Reactions.Num(); ++Index)
	{
		if (TriggeredBossReactionFlags[Index] || Reactions[Index].TriggerTime > Elapsed + 0.001)
		{
			continue;
		}
		TriggeredBossReactionFlags[Index] = true;
		if (CVarExecutionBossReaction.GetValueOnGameThread() != 0)
		{
			PlayBossReaction(*Monster, *Player, Reactions[Index], Index);
		}
	}
}

void UknightFinalUltimateExecutionComponent::PlayBossReaction(AknightMonsterCharacterBase& Monster, const APawn& Player,
	const FknightExecutionBossReaction& Reaction, int32 Index)
{
	const FknightFinalExecutionProfile& Profile = *ActiveExecutionProfile;
	// 움찔 방향은 나이트가 있는 쪽(보스 기준 앞·뒤·좌·우)에서 고른다. 애니메이션 시간이라 히트스톱이 끝난 뒤 크게 보인다.
	Monster.PlayScriptedHitFlinch(Player.GetActorLocation(), Reaction.FlinchStrength, Reaction.FlinchSeconds);
	USoundBase* const Voice = !Reaction.bVoice ? nullptr
		: (Reaction.bFinalBlow && Profile.BossFinalVoice) ? Profile.BossFinalVoice.Get() : Profile.BossHitVoice.Get();
	if (Voice)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Voice, bHasStrikeSurface ? StrikeSurfacePoint : Monster.GetActorLocation());
	}
	const bool bKick = Reaction.PhysicsKick > 0.f && !Profile.BossPhysicsBone.IsNone();
	if (bKick)
	{
		StartBossPhysicsKick(Monster, Player, Reaction, Profile.BossPhysicsBone);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss reaction %d (%s, flinch %.2f/%.2fs, voice %s, kick %.0fcm/s up %+.2f on %s)"),
		Index + 1, *ActiveExecutionProfileName.ToString(), Reaction.FlinchStrength, Reaction.FlinchSeconds, *GetNameSafe(Voice),
		bKick ? Reaction.PhysicsKick : 0.f, Reaction.PhysicsKickUp, bKick ? *Profile.BossPhysicsBone.ToString() : TEXT("-"));
}

void UknightFinalUltimateExecutionComponent::StartBossPhysicsKick(AknightMonsterCharacterBase& Monster, const APawn& Player,
	const FknightExecutionBossReaction& Reaction, FName Bone)
{
	StopBossPhysicsKick();
	USkeletalMeshComponent* const Mesh = Monster.GetMesh();
	if (!Mesh || !Mesh->IsRegistered() || !Mesh->GetBodyInstance(Bone))
	{
		UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: boss physics kick skipped (no body %s on %s)"),
			*Bone.ToString(), *Monster.GetName());
		return;
	}
	KickMesh = Mesh;
	KickBone = Bone;
	KickOldCollision = Mesh->GetCollisionEnabled();
	KickOldPawnResponse = Mesh->GetCollisionResponseToChannel(ECC_Pawn);
	// 바디를 시뮬레이션하려면 메시 충돌에 물리가 있어야 한다. 꺾이는 머리가 나이트 캡슐을 밀지 않게 폰과는 잠깐 겹친다.
	if (!CollisionEnabledHasPhysics(KickOldCollision))
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	// 애니메이션 자세를 따라가는 모터를 걸어, 얻어맞은 목·머리가 축 처지지 않고 탄력 있게 되돌아오게 한다.
	KickPhysicalAnimation = NewObject<UPhysicalAnimationComponent>(&Monster);
	KickPhysicalAnimation->RegisterComponent();
	KickPhysicalAnimation->SetSkeletalMeshComponent(Mesh);
	FPhysicalAnimationData Drive;
	Drive.bIsLocalSimulation = true;
	Drive.OrientationStrength = Reaction.PhysicsSpring;
	Drive.AngularVelocityStrength = Reaction.PhysicsSpring * 0.1f;
	Drive.PositionStrength = 0.f;
	Drive.VelocityStrength = 0.f;
	KickPhysicalAnimation->ApplyPhysicalAnimationSettingsBelow(Bone, Drive, true);

	Mesh->SetAllBodiesBelowSimulatePhysics(Bone, true, true);
	Mesh->SetAllBodiesBelowPhysicsBlendWeight(Bone, Reaction.PhysicsBlend, false, true);
	FVector Direction = Mesh->GetBoneLocation(Bone) - Player.GetActorLocation();
	Direction.Z = 0.f;
	Direction = (Direction.GetSafeNormal() + FVector::UpVector * Reaction.PhysicsKickUp).GetSafeNormal();
	Mesh->AddImpulseToAllBodiesBelow(Direction * Reaction.PhysicsKick, Bone, true, true);

	KickStartTime = GetWorld()->GetTimeSeconds();
	KickSeconds = FMath::Max(Reaction.PhysicsSeconds, 0.05f);
	KickBlend = Reaction.PhysicsBlend;
	bKickActive = true;
}

void UknightFinalUltimateExecutionComponent::UpdateBossPhysicsKick()
{
	if (!bKickActive)
	{
		return;
	}
	USkeletalMeshComponent* const Mesh = KickMesh.Get();
	const UWorld* const World = GetWorld();
	if (!Mesh || !World)
	{
		StopBossPhysicsKick();
		return;
	}
	const float T = static_cast<float>((World->GetTimeSeconds() - KickStartTime) / KickSeconds);
	if (T >= 1.f)
	{
		StopBossPhysicsKick();
		return;
	}
	// 앞 25%는 물리 그대로 휘청이고, 그 뒤로 애니메이션 자세로 부드럽게 돌아온다.
	const float Fade = T < 0.25f ? 1.f : 1.f - FMath::SmoothStep(0.25f, 1.f, T);
	Mesh->SetAllBodiesBelowPhysicsBlendWeight(KickBone, KickBlend * Fade, false, true);
}

void UknightFinalUltimateExecutionComponent::StopBossPhysicsKick()
{
	if (!bKickActive && !KickPhysicalAnimation)
	{
		return;
	}
	bKickActive = false;
	if (KickPhysicalAnimation)
	{
		KickPhysicalAnimation->DestroyComponent();
		KickPhysicalAnimation = nullptr;
	}
	if (USkeletalMeshComponent* const Mesh = KickMesh.Get())
	{
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(KickBone, 0.f, false, true);
		Mesh->SetAllBodiesBelowSimulatePhysics(KickBone, false, true);
		Mesh->SetCollisionResponseToChannel(ECC_Pawn, KickOldPawnResponse);
		if (Mesh->GetCollisionEnabled() != KickOldCollision)
		{
			Mesh->SetCollisionEnabled(KickOldCollision);
		}
	}
	KickMesh.Reset();
	KickBone = NAME_None;
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionMotion(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->MotionSteps.IsEmpty())
	{
		return;
	}
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (!Player || !Monster)
	{
		return;
	}
	const TArray<FknightExecutionMotionStep>& Steps = ActiveExecutionProfile->MotionSteps;
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Steps.Num(); ++Index)
	{
		if (Steps[Index].StartTime <= Elapsed + 0.001 && Steps[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Steps[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE || BestIndex == ActiveMotionStepIndex)
	{
		return;
	}
	ActiveMotionStepIndex = BestIndex;
	const FknightExecutionMotionStep& Step = Steps[BestIndex];
	if (bHasStrikeSurface && BestIndex > 0)
	{
		// 이전 스텝의 루트 모션으로 보스 표면에서 너무 밀리거나 파고들었으면 타격 지점으로 다시 맞춘다.
		const float DriftFromStand = FVector::Dist2D(Player->GetActorLocation(), StrikeStandLocation);
		const float DistToSurface = FVector::Dist2D(Player->GetActorLocation(), StrikeSurfacePoint);
		if (DriftFromStand > 65.f || DistToSurface < 55.f)
		{
			Player->SetActorLocation(StrikeStandLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	if (Step.bFaceBoss)
	{
		FaceBoss(*Player, *Monster);
	}
	if (bHasStrikeSurface)
	{
		UpdateExecutionWarpTarget(*Player, StrikeStandLocation, Player->GetActorRotation());
	}
	UAnimMontage* const Montage = SelectStanceMontage(*Player, Step.Montage2H, Step.Montage1H);
	PlayMontageSafe(*Player, Montage, Step.PlayRate);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: motion %d/%d (%s, rate=%.2f, t=%.2fs)"),
		BestIndex + 1, Steps.Num(), *GetNameSafe(Montage), Step.PlayRate, Elapsed);
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionImpacts(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->Impacts.IsEmpty())
	{
		return;
	}
	const TArray<FknightExecutionImpactEvent>& Impacts = ActiveExecutionProfile->Impacts;
	if (TriggeredImpactFlags.Num() != Impacts.Num())
	{
		TriggeredImpactFlags.Init(false, Impacts.Num());
	}
	for (int32 Index = 0; Index < Impacts.Num(); ++Index)
	{
		if (TriggeredImpactFlags[Index] || Impacts[Index].TriggerTime > Elapsed + 0.001)
		{
			continue;
		}
		TriggeredImpactFlags[Index] = true;
		const FknightExecutionImpactEvent& Event = Impacts[Index];
		const FString Label = FString::Printf(TEXT("%s#%d"), *ActiveExecutionProfileName.ToString(), Index + 1);
		TriggerImpactFeedback(Event.HitStop, Event.SlowMotionDilation, Event.SlowMotionSeconds, Event.ShakeIntensity,
			Event.FlashAlpha, Event.FlashDuration, Event.Effect, Event.EffectScale, Event.SecondaryEffect,
			Event.SecondaryEffectScale, Event.bSpawnEffectOnPlayer, Event.Sound, *Label);
	}
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionCut(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile)
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera();
	UWorld* const World = GetWorld();
	if (!Monster || !UltimateCamera || !World)
	{
		return;
	}
	const TArray<FknightExecutionCut>& Cuts = ActiveExecutionProfile->Cuts;
	if (Cuts.IsEmpty())
	{
		if (ActiveCutIndex == INDEX_NONE)
		{
			ActiveCutIndex = 0;
			const float Remaining = FMath::Max(0.5f, static_cast<float>(SequenceEndTime - World->GetTimeSeconds()) + 2.f);
			UltimateCamera->PlayExternalShot(Monster, ExecutionShot, Remaining, TEXT("Execution"));
		}
		return;
	}
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Cuts.Num(); ++Index)
	{
		if (Cuts[Index].StartTime <= Elapsed + 0.001 && Cuts[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Cuts[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE)
	{
		BestIndex = 0;
	}
	if (BestIndex == ActiveCutIndex)
	{
		return;
	}
	ActiveCutIndex = BestIndex;
	// 이 컷의 길이를 계산해 DriftIn 진행률이 컷 길이에 맞춰 움직이도록 넘긴다(마지막 컷은 종료까지).
	float NextCutStart = ActiveExecutionProfile->Duration;
	for (const FknightExecutionCut& Candidate : Cuts)
	{
		if (Candidate.StartTime > Cuts[BestIndex].StartTime + 0.001f && Candidate.StartTime < NextCutStart)
		{
			NextCutStart = Candidate.StartTime;
		}
	}
	const float CutDuration = FMath::Max(0.25f, NextCutStart - Cuts[BestIndex].StartTime);
	const FName CutLabel(*FString::Printf(TEXT("Exec_%s_Cut%d"), *ActiveExecutionProfileName.ToString(), BestIndex + 1));
	UltimateCamera->PlayExternalShot(Monster, Cuts[BestIndex].Shot, CutDuration + 1.5f, CutLabel);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: cut %d/%d (%s, t=%.2fs)"), BestIndex + 1, Cuts.Num(), *CutLabel.ToString(), Elapsed);
}

void UknightFinalUltimateExecutionComponent::HandleSequenceImpact()
{
	if (SequenceMode == EknightUltimateInteraction::None)
	{
		return;
	}
	const bool bCoreStab = SequenceMode == EknightUltimateInteraction::CoreStab;
	if (bCoreStab)
	{
		TriggerImpactFeedback(CoreStabHitStop, CoreStabSlowMotionDilation, CoreStabSlowMotionSeconds, CoreStabShake,
			// 휘두른 공격을 그대로 보여 줄 때는 찌르기 충격 이펙트(양손 찌르기 고리)를 띄우지 않는다.
			CoreStabFlashAlpha, 0.22f, bCoreStabKeepsPlayerAttack ? nullptr : CoreStabImpactEffect.Get(), CoreStabImpactEffectScale, nullptr, 1.f, false,
			CoreStabImpactSound, TEXT("CoreStab"));
	}
	else if (ActiveExecutionProfile)
	{
		TriggerImpactFeedback(ActiveExecutionProfile->HitStop, ActiveExecutionProfile->SlowMotionDilation,
			ActiveExecutionProfile->SlowMotionSeconds, ActiveExecutionProfile->ShakeIntensity,
			ActiveExecutionProfile->FlashAlpha, ActiveExecutionProfile->FlashDuration,
			ActiveExecutionProfile->ImpactEffect, ActiveExecutionProfile->ImpactEffectScale, nullptr, 1.f, false,
			ActiveExecutionProfile->ImpactSound, *ActiveExecutionProfileName.ToString());
	}
}

void UknightFinalUltimateExecutionComponent::TriggerImpactFeedback(float HitStop, float SlowDilation, float SlowSeconds, float Shake,
	float FlashAlpha, float FlashDuration, UNiagaraSystem* Effect, float EffectScale, UNiagaraSystem* SecondaryEffect,
	float SecondaryEffectScale, bool bOnPlayer, USoundBase* Sound, const TCHAR* Label)
{
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (HitStop > 0.f)
	{
		for (AActor* const Actor : { static_cast<AActor*>(Player), static_cast<AActor*>(Monster) })
		{
			if (UknightHitStopComponent* const HitStopComp = Actor ? Actor->FindComponentByClass<UknightHitStopComponent>() : nullptr)
			{
				HitStopComp->ApplyHitStop(HitStop);
			}
		}
	}
	if (SlowSeconds > 0.f && SlowDilation < 0.99f)
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(this, SlowDilation, SlowSeconds);
	}
	if (Shake > 0.f && Player)
	{
		if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
		{
			if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
			{
				CameraManager->PlayHeavyImpactShake(Shake);
			}
		}
	}
	if (FlashAlpha > 0.f && Player)
	{
		PlayCameraFlash(*Player, FlashAlpha, FlashDuration);
	}
	if (Monster && Player)
	{
		SpawnImpactFX(*Monster, *Player, Effect, EffectScale, SecondaryEffect, SecondaryEffectScale, bOnPlayer, Sound);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: impact (%s, hitstop=%.2fs slow=%.2fx/%.2fs flash=%.2f)"),
		Label, HitStop, SlowDilation, SlowSeconds, FlashAlpha);
}

void UknightFinalUltimateExecutionComponent::FinishSequence()
{
	auto* World = GetWorld();
	auto* Raid = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	auto* Monster = SequenceBoss.Get();
	const FGuid RequestId = SequenceRequestId;
	const int32 Round = SequenceStabRound;
	const auto Kind = SequenceMode;
	if (Kind == EknightUltimateInteraction::None) return;
	APawn* const Player = SequencePlayer.Get();
	const FknightFinalExecutionProfile* const FinishedProfile = Kind == EknightUltimateInteraction::Execution ? ActiveExecutionProfile : nullptr;
	const FName FinishedProfileName = ActiveExecutionProfileName;
	const bool bPlayFinale = FinishedProfile && FinishedProfile->FinaleSeconds > 0.f;

	// 시간표가 정상으로 끝났다. 게임 흐름에 알리기 전에 연출 상태를 정리하되, 컷은 바로 끊지 않는다.
	// 처형은 여운 컷이 지금 컷을 이어받고, 찌르기는 짧게 블렌드해 플레이어 카메라로 돌아간다.
	CancelSequence(nullptr, bPlayFinale ? -1.f : (Kind == EknightUltimateInteraction::CoreStab ? CoreStabReturnBlendTime : 0.f));
	bool bAccepted = false;
	if (Raid && Kind == EknightUltimateInteraction::CoreStab)
	{
		ApplyPlayerProtection(true, false);
		if (CoreStabInvulnerableGrace > 0.f)
			World->GetTimerManager().SetTimer(InvulnerableGraceTimer, this, &ThisClass::ClearInvulnerableLater, CoreStabInvulnerableGrace, false);
		else
			ClearInvulnerableLater();
		bAccepted = Raid->NotifyUltimateCoreStabFinished(Monster, Round, RequestId);
	}
	else if (Raid)
	{
		bAccepted = Raid->NotifyUltimateExecutionFinished(Monster, RequestId);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: timeline finished id=%s round=%d kind=%d accepted=%d"),
		*RequestId.ToString(), Round, static_cast<int32>(Kind), bAccepted);
	if (bPlayFinale)
	{
		PlayExecutionFinale(Monster, Player, *FinishedProfile, FinishedProfileName, bAccepted);
	}
}

void UknightFinalUltimateExecutionComponent::PlayExecutionFinale(AknightMonsterCharacterBase* Monster, APawn* Player,
	const FknightFinalExecutionProfile& Profile, FName ProfileName, bool bAccepted)
{
	UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera();
	if (!UltimateCamera)
	{
		return;
	}
	const float ReturnBlend = Profile.FinaleShot.BlendOut;
	// 처형이 받아들여지지 않았으면(레이드가 이미 끝남 등) 쓰러지는 장면이 없으므로 여운 없이 부드럽게 돌아간다.
	if (!bAccepted || !Monster || !Player)
	{
		UltimateCamera->StopExternalShot(ReturnBlend);
		return;
	}
	// 여운 컷이 끝나 플레이어 카메라로 돌아왔을 때 쓰러진 보스를 바라보도록 조작 회전을 미리 맞춘다.
	if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
	{
		FRotator Facing = (Monster->GetActorLocation() - Player->GetActorLocation()).Rotation();
		Facing.Pitch = FMath::Clamp(Facing.Pitch, -15.f, 0.f);
		Facing.Roll = 0.f;
		PC->SetControlRotation(Facing);
	}
	const FName Label(*FString::Printf(TEXT("Exec_%s_Finale"), *ProfileName.ToString()));
	if (!UltimateCamera->PlayExternalShot(Monster, Profile.FinaleShot, Profile.FinaleSeconds, Label))
	{
		UltimateCamera->StopExternalShot(ReturnBlend);
		return;
	}
	if (Profile.FinaleSlowMotionSeconds > 0.f && Profile.FinaleSlowMotionDilation < 0.99f)
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(this, Profile.FinaleSlowMotionDilation, Profile.FinaleSlowMotionSeconds);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: finale %s (%.1fs, slow=%.2fx/%.2fs, return blend %.2fs)"),
		*Label.ToString(), Profile.FinaleSeconds, Profile.FinaleSlowMotionDilation, Profile.FinaleSlowMotionSeconds, ReturnBlend);
}

void UknightFinalUltimateExecutionComponent::CancelSequence(const TCHAR* Reason, float ShotBlendOut)
{
	if (auto* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ImpactTimer);
		World->GetTimerManager().ClearTimer(SequenceTimer);
		World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	}
	if (IsSequenceActive())
	{
		if (Reason) UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: sequence cancelled (%s)"), Reason);
		if (ShotBlendOut >= 0.f)
		{
			if (auto* UltimateCamera = GetUltimateCamera()) UltimateCamera->StopExternalShot(ShotBlendOut);
		}
	}
	ClearExecutionWarpTarget(SequencePlayer.Get());
	SequenceMode = EknightUltimateInteraction::None;
	SequenceRequestId.Invalidate();
	SequenceBoss.Reset();
	SequencePlayer.Reset();
	SequenceStabRound = 0;
	ActiveExecutionProfile = nullptr;
	ActiveExecutionProfileName = NAME_None;
	ActiveCutIndex = INDEX_NONE;
	ActiveMotionStepIndex = INDEX_NONE;
	TriggeredImpactFlags.Reset();
	TriggeredBossReactionFlags.Reset();
	// 게임 모드에 처형 끝을 알리기 전에(FinishSequence가 이 함수를 먼저 부른다) 물리를 돌려 놓아 사망 래그돌·사망 모션과 겹치지 않게 한다.
	StopBossPhysicsKick();
	StrikeSurfacePoint = FVector::ZeroVector;
	StrikeStandLocation = FVector::ZeroVector;
	bHasStrikeSurface = false;
	ClearPlayerProtection();
}

void UknightFinalUltimateExecutionComponent::ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput)
{
	UknightAbilitySystemComponent* const ASC = GetOwnerASC();
	if (!ASC)
	{
		return;
	}
	if (bInvulnerable != bInvulnerableApplied)
	{
		bInvulnerableApplied = bInvulnerable;
		if (bInvulnerable)
		{
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
	}
	if (bBlockInput != bInputBlockedApplied)
	{
		bInputBlockedApplied = bBlockInput;
		if (bBlockInput)
		{
			ASC->ClearAbilityInput();
			ASC->AddLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
	}
}

void UknightFinalUltimateExecutionComponent::ClearPlayerProtection()
{
	ApplyPlayerProtection(false, false);
}

void UknightFinalUltimateExecutionComponent::ClearInvulnerableLater()
{
	ApplyPlayerProtection(false, bInputBlockedApplied);
}

void UknightFinalUltimateExecutionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateBossPhysicsKick();
	auto* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled())
	{
		HideRangeMarker();
		return;
	}
	UpdateRangeMarker(Player);
	if (IsSequenceActive() && (!SequenceBoss.IsValid() || SequenceBoss->IsDead()))
		CancelSequence(TEXT("boss gone"));
	else if (SequenceMode == EknightUltimateInteraction::Execution)
		AdvanceExecutionTimeline(GetWorld()->GetTimeSeconds() - SequenceStartTime);
}

const FknightFinalExecutionProfile& UknightFinalUltimateExecutionComponent::SelectExecutionProfile(const AknightMonsterCharacterBase& Monster,
	FName& OutProfileName) const
{
	if (const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent())
	{
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			const UGameplayAbility* const Instance = Spec.GetPrimaryInstance();
			if (Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
			{
				OutProfileName = TEXT("Janyeol");
				return JanyeolExecution;
			}
			if (Cast<UknightGameplayAbility_JanhyangResonance>(Instance))
			{
				OutProfileName = TEXT("Janhyang");
				return JanhyangExecution;
			}
			if (Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(Instance))
			{
				OutProfileName = TEXT("Heukgwan");
				return HeukgwanExecution;
			}
		}
	}
	const FString ClassName = Monster.GetClass()->GetName();
	if (ClassName.Contains(TEXT("Janyeol")))
	{
		OutProfileName = TEXT("Janyeol");
		return JanyeolExecution;
	}
	if (ClassName.Contains(TEXT("Janhyang")))
	{
		OutProfileName = TEXT("Janhyang");
		return JanhyangExecution;
	}
	if (ClassName.Contains(TEXT("Heukgwan")))
	{
		OutProfileName = TEXT("Heukgwan");
		return HeukgwanExecution;
	}
	OutProfileName = TEXT("Default");
	return DefaultExecution;
}

bool UknightFinalUltimateExecutionComponent::IsPlayerTwoHanded(const APawn& Player) const
{
	const UknightAbilitySystemComponent* const ASC = Player.FindComponentByClass<UknightAbilitySystemComponent>();
	return !ASC || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
}

void UknightFinalUltimateExecutionComponent::EnsureWeaponInHand(APawn& Player) const
{
	const ACharacter* const Character = Cast<ACharacter>(&Player);
	USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	static const FName WeaponHandSocket(TEXT("weapon_r"));
	static const FName WeaponComponentTag(TEXT("Weapon"));
	if (!CharacterMesh || !CharacterMesh->DoesSocketExist(WeaponHandSocket))
	{
		return;
	}
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh && Mesh != CharacterMesh && Mesh->ComponentHasTag(WeaponComponentTag))
		{
			if (Mesh->GetAttachSocketName() != WeaponHandSocket)
			{
				UknightPartsComponent::AttachWeaponToSocket(Mesh, CharacterMesh, WeaponHandSocket);
			}
			return;
		}
	}
}

UAnimMontage* UknightFinalUltimateExecutionComponent::SelectStanceMontage(const APawn& Player, UAnimMontage* Montage2H,
	UAnimMontage* Montage1H) const
{
	const bool bTwoHanded = IsPlayerTwoHanded(Player);
	if (!bTwoHanded && Montage1H)
	{
		return Montage1H;
	}
	return Montage2H ? Montage2H : Montage1H;
}

namespace
{
	/** 한손·양손 칼 리치에 맞춘 부위 표면과 나이트 사이 거리(허공을 치거나 몸속으로 파고들지 않는 밀착 타격 거리). */
	float ExecutionContactStandOff(bool bTwoHanded)
	{
		return bTwoHanded ? 135.f : 110.f;
	}

	/** 처형 자리 뒤쪽에 비어 있어야 할 카메라 공간(cm). 처형 컷 카메라가 나이트에서 3~6m 떨어져 선다. */
	constexpr float ExecutionSpotCameraRoom = 600.f;
}

void UknightFinalUltimateExecutionComponent::AlignPlayerToStrikeSurface(AknightMonsterCharacterBase& Monster, APawn& Player, bool bCoreStab)
{
	const FVector PlayerLoc = Player.GetActorLocation();
	FVector ContactPoint = Monster.GetActorLocation();
	FVector OutwardDir = FVector::ZeroVector;
	bool bFoundReachableBody = false;

	// 처형 자리가 있는 보스는 그 자리(부위 앞)에서 그대로 시작한다. F는 그 자리 안에서만 받으므로 옮기는 거리는 반경 안팎이다.
	FknightExecutionSpot Spot;
	const bool bUseSpot = !bCoreStab && ResolveExecutionSpot(Monster, Player, Spot);
	if (bUseSpot)
	{
		ContactPoint = Spot.Contact;
		OutwardDir = Spot.Outward;
		bFoundReachableBody = true;
	}

	// 보스 스켈레탈 메시의 실제 피직스 바디 중 날개·꼬리·발가락 대신 몸통·가슴·척추·목·머리 핵심 부위 표면을 최우선으로 찾는다.
	FName ChosenBoneName = bUseSpot ? Spot.Bone : NAME_None;
	const USkeletalMeshComponent* const BossMesh = bUseSpot ? nullptr : Monster.GetMesh();
	if (BossMesh)
	{
		auto ClassifyStrikeBone = [](FName BoneName) -> int32
		{
			const FString Lower = BoneName.ToString().ToLower();
			if (Lower.Contains(TEXT("wing")) || Lower.Contains(TEXT("tail"))
				|| Lower.Contains(TEXT("toe")) || Lower.Contains(TEXT("digit"))
				|| Lower.Contains(TEXT("finger")) || Lower.Contains(TEXT("ray"))
				|| Lower.Contains(TEXT("ear")) || Lower.Contains(TEXT("membrane"))
				|| Lower.Contains(TEXT("hook")))
			{
				return 0;
			}
			if (Lower.Contains(TEXT("chest")) || Lower.Contains(TEXT("spine"))
				|| Lower.Contains(TEXT("pelvis")) || Lower.Contains(TEXT("neck"))
				|| Lower.Contains(TEXT("head")) || Lower.Contains(TEXT("torso"))
				|| Lower.Contains(TEXT("body")) || Lower.Contains(TEXT("rib"))
				|| Lower.Contains(TEXT("jaw")))
			{
				return 2;
			}
			return 1;
		};

		const FVector ProbePoint(PlayerLoc.X, PlayerLoc.Y, PlayerLoc.Z + 65.f);
		int32 BestReachableTier = -1;
		float BestReachableDist2D = MAX_FLT;
		FVector BestReachablePoint = ContactPoint;
		FName BestReachableBone = NAME_None;

		int32 BestAnyTier = -1;
		float BestAnyDist2D = MAX_FLT;
		FVector BestAnyPoint = ContactPoint;
		FName BestAnyBone = NAME_None;

		for (const FBodyInstance* const BodyInst : BossMesh->Bodies)
		{
			if (!BodyInst || !BodyInst->IsValidBodyInstance())
			{
				continue;
			}
			FVector BodyClosest = FVector::ZeroVector;
			if (BodyInst->GetDistanceToBody(ProbePoint, BodyClosest) < 0.f)
			{
				continue;
			}
			const FName BoneName = BossMesh->GetBoneName(BodyInst->InstanceBoneIndex);
			const int32 Tier = ClassifyStrikeBone(BoneName);
			const float Dist2D = FVector::Dist2D(PlayerLoc, BodyClosest);

			if (Tier > BestAnyTier || (Tier == BestAnyTier && Dist2D < BestAnyDist2D))
			{
				BestAnyTier = Tier;
				BestAnyDist2D = Dist2D;
				BestAnyPoint = BodyClosest;
				BestAnyBone = BoneName;
			}

			// 공중에 솟은 부위 대신 검이 실제로 닿는 높이 범위 내 핵심 몸통·머리 바디를 최우선으로 고른다.
			if (BodyClosest.Z <= PlayerLoc.Z + 260.f && BodyClosest.Z >= PlayerLoc.Z - 160.f)
			{
				if (Tier > BestReachableTier || (Tier == BestReachableTier && Dist2D < BestReachableDist2D))
				{
					BestReachableTier = Tier;
					BestReachableDist2D = Dist2D;
					BestReachablePoint = BodyClosest;
					BestReachableBone = BoneName;
					bFoundReachableBody = true;
				}
			}
		}

		// 핵심 몸통(Tier 2)이 도달 높이에 없으면, 말단(날개·꼬리)보다 높이가 약간 높은 핵심 몸통을 우선 사용한다.
		if (bFoundReachableBody && (BestReachableTier >= 1 || BestAnyTier <= BestReachableTier))
		{
			ContactPoint = BestReachablePoint;
			ChosenBoneName = BestReachableBone;
		}
		else if (BestAnyDist2D < MAX_FLT)
		{
			ContactPoint = BestAnyPoint;
			ChosenBoneName = BestAnyBone;
			bFoundReachableBody = true;
		}
	}

	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = (PlayerLoc - ContactPoint).GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = (PlayerLoc - Monster.GetActorLocation()).GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = -Player.GetActorForwardVector().GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = FVector::BackwardVector;
	}

	// 한손·양손 칼 리치에 맞춰 허공을 치거나 몸속으로 파고들지 않는 밀착 타격 거리를 잡는다.
	const bool bTwoHanded = IsPlayerTwoHanded(Player);
	const float ContactStandOff = ExecutionContactStandOff(bTwoHanded);
	const float InitialStandOff = bCoreStab ? (ContactStandOff + 90.f) : ContactStandOff;

	const FVector InitialStand = ResolveGroundedStand(Monster, Player, ContactPoint, OutwardDir, InitialStandOff, PlayerLoc.Z);
	const FVector WarpStand = bCoreStab ? ResolveGroundedStand(Monster, Player, ContactPoint, OutwardDir, ContactStandOff, PlayerLoc.Z)
		: InitialStand;
	const FRotator FacingRot(0.f, (-OutwardDir).Rotation().Yaw, 0.f);

	Player.SetActorLocationAndRotation(InitialStand, FacingRot, false, nullptr, ETeleportType::TeleportPhysics);
	StrikeSurfacePoint = ContactPoint;
	StrikeStandLocation = WarpStand;
	bHasStrikeSurface = true;
	UpdateExecutionWarpTarget(Player, StrikeStandLocation, FacingRot);

	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: aligned %s (%s) %.0fcm -> %.0fcm from %s surface (bone=%s%s, moved %.0fcm)"),
		*Player.GetName(), bTwoHanded ? TEXT("2H") : TEXT("1H"), FVector::Dist2D(PlayerLoc, ContactPoint),
		FVector::Dist2D(InitialStand, ContactPoint), *Monster.GetName(), *ChosenBoneName.ToString(),
		bUseSpot ? TEXT(", execution spot") : TEXT(""), FVector::Dist2D(PlayerLoc, InitialStand));
}

FVector UknightFinalUltimateExecutionComponent::ResolveGroundedStand(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	const FVector& Contact, const FVector& OutwardDir, float StandOff, float ReferenceZ, bool* bOutGrounded) const
{
	if (bOutGrounded)
	{
		*bOutGrounded = false;
	}
	FVector StandXY = FVector(Contact.X, Contact.Y, ReferenceZ) + OutwardDir * StandOff;
	UWorld* const World = GetWorld();
	if (!World)
	{
		return StandXY;
	}
	FCollisionQueryParams WallParams(SCENE_QUERY_STAT(KnightExecutionStandWall), false, &Monster);
	WallParams.AddIgnoredActor(&Player);
	const FVector StartTrace(Contact.X, Contact.Y, ReferenceZ + 60.f);
	const FVector EndTrace(StandXY.X, StandXY.Y, ReferenceZ + 60.f);
	FHitResult WallHit;
	if (World->SweepSingleByObjectType(WallHit, StartTrace, EndTrace, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(36.f), WallParams)
		&& !WallHit.bStartPenetrating)
	{
		StandXY.X = WallHit.Location.X;
		StandXY.Y = WallHit.Location.Y;
	}

	FHitResult GroundHit;
	if (World->LineTraceSingleByObjectType(GroundHit, StandXY + FVector(0.f, 0.f, 220.f),
		StandXY - FVector(0.f, 0.f, 500.f), FCollisionObjectQueryParams(ECC_WorldStatic), WallParams))
	{
		float HalfHeight = Player.GetSimpleCollisionHalfHeight();
		if (const ACharacter* const Char = Cast<ACharacter>(&Player))
		{
			if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
			{
				HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			}
		}
		StandXY.Z = GroundHit.ImpactPoint.Z + HalfHeight + 2.f;
		if (bOutGrounded)
		{
			*bOutGrounded = true;
		}
	}
	return StandXY;
}

bool UknightFinalUltimateExecutionComponent::GetExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	FVector& OutLocation, float& OutRadius) const
{
	FknightExecutionSpot Spot;
	if (!ResolveExecutionSpot(Monster, Player, Spot))
	{
		return false;
	}
	OutLocation = Spot.Marker;
	OutRadius = Spot.Radius;
	return true;
}

bool UknightFinalUltimateExecutionComponent::ResolveExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	FknightExecutionSpot& OutSpot) const
{
	// 처형 대기 자세가 잡힌 뒤(게임 모드가 처형을 연 때)와 처형 중에만 자리를 붙잡아 둔다.
	// 쓰러지는 도중처럼 자세가 바뀌는 동안 계산한 자리는 남기지 않는다.
	const EknightFinalUltimatePhase Phase = Monster.GetFinalUltimatePhase();
	const AknightRaidGameMode* const Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	const bool bHoldPose = Phase == EknightFinalUltimatePhase::Executing
		|| (Phase == EknightFinalUltimatePhase::ExecutionReady && Raid && Raid->IsUltimateExecutionOffered());
	const bool bTwoHanded = IsPlayerTwoHanded(Player);
	if (bHoldPose && CachedExecutionSpotBoss.Get() == &Monster && bCachedExecutionSpotTwoHanded == bTwoHanded)
	{
		OutSpot = CachedExecutionSpot;
		return OutSpot.Radius > 0.f;
	}

	FknightExecutionSpot Spot;
	float SpotAngle = 0.f;
	float SpotCameraRoom = 0.f;
	FName ProfileName = NAME_None;
	const FknightFinalExecutionProfile& Profile = SelectExecutionProfile(Monster, ProfileName);
	const USkeletalMeshComponent* const Mesh = Monster.GetMesh();
	if (!Profile.ExecutionSpotBone.IsNone() && Mesh && Mesh->GetBoneIndex(Profile.ExecutionSpotBone) != INDEX_NONE)
	{
		// 기준 방향: 보스 중심에서 부위 쪽 바깥. 서 있는 잔열은 정면, 쓰러진 보스는 머리가 놓인 쪽이 된다.
		const FVector BossCenter = Monster.GetActorLocation();
		const FVector BoneLoc = Mesh->GetBoneLocation(Profile.ExecutionSpotBone);
		FVector BaseOutward = (BoneLoc - BossCenter).GetSafeNormal2D();
		if (BaseOutward.IsNearlyZero())
		{
			BaseOutward = Monster.GetActorForwardVector().GetSafeNormal2D();
		}

		// 부위 표면은 그 본(바디가 없으면 가장 가까운 부모 본)의 피직스 바디에서 잰다.
		FName BodyBone = Profile.ExecutionSpotBone;
		const FBodyInstance* Body = nullptr;
		while (!BodyBone.IsNone() && (Body = Mesh->GetBodyInstance(BodyBone)) == nullptr)
		{
			BodyBone = Mesh->GetParentBone(BodyBone);
		}

		float HalfHeight = Player.GetSimpleCollisionHalfHeight();
		float PlayerRadius = Player.GetSimpleCollisionRadius();
		if (const ACharacter* const Char = Cast<ACharacter>(&Player))
		{
			if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
			{
				HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
				PlayerRadius = Capsule->GetScaledCapsuleRadius();
			}
		}
		const float ReferenceZ = BossCenter.Z - Monster.GetSimpleCollisionHalfHeight() + HalfHeight;
		const float StandOff = ExecutionContactStandOff(bTwoHanded);
		const float BossRadius = Monster.GetCapsuleComponent() ? Monster.GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;

		// 보스 캡슐이나 다른 부위와 겹쳐 걸어 들어갈 수 없는 자리인지.
		const auto IsBlocked = [&](const FVector& At)
		{
			if (FVector::Dist2D(At, BossCenter) < BossRadius + PlayerRadius)
			{
				return true;
			}
			for (const FBodyInstance* const Other : Mesh->Bodies)
			{
				if (!Other || !Other->IsValidBodyInstance())
				{
					continue;
				}
				for (const float Offset : { 30.f - HalfHeight, 0.f, HalfHeight - 30.f })
				{
					FVector Unused = FVector::ZeroVector;
					const float Distance = Other->GetDistanceToBody(At + FVector(0.f, 0.f, Offset), Unused);
					if (Distance >= 0.f && Distance < PlayerRadius)
					{
						return true;
					}
				}
			}
			return false;
		};

		// 처형 컷 카메라는 나이트 뒤 바깥쪽(±40°)에 수 m 떨어져 선다. 그 공간이 벽·절벽에 막히면 컷이 바위·하늘만 담는다.
		UWorld* const World = GetWorld();
		FCollisionQueryParams CameraParams(SCENE_QUERY_STAT(KnightExecutionSpotCamera), false, &Monster);
		CameraParams.AddIgnoredActor(&Player);
		const auto CameraRoom = [&](const FVector& Stand, const FVector& Outward)
		{
			float Room = ExecutionSpotCameraRoom;
			if (!World)
			{
				return Room;
			}
			const FVector Start = Stand + FVector(0.f, 0.f, 60.f);
			for (const float Yaw : { 0.f, -40.f, 40.f })
			{
				FHitResult Hit;
				if (World->SweepSingleByObjectType(Hit, Start, Start + Outward.RotateAngleAxis(Yaw, FVector::UpVector) * ExecutionSpotCameraRoom,
					FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(40.f), CameraParams))
				{
					Room = FMath::Min(Room, Hit.bStartPenetrating ? 0.f : Hit.Distance);
				}
			}
			return Room;
		};

		// 기준 방향부터 좌우로 30°씩 돌려 보며 설 바닥이 있고 몸에 막히지 않는 자리 중, 기준에 가깝고 카메라 자리가 트인 쪽을 고른다.
		float BestPenalty = MAX_FLT;
		for (const float Angle : { 0.f, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f, 120.f, -120.f })
		{
			const FVector Outward = BaseOutward.RotateAngleAxis(Angle, FVector::UpVector);
			FVector Contact = BoneLoc;
			FVector Closest = FVector::ZeroVector;
			if (Body && Body->IsValidBodyInstance() && Body->GetDistanceToBody(BoneLoc + Outward * 600.f, Closest) >= 0.f)
			{
				Contact = Closest;
			}
			bool bGrounded = false;
			const FVector Stand = ResolveGroundedStand(Monster, Player, Contact, Outward, StandOff, ReferenceZ, &bGrounded);
			if (!bGrounded)
			{
				continue;
			}
			// 바닥 표시·F 판정 자리는 몸에 막히면 조금씩 바깥으로 민다(실제 처형 위치는 Stand 그대로).
			FVector Marker = Stand;
			int32 Pushes = 0;
			bool bFree = !IsBlocked(Marker);
			for (int32 Push = 1; Push <= 8 && !bFree; ++Push)
			{
				bool bPushedGrounded = false;
				const FVector Pushed = ResolveGroundedStand(Monster, Player, Contact, Outward, StandOff + 25.f * Push, ReferenceZ, &bPushedGrounded);
				if (!bPushedGrounded)
				{
					break;
				}
				Marker = Pushed;
				Pushes = Push;
				bFree = !IsBlocked(Marker);
			}
			if (!bFree)
			{
				continue;
			}
			const float Room = CameraRoom(Stand, Outward);
			const float Penalty = FMath::Abs(Angle) + Pushes * 8.f
				+ (Room < ExecutionSpotCameraRoom ? 200.f + (ExecutionSpotCameraRoom - Room) : 0.f);
			if (Penalty < BestPenalty)
			{
				BestPenalty = Penalty;
				Spot.Contact = Contact;
				Spot.Outward = Outward;
				Spot.Marker = Marker;
				Spot.Bone = BodyBone.IsNone() ? Profile.ExecutionSpotBone : BodyBone;
				Spot.Radius = Profile.ExecutionSpotRadius;
				SpotAngle = Angle;
				SpotCameraRoom = Room;
			}
		}
	}

	if (bHoldPose)
	{
		CachedExecutionSpot = Spot;
		CachedExecutionSpotBoss = &Monster;
		bCachedExecutionSpotTwoHanded = bTwoHanded;
		if (Spot.Radius > 0.f)
		{
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution spot for %s [%s] bone=%s, side %+.0fdeg, camera room %.0fcm, %.0fcm from boss center, marker %.0fcm from surface, radius %.0fcm"),
				*Monster.GetName(), *ProfileName.ToString(), *Spot.Bone.ToString(), SpotAngle, SpotCameraRoom,
				FVector::Dist2D(Spot.Marker, Monster.GetActorLocation()), FVector::Dist2D(Spot.Marker, Spot.Contact), Spot.Radius);
		}
		else if (!Profile.ExecutionSpotBone.IsNone())
		{
			UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: no execution spot for %s [%s] (bone %s missing or no floor), F is accepted anywhere around the boss"),
				*Monster.GetName(), *ProfileName.ToString(), *Profile.ExecutionSpotBone.ToString());
		}
	}
	OutSpot = Spot;
	return Spot.Radius > 0.f;
}

void UknightFinalUltimateExecutionComponent::UpdateExecutionWarpTarget(APawn& Player, const FVector& TargetLocation,
	const FRotator& TargetRotation) const
{
	if (UMotionWarpingComponent* const MotionWarping = Player.FindComponentByClass<UMotionWarpingComponent>())
	{
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(TEXT("AttackTarget"), TargetLocation, TargetRotation);
	}
}

void UknightFinalUltimateExecutionComponent::ClearExecutionWarpTarget(APawn* Player) const
{
	if (UMotionWarpingComponent* const MotionWarping = Player ? Player->FindComponentByClass<UMotionWarpingComponent>() : nullptr)
	{
		MotionWarping->RemoveWarpTarget(TEXT("AttackTarget"));
	}
}

void UknightFinalUltimateExecutionComponent::SpawnImpactFX(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	UNiagaraSystem* Effect, float Scale, UNiagaraSystem* SecondaryEffect, float SecondaryScale, bool bOnPlayer, USoundBase* Sound) const
{
	UWorld* const World = GetWorld();
	if (!World || (!Effect && !SecondaryEffect && !Sound))
	{
		return;
	}
	float PlayerHalfHeight = Player.GetSimpleCollisionHalfHeight();
	if (const ACharacter* const Char = Cast<ACharacter>(&Player))
	{
		if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
		{
			PlayerHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		}
	}
	const float PlayerFeetZ = Player.GetActorLocation().Z - PlayerHalfHeight;
	const FVector PlayerCenter(Player.GetActorLocation().X, Player.GetActorLocation().Y, PlayerFeetZ + 105.f);
	const FVector BossAnchor = bHasStrikeSurface ? StrikeSurfacePoint : Monster.GetActorLocation();
	FVector ToBoss2D = BossAnchor - Player.GetActorLocation();
	ToBoss2D.Z = 0.f;
	const float Dist2D = ToBoss2D.Size();
	const FVector ForwardDir = Dist2D > 1.f ? (ToBoss2D / Dist2D) : Player.GetActorForwardVector().GetSafeNormal2D();
	// 실제 검이 닿는 보스 몸 표면 바로 앞쪽에 이펙트를 띄워 허공 폭발·몸속 매몰을 모두 막는다.
	FVector StrikeLoc = PlayerCenter + ForwardDir * FMath::Clamp(Dist2D * 0.35f, 100.f, 200.f);
	if (bHasStrikeSurface)
	{
		StrikeLoc = FVector(
			StrikeSurfacePoint.X - ForwardDir.X * 22.f,
			StrikeSurfacePoint.Y - ForwardDir.Y * 22.f,
			FMath::Clamp(StrikeSurfacePoint.Z, PlayerFeetZ + 80.f, PlayerFeetZ + 185.f));
	}
	// 나이트 자체 기합·차지 이펙트는 투구·얼굴 앞을 가리지 않게 등·허리 뒤쪽에서 번지도록 배치한다.
	const FVector PlayerChargeLoc(
		Player.GetActorLocation().X - ForwardDir.X * 32.f,
		Player.GetActorLocation().Y - ForwardDir.Y * 32.f,
		PlayerFeetZ + 68.f);
	const FVector ImpactLoc = bOnPlayer ? PlayerChargeLoc : StrikeLoc;
	const FRotator ImpactRot = ForwardDir.Rotation();

	// 루핑 나이아가라가 컷씬 종료 후 공중에 남지 않도록 일정 시간 뒤 자동 비활성화한다.
	auto ScheduleAutoDeactivate = [World](UNiagaraComponent* Comp, float MaxSeconds)
	{
		if (!Comp)
		{
			return;
		}
		TWeakObjectPtr<UNiagaraComponent> WeakComp(Comp);
		FTimerHandle CleanupTimer;
		World->GetTimerManager().SetTimer(CleanupTimer, FTimerDelegate::CreateLambda([WeakComp]()
		{
			if (UNiagaraComponent* const LiveComp = WeakComp.Get())
			{
				LiveComp->Deactivate();
				LiveComp->SetAutoDestroy(true);
			}
		}), MaxSeconds, false);
	};

	if (Effect)
	{
		// 근접 히어로 카메라에서 스파크·충격파가 나이트를 하얗게 덮지 않도록 이펙트 스케일을 적절히 다듬는다.
		const float EffectiveScale = bOnPlayer ? FMath::Min(Scale * 0.34f, 0.34f) : FMath::Min(Scale * 0.62f, 1.15f);
		UNiagaraComponent* const Primary = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, ImpactLoc, ImpactRot, FVector(EffectiveScale), true, true);
		ScheduleAutoDeactivate(Primary, bOnPlayer ? 0.55f : 2.5f);
	}
	if (SecondaryEffect)
	{
		const float EffectiveSecondaryScale = FMath::Min(SecondaryScale * 0.80f, 1.60f);
		const FVector GroundLoc = FVector(ImpactLoc.X, ImpactLoc.Y, PlayerFeetZ + 6.f);
		UNiagaraComponent* const Secondary = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SecondaryEffect, GroundLoc, ImpactRot, FVector(EffectiveSecondaryScale), true, true);
		ScheduleAutoDeactivate(Secondary, 2.5f);
	}
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, ImpactLoc);
	}
}

void UknightFinalUltimateExecutionComponent::PlayCameraFlash(const APawn& Player, float Alpha, float Duration) const
{
	if (Alpha <= 0.f || Duration <= 0.f)
	{
		return;
	}
	if (APlayerController* const PC = Cast<APlayerController>(Player.GetController()))
	{
		if (APlayerCameraManager* const CameraManager = PC->PlayerCameraManager)
		{
			// 어두운 레이드 맵에서 처형 타격 섬광이 화면 전체를 하얗게 덮지 않도록 최대 알파를 절제한다.
			CameraManager->StartCameraFade(FMath::Min(Alpha, 0.09f), 0.f, FMath::Min(Duration, 0.14f), FLinearColor::White, false, false);
		}
	}
}

void UknightFinalUltimateExecutionComponent::FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const
{
	const FVector TargetLoc = bHasStrikeSurface ? StrikeSurfacePoint : Monster.GetActorLocation();
	FVector ToBoss = TargetLoc - Player.GetActorLocation();
	ToBoss.Z = 0.f;
	if (!ToBoss.IsNearlyZero())
	{
		Player.SetActorRotation(FRotator(0.f, ToBoss.Rotation().Yaw, 0.f));
	}
}

void UknightFinalUltimateExecutionComponent::PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate) const
{
	if (!Montage)
	{
		return;
	}
	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		Character->PlayAnimMontage(Montage, PlayRate);
	}
}

UknightAbilitySystemComponent* UknightFinalUltimateExecutionComponent::GetOwnerASC() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightAbilitySystemComponent>() : nullptr;
}

UknightFinalUltimateCameraComponent* UknightFinalUltimateExecutionComponent::GetUltimateCamera() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightFinalUltimateCameraComponent>() : nullptr;
}
