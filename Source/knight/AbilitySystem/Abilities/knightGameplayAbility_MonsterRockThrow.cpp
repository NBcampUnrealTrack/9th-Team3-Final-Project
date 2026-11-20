#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightRockThrow
{
	constexpr float TickInterval = 1.f / 30.f;
	constexpr int32 MaxTicks = 100000;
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
	TArray<AknightMonsterCrystal*> RocksToReclaim;
	return Monster && FindRocksToReclaim(*Monster, RocksToReclaim) ? Weight : 0.f;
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
	TArray<AknightMonsterCrystal*> RocksToReclaim;
	return Monster && FindRocksToReclaim(*Monster, RocksToReclaim);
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
	// 뭉칠 자리는 발동 순간 몸 기준으로 정한다. 몸이 타깃 쪽으로 돌아도 바위는 그 자리에 있다.
	// 좌우는 타깃이 있는 쪽으로 치우친다(머리 위 정면보다 살짝 옆).
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (Monster)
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
	const float Step = GetMonsterTimeStep(knightRockThrow::TickInterval);
	Elapsed += Step;
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!bThrown && Target)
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
	if (!bLifted && Elapsed >= LiftTime && !Lift())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
		return;
	}
	if (!bFlashed && Elapsed >= LaunchTime - FlashTime)
	{
		Flash();
	}
	if (!bThrown && Elapsed >= LaunchTime)
	{
		Throw();
	}
	if (Elapsed >= LaunchTime + RecoveryTime)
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
	UWorld* const World = GetWorld();
	if (!Monster || !World || RockClasses.IsEmpty())
	{
		return false;
	}
	const TSubclassOf<AknightMonsterCrystal> RockClass = RockClasses[FMath::RandRange(0, RockClasses.Num() - 1)];
	if (!RockClass)
	{
		return false;
	}
	TArray<AknightMonsterCrystal*> RocksToReclaim;
	if (!FindRocksToReclaim(*Monster, RocksToReclaim))
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: rock throw has no available slot at lift time."), *GetNameSafe(Monster));
		return false;
	}
	const FVector Center = LiftLocation + FVector::UpVector * HoverHeight;
	const FTransform SpawnTransform(FRotator(0.f, Monster->GetActorRotation().Yaw, 0.f), Center);
	AknightMonsterCrystal* const NewRock = World->SpawnActorDeferred<AknightMonsterCrystal>(RockClass, SpawnTransform, Monster, Monster,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!NewRock)
	{
		return false;
	}
	// BeginPlay가 새 바위를 등록하기 전에 자리를 비운다.
	for (AknightMonsterCrystal* const Crystal : RocksToReclaim)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: rock cap reclaims %s (%s)."), *GetNameSafe(Monster), *Crystal->GetName(),
			Crystal->GetState() == EknightCrystalState::Normal ? TEXT("Normal") : TEXT("Contaminated"));
		Crystal->Crumble();
	}
	NewRock->FinishSpawning(SpawnTransform, false, nullptr, ESpawnActorScaleMethod::MultiplyWithRoot);
	if (!IsValid(NewRock) || NewRock->IsActorBeingDestroyed())
	{
		return false;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	NewRock->BeginForm(Center, Targeting ? Targeting->GetCurrentTarget() : nullptr, RockLifetime, Form);
	Rock = NewRock;
	UE_LOG(LogknightAI, Log, TEXT("%s: %s forms %s at %s."), *GetNameSafe(Monster), *GetName(), *NewRock->GetName(), *Center.ToCompactString());
	return true;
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
	// 섬광이 시작될 때 조준을 고정한다(타깃 몸통). 이후로 피하면 빗나간다.
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	AimPoint = Target ? Target->GetActorLocation() : Formed->GetActorLocation() + Monster->GetActorForwardVector() * 2500.f - FVector(0.f, 0.f, 500.f);
	Formed->StartFlash(FlashTime);
	UStaticMeshComponent* const RockMesh = Formed->FindComponentByClass<UStaticMeshComponent>();
	if (UknightAttackWarningSubsystem* const Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>(); Warnings && RockMesh && FlashWarning.bEnabled)
	{
		FlashWarningId = Warnings->Start(RockMesh, FlashWarning, FlashTime);
	}
}

void UknightGameplayAbility_MonsterRockThrow::Throw()
{
	bThrown = true;
	if (FlashWarningId != 0)
	{
		if (UknightAttackWarningSubsystem* const Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>())
		{
			Warnings->Stop(FlashWarningId);
		}
		FlashWarningId = 0;
	}
	AknightMonsterCrystal* const Thrown = Rock.Get();
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Thrown || !Monster)
	{
		return;
	}
	if (!Thrown->IsReadyToLaunch())
	{
		// 아직 다 뭉치지 못했으면(타이밍 설정 오류) 던지지 않고 부순다.
		UE_LOG(LogknightAI, Warning, TEXT("%s: %s was not ready at launch time; check Form.FormTime vs LaunchTime."), *GetName(), *Thrown->GetName());
		Thrown->Crumble();
		return;
	}
	Thrown->Launch(Monster, AimPoint, Impact);
	if (LaunchSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, LaunchSound, Thrown->GetActorLocation());
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: %s launches %s at %s."), *GetNameSafe(Monster), *GetName(), *Thrown->GetName(), *AimPoint.ToCompactString());
}

bool UknightGameplayAbility_MonsterRockThrow::FindRocksToReclaim(const AknightMonsterCharacterBase& Monster,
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
	int32 ReclaimCount = FMath::Max(0, ActiveThrownCount + 1 - FMath::Max(1, MaxThrownRocks));
	if (MaxTotalActiveRocks > 0)
	{
		ReclaimCount = FMath::Max(ReclaimCount, PlacedCount + ActiveThrownCount + 1 - MaxTotalActiveRocks);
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

FVector UknightGameplayAbility_MonsterRockThrow::FindGround(const FVector& Location) const
{
	// 지형만 본다(바위·폰 제외).
	FHitResult Ground;
	if (GetWorld()->LineTraceSingleByObjectType(Ground, Location + FVector(0.f, 0.f, 1000.f), Location - FVector(0.f, 0.f, 3000.f),
		FCollisionObjectQueryParams(ECC_WorldStatic)))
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
	if (FlashWarningId != 0)
	{
		if (UknightAttackWarningSubsystem* const Warnings = GetWorld() ? GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>() : nullptr)
		{
			Warnings->Stop(FlashWarningId);
		}
		FlashWarningId = 0;
	}
	// 발사 전에 끊기면 뭉치던(떠 있던) 바위는 부서진다.
	if (!bThrown)
	{
		if (AknightMonsterCrystal* const Lifted = Rock.Get())
		{
			Lifted->Crumble();
		}
	}
	Rock.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
