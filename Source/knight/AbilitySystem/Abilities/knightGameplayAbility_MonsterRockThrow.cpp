#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "UObject/Package.h"
#include "knight.h"

namespace knightRockThrow
{
	constexpr float TickInterval = 1.f / 30.f;
	constexpr int32 MaxTicks = 100000;
	constexpr int32 BarrageCount = 3;
	constexpr float BarrageSpacing = 1.25f;
	constexpr double BarrageFlightTimeout = 4.0;

	FknightThrownRockForm MakeScaledRockForm(const FknightThrownRockForm& Source, int32 Quality)
	{
		if (Quality >= 3)
		{
			return Source;
		}
		FknightThrownRockForm Scaled = Source;
		const float FormScale = Quality == 2 ? 0.70f : (Quality == 1 ? 0.45f : 0.25f);
		if (Scaled.SwirlPebbles > 0)
		{
			Scaled.SwirlPebbles = FMath::Max(1, FMath::RoundToInt(Scaled.SwirlPebbles * FormScale));
		}
		if (Scaled.SwirlDustPuffs > 0)
		{
			Scaled.SwirlDustPuffs = FMath::Max(1, FMath::RoundToInt(Scaled.SwirlDustPuffs * FormScale));
		}
		if (Scaled.SwirlDustStreaks > 0)
		{
			Scaled.SwirlDustStreaks = FMath::Max(1, FMath::RoundToInt(Scaled.SwirlDustStreaks * FormScale));
		}
		Scaled.WallTrickleCount = Quality == 2 ? FMath::Min(Scaled.WallTrickleCount, 2) : 0;
		if (Quality <= 1)
		{
			Scaled.AimDebrisEffect = nullptr;
			Scaled.WallDustEffect = nullptr;
			Scaled.SwirlWarpMaterial = nullptr;
		}
		if (Quality == 0)
		{
			Scaled.CoreLightIntensity *= 0.6f;
		}
		return Scaled;
	}
}

UknightGameplayAbility_MonsterRockThrow::UknightGameplayAbility_MonsterRockThrow(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Selection.MinRange = 1500.f;
	Selection.MaxRange = 4000.f;
	Selection.MaxAngle = 180.f;
	Impact.HitParams.BaseDamage = 250.f;
	Impact.HitParams.MotionValue = 0.f;
	Impact.HitParams.PoiseDamage = 60.f;
	Impact.HitParams.bKnockdown = true;
	Impact.HitParams.bCanBeParried = false;
	FlashWarning.bEnabled = true;
	FlashWarning.Offset = FVector(0.f, 0.f, 150.f);
	FlashWarning.EmberScale = 3.f;
}

float UknightGameplayAbility_MonsterRockThrow::GetSelectionWeight(const FknightMonsterAttackContext& Context) const
{
	const float Weight = Super::GetSelectionWeight(Context);
	// 에디터의 공격 선택 시뮬레이터는 월드의 몬스터 없이 거리와 각도만 평가한다.
	if (Weight <= 0.f || !Context.Monster)
	{
		return Weight;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Context.Monster);
	return Monster && HasRockSlots(*Monster, bRockBarrage ? knightRockThrow::BarrageCount : 1) ? Weight : 0.f;
}

bool UknightGameplayAbility_MonsterRockThrow::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get());
	return Monster && HasRockSlots(*Monster, bRockBarrage ? knightRockThrow::BarrageCount : 1);
}

bool UknightGameplayAbility_MonsterRockThrow::CanFormRock(const AknightMonsterCharacterBase& Monster) const
{
	return HasRockSlots(Monster, 1);
}

bool UknightGameplayAbility_MonsterRockThrow::HasRockSlots(const AknightMonsterCharacterBase& Monster, int32 RequiredSlots) const
{
	TArray<AknightMonsterCrystal*> RocksToReclaim;
	return FindRocksToReclaim(Monster, RequiredSlots, RocksToReclaim);
}

