#include "Combat/knightGroggyFeedbackComponent.h"

#include "Combat/knightCombatLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotify_MeleeArea.h"
#include "Combat/knightHitReactionComponent.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightTargetLockComponent.h"
#include "Camera/knightPlayerCameraManager.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Executions/knightDamageExecution.h"
#include "Containers/Ticker.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GenericTeamAgentInterface.h"
#include "GameplayEffect.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/CombatInterface.h"
#include "Interfaces/TargetableInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterPartComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "Kismet/GameplayStatics.h"
#include "MotionWarpingComponent.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "Quest/KnightQuestTypes.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "Engine/GameInstance.h"
#include "knightCharacter.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "knight.h"

namespace
{
	// 공격이 돌진할 자리(모션 워핑 목표). MeleeAttack·강공격이 WatchAttack 전에 정한다(락온 중일 때만).
	const FName PredictionWarpTargetName(TEXT("AttackTarget"));

	/** Position 뒤에 오는 첫 판정(근접 트레이스 시작 또는 범위 판정) 시각. 없으면 MAX_FLT. */
	float FindNextHitTime(const UAnimMontage* Montage, float Position)
	{
		float Best = MAX_FLT;
		if (!Montage)
		{
			return Best;
		}
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			const bool bIsMeleeTrace = Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>();
			const bool bIsMeleeArea = Event.Notify && Event.Notify->IsA<UknightAnimNotify_MeleeArea>();
			const float Trigger = Event.GetTriggerTime();
			if ((bIsMeleeTrace || bIsMeleeArea) && Trigger > Position)
			{
				Best = FMath::Min(Best, Trigger);
			}
		}
		return Best;
	}

	/** HitTime에 시작하는 판정 구간이 끝나는 시각(모션 초). 범위 판정처럼 순간인 판정은 시작 시각 그대로. */
	float FindHitWindowEnd(const UAnimMontage* Montage, float HitTime)
	{
		float End = HitTime;
		if (!Montage || HitTime == MAX_FLT)
		{
			return End;
		}
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			const bool bIsMeleeTrace = Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>();
			if (bIsMeleeTrace && FMath::IsNearlyEqual(Event.GetTriggerTime(), HitTime, 0.001f))
			{
				End = FMath::Max(End, Event.GetEndTriggerTime());
			}
		}
		return End;
	}

	bool IsInHitStop(const AActor* Actor)
	{
		const UknightHitStopComponent* const HitStop = Actor ? Actor->FindComponentByClass<UknightHitStopComponent>() : nullptr;
		return HitStop && HitStop->IsInHitStop();
	}

	void RestoreAppliedSpeed(AActor* Actor, float AppliedSpeed, float BaseSpeed, bool bApplied)
	{
		if (!Actor || !bApplied)
		{
			return;
		}
		if (UknightHitStopComponent* const HitStop = Actor->FindComponentByClass<UknightHitStopComponent>(); HitStop && HitStop->IsInHitStop())
		{
			HitStop->ReplaceRestoreTimeDilation(AppliedSpeed, BaseSpeed);
		}
		else if (FMath::IsNearlyEqual(Actor->CustomTimeDilation, AppliedSpeed))
		{
			Actor->CustomTimeDilation = BaseSpeed;
		}
	}

	float FindClosestMonsterBodyDistance2D(const AknightMonsterCharacterBase* Boss, const FVector& PlayerLoc, const FVector& TargetPoint, FVector* OutClosestPoint = nullptr)
	{
		if (OutClosestPoint)
		{
			*OutClosestPoint = TargetPoint;
		}
		float BestDist2D = FVector::Dist2D(PlayerLoc, TargetPoint);
		if (const USkeletalMeshComponent* const BossMesh = Boss ? Boss->GetMesh() : nullptr)
		{
			const FVector ProbePoint(PlayerLoc.X, PlayerLoc.Y, PlayerLoc.Z + 35.f);
			for (const FBodyInstance* const BodyInst : BossMesh->Bodies)
			{
				if (!BodyInst || !BodyInst->IsValidBodyInstance())
				{
					continue;
				}
				FVector BodyClosest = FVector::ZeroVector;
				if (BodyInst->GetDistanceToBody(ProbePoint, BodyClosest) >= 0.f)
				{
					const float Dist2D = FVector::Dist2D(PlayerLoc, BodyClosest);
					if (Dist2D < BestDist2D)
					{
						BestDist2D = Dist2D;
						if (OutClosestPoint)
						{
							*OutClosestPoint = BodyClosest;
						}
					}
				}
			}
		}
		return BestDist2D;
	}

	/**
	 * 칼이 닿을 수 있는 몸(가장 가까운 몸 거리 ClosestDist2D + Slack 안)의 부위마다 Visit을 부른다.
	 * 칼은 호를 그리며 여러 몸을 지나가서, 가장 가까운 몸이 머리여도 옆의 앞다리에 먼저 맞을 수 있다. 하나도 못 찾으면 false.
	 */
	bool ForEachReachablePart(const AknightMonsterCharacterBase* Boss, const UknightMonsterPartComponent* Parts, const FVector& PlayerLoc,
		float ClosestDist2D, float Slack, TFunctionRef<void(const FGameplayTag&)> Visit)
	{
		USkeletalMeshComponent* const BossMesh = Boss ? Boss->GetMesh() : nullptr;
		if (!BossMesh || !Parts)
		{
			return false;
		}
		bool bFound = false;
		const FVector ProbePoint(PlayerLoc.X, PlayerLoc.Y, PlayerLoc.Z + 35.f);
		for (const FBodyInstance* const BodyInst : BossMesh->Bodies)
		{
			if (!BodyInst || !BodyInst->IsValidBodyInstance() || !BodyInst->BodySetup.IsValid())
			{
				continue;
			}
			FVector BodyClosest = FVector::ZeroVector;
			if (BodyInst->GetDistanceToBody(ProbePoint, BodyClosest) < 0.f
				|| FVector::Dist2D(PlayerLoc, BodyClosest) > ClosestDist2D + Slack)
			{
				continue;
			}
			FHitResult Probe;
			Probe.BoneName = BodyInst->BodySetup->BoneName;
			Probe.Component = BossMesh;
			Probe.ImpactPoint = BodyClosest;
			Probe.Location = BodyClosest;
			const FGameplayTag Part = Parts->ResolvePart(Probe);
			if (!Part.IsValid())
			{
				continue;
			}
			Visit(Part);
			bFound = true;
		}
		return bFound;
	}

	/** 칼이 닿을 수 있는 부위 중 그로기 배율이 가장 큰 부위. 못 찾으면 false. */
	bool FindMaxReachablePartPoise(const AknightMonsterCharacterBase* Boss, const UknightMonsterPartComponent* Parts, const FVector& PlayerLoc,
		float ClosestDist2D, float Slack, FGameplayTag& OutPart, float& OutMultiplier)
	{
		bool bFound = false;
		ForEachReachablePart(Boss, Parts, PlayerLoc, ClosestDist2D, Slack, [&](const FGameplayTag& Part)
		{
			const float Multiplier = Parts->GetPoiseMultiplier(Part);
			if (!bFound || Multiplier > OutMultiplier)
			{
				OutPart = Part;
				OutMultiplier = Multiplier;
				bFound = true;
			}
		});
		return bFound;
	}

	/**
	 * 체력이 0이 되면 이 보스가 바로 죽는지. 어려움 의뢰는 체력 0에서 최후 궁극기가 시작되고(처형으로 끝남),
	 * 최후 궁극기 중에는 체력으로 죽지 않고, 튜토리얼 LastStand는 체력 0에서 탈진한 뒤 무기 스킬로 마무리한다.
	 */
	bool WillHealthLossKill(const AknightMonsterCharacterBase& Boss, const UAbilitySystemComponent& BossASC)
	{
		if (Boss.IsInFinalUltimate() || BossASC.HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand))
		{
			return false;
		}
		const UGameInstance* const GameInstance = Boss.GetGameInstance();
		const UknightRaidSubsystem* const Raids = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
		FKnightQuestRunContext Quest;
		return !(Raids && Raids->GetActiveQuestRunContext(Quest) && Quest.Difficulty == EKnightQuestDifficulty::Hard
			&& Boss.GetFinalUltimatePhase() != EknightFinalUltimatePhase::Finished);
	}
}

UknightGroggyFeedbackComponent::UknightGroggyFeedbackComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	GroggyCueTag = knightGameplayTags::GameplayCue_Hit_Groggy;
	ReleaseCueTag = knightGameplayTags::GameplayCue_Hit_Groggy_Release;
	// Hard default reference keeps the presentation material in the cooked dependency graph.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PullMaterial(TEXT("/Game/Knight/Camera/PostProcess/M_PP_GroggyPull.M_PP_GroggyPull"));
	RadialPullMaterial = PullMaterial.Object;
}

void UknightGroggyFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();
	const FString MapPackage = UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName());
	bUseRaidPeripheralTone = MapPackage == TEXT("/Game/Knight/Maps/L_Raid01")
		|| MapPackage == TEXT("/Game/Knight/Maps/L_Raid02")
		|| MapPackage == TEXT("/Game/Knight/Maps/L_Raid03");
	InitializeRadialPull();
	PoiseBrokenHandle = UknightHitReactionComponent::OnAnyPoiseBroken.AddUObject(this, &ThisClass::HandleAnyPoiseBroken);
}

void UknightGroggyFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UknightHitReactionComponent::OnAnyPoiseBroken.Remove(PoiseBrokenHandle);
	PoiseBrokenHandle.Reset();
	CancelKnockdownPresentation();
	ShutdownRadialPull();
	SetPredictionAudio(false);
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseDelayTimer);
		World->GetTimerManager().ClearTimer(DeferredGroggyTimer);
	}
	DeferredGroggyVictim.Reset();
	FinishRelease();
	if (FeedbackTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(FeedbackTicker);
		FeedbackTicker.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void UknightGroggyFeedbackComponent::WatchAttack(UGameplayAbility* Attack, UAnimMontage* Montage, const FknightMeleeHitParams& HitParams,
	const TSet<TWeakObjectPtr<AActor>>* AlreadyHitTargets)
{
	if (!Attack || !Montage || !Attack->IsActive() || Montage->bLoop)
	{
		return;
	}
	// (2026-10-20) 돌진 중에 시작한 예측 슬로를 베기 모션이 이어받는다. 슬로는 유지한 채 진행률만 베기 기준으로 바꾼다.
	if (bPredictionActive && bPredictionLead && PredictionAttack.Get() == Attack)
	{
		bLungeWatch = false;
		bPredictionLead = false;
		WatchedAttack = Attack;
		WatchedMontage = Montage;
		WatchedHitParams = HitParams;
		bWatchedPredictionAttempted = true;
		PredictionStartPosition = 0.f;
		PredictionHitTime = FindNextHitTime(Montage, 0.f);
		EnsureFeedbackTicker();
		return;
	}
	bLungeWatch = false;
	if (WatchedAttack.IsValid() && WatchedAttack.Get() != Attack)
	{
		EndPredictionForAttack(WatchedAttack.Get());
	}
	else if (bPredictionActive && PredictionAttack.Get() == Attack)
	{
		BeginPredictionReturn();
	}
	// 새 모션(콤보 다음 타 등)은 앞 모션에서 보여 준 슬로의 늦은 명중 보장을 이어받지 않는다.
	ShownPredictionAttack.Reset();
	WatchedAttack = Attack;
	WatchedMontage = Montage;
	WatchedHitParams = HitParams;
	PredictedTargetsThisAttack.Reset();
	LastPredictionReject = FString::Printf(TEXT("not attempted (%s)"), *GetNameSafe(Montage));
	// 이미 맞힌 대상은 이번 몽타주에서 맞지 않으니 예측한 것으로 쳐서 건너뛴다.
	if (AlreadyHitTargets)
	{
		PredictedTargetsThisAttack.Append(*AlreadyHitTargets);
	}
	bWatchedPredictionAttempted = TryStartPredictedKnockdown(Attack, HitParams);
	EnsureFeedbackTicker();
}

void UknightGroggyFeedbackComponent::WatchLungeDash(UGameplayAbility* Attack, UAnimMontage* StrikeMontage, float StrikePlayRate,
	const FknightMeleeHitParams& HitParams, const FVector& Destination, float DashDuration)
{
	if (!Attack || !Attack->IsActive() || !StrikeMontage || StrikePlayRate <= 0.f)
	{
		return;
	}
	if (WatchedAttack.IsValid() && WatchedAttack.Get() != Attack)
	{
		EndPredictionForAttack(WatchedAttack.Get());
	}
	const float StrikeHitTime = FindNextHitTime(StrikeMontage, 0.f);
	if (StrikeHitTime == MAX_FLT)
	{
		return;
	}
	PredictedTargetsThisAttack.Reset();
	LungeAttack = Attack;
	LungeHitParams = HitParams;
	LungeDestination = Destination;
	LungeDashRemaining = FMath::Max(DashDuration, 0.f);
	LungeStrikeLead = StrikeHitTime / StrikePlayRate;
	bLungeWatch = true;
	EnsureFeedbackTicker();
	TickLungeWatch(0.f);
}

void UknightGroggyFeedbackComponent::TickLungeWatch(float DeltaRealTime)
{
	UGameplayAbility* const Attack = LungeAttack.Get();
	const AActor* const Owner = GetOwner();
	if (!bLungeWatch || !Attack || !Attack->IsActive() || !Owner)
	{
		bLungeWatch = false;
		return;
	}
	// 돌진은 루트 모션 힘이라 액터 시간(CustomTimeDilation)을 따른다.
	LungeDashRemaining = FMath::Max(0.f, LungeDashRemaining - DeltaRealTime * FMath::Max(Owner->CustomTimeDilation, 0.f));
	if (IsPredictionBlockedByPresentation())
	{
		return;
	}
	const float Remaining = LungeDashRemaining + LungeStrikeLead;
	// (2026-10-20 사용자 요청) 돌진 시작부터 슬로: 남은 시간 제한 없이 조건이 맞으면 바로 시작한다.
	const bool bInLeadWindow = bLungeSlowFromDashStart || Remaining <= FMath::Max(LungePredictionLeadTime, 0.1f);
	if (bInLeadWindow && Remaining > 0.08f
		&& TryStartPredictedKnockdown(Attack, LungeHitParams, Remaining, &LungeDestination))
	{
		bPredictionLead = true;
		bLungeWatch = false;
	}
}

bool UknightGroggyFeedbackComponent::TryStartPredictedKnockdown(UGameplayAbility* Attack, const FknightMeleeHitParams& HitParams,
	float LeadRemaining, const FVector* LeadDestination)
{
	const bool bLeadMode = LeadRemaining >= 0.f;
	// 예측을 시작하지 않은 이유를 남긴다. 예측 없이 그로기가 터지면(끝에만 슬로) HandleAnyPoiseBroken이 로그에 찍는다.
	auto Reject = [this](const FString& Reason)
	{
		LastPredictionReject = Reason;
		return false;
	};
	AknightCharacter* const Player = Cast<AknightCharacter>(GetOwner());
	APlayerController* const PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
	UWorld* const World = GetWorld();
	if (!World || !Attack || !Attack->IsActive() || !Player || Player->IsDead() || !HitParams.DamageEffect
		|| !PC || !PC->IsLocalController() || PC->GetViewTarget() != Player || World->IsPaused() || PredictionMaxTime <= 0.f)
	{
		return Reject(TEXT("inactive attack or player"));
	}
	if (IsPredictionBlockedByPresentation())
	{
		return Reject(FString::Printf(TEXT("previous groggy presentation still running (prediction %d, hit pending %d, releasing %d)"),
			bPredictionActive ? 1 : 0, bPredictionHitPending ? 1 : 0, bReleasing ? 1 : 0));
	}
	if (IsInHitStop(Player))
	{
		return Reject(TEXT("player in hit stop"));
	}
	if (const AknightRaidGameState* const Raid = World->GetGameState<AknightRaidGameState>())
	{
		const EknightRaidPhase Phase = Raid->GetRaidPhase();
		if (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat)
		{
			return Reject(TEXT("raid phase"));
		}
	}
	// Only effects using the same execution formula can be predicted from current attributes.
	const UGameplayEffect* const Effect = HitParams.DamageEffect->GetDefaultObject<UGameplayEffect>();
	bool bKnownPoiseFormula = false;
	for (const FGameplayEffectExecutionDefinition& Execution : Effect->Executions)
	{
		bKnownPoiseFormula |= Execution.CalculationClass && Execution.CalculationClass->IsChildOf(UknightDamageExecution::StaticClass());
	}
	if (!bKnownPoiseFormula)
	{
		return Reject(TEXT("unknown damage formula"));
	}

	UknightTargetLockComponent* const Lock = Player->FindComponentByClass<UknightTargetLockComponent>();
	if (!Lock)
	{
		return Reject(TEXT("no target lock component"));
	}
	const bool bLocked = Lock->IsLockedOn();
	FVector TargetPoint = FVector::ZeroVector;
	AActor* Candidate = nullptr;
	FGameplayTag PartTag;
	if (bLocked)
	{
		Candidate = Lock->GetLockedTarget();
		PartTag = Lock->GetLockedPartTag();
		if (!Lock->GetLockedTargetLocation(TargetPoint))
		{
			return Reject(TEXT("no locked target location"));
		}
	}
	else if (!Lock->FindSoftTarget(Player->GetActorForwardVector(), PredictionRange + 150.f, PredictionAngle + 15.f,
		TargetPoint, Candidate, PartTag))
	{
		return Reject(TEXT("not locked and no soft target in front"));
	}
	AknightMonsterCharacterBase* const Boss = Cast<AknightMonsterCharacterBase>(Candidate);
	UAbilitySystemComponent* const SourceASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Boss);
	const UknightCoreAttributeSet* const SourceCore = SourceASC ? SourceASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	const UknightCoreAttributeSet* const TargetCore = TargetASC ? TargetASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	// (2026-10-27) 패링으로 이미 그로기가 터져 연출을 기다리는 보스(DeferredGroggyVictim)면, 그로기가 이미 확정이다.
	// Poise 0·다운 중이라도 반격에 예측 슬로를 건다. 예전에는 여기서 막혀 패링이 그로기를 터뜨린 판에서는
	// 반격이 맞은 뒤의 짧은 슬로(0.2 + 0.3초)만 나왔다 → '가끔 끝부분만 잠깐 슬로'.
	const bool bDeferredParryTarget = Boss && DeferredGroggyVictim.Get() == Boss;
	if (!Boss || Boss->IsDead() || !SourceCore || !TargetCore
		|| FGenericTeamId::GetAttitude(Player, Boss) != ETeamAttitude::Hostile
		|| !ICombatInterface::Execute_CanReceiveHitBP(Boss, Player)
		|| SourceASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
	{
		return Reject(FString::Printf(TEXT("target %s is not a hittable living boss"), *GetNameSafe(Candidate)));
	}
	if (PredictedTargetsThisAttack.Contains(Boss))
	{
		return Reject(TEXT("already predicted or hit in this attack"));
	}
	if (IsInHitStop(Boss))
	{
		return Reject(TEXT("boss in hit stop"));
	}
	if (SourceASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact))
	{
		return Reject(TEXT("player hit react"));
	}
	if (TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying))
	{
		return Reject(TEXT("boss invulnerable, guarding or parrying"));
	}
	// 그로기가 이미 0이거나 다운 중이면 그로기 예측은 하지 않는다. 이 타격으로 죽는 경우(치명 예측)만 아래에서 받는다.
	const bool bPoiseAlreadyOut = !bDeferredParryTarget
		&& (TargetCore->GetPoise() <= 0.f || TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown));
	if (bPoiseAlreadyOut && !bPredictLethalHits)
	{
		return Reject(TEXT("boss poise already 0 or knocked down"));
	}

	// (2026-10-20) 슬로는 첫 판정 PredictionLeadTime초(정상 속도 기준) 전부터만 시작한다. 더 일찍 시작하면 슬로가 길어져
	// 안전 제한(최대 시간)에 걸려 맞기 전에 풀렸고, 그러면 타격은 일반 그로기 연출(끝에만 슬로)으로 처리됐다.
	float MontagePosition = 0.f;
	float NextHitTime = MAX_FLT;
	float RemainingToHit = LeadRemaining;
	float RemainingToWindowEnd = LeadRemaining;
	if (!bLeadMode)
	{
		UAnimInstance* const PlayerAnim = Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;
		UAnimMontage* const AttackMontage = WatchedMontage.Get();
		if (!PlayerAnim || !AttackMontage || !PlayerAnim->Montage_IsPlaying(AttackMontage))
		{
			return Reject(TEXT("attack montage not playing"));
		}
		MontagePosition = PlayerAnim->Montage_GetPosition(AttackMontage);
		const float MontageRate = PlayerAnim->Montage_GetPlayRate(AttackMontage) * FMath::Max(Player->CustomTimeDilation, 0.01f);
		NextHitTime = FindNextHitTime(AttackMontage, MontagePosition);
		if (NextHitTime == MAX_FLT || MontageRate <= 0.f)
		{
			return Reject(FString::Printf(TEXT("no hit window left in the montage (position %.2f)"), MontagePosition));
		}
		RemainingToHit = (NextHitTime - MontagePosition) / MontageRate;
		RemainingToWindowEnd = (FindHitWindowEnd(AttackMontage, NextHitTime) - MontagePosition) / MontageRate;
		if (RemainingToHit > FMath::Max(PredictionLeadTime, 0.1f) || RemainingToHit < 0.025f)
		{
			return Reject(FString::Printf(TEXT("timing (%.2fs to hit, position %.2f, next hit %.2f, rate %.2f)"),
				RemainingToHit, MontagePosition, NextHitTime, MontageRate));
		}
	}

	// (2026-10-20) 락온 공격은 모션 워핑으로 대상 앞까지 다가간다. 거리는 지금 자리 대신 도착할 자리(워핑 목표)에서 재고,
	// 그 자리는 대상 표면에서 WarpStopDistance(기본 150cm) 떨어져 있으니 표면 거리 허용치를 그만큼 늘린다.
	// 예전에는 현재 자리 기준 70cm라, 다가가는 동안에는 실패하다가 늦게(휘두르기 끝무렵) 시작하거나 아예 시작 못 했다.
	FVector PlayerLoc = Player->GetActorLocation();
	bool bUsingWarpTarget = false;
	if (LeadDestination)
	{
		// 돌진 베기: 도착 자리(대상 표면에서 StopDistance 앞)에서 잰다.
		PlayerLoc = FVector(LeadDestination->X, LeadDestination->Y, PlayerLoc.Z);
		bUsingWarpTarget = true;
	}
	else if (bLocked)
	{
		if (const UMotionWarpingComponent* const Warping = Player->FindComponentByClass<UMotionWarpingComponent>())
		{
			if (const FMotionWarpingTarget* const Warp = Warping->FindWarpTarget(PredictionWarpTargetName))
			{
				const FVector WarpLoc = Warp->GetLocation();
				if (FVector::Dist2D(WarpLoc, PlayerLoc) <= 700.f)
				{
					PlayerLoc = FVector(WarpLoc.X, WarpLoc.Y, PlayerLoc.Z);
					bUsingWarpTarget = true;
				}
			}
		}
	}
	const FVector PlayerForward2D = Player->GetActorForwardVector().GetSafeNormal2D();
	const FVector ViewForward2D = PC->GetControlRotation().Vector().GetSafeNormal2D();

	FVector ClosestBodyPoint = TargetPoint;
	// (돌진 베기는 StopDistance가 더 길 수 있어 아래 표면 허용치에 더해 준다.)
	const float LeadSlack = bLeadMode ? 120.f : 0.f;
	const float PointDistance2D = FVector::Dist2D(PlayerLoc, TargetPoint);
	const float SurfaceDistance2D = FindClosestMonsterBodyDistance2D(Boss, PlayerLoc, TargetPoint, &ClosestBodyPoint);
	const bool bIsLungingOrHeavyAttack = HitParams.PoiseDamage >= 20.f;
	const float WarpSlack = bUsingWarpTarget ? 160.f : 0.f;
	// 대검의 실제 타격 사거리(칼끝 리치 약 250~320cm)에 맞춰 표면·포인트 허용 거리를 넉넉히 잡는다.
	const float MaxSurfaceRange = (bIsLungingOrHeavyAttack ? 260.f : 185.f) + WarpSlack + LeadSlack;
	const float MaxPointRange = (bIsLungingOrHeavyAttack ? 540.f : 420.f) + LeadSlack;
	// 락온 지점(부위 소켓)까지의 거리 제한은 몸 표면을 못 찾았을 때(표면 거리 = 지점 거리)만 본다.
	// 잔열처럼 큰 보스는 몸이 바로 앞(표면 105cm)이어도 락온한 앞다리 소켓은 5m 넘게 멀 수 있어서,
	// 지점 거리(540) 때문에 예측이 빠지고 끝에만 슬로가 걸렸다. 칼이 닿는지는 표면 거리가 정한다.
	const bool bFoundBodySurface = SurfaceDistance2D + 1.f < PointDistance2D;
	if (SurfaceDistance2D > MaxSurfaceRange || (!bFoundBodySurface && PointDistance2D > MaxPointRange))
	{
		return Reject(FString::Printf(TEXT("too far (surface %.0f / %.0f, point %.0f / %.0f, %s)"),
			SurfaceDistance2D, MaxSurfaceRange, PointDistance2D, MaxPointRange, bUsingWarpTarget ? TEXT("from warp target") : TEXT("from player")));
	}

	FVector ToTarget2D = ClosestBodyPoint - PlayerLoc;
	ToTarget2D.Z = 0.f;
	const float TargetDist2D = ToTarget2D.Size();
	const FVector DirToTarget = TargetDist2D > KINDA_SMALL_NUMBER ? (ToTarget2D / TargetDist2D) : PlayerForward2D;
	const float CosAngle = FMath::Max(
		FVector::DotProduct(DirToTarget, PlayerForward2D),
		bLocked ? FVector::DotProduct(DirToTarget, ViewForward2D) : -1.f);
	const float AllowedAngle = bLocked ? FMath::Max(PredictionAngle, 65.f) : PredictionAngle;
	if (SurfaceDistance2D > 45.f && CosAngle < FMath::Cos(FMath::DegreesToRadians(AllowedAngle)))
	{
		return Reject(FString::Printf(TEXT("angle %.0f > %.0f"), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(CosAngle, -1.f, 1.f))), AllowedAngle));
	}

	// 치명 예측: 칼이 닿을 만한 부위 중 피해 배율이 가장 낮은 부위로, 치명타 없이 맞아도 남은 체력을 다 깎는지 본다.
	// 맞기만 하면 죽는 타격에만 슬로를 건다. 피해 공식은 피해 실행(knightDamageExecution)과 같다.
	bool bLethalHit = false;
	float ExpectedHealthDamage = 0.f;
	float LethalPartMultiplier = 1.f;
	if (bPredictLethalHits && WillHealthLossKill(*Boss, *TargetASC))
	{
		LethalPartMultiplier = ICombatInterface::Execute_GetPartDamageMultiplierBP(Boss, PartTag);
		ForEachReachablePart(Boss, Boss->GetPartComponent(), PlayerLoc, SurfaceDistance2D, PredictionContactPartSlack, [&](const FGameplayTag& Part)
		{
			LethalPartMultiplier = FMath::Min(LethalPartMultiplier, ICombatInterface::Execute_GetPartDamageMultiplierBP(Boss, Part));
		});
		knightDamageMath::FInputs Lethal;
		Lethal.BaseDamage = HitParams.BaseDamage;
		Lethal.AttackPower = SourceASC->GetNumericAttribute(UknightCoreAttributeSet::GetAttackPowerAttribute());
		Lethal.MotionValue = HitParams.MotionValue;
		Lethal.PartMultiplier = LethalPartMultiplier;
		Lethal.Defense = TargetASC->GetNumericAttribute(UknightCoreAttributeSet::GetDefenseAttribute());
		Lethal.DamageTakenMultiplier = TargetASC->GetNumericAttribute(UknightCoreAttributeSet::GetDamageTakenMultiplierAttribute());
		ExpectedHealthDamage = knightDamageMath::Compute(Lethal).Damage;
		bLethalHit = ExpectedHealthDamage > 0.f && ExpectedHealthDamage >= TargetCore->GetHealth();
	}
	if (bPoiseAlreadyOut && !bLethalHit)
	{
		return Reject(FString::Printf(TEXT("boss poise already 0 or knocked down (not lethal: expected damage %.1f < health %.1f)"),
			ExpectedHealthDamage, TargetCore->GetHealth()));
	}

	knightDamageMath::FInputs In;
	In.BasePoiseDamage = HitParams.PoiseDamage;
	In.StaggerPower = SourceASC->GetNumericAttribute(UknightCoreAttributeSet::GetStaggerPowerAttribute());
	In.PoiseDamageTakenMultiplier = TargetASC->GetNumericAttribute(UknightCoreAttributeSet::GetPoiseDamageTakenMultiplierAttribute());
	// 맞을 부위의 그로기 배율도 실제 피해 계산(knightDamageExecution)처럼 곱한다.
	// 빠져 있으면 잔열 앞다리(1.5배)처럼 그로기를 더 쌓는 부위로 그로기를 터뜨리는 타격을 예측하지 못해,
	// 맞은 뒤의 일반 그로기 연출(멈춤 + 끝에만 슬로)로 처리됐다.
	// 락온은 머리여도 칼은 호를 그리며 옆의 앞다리(그로기 1.5배)에 먼저 맞을 수 있다. 그러면 머리 기준 예상치로는
	// 모자라 예측하지 않았는데 그로기가 터져 끝에만 슬로가 걸렸다. 치는 자리에서 닿을 만한 부위(가장 가까운 몸
	// + PredictionContactPartSlack) 중 그로기 배율이 가장 큰 것과 노린 부위 중 큰 쪽을 쓴다.
	FGameplayTag ContactPart = PartTag;
	if (const UknightMonsterPartComponent* const Parts = Boss->GetPartComponent())
	{
		float PartMultiplier = ContactPart.IsValid() ? Parts->GetPoiseMultiplier(ContactPart) : 1.f;
		FGameplayTag ReachPart;
		float ReachMultiplier = 1.f;
		if (FindMaxReachablePartPoise(Boss, Parts, PlayerLoc, SurfaceDistance2D, FMath::Max(PredictionContactPartSlack, 0.f), ReachPart, ReachMultiplier)
			&& ReachMultiplier > PartMultiplier)
		{
			ContactPart = ReachPart;
			PartMultiplier = ReachMultiplier;
		}
		In.PartPoiseMultiplier = PartMultiplier;
	}
	const float ExpectedPoiseDamage = knightDamageMath::Compute(In).PoiseDamage;
	// 슬로를 보여 준 타격은 그로기로 끝나야 한다. 칼이 닿을 만한 부위 중 그로기 배율이 가장 낮은 부위에 맞아도
	// 그로기 보장(GetGuaranteedPoiseDamage, 최대 PredictedGroggyGuaranteeMaxScale배)으로 그로기가 나는 타격만 그로기 예측을 한다.
	// 보장이 모자라면 슬로 뒤에 그로기가 안 날 수 있어서 예측하지 않는다(그로기가 나면 일반 그로기 연출이 나온다).
	float LowestPoiseMultiplier = In.PartPoiseMultiplier;
	if (const UknightMonsterPartComponent* const Parts = Boss->GetPartComponent())
	{
		if (PartTag.IsValid())
		{
			LowestPoiseMultiplier = FMath::Min(LowestPoiseMultiplier, Parts->GetPoiseMultiplier(PartTag));
		}
		ForEachReachablePart(Boss, Parts, PlayerLoc, SurfaceDistance2D, PredictionContactPartSlack, [&](const FGameplayTag& Part)
		{
			LowestPoiseMultiplier = FMath::Min(LowestPoiseMultiplier, Parts->GetPoiseMultiplier(Part));
		});
	}
	knightDamageMath::FInputs LowestPerBase = In;
	LowestPerBase.BasePoiseDamage = 1.f;
	LowestPerBase.PartPoiseMultiplier = LowestPoiseMultiplier;
	const float LowestPoisePerBase = knightDamageMath::Compute(LowestPerBase).PoiseDamage;
	const float LowestPoiseDamage = LowestPoisePerBase * HitParams.PoiseDamage;
	// GetGuaranteedPoiseDamage와 같은 식: 필요한 기본 그로기 피해가 보장 한도 안이면 그로기가 난다.
	const bool bGroggyCertain = LowestPoisePerBase > KINDA_SMALL_NUMBER && (bGuaranteePredictedGroggy
		? TargetCore->GetPoise() / LowestPoisePerBase + 0.01f <= HitParams.PoiseDamage * PredictedGroggyGuaranteeMaxScale
		: LowestPoiseDamage + KINDA_SMALL_NUMBER >= TargetCore->GetPoise());
	const bool bPoiseBreaks = bDeferredParryTarget
		|| (!bPoiseAlreadyOut && HitParams.PoiseDamage > 0.f && ExpectedPoiseDamage + KINDA_SMALL_NUMBER >= TargetCore->GetPoise() && bGroggyCertain);
	if (!bPoiseBreaks && !bLethalHit)
	{
		return Reject(FString::Printf(TEXT("not enough poise damage (expected %.1f, lowest reachable part x%.2f -> %.1f, poise %.1f, part %s x%.2f) and not lethal (expected damage %.1f < health %.1f)"),
			ExpectedPoiseDamage, LowestPoiseMultiplier, LowestPoiseDamage, TargetCore->GetPoise(), *ContactPart.ToString(), In.PartPoiseMultiplier,
			ExpectedHealthDamage, TargetCore->GetHealth()));
	}
	LastPredictionReject.Reset();
	bPredictionForKill = !bPoiseBreaks;

	PredictedBoss = Boss;
	PredictedTargetsThisAttack.Add(Boss);
	PredictionAttack = Attack;
	ShownPredictionAttack = Attack;
	bPredictionWasLocked = bLocked;
	bPredictionActive = true;
	bPredictionHitPending = false;
	bCameraBeatActive = true;
	bOwnerSpeedApplied = false;
	bVictimSpeedApplied = false;
	OwnerBaseSpeed = Player->CustomTimeDilation;
	VictimBaseSpeed = Boss->CustomTimeDilation;
	PredictionStartTime = FPlatformTime::Seconds();
	PredictionStartPosition = MontagePosition;
	PredictionHitTime = NextHitTime;
	bPredictionLead = bLeadMode;
	// (2026-10-20) 배속과 안전 제한을 이번 슬로에 맞게 정한다. 제한 = 맞기까지 슬로로 늘어난 시간 + 여유.
	ActivePredictionSlowSpeed = FMath::Clamp(bLeadMode ? LungeSlowSpeed : PredictionSlowSpeed, 0.02f, 1.f);
	ActivePredictionMaxDuration = FMath::Max<double>(PredictionMaxTime, RemainingToHit / FMath::Max(ActivePredictionSlowSpeed, 0.1f) + 0.6);
	// 판정 구간이 길면 구간이 끝날 때까지는 슬로를 둔다. 구간 끝무렵에 맞았는데 제한에 걸려 먼저 풀리면 그로기 없이 슬로만 보였다.
	ActivePredictionMaxDuration = FMath::Max<double>(ActivePredictionMaxDuration,
		RemainingToWindowEnd / FMath::Max(ActivePredictionSlowSpeed, 0.1f) + PredictionWindowEndGrace);
	Player->OnDeathStarted.AddUniqueDynamic(this, &ThisClass::HandlePlayerDied);
	Boss->OnMonsterDefeated.AddUniqueDynamic(this, &ThisClass::HandleBossDefeated);
	ZoomCameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager);
	if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
	{
		CameraManager->StartKnockdownZoom(Player, PredictionZoomDegrees, FMath::Min(PredictionZoomEnterTime, 0.22f), PredictionStartTime);
	}
	// (2026-10-20) 슬로 동안 소리를 먹먹하게. 맞는 순간(ResolvePredictedMeleeContact) 바로 되돌린다.
	SetPredictionAudio(true);
	EnsureFeedbackTicker();
	if (bPredictionForKill)
	{
		UE_LOG(LogknightCombat, Log, TEXT("Predicted lethal hit %s -> %s: health %.1f, expected damage %.1f (lowest reachable part x%.2f, no critical), poise %.1f, expected poise %.1f (surfaceDist %.0f, %s, %.2fs to hit)"),
			*GetNameSafe(Player), *GetNameSafe(Boss), TargetCore->GetHealth(), ExpectedHealthDamage, LethalPartMultiplier,
			TargetCore->GetPoise(), ExpectedPoiseDamage, SurfaceDistance2D,
			bLeadMode ? TEXT("lunge dash") : (bUsingWarpTarget ? TEXT("from warp target") : TEXT("from player")), RemainingToHit);
	}
	else
	{
		UE_LOG(LogknightCombat, Log, TEXT("Predicted knockdown %s -> %s: poise %.1f, expected %.1f (part %s x%.2f, surfaceDist %.0f, pointDist %.0f, %s, %.2fs to hit%s)"),
			*GetNameSafe(Player), *GetNameSafe(Boss), TargetCore->GetPoise(), ExpectedPoiseDamage, *ContactPart.ToString(), In.PartPoiseMultiplier,
			SurfaceDistance2D, PointDistance2D,
			bLeadMode ? TEXT("lunge dash") : (bUsingWarpTarget ? TEXT("from warp target") : TEXT("from player")), RemainingToHit,
			bLethalHit ? TEXT(", lethal") : TEXT(""));
	}
	PlayRadialPull(Boss, TargetPoint);
	OnPresentationEvent.Broadcast(false);
	UE_LOG(LogknightCombat, Verbose, TEXT("Predicted knockdown %s -> %s: poise %.1f, expected %.1f"),
		*GetNameSafe(Player), *GetNameSafe(Boss), TargetCore->GetPoise(), ExpectedPoiseDamage);
	return true;
}

