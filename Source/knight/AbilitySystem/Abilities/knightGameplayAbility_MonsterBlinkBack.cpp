#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBlinkBack.h"

#include "Camera/CameraShakeBase.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "knight.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

bool UknightGameplayAbility_MonsterBlinkBack::BlinkToGround(AknightMonsterCharacterBase& Monster, const FVector& Ground, const FRotator& Facing)
{
	return Monster.TeleportTo(Ground + FVector(0.f, 0.f, Monster.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.f), Facing, false, false);
}

void UknightGameplayAbility_MonsterBlinkBack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	bHidden = false;
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	TArray<FVector> Candidates;
	if (!World || !Target || !FindDestinations(*Target, Candidates))
	{
		// 갈 곳이 없으면 쏘지 않는다(가까이서 공중 브레스를 쏘면 거리를 벌리는 패턴이 아니다). AI는 다른 공격을 고른다.
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s finds no place to blink to."), *GetNameSafe(Monster), *GetName());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	const float HalfHeight = Monster->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector FromFeet = Monster->GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
	// 엔진의 겹침 검사가 미리 본 것과 조금 달라 순간이동이 거절될 수 있다. 다음 후보로 넘어간다.
	FRotator Facing = Monster->GetActorRotation();
	bool bMoved = false;
	for (const FVector& Destination : Candidates)
	{
		Facing = FRotator(0.f, (Target->GetActorLocation() - Destination).GetSafeNormal2D().Rotation().Yaw, 0.f);
		if (BlinkToGround(*Monster, Destination, Facing))
		{
			bMoved = true;
			break;
		}
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s could not teleport to %s, trying the next place."), *GetNameSafe(Monster), *GetName(), *Destination.ToCompactString());
	}
	if (!bMoved)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const FVector ToFeet = Monster->GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s blinks %.0f cm (now %.0f cm from target)."), *GetNameSafe(Monster), *GetName(),
		FVector::Dist2D(FromFeet, ToFeet), FVector::Dist2D(ToFeet, Target->GetActorLocation()));

	if (DepartureEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, DepartureEffect, FromFeet, Facing);
	}
	SpawnTrail(FromFeet, ToFeet);
	if (ArrivalEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ArrivalEffect, ToFeet + FVector(0.f, 0.f, ArrivalEffectHeight), Facing);
	}
	// 새 자리에서 공격을 시작한다(판정 위치·몽타주·예고가 도착점 기준).
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive())
	{
		return;
	}

	const auto Appear = [this, ToFeet]()
	{
		SetMeshHidden(false);
		if (ArrivalShake)
		{
			UGameplayStatics::PlayWorldCameraShake(this, ArrivalShake, ToFeet, 0.f, ArrivalShakeRadius);
		}
	};
	if (HiddenTime > 0.f)
	{
		// 사라졌다가 도착 자리 연기 속에서 공중에 뜬 채 나타난다. 몽타주가 섞여 드는 동안은 가린다.
		SetMeshHidden(true);
		World->GetTimerManager().SetTimer(ShowTimer, FTimerDelegate::CreateWeakLambda(this, Appear), HiddenTime, false);
	}
	else
	{
		Appear();
	}
}