void UknightGameplayAbility_MonsterRockThrow::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Elapsed = 0.f;
	bMontageStarted = false;
	bLifted = false;
	bFlashed = false;
	bThrown = false;
	FlashWarningId = 0;
	Rock.Reset();
	BarrageShots.Reset();
	BarrageFlightDeadline = 0.0;
	// 뭉칠 자리는 발동 순간 몸 기준으로 정한다. 몸이 타깃 쪽으로 돌아도 바위는 그 자리에 있다.
	// 좌우는 타깃이 있는 쪽으로 치우친다(머리 위 정면보다 살짝 옆).
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (Monster && !bRockBarrage)
	{
		const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
		const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		const float Side = Target && FVector::DotProduct(Target->GetActorLocation() - Monster->GetActorLocation(), Monster->GetActorRightVector()) < 0.f ? -1.f : 1.f;
		const FVector Offset(LiftOffset.X, FMath::Abs(LiftOffset.Y) * Side, LiftOffset.Z);
		LiftLocation = FindGround(Monster->GetActorTransform().TransformPosition(Offset));
	}
	if (MontageDelay <= 0.f)
	{
		PlayMontage();
	}
	UAbilityTask_Repeat* const Task = UAbilityTask_Repeat::RepeatAction(this, knightRockThrow::TickInterval, knightRockThrow::MaxTicks);
	Task->OnPerformAction.AddDynamic(this, &ThisClass::HandleTick);
	TickTask = Task;
	Task->ReadyForActivation();
}

void UknightGameplayAbility_MonsterRockThrow::HandleTick(int32 ActionNumber)
{
	// Repeat의 첫 호출은 발동 요청 안에서 실행된다. 난사 준비 실패도 문턱 실행기가 종료를 받도록 다음 틱부터 처리한다.
	if (bRockBarrage && ActionNumber == 0)
	{
		return;
	}
	const float Step = GetMonsterTimeStep(knightRockThrow::TickInterval);
	Elapsed += Step;
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!bRockBarrage && !bThrown && Target)
	{
		if (UknightMonsterMovementComponent* const Movement = Monster->GetMonsterMovementComponent())
		{
			Movement->TurnTowards(Target->GetActorLocation(), Step, AimTurnRate, 2.f);
		}
	}
	if (!bMontageStarted && Elapsed >= MontageDelay)
	{
		PlayMontage();
	}
	if (!bLifted && Elapsed >= LiftTime)
	{
		if (bRockBarrage)
		{
			bLifted = true;
			if (!Monster || !LiftBarrage(*Monster))
			{
				FinishBarrageWithoutVolley(TEXT("could not form the three rocks"));
				return;
			}
		}
		else if (!Lift())
		{
			EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
			return;
		}
	}
	if (!bFlashed && Elapsed >= LaunchTime - FlashTime)
	{
		if (bRockBarrage)
		{
			bFlashed = true;
			if (!Monster || !FlashBarrage(*Monster))
			{
				FinishBarrageWithoutVolley(TEXT("no clear three-rock aim"));
				return;
			}
		}
		else
		{
			Flash();
		}
	}
	if (!bThrown && Elapsed >= LaunchTime)
	{
		if (bRockBarrage)
		{
			bThrown = true;
			if (!Monster || !ThrowBarrage(*Monster))
			{
				FinishBarrageWithoutVolley(TEXT("the warned path became blocked before launch"));
				return;
			}
		}
		else
		{
			Throw();
		}
	}
	if (Elapsed >= LaunchTime + RecoveryTime && (!bRockBarrage || IsBarrageSettled()))
	{
		if (TickTask.IsValid())
		{
			TickTask->EndTask();
		}
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterRockThrow::PlayMontage()
{
	bMontageStarted = true;
	if (Montage)
	{
		UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage);
		MontageTask->ReadyForActivation();
	}
}

bool UknightGameplayAbility_MonsterRockThrow::Lift()
{
	bLifted = true;
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const FVector Center = LiftLocation + FVector::UpVector * HoverHeight;
	AknightMonsterCrystal* const NewRock = Monster ? FormRock(*Monster, Center) : nullptr;
	if (!NewRock)
	{
		return false;
	}
	Rock = NewRock;
	UE_LOG(LogknightAI, Log, TEXT("%s: %s forms %s at %s."), *GetNameSafe(Monster), *GetName(), *NewRock->GetName(), *Center.ToCompactString());
	return true;
}