void UknightGroggyFeedbackComponent::EndPredictionForAttack(const UGameplayAbility* Attack)
{
	if (ShownPredictionAttack.Get() == Attack)
	{
		ShownPredictionAttack.Reset();
	}
	if (LungeAttack.Get() == Attack)
	{
		bLungeWatch = false;
		LungeAttack.Reset();
	}
	if (WatchedAttack.Get() == Attack)
	{
		WatchedAttack.Reset();
		WatchedMontage.Reset();
		PredictedTargetsThisAttack.Reset();
	}
	if (bPredictionActive && PredictionAttack.Get() == Attack)
	{
		LastPredictionReject = TEXT("cancelled: attack ended before hit");
		UE_LOG(LogknightCombat, Log, TEXT("Predicted knockdown cancelled (%s, elapsed %.2fs)"),
			*LastPredictionReject, FPlatformTime::Seconds() - PredictionStartTime);
		BeginPredictionReturn();
	}
}

void UknightGroggyFeedbackComponent::ResolvePredictedMeleeContact(AActor* HitTarget, bool bAccepted, const UGameplayAbility* SourceAbility)
{
	if (!bPredictionActive)
	{
		// 슬로가 제한·히트 스톱으로 먼저 풀린 뒤 같은 공격이 그 보스에 늦게 맞았다. 슬로를 보여 줬으니 그로기 보장을 그대로 적용한다
		// (bPredictionHitPending → GetGuaranteedPoiseDamage, CompletePredictedMeleeHit이 지운다).
		if (bAccepted && !bPredictionHitPending && HitTarget && HitTarget == PredictedBoss.Get()
			&& SourceAbility && SourceAbility == ShownPredictionAttack.Get())
		{
			ShownPredictionAttack.Reset();
			bPredictionHitPending = true;
			UE_LOG(LogknightCombat, Log, TEXT("Predicted hit on %s landed after the slow ended (%.2fs after start): groggy guarantee kept"),
				*GetNameSafe(HitTarget), FPlatformTime::Seconds() - PredictionStartTime);
		}
		return;
	}
	const bool bMatchingTarget = HitTarget && HitTarget == PredictedBoss.Get() && SourceAbility == PredictionAttack.Get();
	if (bMatchingTarget && bAccepted)
	{
		ShownPredictionAttack.Reset();
		// End pre-hit local slow before the damage effect / hit-stop snapshots CustomTimeDilation,
		// but keep the camera zoom held through FreezeTime so the impact freezes at peak close-up.
		FinishPredictionSlow();
		SetPredictionAudio(false);
		bPredictionActive = false;
		PredictionAttack.Reset();
		bPredictionHitPending = true;
		// (2026-10-20) 맞는 순간 줌을 한 번 더 당긴다(멈춤 동안 유지, 풀릴 때 함께 돌아감).
		if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
		{
			CameraManager->PunchKnockdownZoom(ImpactZoomPunchDegrees, ImpactZoomPunchTime);
		}
		PresentationEndTime = FPlatformTime::Seconds() + FMath::Max(PredictedImpactFreezeTime, 0.f) + FMath::Max(PredictionZoomReturnTime, 0.f) + 0.5;
		return;
	}
	LastPredictionReject = FString::Printf(TEXT("cancelled: contact mismatch or rejected (target %s, accepted %d)"),
		*GetNameSafe(HitTarget), bAccepted ? 1 : 0);
	UE_LOG(LogknightCombat, Log, TEXT("Predicted knockdown cancelled (%s, elapsed %.2fs)"),
		*LastPredictionReject, FPlatformTime::Seconds() - PredictionStartTime);
	BeginPredictionReturn();
}

