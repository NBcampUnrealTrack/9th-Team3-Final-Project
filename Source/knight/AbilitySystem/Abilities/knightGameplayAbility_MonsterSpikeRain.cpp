#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterSpikeRain.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Combat/knightCombatLibrary.h"
#include "Animation/AnimMontage.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterSpikeProjectile.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "UObject/Package.h"
#include "knight.h"

UknightGameplayAbility_MonsterSpikeRain::UknightGameplayAbility_MonsterSpikeRain(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Selection.MinRange = 1000.f;
	Selection.MaxRange = 4000.f;
	Selection.MaxAngle = 60.f;
	BlockAbilitiesWithTag.AddTag(knightGameplayTags::Ability_Attack);
}

void UknightGameplayAbility_MonsterSpikeRain::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	bMontageFinished = false;
	bRecoveryFinished = false;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!Montage)
	{
		UE_LOG(LogknightAbility, Error, TEXT("%s has no Montage."), *GetName());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage);
	MontageTask->OnCompleted.AddDynamic(this, &ThisClass::HandleMontageFinished);
	MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleMontageFinished);
	MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageAborted);
	MontageTask->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageAborted);
	MontageTask->ReadyForActivation();
	if (!IsActive())
	{
		return;
	}

	// 가시를 쏘아 올리는 순간까지. 떨어지는 자리는 바닥 예고가 따로 알려 준다.
	StartAttackWarning(FireTime);

	UAbilityTask_WaitDelay* const FireTask = UAbilityTask_WaitDelay::WaitDelay(this, FireTime);
	FireTask->OnFinish.AddDynamic(this, &ThisClass::HandleFire);
	FireTask->ReadyForActivation();
}

namespace
{
	/** 가시 하나를 예약할 때 필요한 값. 어빌리티가 먼저 끝나도 가시는 떨어지므로 값으로 들고 간다. */
	struct FSpikeVolley
	{
		TWeakObjectPtr<AActor> Monster;
		FknightMeleeHitParams HitParams;
		EknightMonsterGuardReaction GuardReaction = EknightMonsterGuardReaction::Light;
		FknightSpikeLook Look;
		float FallHeight = 0.f;
		/** 출발점을 수직에서 몬스터 쪽으로 기울이는 각도(도). */
		float FallAngle = 0.f;
		/** 출발점 방향을 몬스터 쪽에서 좌우로 비트는 각도(도, 좌우는 가시마다 무작위). */
		float FallYawOffset = 0.f;
		FknightSpikeFall Fall;
		TObjectPtr<UMaterialInterface> WarningDecal;
		float WarningTime = 0.f;
		TSharedPtr<FknightSpikeVolleyHits> Hits;
	};

	/** 떨어지는 가시의 출발점: 착탄점에서 몬스터 쪽(좌우로 YawOffset 비틂)으로 Angle만큼 기운 방향으로 Height만큼. 몬스터가 없으면 바로 위. */
	FVector FallStartFor(const FSpikeVolley& Volley, const FVector& Landing)
	{
		const AActor* const Monster = Volley.Monster.Get();
		const float Yaw = FMath::RandBool() ? Volley.FallYawOffset : -Volley.FallYawOffset;
		const FVector Toward = Monster ? (Monster->GetActorLocation() - Landing).GetSafeNormal2D().RotateAngleAxis(Yaw, FVector::UpVector) : FVector::ZeroVector;
		const float Angle = FMath::DegreesToRadians(Toward.IsNearlyZero() ? 0.f : Volley.FallAngle);
		return Landing + (Toward * FMath::Sin(Angle) + FVector::UpVector * FMath::Cos(Angle)) * Volley.FallHeight;
	}