bool UknightGameplayAbility_MonsterRockThrow::LiftBarrage(AknightMonsterCharacterBase& Monster)
{
	using namespace knightRockThrow;
	UWorld* const World = Monster.GetWorld();
	TArray<AknightMonsterCrystal*> RocksToReclaim;
	if (!World || RockClasses.IsEmpty() || !FindRocksToReclaim(Monster, BarrageCount, RocksToReclaim))
	{
		return false;
	}
	const TSubclassOf<AknightMonsterCrystal> RockClass = RockClasses[FMath::RandRange(0, RockClasses.Num() - 1)];
	if (!RockClass)
	{
		return false;
	}

	const FVector Origin = Monster.GetActorLocation();
	const UknightMonsterTargetingComponent* const Targeting = Monster.GetTargetingComponent();
	AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	BarrageForward = Target ? (Target->GetActorLocation() - Origin).GetSafeNormal2D() : FVector::ZeroVector;
	if (BarrageForward.IsNearlyZero())
	{
		BarrageForward = Monster.GetActorForwardVector().GetSafeNormal2D();
	}
	const FVector Right = FVector::CrossProduct(FVector::UpVector, BarrageForward);
	const FRotator Facing = BarrageForward.Rotation();
	const FCollisionObjectQueryParams Terrain(ECC_WorldStatic);
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockBarrageLift), false, &Monster);
	const FCollisionShape RockBounds = FCollisionShape::MakeSphere(RockClass.GetDefaultObject()->GetCoverRadius());
	TArray<FTransform, TInlineAllocator<BarrageCount>> SpawnTransforms;
	for (const float HalfWidth : {850.f, 700.f, 550.f})
	{
		SpawnTransforms.Reset();
		// 중앙부터 만들고 좌우로 나눈다. 바닥을 찾은 뒤 중앙의 높이 차를 더한다.
		for (const float Side : {0.f, -1.f, 1.f})
		{
			const FVector Place = Origin + BarrageForward * (Side == 0.f ? 420.f : 300.f) + Right * (Side * HalfWidth);
			FHitResult Floor;
			if (!UknightCombatLibrary::TraceVisibleWorldStatic(World, Place + FVector::UpVector * 1000.f,
				Place - FVector::UpVector * 3000.f, Query, Floor) || Floor.ImpactNormal.Z < 0.5f)
			{
				break;
			}
			const FVector Lift = Floor.ImpactPoint + FVector::UpVector * (HoverHeight + (Side == 0.f ? 220.f : 0.f));
			if (World->OverlapAnyTestByObjectType(Lift, FQuat::Identity, Terrain, RockBounds, Query))
			{
				break;
			}
			SpawnTransforms.Emplace(Facing, Lift);
		}
		if (SpawnTransforms.Num() == BarrageCount)
		{
			break;
		}
	}
	if (SpawnTransforms.Num() != BarrageCount)
	{
		return false;
	}

	TArray<AknightMonsterCrystal*, TInlineAllocator<BarrageCount>> NewRocks;
	for (const FTransform& Transform : SpawnTransforms)
	{
		AknightMonsterCrystal* const NewRock = World->SpawnActorDeferred<AknightMonsterCrystal>(RockClass, Transform, &Monster, &Monster,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!NewRock)
		{
			for (AknightMonsterCrystal* const Deferred : NewRocks)
			{
				Deferred->Destroy();
			}
			return false;
		}
		NewRocks.Add(NewRock);
	}
	ReclaimRocks(Monster, RocksToReclaim);
	for (int32 Index = 0; Index < NewRocks.Num(); ++Index)
	{
		AknightMonsterCrystal* const NewRock = NewRocks[Index];
		const FTransform& Transform = SpawnTransforms[Index];
		NewRock->FinishSpawning(Transform, false, nullptr, ESpawnActorScaleMethod::MultiplyWithRoot);
		if (IsValid(NewRock) && !NewRock->IsActorBeingDestroyed())
		{
			NewRock->BeginForm(Transform.GetLocation(), Target, RockLifetime, MakeScaledRockForm(Form, UknightCombatLibrary::GetEffectsQualityLevel()));
			BarrageShots.AddDefaulted_GetRef().Rock = NewRock;
			UE_LOG(LogknightAI, Log, TEXT("%s: barrage forms %s at %s."), *Monster.GetName(), *NewRock->GetName(),
				*Transform.GetLocation().ToCompactString());
		}
	}
	return BarrageShots.Num() == BarrageCount;
}