void UknightGroggyFeedbackComponent::CompletePredictedMeleeHit(AActor* HitTarget, bool bNewKnockdown)
{
	// (2026-10-27) 패링으로 터진 그로기를 기다리던 보스를 반격이 맞혔다 → 지금 그로기 연출을 낸다.
	PlayDeferredParryGroggy(HitTarget);

	if (bPredictionHitPending && HitTarget == PredictedBoss.Get())
	{
		UE_LOG(LogknightCombat, Verbose, TEXT("Predicted hit on %s: new knockdown %s"),
			*GetNameSafe(HitTarget), bNewKnockdown ? TEXT("yes") : TEXT("no"));
		bPredictionHitPending = false;
		const UWorld* const World = GetWorld();
		const bool bFreezeWaiting = World && World->GetTimerManager().IsTimerActive(ReleaseDelayTimer);
		if (!bNewKnockdown && !bFreezeWaiting)
		{
			if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
			{
				CameraManager->ReturnKnockdownZoom(PredictionZoomReturnTime);
			}
			PresentationEndTime = FPlatformTime::Seconds() + FMath::Max(PredictionZoomReturnTime, 0.f);
		}
	}
}

float UknightGroggyFeedbackComponent::GetGuaranteedPoiseDamage(AActor* Target, const FHitResult& Hit, const float BasePoiseDamage) const
{
	if (!bGuaranteePredictedGroggy || bPredictionForKill || !bPredictionHitPending || !Target || PredictedBoss.Get() != Target || BasePoiseDamage <= 0.f)
	{
		return BasePoiseDamage;
	}
	const UAbilitySystemComponent* const SourceASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	const UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
	const UknightCoreAttributeSet* const TargetCore = TargetASC ? TargetASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	if (!SourceASC || !TargetCore || TargetCore->GetPoise() <= 0.f)
	{
		return BasePoiseDamage;
	}
	// 피해 실행(knightDamageExecution)과 같은 식으로 맞은 부위의 그로기 배율까지 넣어, 남은 그로기를 다 깎는 기본 그로기 피해를 구한다.
	knightDamageMath::FInputs In;
	In.BasePoiseDamage = 1.f;
	In.StaggerPower = SourceASC->GetNumericAttribute(UknightCoreAttributeSet::GetStaggerPowerAttribute());
	In.PoiseDamageTakenMultiplier = TargetASC->GetNumericAttribute(UknightCoreAttributeSet::GetPoiseDamageTakenMultiplierAttribute());
	FGameplayTag HitPart;
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Target))
	{
		if (const UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
		{
			if (Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
			{
				HitPart = ICombatInterface::Execute_ResolveHitPartBP(Target, Hit);
			}
			In.PartPoiseMultiplier = Parts->GetPoiseMultiplier(HitPart);
		}
	}
	const float PoisePerBase = knightDamageMath::Compute(In).PoiseDamage;
	if (PoisePerBase <= KINDA_SMALL_NUMBER)
	{
		return BasePoiseDamage;
	}
	const float Required = TargetCore->GetPoise() / PoisePerBase + 0.01f;
	if (Required <= BasePoiseDamage)
	{
		return BasePoiseDamage;
	}
	// 부위 배율 차이(앞다리 1.5배를 예측했는데 머리 1.0배)만큼만 채운다. 그보다 많이 모자라면 예측이 틀린 것이라 채우지 않는다.
	// (상한이 없을 때 패링 반격 40이 360까지 채워져 1분에 그로기가 5번 났다.)
	if (Required > BasePoiseDamage * FMath::Max(PredictedGroggyGuaranteeMaxScale, 1.f))
	{
		UE_LOG(LogknightCombat, Log, TEXT("%s: predicted groggy on %s NOT guaranteed: needs base poise damage %.1f, over %.1f x %.2f (hit part %s, poise %.1f)"),
			*GetNameSafe(GetOwner()), *GetNameSafe(Target), Required, BasePoiseDamage, PredictedGroggyGuaranteeMaxScale, *HitPart.ToString(), TargetCore->GetPoise());
		return BasePoiseDamage;
	}
	UE_LOG(LogknightCombat, Log, TEXT("%s: predicted groggy on %s guaranteed: hit part %s (poise x%.2f), poise %.1f, base poise damage %.1f -> %.1f"),
		*GetNameSafe(GetOwner()), *GetNameSafe(Target), *HitPart.ToString(), In.PartPoiseMultiplier, TargetCore->GetPoise(), BasePoiseDamage, Required);
	return Required;
}

void UknightGroggyFeedbackComponent::FinishPredictionSlow()
{
	RestoreAppliedSpeed(GetOwner(), OwnerAppliedSpeed, OwnerBaseSpeed, bOwnerSpeedApplied);
	RestoreAppliedSpeed(PredictedBoss.Get(), VictimAppliedSpeed, VictimBaseSpeed, bVictimSpeedApplied);
	bOwnerSpeedApplied = false;
	bVictimSpeedApplied = false;
}

void UknightGroggyFeedbackComponent::BeginPredictionReturn()
{
	if (!bPredictionActive)
	{
		return;
	}
	CancelRadialPull();
	bPredictionLead = false;
	FinishPredictionSlow();
	SetPredictionAudio(false);
	bPredictionActive = false;
	PredictionAttack.Reset();
	if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
	{
		CameraManager->ReturnKnockdownZoom(PredictionZoomReturnTime);
	}
	PresentationEndTime = FPlatformTime::Seconds() + FMath::Max(PredictionZoomReturnTime, 0.f);
}

void UknightGroggyFeedbackComponent::SetPredictionAudio(const bool bMuffled)
{
	if (bMuffled == bPredictionAudioPushed)
	{
		return;
	}
	if (bMuffled && PredictionMuffledClasses.IsEmpty())
	{
		return;
	}
	if (bMuffled && !PredictionSoundMix)
	{
		// 튜닝값(클래스·주파수·볼륨)만 컴포넌트에 두고, 믹스는 처음 쓸 때 런타임에 만든다.
		PredictionSoundMix = NewObject<USoundMix>(this, TEXT("GroggyPredictionMix"));
		PredictionSoundMix->FadeInTime = FMath::Max(PredictionSlowEnterTime, 0.02f);
		PredictionSoundMix->FadeOutTime = 0.03f;
		for (USoundClass* const SoundClass : PredictionMuffledClasses)
		{
			if (!SoundClass)
			{
				continue;
			}
			FSoundClassAdjuster Adjuster;
			Adjuster.SoundClassObject = SoundClass;
			Adjuster.VolumeAdjuster = PredictionVolumeScale;
			Adjuster.LowPassFilterFrequency = PredictionLowPassFrequency;
			Adjuster.bApplyToChildren = true;
			PredictionSoundMix->SoundClassEffects.Add(Adjuster);
		}
	}
	if (!PredictionSoundMix)
	{
		return;
	}
	if (bMuffled)
	{
		UGameplayStatics::PushSoundMixModifier(this, PredictionSoundMix);
	}
	else
	{
		UGameplayStatics::PopSoundMixModifier(this, PredictionSoundMix);
	}
	bPredictionAudioPushed = bMuffled;
}

void UknightGroggyFeedbackComponent::FinishPredictionVisual()
{
	if (!bCameraBeatActive)
	{
		return;
	}
	FinishPredictionSlow();
	SetPredictionAudio(false);
	if (AknightCharacter* const Player = Cast<AknightCharacter>(GetOwner()))
	{
		Player->OnDeathStarted.RemoveDynamic(this, &ThisClass::HandlePlayerDied);
	}
	if (AknightMonsterCharacterBase* const Boss = PredictedBoss.Get())
	{
		Boss->OnMonsterDefeated.RemoveDynamic(this, &ThisClass::HandleBossDefeated);
	}
	if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
	{
		CameraManager->CancelKnockdownZoom();
	}
	PredictedBoss.Reset();
	PredictionAttack.Reset();
	ZoomCameraManager.Reset();
	bPredictionActive = false;
	bPredictionHitPending = false;
	bCameraBeatActive = false;
}

void UknightGroggyFeedbackComponent::CancelKnockdownPresentation()
{
	CancelRadialPull();
	bLungeWatch = false;
	bPredictionLead = false;
	LungeAttack.Reset();
	WatchedAttack.Reset();
	WatchedMontage.Reset();
	ShownPredictionAttack.Reset();
	PredictedTargetsThisAttack.Reset();
	FinishPredictionVisual();
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseDelayTimer);
	}
	FinishRelease();
	bSkipGenericReleaseSlow = false;
}