	/** 지금부터 LandDelay초 뒤에 Impact.Landing에 꽂힐 가시 하나를 예약한다(바닥 경고 + 떨어지는 가시). */
	void ScheduleSpike(UWorld* World, const FSpikeVolley& Volley, const FknightSpikeImpact& Impact, float LandDelay)
	{
		// 바닥 경고 원. 위에서 아래로 투영하고, 반지름은 판정과 같다. 경고 시간 동안 페이드인한다.
		if (Volley.WarningDecal && Volley.WarningTime > 0.f)
		{
			const TObjectPtr<UMaterialInterface> Decal = Volley.WarningDecal;
			const float FadeIn = FMath::Min(Volley.WarningTime, LandDelay);
			const float Radius = Impact.WarningRadius > 0.f ? Impact.WarningRadius : Impact.HitRadius;
			const FTimerDelegate ShowWarning = FTimerDelegate::CreateWeakLambda(World, [World, Decal, Impact, FadeIn, Radius, Monster = Volley.Monster]()
			{
				// 예약된 가시는 월드 타이머라 어빌리티가 취소돼도 남는다. 몬스터가 죽었으면 새 경고와 가시를 만들지 않는다.
				if (AknightMonsterCharacterBase::IsDefeatedMonster(Monster.Get()))
				{
					return;
				}
				if (UDecalComponent* const Warning = UGameplayStatics::SpawnDecalAtLocation(World, Decal,
					FVector(300.f, Radius, Radius), Impact.Landing, FRotator(-90.f, 0.f, 0.f), FadeIn + 0.05f))
				{
					Warning->SetFadeIn(0.f, FadeIn);
				}
			});
			const float WarningDelay = LandDelay - Volley.WarningTime;
			if (WarningDelay > 0.f)
			{
				FTimerHandle WarningHandle;
				World->GetTimerManager().SetTimer(WarningHandle, ShowWarning, WarningDelay, false);
			}
			else
			{
				ShowWarning.Execute();
			}
		}

		// 떨어지는 가시: 착탄 (걸림 + 낙하) 전에 하늘의 출발점에 새로 만든다. 늦게 예약돼 시간이 모자라면 걸림부터 줄인다.
		FknightSpikeFall Fall = Volley.Fall;
		Fall.FallTime = FMath::Min(Fall.FallTime, LandDelay);
		Fall.HoldTime = FMath::Clamp(LandDelay - Fall.FallTime, 0.f, Fall.HoldTime);
		const FTimerDelegate Drop = FTimerDelegate::CreateWeakLambda(World, [World, Volley, Impact, Fall]()
		{
			if (AknightMonsterCharacterBase::IsDefeatedMonster(Volley.Monster.Get()))
			{
				return;
			}
			FActorSpawnParameters FallParams;
			FallParams.Owner = Volley.Monster.Get();
			FallParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AknightMonsterSpikeProjectile* const Down = World->SpawnActor<AknightMonsterSpikeProjectile>(
				FallStartFor(Volley, Impact.Landing), FRotator::ZeroRotator, FallParams))
			{
				Down->SetLook(Volley.Look);
				Down->SetGuardReaction(Volley.GuardReaction);
				Down->LaunchDown(Volley.Monster.Get(), Volley.HitParams, Impact, Fall, Volley.Hits);
			}
		});
		const float DropDelay = LandDelay - Fall.FallTime - Fall.HoldTime;
		if (DropDelay > 0.f)
		{
			FTimerHandle FallHandle;
			World->GetTimerManager().SetTimer(FallHandle, Drop, DropDelay, false);
		}
		else
		{
			Drop.Execute();
		}
	}

	/**
	 * LandTime 뒤에 꽂힐 가시를 예약하되, 착탄점은 경고가 뜨는 순간(LandTime - WarningTime)의 타깃 자리로 정한다.
	 * 타깃이 없으면 Center에 떨어진다.
	 */
	void ScheduleTracked(UWorld* World, const FSpikeVolley& Volley, const FknightSpikeImpact& SpikeImpact, float LandTime,
		const TWeakObjectPtr<AActor>& WeakTarget, const FVector& Center, float Jitter, float GroundZ)
	{
		const float PlaceTime = FMath::Max(LandTime - Volley.WarningTime, 0.f);
		const float LandDelay = LandTime - PlaceTime;
		const FTimerDelegate Place = FTimerDelegate::CreateWeakLambda(World, [World, Volley, SpikeImpact, WeakTarget, Center, Jitter, GroundZ, LandDelay]()
		{
			if (AknightMonsterCharacterBase::IsDefeatedMonster(Volley.Monster.Get()))
			{
				return;
			}
			const AActor* const Goal = WeakTarget.Get();
			const FVector2D Offset = FMath::RandPointInCircle(Jitter);
			FknightSpikeImpact Impact = SpikeImpact;
			Impact.ResolveLanding(World, Volley.Monster.Get(), (Goal ? Goal->GetActorLocation() : Center) + FVector(Offset.X, Offset.Y, 0.f), GroundZ);
			ScheduleSpike(World, Volley, Impact, LandDelay);
		});
		if (PlaceTime > 0.f)
		{
			FTimerHandle PlaceHandle;
			World->GetTimerManager().SetTimer(PlaceHandle, Place, PlaceTime, false);
		}
		else
		{
			Place.Execute();
		}
	}
}