void UknightGameplayAbility_MonsterBlinkBack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ShowTimer);
	}
	// 숨긴 채 끊기면(그로기 등) 보이지 않는 몬스터가 남는다.
	if (bHidden)
	{
		SetMeshHidden(false);
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

bool UknightGameplayAbility_MonsterBlinkBack::FindDestinations(const AActor& Target, TArray<FVector>& OutLocations, int32 MaxCount) const
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}
	const UCapsuleComponent* const Capsule = Monster->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector TargetLocation = Target.GetActorLocation();
	const FVector Here = Monster->GetActorLocation();
	// 경기장 가운데: 처음 자리를 품은 내비 메시 범위의 가운데. 보스가 가운데에 놓이지 않은 맵도 있다(L_Raid03은 서쪽으로 약 29 m).
	// 내비 메시가 없으면 처음 자리를 쓴다.
	FVector Home = Monster->GetHomeLocation();
	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Home))
		{
			Home = FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, Home.Z);
			break;
		}
	}
	FVector Away = (Here - TargetLocation).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = -Monster->GetActorForwardVector().GetSafeNormal2D();
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterBlink), false, Monster);
	Params.AddIgnoredActor(&Target);
	const FCollisionObjectQueryParams Static(ECC_WorldStatic);
	constexpr int32 DirectionCount = 24;
	constexpr int32 ClearanceRays = 8;

	// 엄격한 조건(벽에서 멀고 경기장 가운데가 보이는 곳)으로 먼저 찾고, 없으면 조건을 풀어 다른 방향·가까운 거리까지 찾는다.
	// 구석에 몰려 뒤로 물러날 곳이 없어도 옆이나 플레이어 너머로 빠져나간다.
	struct FPass { float DistanceScale; float Clearance; bool bNeedHomeView; };
	const FPass Passes[] = {
		{ 1.f, MinWallClearance, true }, { 0.85f, MinWallClearance, true }, { 0.7f, MinWallClearance, true },
		{ 1.f, MinWallClearance * 0.6f, false }, { 0.8f, MinWallClearance * 0.6f, false }, { 0.6f, MinWallClearance * 0.6f, false },
	};
	for (const FPass& Pass : Passes)
	{
		const float ClearanceReach = FMath::Max(Pass.Clearance * 2.f, 1.f);
		TArray<TPair<float, FVector>, TInlineAllocator<DirectionCount>> Found;
		for (int32 Index = 0; Index < DirectionCount; ++Index)
		{
			const FVector Direction = Away.RotateAngleAxis(360.f * Index / DirectionCount, FVector::UpVector);
			const FVector Probe = TargetLocation + Direction * BlinkDistanceFromTarget * Pass.DistanceScale;
			if (FVector::Dist2D(Probe, Here) < MinBlinkTravel)
			{
				continue;
			}
			// 바닥: 지금 높이에서 위아래로 넉넉히 찾는다(언덕 속에서 시작하면 지면을 못 찾는다). 절벽 아래·위로 크게 옮겨 가지 않게 높이 차를 제한한다.
			FHitResult Ground;
			if (!World->LineTraceSingleByObjectType(Ground, FVector(Probe.X, Probe.Y, Here.Z + HalfHeight * 6.f),
				FVector(Probe.X, Probe.Y, Here.Z - HalfHeight * 6.f), Static, Params)
				|| FMath::Abs(Ground.ImpactPoint.Z - (Here.Z - HalfHeight)) > HalfHeight * 3.f)
			{
				continue;
			}
			// 몸이 들어갈 자리인지.
			const FVector Center = Ground.ImpactPoint + FVector(0.f, 0.f, HalfHeight + 5.f);
			if (World->OverlapBlockingTestByChannel(Center, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params))
			{
				continue;
			}
			// 타깃이 보여야 브레스가 닿는다(공중에서 쏘므로 몸 위쪽에서 본다). 엄격한 단계는 경기장 가운데도 보여야 한다(벽 너머·경계 밖 방지).
			const FVector Eye = Center + FVector(0.f, 0.f, HalfHeight);
			if (World->LineTraceTestByObjectType(Eye, TargetLocation, Static, Params)
				|| (Pass.bNeedHomeView && World->LineTraceTestByObjectType(Eye, Home + FVector(0.f, 0.f, HalfHeight), Static, Params)))
			{
				continue;
			}
			// 벽·바위까지 거리: 가장 가까운 것이 이 단계의 기준보다 멀어야 하고, 트여 있을수록 좋다.
			float Nearest = ClearanceReach;
			const FVector WallEye = Center + FVector(0.f, 0.f, HalfHeight * 0.5f);
			for (int32 Ray = 0; Ray < ClearanceRays; ++Ray)
			{
				const FVector RayDir = FVector::ForwardVector.RotateAngleAxis(360.f * Ray / ClearanceRays, FVector::UpVector);
				FHitResult Wall;
				if (World->LineTraceSingleByObjectType(Wall, WallEye, WallEye + RayDir * ClearanceReach, Static, Params))
				{
					Nearest = FMath::Min(Nearest, static_cast<float>(Wall.Distance));
				}
			}
			if (Nearest < Pass.Clearance || !AcceptDestination(Direction, Away, Here, Center))
			{
				continue;
			}
			// 가운데에 가깝고, 트여 있고, 타깃에게서 멀어지는 쪽(지나쳐 넘어가지 않게)일수록 높다.
			const float Score = Nearest - 0.5f * FVector::Dist2D(Ground.ImpactPoint, Home) + 600.f * FVector::DotProduct(Direction, Away);
			Found.Emplace(Score, Ground.ImpactPoint);
		}
		// 이 단계에서 찾은 곳을 점수 순으로 넘긴다(엄격한 단계의 자리가 먼저).
		Found.Sort([](const TPair<float, FVector>& A, const TPair<float, FVector>& B) { return A.Key > B.Key; });
		for (const TPair<float, FVector>& Entry : Found)
		{
			if (OutLocations.Num() >= MaxCount)
			{
				return true;
			}
			OutLocations.Add(Entry.Value);
		}
	}
	return !OutLocations.IsEmpty();
}