bool UknightGroggyFeedbackComponent::IsPredictionBlockedByPresentation() const
{
	// 앞 예측이 빗나가 줌만 돌아가는 중(bCameraBeatActive이지만 슬로·멈춤·풀기는 끝남)에는 새 예측을 막지 않는다.
	// 예전에는 이 동안(PredictionZoomReturnTime) 콤보 다음 타가 예측을 시작하지 못해, 그 타로 그로기가 나면 끝에만 슬로가 걸렸다.
	const UWorld* const World = GetWorld();
	return bPredictionActive || bPredictionHitPending || bReleasing
		|| (World && World->GetTimerManager().IsTimerActive(ReleaseDelayTimer));
}

bool UknightGroggyFeedbackComponent::IsPresentationActive() const
{
	const UWorld* const World = GetWorld();
	return bCameraBeatActive || bReleasing || (World && World->GetTimerManager().IsTimerActive(ReleaseDelayTimer));
}

void UknightGroggyFeedbackComponent::HandlePlayerDied(AknightCharacter* DeadCharacter)
{
	CancelKnockdownPresentation();
}

void UknightGroggyFeedbackComponent::HandleBossDefeated(AknightMonsterCharacterBase* Boss, AActor* Killer)
{
	CancelKnockdownPresentation();
}