bool UknightGameplayAbility_MonsterRockThrow::TryBarrageAim(FBarrageShot& Shot, const FVector& Aim) const
{
	using namespace knightRockThrow;
	const AknightMonsterCrystal* const RockToAim = Shot.Rock.Get();
	FVector Start;
	FVector Landing;
	if (!RockToAim || !RockToAim->IsReadyToLaunch() || !RockToAim->PredictThrowLanding(Aim, Impact, Start, Landing))
	{
		return false;
	}
	const UknightMonsterCrystalSubsystem* const Crystals = UWorld::GetSubsystem<UknightMonsterCrystalSubsystem>(RockToAim->GetWorld());
	if (!Crystals)
	{
		return false;
	}
	const float Radius = RockToAim->GetCoverRadius();
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals->GetCrystals())
	{
		const AknightMonsterCrystal* const Other = Entry.Get();
		if (Other && Other != RockToAim && Other->IsCover() && !Other->IsAirborne()
			&& FVector::Dist2D(Landing, Other->GetActorLocation()) < (Radius + Other->GetCoverRadius()) * BarrageSpacing)
		{
			return false;
		}
	}
	for (const FBarrageShot& Other : BarrageShots)
	{
		const AknightMonsterCrystal* const OtherRock = Other.Rock.Get();
		if (&Other == &Shot || !Other.bHasAim || !OtherRock)
		{
			continue;
		}
		const float MinSpacing = (Radius + OtherRock->GetCoverRadius()) * BarrageSpacing;
		FVector ClosestA;
		FVector ClosestB;
		FMath::SegmentDistToSegmentSafe(Start, Landing, Other.PathStart, Other.Landing, ClosestA, ClosestB);
		if (FVector::Dist2D(Landing, Other.Landing) < MinSpacing || FVector::Dist(ClosestA, ClosestB) < MinSpacing)
		{
			return false;
		}
	}
	Shot.Aim = Aim;
	Shot.PathStart = Start;
	Shot.Landing = Landing;
	Shot.bHasAim = true;
	return true;
}