float UknightGameplayAbility_MonsterBlinkBack::GetSelectionWeight(const FknightMonsterAttackContext& Context) const
{
	const float Weight = Super::GetSelectionWeight(Context);
	if (Weight <= 0.f)
	{
		return Weight;
	}
	// 갈 곳이 없으면(구석, 좁은 곳) 후보에서 빠져 다른 공격을 고르게 한다. 같은 판단을 잠깐 동안 다시 쓰지 않는다.
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!Target || !World)
	{
		return Weight;
	}
	const double Now = World->GetTimeSeconds();
	if (EngageTime < 0.0)
	{
		EngageTime = Now;
	}
	if (Now - EngageTime < FirstUseDelay)
	{
		return 0.f;
	}
	if (!NeedsDestination())
	{
		return Weight;
	}
	if (Now - LastDestinationCheckTime > 0.5)
	{
		TArray<FVector> Unused;
		bLastDestinationFound = FindDestinations(*Target, Unused, 1);
		LastDestinationCheckTime = Now;
	}
	return bLastDestinationFound ? Weight : 0.f;
}

void UknightGameplayAbility_MonsterBlinkBack::SpawnTrail(const FVector& FromFeet, const FVector& ToFeet) const
{
	UWorld* const World = GetWorld();
	if (!TrailEffect || !World)
	{
		return;
	}
	const FVector Path = ToFeet - FromFeet;
	const float Length = Path.Size();
	if (Length < KINDA_SMALL_NUMBER)
	{
		return;
	}
	const int32 Segments = FMath::Max(1, FMath::RoundToInt(Length / TrailSpacing));
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		const float Alpha = (Index + 0.5f) / Segments;
		const FVector Mid = FromFeet + Path * Alpha + FVector(0.f, 0.f, FMath::Lerp(TrailHeight, TrailEndHeight, Alpha));
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, TrailEffect, Mid, (ToFeet + FVector(0.f, 0.f, TrailEndHeight) - FromFeet - FVector(0.f, 0.f, TrailHeight)).Rotation());
	}
}

void UknightGameplayAbility_MonsterBlinkBack::SetMeshHidden(bool bInHidden)
{
	// 액터 단위로 숨긴다. 컴포넌트 가시성을 건드리면 원래 숨겨 둔 것(부위 셸 등)까지 드러난다.
	if (AActor* const Avatar = GetAvatarActorFromActorInfo())
	{
		Avatar->SetActorHiddenInGame(bInHidden);
	}
	bHidden = bInHidden;
}