void UknightGroggyFeedbackComponent::HandleAnyPoiseBroken(AActor* InVictim, AActor* Instigator, const FGameplayEffectContextHandle& Context)
{
	AActor* const Owner = GetOwner();
	UWorld* const World = GetWorld();
	// 모션 전시 맵의 전시 나이트는 그로기 연출(멈춤·슬로·줌)을 내지 않는다.
	if (!Owner || !World || !InVictim || Instigator != Owner || InVictim == Owner || UknightCombatLibrary::IsShowcaseActor(Owner))
	{
		return;
	}
	const bool bPredictedContact = bPredictionHitPending && PredictedBoss.Get() == InVictim;

	// (2026-10-27) 패링(퍼펙트 가드)의 그로기 피해로 터진 그로기는 타격 지점이 없다.
	const bool bParryBreak = !bPredictedContact && !Context.GetHitResult() && !bPlayingDeferredGroggy;
	const double NowReal = FPlatformTime::Seconds();
	// 같은 보스에 방금(1초 안) 그로기 연출을 냈으면 패링 붕괴 알림으로 두 번째 슬로를 걸지 않는다.
	if (bParryBreak && LastPresentedGroggyVictim.Get() == InVictim && NowReal - LastPresentedGroggyTime < 1.0)
	{
		UE_LOG(LogknightCombat, Log, TEXT("%s: groggy feedback on %s skipped (already presented %.2fs ago, parry break)"),
			*GetNameSafe(Owner), *GetNameSafe(InVictim), NowReal - LastPresentedGroggyTime);
		return;
	}
	// 패링 순간에는 번개 큐만 내고, 멈춤·슬로·줌은 반격이 맞는 순간(PlayDeferredParryGroggy)으로 미룬다.
	if (bParryBreak && bDeferParryGroggyToCounter && ParryGroggyCounterWait > 0.f)
	{
		DeferredGroggyVictim = InVictim;
		DeferredGroggyContext = Context;
		World->GetTimerManager().SetTimer(DeferredGroggyTimer, this, &ThisClass::OnDeferredParryGroggyTimeout, ParryGroggyCounterWait, false);
		if (UAbilitySystemComponent* const DeferredVictimASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InVictim);
			DeferredVictimASC && GroggyCueTag.IsValid())
		{
			FGameplayCueParameters ParryCue;
			ParryCue.Instigator = Owner;
			ParryCue.EffectCauser = Owner;
			float Radius = 0.f;
			float HalfHeight = 0.f;
			InVictim->GetSimpleCollisionCylinder(Radius, HalfHeight);
			const FVector ToOwner = (Owner->GetActorLocation() - InVictim->GetActorLocation()).GetSafeNormal2D();
			ParryCue.Location = InVictim->GetActorLocation() + ToOwner * Radius;
			ParryCue.Normal = ToOwner;
			DeferredVictimASC->ExecuteGameplayCue(GroggyCueTag, ParryCue);
		}
		if (const APawn* const OwnerPawn = Cast<APawn>(Owner))
		{
			if (const APlayerController* const OwnerPC = Cast<APlayerController>(OwnerPawn->GetController());
				OwnerPC && OwnerPC->IsLocalController() && OwnerPC->GetViewTarget() == OwnerPawn)
			{
				if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(OwnerPC->PlayerCameraManager))
				{
					CameraManager->TriggerGroggyOpportunityPulse();
				}
			}
		}
		UE_LOG(LogknightCombat, Log, TEXT("%s: groggy feedback on %s deferred to the counter attack (parry break, waits %.2fs)"),
			*GetNameSafe(Owner), *GetNameSafe(InVictim), ParryGroggyCounterWait);
		return;
	}
	LastPresentedGroggyVictim = InVictim;
	LastPresentedGroggyTime = NowReal;

	if (!bPredictedContact)
	{
		CancelKnockdownPresentation();
	}
	// When the groggy attack already played slow-motion from the start of the attack and released at impact,
	// skip the post-hit slow-motion so the enemy collapses into groggy cleanly right after impact.
	bSkipGenericReleaseSlow = bPredictedContact;
	// (2026-10-20) 예측 슬로로 들어온 타격은 멈춤을 PredictedImpactFreezeTime(기본 0.14초)만큼. 예전엔 0.08초 고정.
	const float EffectiveFreezeTime = bPredictedContact ? PredictedImpactFreezeTime : FreezeTime;
	// 앞 그로기의 슬로모션이 아직 진행 중이면 정리하고 새로 시작한다.
	World->GetTimerManager().ClearTimer(ReleaseDelayTimer);
	FinishRelease();
	Victim = InVictim;

	// 1. 멈춤: 히트스탑 컴포넌트로 양쪽을 거의 정지(같은 순간의 일반 타격·패링 히트스탑보다 길면 늘어남).
	for (AActor* const Actor : { Owner, InVictim })
	{
		if (UknightHitStopComponent* const HitStop = Actor->FindComponentByClass<UknightHitStopComponent>())
		{
			HitStop->ApplyHitStop(EffectiveFreezeTime);
		}
	}

	// 예측 슬로우 없이 터진 그로기(퍼펙트 가드 패링, 칼끝 사거리 타격 등)에서도 시네마틱 줌 + 포스트프로세스 연출이 빠지지 않게 건다.
	if (!bPredictedContact)
	{
		if (AknightCharacter* const Player = Cast<AknightCharacter>(Owner))
		{
			if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
			{
				if (PC->IsLocalController() && PC->GetViewTarget() == Player)
				{
					ZoomCameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager);
					if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
					{
						const double Now = FPlatformTime::Seconds();
						CameraManager->StartKnockdownZoom(Player, PredictionZoomDegrees, 0.06f, Now);
						CameraManager->PunchKnockdownZoom(ImpactZoomPunchDegrees, ImpactZoomPunchTime);
						PredictedBoss = Cast<AknightMonsterCharacterBase>(InVictim);
						bCameraBeatActive = true;
						PresentationEndTime = Now + EffectiveFreezeTime + SlowReleaseTime + FMath::Max(PredictionZoomReturnTime, 0.f) + 0.2;
						EnsureFeedbackTicker();
					}
				}
			}
		}
	}

	// 타격 큐 위치: 타격 지점이 있으면 거기(일반 공격·스킬), 없으면(패링 그로기) 상대 몸에서 나를 향한 표면 쪽.
	CueParams = FGameplayCueParameters();
	CueParams.Instigator = Owner;
	CueParams.EffectCauser = Owner;
	if (const FHitResult* const Hit = Context.GetHitResult())
	{
		CueParams.Location = Hit->ImpactPoint;
		CueParams.Normal = Hit->ImpactNormal;
	}
	else
	{
		float Radius = 0.f;
		float HalfHeight = 0.f;
		InVictim->GetSimpleCollisionCylinder(Radius, HalfHeight);
		const FVector ToOwner = (Owner->GetActorLocation() - InVictim->GetActorLocation()).GetSafeNormal2D();
		CueParams.Location = InVictim->GetActorLocation() + ToOwner * Radius;
		CueParams.Normal = ToOwner;
	}
	UAbilitySystemComponent* const VictimASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InVictim);
	// (2026-10-27) 미루어 둔 패링 그로기는 번개 큐를 패링 순간에 이미 냈다.
	if (VictimASC && GroggyCueTag.IsValid() && !bPlayingDeferredGroggy)
	{
		VictimASC->ExecuteGameplayCue(GroggyCueTag, CueParams);
	}

	PlayRadialPull(InVictim, CueParams.Location);
	if (const APawn* const OwnerPawn = Cast<APawn>(Owner))
	{
		if (const APlayerController* const OwnerPC = Cast<APlayerController>(OwnerPawn->GetController());
			OwnerPC && OwnerPC->IsLocalController() && OwnerPC->GetViewTarget() == OwnerPawn)
		{
			if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(OwnerPC->PlayerCameraManager))
			{
				CameraManager->TriggerGroggyOpportunityPulse();
			}
		}
	}
	OnPresentationEvent.Broadcast(true);

	// 2·3. FreezeTime 뒤 '쾅'과 슬로모션. 기존 히트스톱 지연 뒤 슬로우 길이는 실시간 티커로 잰다.
	if (EffectiveFreezeTime > 0.f)
	{
		World->GetTimerManager().SetTimer(ReleaseDelayTimer, this, &ThisClass::StartRelease, EffectiveFreezeTime, false);
	}
	else
	{
		StartRelease();
	}

	// 예측 없이 타격으로 터진 그로기(끝에만 슬로): 왜 예측이 빗나갔는지 보려고 맞은 부위와 배율, 락온 부위를 남긴다.
	if (!bPredictedContact && !bPlayingDeferredGroggy)
	{
		if (const FHitResult* const Hit = Context.GetHitResult())
		{
			const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(InVictim);
			const UknightMonsterPartComponent* const Parts = Monster ? Monster->GetPartComponent() : nullptr;
			const FGameplayTag HitPart = Parts ? Parts->ResolvePart(*Hit) : FGameplayTag();
			const UknightTargetLockComponent* const Lock = Owner->FindComponentByClass<UknightTargetLockComponent>();
			const float Dist2D = FVector::Dist2D(Owner->GetActorLocation(), FVector(Hit->ImpactPoint));
			UE_LOG(LogknightCombat, Log, TEXT("%s: groggy on %s was NOT predicted: hit part %s (poise x%.2f, bone %s), locked %s part %s, impact %.0f cm, ability %s, last reject: %s"),
				*GetNameSafe(Owner), *GetNameSafe(InVictim), *HitPart.ToString(), Parts ? Parts->GetPoiseMultiplier(HitPart) : 1.f,
				*Hit->BoneName.ToString(), (Lock && Lock->IsLockedOn()) ? TEXT("yes") : TEXT("no"),
				(Lock && Lock->IsLockedOn()) ? *Lock->GetLockedPartTag().ToString() : TEXT("-"), Dist2D,
				*GetNameSafe(Context.GetAbility()), LastPredictionReject.IsEmpty() ? TEXT("-") : *LastPredictionReject);
		}
	}
	UE_LOG(LogknightCombat, Log, TEXT("%s: groggy feedback on %s (freeze %.2fs + slow release %.2fs from x%.2f, %s)."), *GetNameSafe(Owner), *GetNameSafe(InVictim),
		EffectiveFreezeTime, bSkipGenericReleaseSlow ? 0.f : SlowReleaseTime, SlowReleaseStartSpeed,
		bPlayingDeferredGroggy ? (bPredictedContact ? TEXT("parry counter, predicted") : TEXT("parry counter"))
			: (Context.GetHitResult() ? (bPredictedContact ? TEXT("hit point, predicted") : TEXT("hit point, NOT predicted")) : TEXT("no hit point (parry)")));
}