bool UknightGameplayAbility_MonsterRockThrow::FlashBarrage(const AknightMonsterCharacterBase& Monster)
{
	if (BarrageShots.Num() != knightRockThrow::BarrageCount)
	{
		return false;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster.GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const FVector CenterAim = Target ? Target->GetActorLocation() : Monster.GetActorLocation() + BarrageForward * 1700.f;
	if (!TryBarrageAim(BarrageShots[0], CenterAim))
	{
		return false;
	}
	for (int32 Index = 1; Index < BarrageShots.Num(); ++Index)
	{
		FBarrageShot& Shot = BarrageShots[Index];
		const float Side = Index == 1 ? -1.f : 1.f;
		for (const float Angle : {62.f, 70.f, 55.f, 85.f})
		{
			const FVector Direction = BarrageForward.RotateAngleAxis(Side * Angle, FVector::UpVector);
			for (const float Distance : {750.f, 850.f, 600.f})
			{
				const FVector Ground = FindGround(CenterAim + Direction * Distance);
				if (TryBarrageAim(Shot, Ground))
				{
					break;
				}
			}
			if (Shot.bHasAim)
			{
				break;
			}
		}
		if (!Shot.bHasAim)
		{
			return false;
		}
	}
	for (FBarrageShot& Shot : BarrageShots)
	{
		if (AknightMonsterCrystal* const Formed = Shot.Rock.Get())
		{
			Formed->LockThrowAim(Shot.Aim);
			StartRockWarning(*Formed, Shot.WarningId);
		}
	}
	return true;
}

bool UknightGameplayAbility_MonsterRockThrow::ThrowBarrage(AknightMonsterCharacterBase& Monster)
{
	// 예고에 쓴 조준점을 유지한 채 이동했거나 솟아오른 장애물과 바위 간 간격을 다시 검사한다.
	for (FBarrageShot& Shot : BarrageShots)
	{
		Shot.bHasAim = false;
	}
	for (FBarrageShot& Shot : BarrageShots)
	{
		if (!TryBarrageAim(Shot, Shot.Aim))
		{
			return false;
		}
	}
	for (FBarrageShot& Shot : BarrageShots)
	{
		StopRockWarning(GetWorld(), Shot.WarningId);
		if (AknightMonsterCrystal* const Thrown = Shot.Rock.Get())
		{
			Shot.bLaunched = LaunchRock(Monster, *Thrown, Shot.Aim, *this);
			if (Shot.bLaunched)
			{
				UE_LOG(LogknightAI, Log, TEXT("%s: barrage launches %s toward predicted landing %s."), *Monster.GetName(),
					*Thrown->GetName(), *Shot.Landing.ToCompactString());
			}
		}
	}
	BarrageFlightDeadline = GetWorld()->GetTimeSeconds() + knightRockThrow::BarrageFlightTimeout;
	return true;
}

bool UknightGameplayAbility_MonsterRockThrow::IsBarrageSettled()
{
	const bool bTimedOut = GetWorld()->GetTimeSeconds() >= BarrageFlightDeadline;
	int32 Landed = 0;
	for (const FBarrageShot& Shot : BarrageShots)
	{
		AknightMonsterCrystal* const Thrown = Shot.Rock.Get();
		if (!Shot.bLaunched || !Thrown || Thrown->IsActorBeingDestroyed())
		{
			continue;
		}
		if (Thrown->IsAirborne())
		{
			if (!bTimedOut)
			{
				return false;
			}
			UE_LOG(LogknightAI, Warning, TEXT("%s: barrage flight timed out for %s."), *GetName(), *Thrown->GetName());
			Thrown->Crumble();
		}
		else if (Thrown->IsCover())
		{
			++Landed;
		}
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: barrage settled (%d/%d landed)."), *GetName(), Landed, knightRockThrow::BarrageCount);
	return true;
}

void UknightGameplayAbility_MonsterRockThrow::FinishBarrageWithoutVolley(const TCHAR* Reason)
{
	UE_LOG(LogknightAI, Warning, TEXT("%s: barrage skipped: %s; continue to the ultimate."), *GetName(), Reason);
	// 지형이나 슬롯 문제만 기존 궁극기로 진행한다. 전투 파훼는 GAS 취소로 별도 처리된다.
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
}

AknightMonsterCrystal* UknightGameplayAbility_MonsterRockThrow::FormRock(AknightMonsterCharacterBase& Monster, const FVector& Center) const
{
	UWorld* const World = Monster.GetWorld();
	if (!World || RockClasses.IsEmpty())
	{
		return nullptr;
	}
	const TSubclassOf<AknightMonsterCrystal> RockClass = RockClasses[FMath::RandRange(0, RockClasses.Num() - 1)];
	if (!RockClass)
	{
		return nullptr;
	}
	TArray<AknightMonsterCrystal*> RocksToReclaim;
	if (!FindRocksToReclaim(Monster, 1, RocksToReclaim))
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: rock throw has no available slot at lift time."), *Monster.GetName());
		return nullptr;
	}
	const FTransform SpawnTransform(FRotator(0.f, Monster.GetActorRotation().Yaw, 0.f), Center);
	AknightMonsterCrystal* const NewRock = World->SpawnActorDeferred<AknightMonsterCrystal>(RockClass, SpawnTransform, &Monster, &Monster,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!NewRock)
	{
		return nullptr;
	}
	// BeginPlay가 새 바위를 등록하기 전에 자리를 비운다.
	ReclaimRocks(Monster, RocksToReclaim);
	NewRock->FinishSpawning(SpawnTransform, false, nullptr, ESpawnActorScaleMethod::MultiplyWithRoot);
	if (!IsValid(NewRock) || NewRock->IsActorBeingDestroyed())
	{
		return nullptr;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster.GetTargetingComponent();
	NewRock->BeginForm(Center, Targeting ? Targeting->GetCurrentTarget() : nullptr, RockLifetime, knightRockThrow::MakeScaledRockForm(Form, UknightCombatLibrary::GetEffectsQualityLevel()));
	return NewRock;
}

void UknightGameplayAbility_MonsterRockThrow::Flash()
{
	bFlashed = true;
	AknightMonsterCrystal* const Formed = Rock.Get();
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Formed || !Monster)
	{
		return;
	}
	AimPoint = FlashRock(*Monster, *Formed, FlashWarningId);
}

FVector UknightGameplayAbility_MonsterRockThrow::FlashRock(const AknightMonsterCharacterBase& Monster, AknightMonsterCrystal& Formed,
	int32& WarningId) const
{
	// 섬광이 시작될 때 조준을 고정한다(타깃 몸통). 이후로 피하면 빗나간다.
	const UknightMonsterTargetingComponent* const Targeting = Monster.GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const FVector Aim = Target ? Target->GetActorLocation() : Formed.GetActorLocation() + Monster.GetActorForwardVector() * 2500.f - FVector(0.f, 0.f, 500.f);
	StartRockWarning(Formed, WarningId);
	return Aim;
}

void UknightGameplayAbility_MonsterRockThrow::StartRockWarning(AknightMonsterCrystal& Formed, int32& WarningId) const
{
	Formed.StartFlash(FlashTime);
	UStaticMeshComponent* const RockMesh = Formed.FindComponentByClass<UStaticMeshComponent>();
	if (auto* const Warnings = UWorld::GetSubsystem<UknightAttackWarningSubsystem>(Formed.GetWorld()); Warnings && RockMesh && FlashWarning.bEnabled)
	{
		WarningId = Warnings->Start(RockMesh, FlashWarning, FlashTime);
	}
}

void UknightGameplayAbility_MonsterRockThrow::Throw()
{
	bThrown = true;
	StopRockWarning(GetWorld(), FlashWarningId);
	AknightMonsterCrystal* const Thrown = Rock.Get();
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (Thrown && Monster && LaunchRock(*Monster, *Thrown, AimPoint, *this))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: %s launches %s at %s."), *GetNameSafe(Monster), *GetName(), *Thrown->GetName(), *AimPoint.ToCompactString());
	}
}