void UknightGameplayAbility_MonsterSpikeRain::HandleFire()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = GetWorld();
	if (!Monster || !World)
	{
		HandleMontageAborted();
		return;
	}
	StopAttackWarning();
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const USkeletalMeshComponent* const MonsterMesh = Monster->GetMesh();
	const FVector Back = MonsterMesh && MonsterMesh->DoesSocketExist(LaunchSocket) ? MonsterMesh->GetSocketLocation(LaunchSocket) : Monster->GetActorLocation();
	// 타깃이 없으면 정면 먼 곳에 떨어뜨린다.
	const FVector Center = Target ? Target->GetActorLocation() : Monster->GetActorLocation() + Monster->GetActorForwardVector() * Selection.MaxRange * 0.5f;
	const float GroundZ = Monster->GetActorLocation().Z;

	const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();

	FSpikeVolley Volley;
	Volley.Monster = Monster;
	Volley.HitParams = HitParams;
	Volley.GuardReaction = GuardReaction;
	Volley.Look.Mesh = SpikeMesh;
	Volley.Look.Material = SpikeMaterial;
	Volley.Look.Scale = SpikeScale;
	Volley.Look.Effect = (Quality >= SpikeEffectMinQuality) ? SpikeEffect.Get() : nullptr;
	Volley.Look.TrailMaterial = (Quality >= TrailMinQuality) ? TrailMaterial.Get() : nullptr;
	Volley.Look.TrailTime = (Quality == 1) ? (TrailTime * MediumTrailTimeMultiplier) : TrailTime;
	Volley.Look.TrailWidth = TrailWidth;
	Volley.Look.StuckEffect = (Quality >= StuckEffectMinQuality) ? StuckEffect.Get() : nullptr;
	Volley.Look.StuckEffectRefLength = StuckEffectRefLength;
	Volley.Look.StuckEffectOffHeat = StuckEffectOffHeat;
	Volley.Look.bEnableCoolingHeat = (Quality >= CoolingHeatMinQuality);
	Volley.FallHeight = FallHeight;
	Volley.FallAngle = FallAngle;
	Volley.FallYawOffset = FallYawOffset;
	Volley.Fall.FallTime = FallTime;
	Volley.Fall.HoldTime = ApexHoldTime;
	Volley.Fall.EaseExponent = FallEaseExponent;
	Volley.Fall.ArcHeight = FallArcHeight;
	Volley.WarningDecal = WarningDecal;
	Volley.WarningTime = WarningTime;
	Volley.Hits = MakeShared<FknightSpikeVolleyHits>();
	Volley.Hits->RehitInterval = RehitInterval;

	FknightSpikeImpact ImpactTemplate;
	static const FName BackSpikePackage(TEXT("/Game/Knight/Creatures/Janyeol/Abilities/GA_Janyeol_BackSpike"));
	const bool bBackSpike = GetClass()->GetOutermost()->GetFName() == BackSpikePackage;
	ImpactTemplate.bPlayBackSpikeHaptic = bBackSpike;
	ImpactTemplate.bBlockPawnsWhenLanded = bBackSpike;
	ImpactTemplate.HitRadius = HitRadius;
	ImpactTemplate.PathHeight = PathHeight;
	ImpactTemplate.Effects = ImpactEffects;
	if (Quality >= 2)
	{
		for (UNiagaraSystem* const Extra : HighImpactEffects)
		{
			if (Extra)
			{
				ImpactTemplate.Effects.Add(Extra);
			}
		}
	}
	ImpactTemplate.EffectScale = ImpactEffectScale;
	ImpactTemplate.FallPitch = FallPitch;
	ImpactTemplate.ImpactPitch = ImpactPitch;
	ImpactTemplate.ImpactVolume = ImpactVolume;
	ImpactTemplate.ImpactLayerPitch = ImpactLayerPitch;
	ImpactTemplate.ImpactLayerVolume = ImpactLayerVolume;
	ImpactTemplate.StuckTime = StuckTime;
	ImpactTemplate.SinkTime = bBackSpike ? 0.f : SinkTime;
	ImpactTemplate.FadeTime = bBackSpike ? FMath::Max(SinkTime, .45f) : 0.f;
	ImpactTemplate.Shake = ImpactShake;
	ImpactTemplate.ShakeInnerRadius = ShakeInnerRadius;
	ImpactTemplate.ShakeOuterRadius = ShakeOuterRadius;
	// SoundEvery개마다 하나만 소리를 낸다.
	const int32 Every = FMath::Max(SoundEvery, 1);
	const auto ImpactFor = [this, &ImpactTemplate, Every](int32 Index)
	{
		FknightSpikeImpact Impact = ImpactTemplate;
		if (Index % Every == 0)
		{
			Impact.FallSound = FallSound;
			Impact.ImpactSound = ImpactSound;
			Impact.ImpactLayerSound = ImpactLayerSound;
		}
		return Impact;
	};

	const int32 Count = SpikeCount;

	if (LaunchEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(Monster, LaunchEffect, Back + FVector::UpVector * LaunchHeight * 0.5f, FRotator::ZeroRotator,
			FVector(LaunchEffectScale), true, true, ENCPoolMethod::AutoRelease);
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Monster;
	SpawnParams.Instigator = Monster;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// 올라가는 가시: 등에서 위로 곧게 솟아 화면 밖에서 사라진다.
		const FVector2D Spread = FMath::RandPointInCircle(LaunchSpread);
		if (AknightMonsterSpikeProjectile* const Up = World->SpawnActor<AknightMonsterSpikeProjectile>(
			Back + FVector(Spread.X, Spread.Y, LaunchHeight), FRotator::ZeroRotator, SpawnParams))
		{
			Up->SetLook(Volley.Look);
			Up->LaunchUp(AscendSpeed * FMath::FRandRange(0.9f, 1.1f), AscendTime);
		}
	}

	// 마무리 거대 가시: 앞 가시들과 같이 솟아오르고, 마지막 가시가 꽂힌 뒤 Delay만큼 쉬었다가 꽂힌다.
	FSpikeVolley FinaleVolley = Volley;
	FknightSpikeImpact FinaleImpact = ImpactTemplate;
	const float LastLandTime = FirstLandTime + LandInterval * FMath::Max(Count - 1, 0) + LandJitter;
	const float FinaleLandTime = LastLandTime + Finale.Delay;
	// 낙하와 같은 월드 시간으로 대기하므로 분노 시 몽타주 배속이 유예를 줄이지 않는다.
	const float RecoveryDelay = FMath::Max((Finale.bEnabled ? FinaleLandTime : LastLandTime) + PostLandGraceTime, UE_KINDA_SMALL_NUMBER);
	World->GetTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::HandleRecoveryFinished, RecoveryDelay, false);
	if (Finale.bEnabled)
	{
		FinaleVolley.HitParams = Finale.HitParams;
		FinaleVolley.GuardReaction = Finale.GuardReaction;
		FinaleVolley.Look.Scale = Finale.SpikeScale;
		if (Finale.SpikeEffect && Quality >= SpikeEffectMinQuality)
		{
			FinaleVolley.Look.Effect = Finale.SpikeEffect;
		}
		FinaleVolley.WarningTime = Finale.WarningTime;
		FinaleVolley.Fall.FallTime = Finale.FallTime;
		FinaleVolley.Fall.HoldTime = Finale.HoldTime;
		// 앞 가시에 맞았어도 거대 가시는 맞는다.
		FinaleVolley.Hits = MakeShared<FknightSpikeVolleyHits>();
		FinaleImpact.HitRadius = Finale.HitRadius;
		FinaleImpact.PathHeight = Finale.PathHeight;
		FinaleImpact.WarningRadius = FMath::Max(Finale.HitRadius, Finale.ShockwaveRadius);
		FinaleImpact.ShockwaveRadius = Finale.ShockwaveRadius;
		FinaleImpact.ShockwaveHitParams = Finale.ShockwaveHitParams;
		if (!Finale.ImpactEffects.IsEmpty())
		{
			FinaleImpact.Effects = Finale.ImpactEffects;
		}
		if (Quality >= 3)
		{
			for (UNiagaraSystem* const Extra : Finale.EpicImpactEffects)
			{
				if (Extra)
				{
					FinaleImpact.Effects.Add(Extra);
				}
			}
		}
		FinaleImpact.FallSound = Finale.FallSound ? Finale.FallSound : FallSound;
		FinaleImpact.ImpactSound = Finale.ImpactSound ? Finale.ImpactSound : ImpactSound;
		FinaleImpact.ImpactLayerSound = Finale.ImpactLayerSound ? Finale.ImpactLayerSound : ImpactLayerSound;
		FinaleImpact.FallPitch = Finale.FallPitch;
		FinaleImpact.ImpactPitch = Finale.ImpactPitch;
		FinaleImpact.ImpactVolume = Finale.ImpactVolume;
		FinaleImpact.ImpactLayerPitch = Finale.ImpactLayerPitch;
		FinaleImpact.ImpactLayerVolume = Finale.ImpactLayerVolume;
		if (Finale.ImpactShake)
		{
			FinaleImpact.Shake = Finale.ImpactShake;
		}
		FinaleImpact.ShakeOuterRadius = Finale.ShakeOuterRadius;
		FinaleImpact.StuckTime = Finale.StuckTime;
		FinaleImpact.EffectScale = Finale.ImpactEffectScale;

		const FVector2D Spread = FMath::RandPointInCircle(LaunchSpread * 0.3f);
		if (AknightMonsterSpikeProjectile* const Up = World->SpawnActor<AknightMonsterSpikeProjectile>(
			Back + FVector(Spread.X, Spread.Y, LaunchHeight), FRotator::ZeroRotator, SpawnParams))
		{
			Up->SetLook(FinaleVolley.Look);
			// 거대 가시는 조금 늦게 사라져 하늘에 남는 것처럼 보이게 한다.
			Up->LaunchUp(AscendSpeed * 0.8f, AscendTime * 1.25f);
		}
	}

	if (Pattern == EknightSpikeRainPattern::Scatter)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			// 첫 가시는 타깃 자리, 나머지는 무작위 방향으로 흩뿌리되 CenterBias만큼 타깃 쪽으로 모은다.
			FVector Landing = Center;
			if (Index > 0)
			{
				const float Angle = FMath::FRandRange(0.f, 2.f * PI);
				Landing += FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * ScatterRadius * FMath::Pow(FMath::FRand(), CenterBias);
			}
			FknightSpikeImpact Impact = ImpactFor(Index);
			Impact.ResolveLanding(World, Monster, Landing, GroundZ);
			ScheduleSpike(World, Volley, Impact, FirstLandTime + LandInterval * Index + FMath::FRandRange(0.f, LandJitter));
		}
		if (Finale.bEnabled)
		{
			FinaleImpact.ResolveLanding(World, Monster, Center, GroundZ);
			ScheduleSpike(World, FinaleVolley, FinaleImpact, FinaleLandTime);
		}
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s fired %d spikes around %s."), *GetNameSafe(Monster), *GetName(), Count, *GetNameSafe(Target));
		return;
	}

	// Track: 각 가시는 경고가 뜨는 순간의 타깃 자리를 노린다. 타깃이 없으면 처음 자리에 떨어진다.
	const TWeakObjectPtr<AActor> WeakTarget(Target);
	const float Jitter = TrackJitter;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		ScheduleTracked(World, Volley, ImpactFor(Index), FirstLandTime + LandInterval * Index + FMath::FRandRange(0.f, LandJitter), WeakTarget, Center, Jitter, GroundZ);
	}
	if (Finale.bEnabled)
	{
		// 거대 가시는 흔들지 않고 경고가 뜨는 순간의 발밑을 그대로 노린다.
		ScheduleTracked(World, FinaleVolley, FinaleImpact, FinaleLandTime, WeakTarget, Center, 0.f, GroundZ);
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s fired %d spikes tracking %s."), *GetNameSafe(Monster), *GetName(), Count, *GetNameSafe(Target));
}

void UknightGameplayAbility_MonsterSpikeRain::HandleMontageFinished()
{
	bMontageFinished = true;
	FinishIfReady();
}

void UknightGameplayAbility_MonsterSpikeRain::HandleMontageAborted()
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
	}
}

void UknightGameplayAbility_MonsterSpikeRain::HandleRecoveryFinished()
{
	bRecoveryFinished = true;
	FinishIfReady();
}

void UknightGameplayAbility_MonsterSpikeRain::FinishIfReady()
{
	if (bMontageFinished && bRecoveryFinished && IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterSpikeRain::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RecoveryTimer);
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