void UknightGroggyFeedbackComponent::PlayDeferredParryGroggy(AActor* const HitTarget)
{
	AActor* const Deferred = DeferredGroggyVictim.Get();
	if (!Deferred || HitTarget != Deferred)
	{
		return;
	}
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeferredGroggyTimer);
	}
	const FGameplayEffectContextHandle DeferredContext = DeferredGroggyContext;
	DeferredGroggyVictim.Reset();
	DeferredGroggyContext = FGameplayEffectContextHandle();
	if (const AknightMonsterCharacterBase* const Boss = Cast<AknightMonsterCharacterBase>(Deferred); Boss && Boss->IsDead())
	{
		return;
	}
	bPlayingDeferredGroggy = true;
	HandleAnyPoiseBroken(Deferred, GetOwner(), DeferredContext);
	bPlayingDeferredGroggy = false;
}

void UknightGroggyFeedbackComponent::OnDeferredParryGroggyTimeout()
{
	// 반격이 없었다: 늦게 슬로를 걸면 어색하므로 연출은 생략한다(번개 큐는 패링 순간에 이미 냈다).
	UE_LOG(LogknightCombat, Log, TEXT("%s: deferred parry groggy on %s dropped (no counter hit)"),
		*GetNameSafe(GetOwner()), *GetNameSafe(DeferredGroggyVictim.Get()));
	DeferredGroggyVictim.Reset();
	DeferredGroggyContext = FGameplayEffectContextHandle();
}

void UknightGroggyFeedbackComponent::StartRelease()
{
	AActor* const Owner = GetOwner();
	AActor* const VictimActor = Victim.Get();
	UWorld* const World = GetWorld();
	if (!Owner || !World)
	{
		return;
	}
	if (bCameraBeatActive && (!PredictedBoss.IsValid() || PredictedBoss->IsDead()))
	{
		CancelKnockdownPresentation();
		return;
	}
	if (bCameraBeatActive)
	{
		if (AknightPlayerCameraManager* const CameraManager = ZoomCameraManager.Get())
		{
			CameraManager->ReturnKnockdownZoom(PredictionZoomReturnTime);
		}
		PresentationEndTime = FPlatformTime::Seconds() + FMath::Max(PredictionZoomReturnTime, 0.f);
	}

	if (UAbilitySystemComponent* const VictimASC = VictimActor ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(VictimActor) : nullptr)
	{
		if (ReleaseCueTag.IsValid())
		{
			VictimASC->ExecuteGameplayCue(ReleaseCueTag, CueParams);
		}
	}
	bReleaseVictimOnly = false;
	ActiveReleaseTime = SlowReleaseTime;
	ActiveReleaseStartSpeed = SlowReleaseStartSpeed;
	if (bSkipGenericReleaseSlow)
	{
		bSkipGenericReleaseSlow = false;
		// (2026-10-20) 예측 슬로 뒤에는 나이트는 바로 정상 속도, 보스만 잠깐 느리게 쓰러지는 여운.
		if (VictimFollowThroughTime <= 0.f || !VictimActor)
		{
			return;
		}
		bReleaseVictimOnly = true;
		ActiveReleaseTime = VictimFollowThroughTime;
		ActiveReleaseStartSpeed = VictimFollowThroughStartSpeed;
	}

	// 원래 속도: 히트스탑이 아직 걸려 있으면(같은 순간에 끝나는 타이머) 그쪽이 1배속으로 돌려놓으므로 1로 본다.
	OwnerBaseSpeed = IsInHitStop(Owner) ? 1.f : Owner->CustomTimeDilation;
	VictimBaseSpeed = !VictimActor || IsInHitStop(VictimActor) ? 1.f : VictimActor->CustomTimeDilation;
	ReleaseStartTime = FPlatformTime::Seconds();
	bOwnerSpeedApplied = false;
	bVictimSpeedApplied = false;
	bReleasing = true;
	EnsureFeedbackTicker();
	TickRelease();
}

void UknightGroggyFeedbackComponent::TickRelease()
{
	if (!bReleasing || !GetWorld())
	{
		return;
	}
	const float Duration = ActiveReleaseTime;
	const float Alpha = Duration > 0.f
		? FMath::Clamp(static_cast<float>(FPlatformTime::Seconds() - ReleaseStartTime) / Duration, 0.f, 1.f) : 1.f;
	const float Speed = FMath::Lerp(ActiveReleaseStartSpeed, 1.f, Alpha * Alpha);

	bool bWaitingForHitStop = false;
	auto ApplySpeed = [Speed, &bWaitingForHitStop](AActor* Actor, float BaseSpeed, float& LastApplied, bool& bApplied)
	{
		if (!Actor)
		{
			return;
		}
		// 다른 타격의 히트스탑이 걸려 있으면 그 동안은 히트스탑 컴포넌트에 맡긴다(끝나면 다시 이어서 바꾼다).
		if (IsInHitStop(Actor))
		{
			bWaitingForHitStop = true;
			return;
		}
		LastApplied = BaseSpeed * Speed;
		Actor->CustomTimeDilation = LastApplied;
		bApplied = true;
	};
	if (!bReleaseVictimOnly)
	{
		ApplySpeed(GetOwner(), OwnerBaseSpeed, OwnerAppliedSpeed, bOwnerSpeedApplied);
	}
	ApplySpeed(Victim.Get(), VictimBaseSpeed, VictimAppliedSpeed, bVictimSpeedApplied);
	if (Alpha >= 1.f && !bWaitingForHitStop)
	{
		FinishRelease();
	}
}

void UknightGroggyFeedbackComponent::EnsureFeedbackTicker()
{
	if (!FeedbackTicker.IsValid())
	{
		FeedbackTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickFeedback));
	}
}

void UknightGroggyFeedbackComponent::TickWatchedAttack()
{
	UGameplayAbility* const Attack = WatchedAttack.Get();
	UAnimMontage* const Montage = WatchedMontage.Get();
	const AknightCharacter* const Player = Cast<AknightCharacter>(GetOwner());
	UAnimInstance* const Anim = Player && Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;
	if (!Attack || !Attack->IsActive() || !Montage || !Anim || !Anim->Montage_IsPlaying(Montage))
	{
		EndPredictionForAttack(Attack);
		return;
	}
	if (bWatchedPredictionAttempted)
	{
		return;
	}
	if (IsPredictionBlockedByPresentation())
	{
		LastPredictionReject = FString::Printf(TEXT("previous groggy presentation still running (prediction %d, hit pending %d, releasing %d)"),
			bPredictionActive ? 1 : 0, bPredictionHitPending ? 1 : 0, bReleasing ? 1 : 0);
		return;
	}
	const float Position = Anim->Montage_GetPosition(Montage);
	const float BaseRate = Anim->Montage_GetPlayRate(Montage) * FMath::Max(Player->CustomTimeDilation, 0.01f);
	if (BaseRate <= 0.f)
	{
		return;
	}
	// (2026-10-20) 예전에는 1.2초 전부터 시작해서 슬로가 안전 제한에 걸려 맞기 전에 풀렸다. 시작 시점은 TryStartPredictedKnockdown이 PredictionLeadTime으로 거른다.
	const float SwingLeadTime = FMath::Max(PredictionLeadTime, 0.1f);

	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const bool bIsMeleeTrace = Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>();
		const bool bIsMeleeArea = Event.Notify && Event.Notify->IsA<UknightAnimNotify_MeleeArea>();
		if (!bIsMeleeTrace && !bIsMeleeArea)
		{
			continue;
		}
		const float StartRemaining = (Event.GetTriggerTime() - Position) / BaseRate;
		if (StartRemaining <= SwingLeadTime && StartRemaining > 0.025f
			&& TryStartPredictedKnockdown(Attack, WatchedHitParams))
		{
			bWatchedPredictionAttempted = true;
			return;
		}
	}
}