bool UknightGameplayAbility_MonsterRockThrow::LaunchRock(AknightMonsterCharacterBase& Monster, AknightMonsterCrystal& Thrown,
	const FVector& Aim, const UGameplayAbility& SourceAbility) const
{
	if (!Thrown.IsReadyToLaunch())
	{
		// 아직 다 뭉치지 못했으면(타이밍 설정 오류) 던지지 않고 부순다.
		UE_LOG(LogknightAI, Warning, TEXT("%s: %s was not ready at launch time; check Form.FormTime vs LaunchTime."), *GetName(), *Thrown.GetName());
		Thrown.Crumble();
		return false;
	}
	// WindLeapRock uses the ordinary throw's class defaults. Identify the attack that launched this rock.
	static const FName RockThrowPackage(TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_RockThrow"));
	static const FName WindLeapRockPackage(TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_WindLeapRock"));
	const FName SourcePackage = SourceAbility.GetClass()->GetOutermost()->GetFName();
	EKnightHapticEvent LandingHaptic = EKnightHapticEvent::Count;
	if (SourcePackage == RockThrowPackage)
	{
		LandingHaptic = EKnightHapticEvent::HeukgwanRockThrow;
	}
	else if (SourcePackage == WindLeapRockPackage)
	{
		LandingHaptic = EKnightHapticEvent::HeukgwanWindLeapRock;
	}
	Thrown.Launch(&Monster, Aim, Impact, LandingHaptic);
	if (LaunchSound)
	{
		UGameplayStatics::PlaySoundAtLocation(&Thrown, LaunchSound, Thrown.GetActorLocation());
	}
	return true;
}

void UknightGameplayAbility_MonsterRockThrow::StopRockWarning(UWorld* World, int32& WarningId)
{
	if (WarningId == 0)
	{
		return;
	}
	if (auto* const Warnings = UWorld::GetSubsystem<UknightAttackWarningSubsystem>(World))
	{
		Warnings->Stop(WarningId);
	}
	WarningId = 0;
}

bool UknightGameplayAbility_MonsterRockThrow::FindRocksToReclaim(const AknightMonsterCharacterBase& Monster, int32 RequiredSlots,
	TArray<AknightMonsterCrystal*>& OutRocks) const
{
	OutRocks.Reset();
	const UWorld* const World = Monster.GetWorld();
	const UknightMonsterCrystalSubsystem* const Crystals = World ? World->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
	if (!Crystals || !ASC || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageFinale)
		|| ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing))
	{
		return false;
	}
	int32 PlacedCount = 0;
	int32 ActiveThrownCount = 0;
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals->GetCrystals())
	{
		AknightMonsterCrystal* const Crystal = Entry.Get();
		if (!Crystal || Crystal->IsActorBeingDestroyed())
		{
			continue;
		}
		if (!Crystal->IsThrown())
		{
			// 흡수되거나 터진 배치 바위가 다시 솟아날 자리를 남긴다.
			++PlacedCount;
			continue;
		}
		if (!Crystal->IsCover() && !Crystal->IsAirborne())
		{
			continue;
		}
		++ActiveThrownCount;
		const EknightCrystalState State = Crystal->GetState();
		if (Crystal->GetOwner() == &Monster && !Crystal->IsAirborne()
			&& (State == EknightCrystalState::Normal || State == EknightCrystalState::Contaminated))
		{
			OutRocks.Add(Crystal);
		}
	}
	int32 ReclaimCount = FMath::Max(0, ActiveThrownCount + RequiredSlots - FMath::Max(1, MaxThrownRocks));
	if (MaxTotalActiveRocks > 0)
	{
		ReclaimCount = FMath::Max(ReclaimCount, PlacedCount + ActiveThrownCount + RequiredSlots - MaxTotalActiveRocks);
	}
	if (OutRocks.Num() < ReclaimCount)
	{
		return false;
	}
	if (ReclaimCount > 0)
	{
		OutRocks.Sort([](const AknightMonsterCrystal& A, const AknightMonsterCrystal& B)
		{
			if (A.GetState() != B.GetState())
			{
				return A.GetState() == EknightCrystalState::Normal;
			}
			return A.GetGameTimeSinceCreation() > B.GetGameTimeSinceCreation();
		});
	}
	OutRocks.SetNum(ReclaimCount, EAllowShrinking::No);
	return true;
}