void UknightGroggyFeedbackComponent::TickPrediction()
{
	AknightCharacter* const Player = Cast<AknightCharacter>(GetOwner());
	AknightMonsterCharacterBase* const Boss = PredictedBoss.Get();
	UGameplayAbility* const Attack = PredictionAttack.Get();
	UAnimMontage* const Montage = WatchedMontage.Get();
	UAnimInstance* const Anim = Player && Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;
	UknightTargetLockComponent* const Lock = Player ? Player->FindComponentByClass<UknightTargetLockComponent>() : nullptr;
	UAbilitySystemComponent* const SourceASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Boss);
	auto CancelPrediction = [this](const FString& Reason)
	{
		LastPredictionReject = FString::Printf(TEXT("cancelled: %s"), *Reason);
		UE_LOG(LogknightCombat, Log, TEXT("Predicted knockdown cancelled (%s, elapsed %.2fs)"),
			*Reason, FPlatformTime::Seconds() - PredictionStartTime);
		BeginPredictionReturn();
	};
	const double MaxPredictionDuration = ActivePredictionMaxDuration;
	const bool bMontageMissing = !bPredictionLead && (!Montage || !Anim || !Anim->Montage_IsPlaying(Montage));
	if (!Player || !Boss || !Attack || !Attack->IsActive() || bMontageMissing || !Lock || !SourceASC || !TargetASC)
	{
		CancelPrediction(bMontageMissing ? TEXT("montage ended") : TEXT("actor or attack inactive"));
		return;
	}
	if (IsInHitStop(Player) || IsInHitStop(Boss))
	{
		CancelPrediction(FString::Printf(TEXT("hit stop (player %d, boss %d)"), IsInHitStop(Player) ? 1 : 0, IsInHitStop(Boss) ? 1 : 0));
		return;
	}
	if (SourceASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
		|| SourceASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding)
		|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying)
		|| (TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown) && !bPredictionForKill))
	{
		CancelPrediction(TEXT("state tag blocked"));
		return;
	}
	if (FPlatformTime::Seconds() - PredictionStartTime >= MaxPredictionDuration)
	{
		CancelPrediction(FString::Printf(TEXT("max duration %.2fs reached"), MaxPredictionDuration));
		return;
	}

	// 돌진 중(아직 베기 전): 슬로로 들어가서 유지만 한다. 베기가 시작되면 WatchAttack이 모션 기준으로 바꾼다.
	if (bPredictionLead)
	{
		if (bPredictionWasLocked && Lock->IsLockedOn() && Lock->GetLockedTarget() != Boss)
		{
			CancelPrediction(TEXT("locked target changed during lunge"));
			return;
		}
		const double LeadElapsed = FPlatformTime::Seconds() - PredictionStartTime;
		const float LeadEnter = FMath::Clamp(static_cast<float>(LeadElapsed / FMath::Max(PredictionSlowEnterTime, 0.01f)), 0.f, 1.f);
		const float LeadSpeed = FMath::Lerp(1.f, ActivePredictionSlowSpeed, 1.f - FMath::Square(1.f - LeadEnter));
		auto ApplyLeadSpeed = [LeadSpeed](AActor* Actor, float BaseSpeed, float& LastApplied, bool& bApplied)
		{
			if (bApplied && !FMath::IsNearlyEqual(Actor->CustomTimeDilation, LastApplied))
			{
				bApplied = false;
				return;
			}
			if (!bApplied && !FMath::IsNearlyEqual(Actor->CustomTimeDilation, BaseSpeed))
			{
				return;
			}
			LastApplied = BaseSpeed * LeadSpeed;
			Actor->CustomTimeDilation = LastApplied;
			bApplied = true;
		};
		ApplyLeadSpeed(Player, OwnerBaseSpeed, OwnerAppliedSpeed, bOwnerSpeedApplied);
		ApplyLeadSpeed(Boss, VictimBaseSpeed, VictimAppliedSpeed, bVictimSpeedApplied);
		return;
	}

	const float Position = Anim->Montage_GetPosition(Montage);
	float FirstHitTriggerTime = MAX_FLT;
	bool bHasActiveOrPendingSwingWindow = false;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const bool bIsMeleeTrace = Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>();
		const bool bIsMeleeArea = Event.Notify && Event.Notify->IsA<UknightAnimNotify_MeleeArea>();
		if (!bIsMeleeTrace && !bIsMeleeArea)
		{
			continue;
		}
		FirstHitTriggerTime = FMath::Min(FirstHitTriggerTime, Event.GetTriggerTime());
		const float WindowEnd = bIsMeleeTrace ? (Event.GetEndTriggerTime() + 0.02f) : (Event.GetTriggerTime() + 0.04f);
		if (Position <= WindowEnd)
		{
			bHasActiveOrPendingSwingWindow = true;
		}
	}
	if (!bHasActiveOrPendingSwingWindow)
	{
		CancelPrediction(FString::Printf(TEXT("swing window passed (pos %.2f)"), Position));
		return;
	}

	// 시작 판정(TryStartPredictedKnockdown)처럼 모션 워핑 도착 자리도 함께 확인한다.
	// 패링 반격 등 워프로 다가가는 공격은 아직 플레이어가 멀어 보여도 도착 자리에서 명중하므로 조기 취소하면 안 된다.
	const FVector PlayerLoc = Player->GetActorLocation();
	const FVector BossTargetLoc = Boss->GetTargetLocation(Player);
	const float PlayerSurfaceDist2D = FindClosestMonsterBodyDistance2D(Boss, PlayerLoc, BossTargetLoc);
	float EffectiveSurfaceDist2D = PlayerSurfaceDist2D;
	if (const UMotionWarpingComponent* const Warping = Player->FindComponentByClass<UMotionWarpingComponent>())
	{
		if (const FMotionWarpingTarget* const Warp = Warping->FindWarpTarget(PredictionWarpTargetName))
		{
			const FVector WarpLoc = Warp->GetLocation();
			if (FVector::Dist2D(WarpLoc, PlayerLoc) <= 700.f)
			{
				const FVector ProbeWarpLoc(WarpLoc.X, WarpLoc.Y, PlayerLoc.Z);
				EffectiveSurfaceDist2D = FMath::Min(EffectiveSurfaceDist2D,
					FindClosestMonsterBodyDistance2D(Boss, ProbeWarpLoc, BossTargetLoc));
			}
		}
	}
	const float MaxTickSurfaceDist = FMath::Max(PredictionRange + 120.f, 480.f);
	if (EffectiveSurfaceDist2D > MaxTickSurfaceDist)
	{
		CancelPrediction(FString::Printf(TEXT("too far (effective %.0f, player %.0f / %.0f)"),
			EffectiveSurfaceDist2D, PlayerSurfaceDist2D, MaxTickSurfaceDist));
		return;
	}
	if (bPredictionWasLocked && Lock->IsLockedOn() && Lock->GetLockedTarget() != Boss)
	{
		CancelPrediction(TEXT("locked target changed"));
		return;
	}

	// Start in slow-motion right when the attack begins, then smoothly accelerate/release back to 1.0x speed
	// as the montage reaches the hit moment (FirstHitTriggerTime), so the slow-motion releases right as the enemy is hit.
	// (2026-10-20) 들어갈 때: PredictionSlowEnterTime 동안 감속 곡선(처음 빠르고 끝에 부드럽게). 예전에는 0.04초에 뚝.
	// 풀 때: 첫 판정까지 PredictionWhipStartProgress만큼은 슬로를 유지하고, 남은 구간에서 가속 곡선으로 확 빨라져 정상 속도로 맞힌다(채찍).
	const double Elapsed = FPlatformTime::Seconds() - PredictionStartTime;
	const float EnterDuration = FMath::Max(PredictionSlowEnterTime, 0.01f);
	const float EnterAlpha = FMath::Clamp(static_cast<float>(Elapsed / EnterDuration), 0.f, 1.f);
	const float EnterEase = 1.f - FMath::Square(1.f - EnterAlpha);
	const float SlowSpeed = ActivePredictionSlowSpeed;
	const float EnteredSpeed = FMath::Lerp(1.f, SlowSpeed, EnterEase);

	// (2026-10-20) 진행률은 모션 처음이 아니라 슬로가 시작된 자리에서 맞는 자리(그때 잰 다음 판정)까지로 잰다.
	// 그래야 늦게 시작해도 들어가기 → 유지 → 채찍이 다 나온다(예전에는 모션 처음 기준이라 늦게 시작하면 바로 풀렸다).
	const float HitTime = PredictionHitTime < MAX_FLT ? PredictionHitTime
		: ((FirstHitTriggerTime < MAX_FLT && FirstHitTriggerTime > 0.05f) ? FirstHitTriggerTime : 0.30f);
	const float Span = FMath::Max(HitTime - PredictionStartPosition, 0.01f);
	const float AttackProgress = FMath::Clamp((Position - PredictionStartPosition) / Span, 0.f, 1.f);
	const float WhipStart = FMath::Clamp(PredictionWhipStartProgress, 0.f, 0.98f);
	const float ReleaseAlpha = FMath::Clamp((AttackProgress - WhipStart) / FMath::Max(0.99f - WhipStart, 0.01f), 0.f, 1.f);
	const float Speed = FMath::Lerp(EnteredSpeed, 1.f, ReleaseAlpha * ReleaseAlpha);

	auto ApplySpeed = [Speed](AActor* Actor, float BaseSpeed, float& LastApplied, bool& bApplied)
	{
		if (bApplied && !FMath::IsNearlyEqual(Actor->CustomTimeDilation, LastApplied))
		{
			// Another system took ownership of this actor's dilation; do not overwrite it.
			bApplied = false;
			return;
		}
		if (!bApplied && !FMath::IsNearlyEqual(Actor->CustomTimeDilation, BaseSpeed))
		{
			return;
		}
		LastApplied = BaseSpeed * Speed;
		Actor->CustomTimeDilation = LastApplied;
		bApplied = true;
	};
	ApplySpeed(Player, OwnerBaseSpeed, OwnerAppliedSpeed, bOwnerSpeedApplied);
	ApplySpeed(Boss, VictimBaseSpeed, VictimAppliedSpeed, bVictimSpeedApplied);
}

bool UknightGroggyFeedbackComponent::TickFeedback(float DeltaRealTime)
{
	if (bLungeWatch)
	{
		TickLungeWatch(DeltaRealTime);
	}
	if (WatchedAttack.IsValid())
	{
		TickWatchedAttack();
	}
	if (bCameraBeatActive)
	{
		const AknightCharacter* const Player = Cast<AknightCharacter>(GetOwner());
		const AknightMonsterCharacterBase* const Boss = PredictedBoss.Get();
		const UWorld* const World = GetWorld();
		const APlayerController* const PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		const AknightRaidGameState* const Raid = World ? World->GetGameState<AknightRaidGameState>() : nullptr;
		const EknightRaidPhase Phase = Raid ? Raid->GetRaidPhase() : EknightRaidPhase::Combat;
		if (!World || World->IsPaused() || !Player || Player->IsDead() || !Boss || Boss->IsDead()
			|| !PC || !PC->IsLocalController() || PC->GetViewTarget() != Player
			|| (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat))
		{
			CancelKnockdownPresentation();
		}
	}
	if (bPredictionActive)
	{
		TickPrediction();
	}
	if (bReleasing)
	{
		TickRelease();
	}
	if (bCameraBeatActive && !bPredictionActive && FPlatformTime::Seconds() >= PresentationEndTime)
	{
		FinishPredictionVisual();
	}
	if (!bReleasing && !bCameraBeatActive && !WatchedAttack.IsValid() && !bLungeWatch)
	{
		FeedbackTicker.Reset();
		return false;
	}
	return true;
}

void UknightGroggyFeedbackComponent::FinishRelease()
{
	if (!bReleasing)
	{
		return;
	}
	bReleasing = false;
	RestoreAppliedSpeed(GetOwner(), OwnerAppliedSpeed, OwnerBaseSpeed, bOwnerSpeedApplied);
	RestoreAppliedSpeed(Victim.Get(), VictimAppliedSpeed, VictimBaseSpeed, bVictimSpeedApplied);
	bOwnerSpeedApplied = false;
	bVictimSpeedApplied = false;
}