void UknightGameplayAbility_MonsterRockThrow::ReclaimRocks(const AknightMonsterCharacterBase& Monster, const TArray<AknightMonsterCrystal*>& RocksToReclaim) const
{
	for (AknightMonsterCrystal* const Crystal : RocksToReclaim)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: rock cap reclaims %s (%s)."), *Monster.GetName(), *Crystal->GetName(),
			Crystal->GetState() == EknightCrystalState::Normal ? TEXT("Normal") : TEXT("Contaminated"));
		Crystal->Crumble();
	}
}

FVector UknightGameplayAbility_MonsterRockThrow::FindGround(const FVector& Location) const
{
	// 보이는 지형만 본다(바위·폰·투명 외곽벽 제외).
	FHitResult Ground;
	if (UknightCombatLibrary::TraceVisibleWorldStatic(GetWorld(), Location + FVector(0.f, 0.f, 1000.f), Location - FVector(0.f, 0.f, 3000.f),
		FCollisionQueryParams::DefaultQueryParam, Ground))
	{
		return Ground.ImpactPoint;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const float FootZ = Character ? Character->GetActorLocation().Z - Character->GetSimpleCollisionHalfHeight() : Location.Z;
	return FVector(Location.X, Location.Y, FootZ);
}

void UknightGameplayAbility_MonsterRockThrow::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	StopRockWarning(GetWorld(), FlashWarningId);
	// 발사 전에 끊기면 뭉치던(떠 있던) 바위는 부서진다.
	if (!bThrown)
	{
		if (AknightMonsterCrystal* const Lifted = Rock.Get())
		{
			Lifted->Crumble();
		}
	}
	Rock.Reset();
	for (FBarrageShot& Shot : BarrageShots)
	{
		StopRockWarning(GetWorld(), Shot.WarningId);
		if (AknightMonsterCrystal* const Lifted = Shot.Rock.Get(); Lifted && !Shot.bLaunched)
		{
			Lifted->Crumble();
		}
	}
	BarrageShots.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
