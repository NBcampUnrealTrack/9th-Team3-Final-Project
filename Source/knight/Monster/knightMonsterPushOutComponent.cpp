#include "Monster/knightMonsterPushOutComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Monster/knightMonsterBodyBlockerComponent.h"
#include "Interfaces/CombatInterface.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightMonsterPushOut
{
	// 플레이어 캡슐을 조금 줄여서 검사한다. 몸에 맞닿아 서 있는 것(겹침 0)까지 밀어내지 않게.
	constexpr float Skin = 2.f;
	// 발밑을 이만큼 쓸어 몸 윗면에 서 있거나 걸쳐 있는지 본다.
	constexpr float StandProbe = 5.f;
	// 메시 바디에서 빠져나오는 방향의 수평 성분이 이보다 작으면 위에서 누른 것으로 보고 중심선 기준으로 민다.
	constexpr float MinHorizontalMTD = 0.3f;
}

UknightMonsterPushOutComponent::UknightMonsterPushOutComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 몬스터와 플레이어가 이번 프레임 이동을 마친 뒤에 겹침을 본다.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	ShallowMeshPushOutTags.AddTag(knightGameplayTags::State_HitReact_Knockdown);
	ShallowMeshPushOutTags.AddTag(knightGameplayTags::State_HitReact_Groggy);
	ShallowMeshPushOutTags.AddTag(knightGameplayTags::State_Monster_Collapsed);
	PassThroughPawnTags.AddTag(knightGameplayTags::State_Monster_PassThroughPawns);
	PassThroughBoneTags.AddTag(knightGameplayTags::State_HitReact_Knockdown);
	PassThroughBoneTags.AddTag(knightGameplayTags::State_HitReact_Groggy);
	PassThroughBoneTags.AddTag(knightGameplayTags::State_Monster_Exhausted);
	PassThroughBoneTags.AddTag(knightGameplayTags::State_Monster_Collapsed);
}

void UknightMonsterPushOutComponent::BeginPlay()
{
	Super::BeginPlay();

	const AActor* const Owner = GetOwner();
	if (Owner)
	{
		TArray<UknightMonsterBodyBlockerComponent*> BlockerComponents;
		Owner->GetComponents<UknightMonsterBodyBlockerComponent>(BlockerComponents);
		Blockers.Append(BlockerComponents);
		BodyPrimitives.Append(BlockerComponents);
		TopPrimitives.Append(BlockerComponents);
		const ACharacter* const Character = Cast<ACharacter>(Owner);
		MovementCapsule = Character ? Character->GetCapsuleComponent() : nullptr;
		// 이동 캡슐이 플레이어를 막으면 그 윗면에도 올라설 수 있다.
		if (MovementCapsule && MovementCapsule->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
		{
			TopPrimitives.Add(MovementCapsule);
		}
		if (bPushOutOfMesh && Character && Character->GetMesh())
		{
			MeshPrimitive = Character->GetMesh();
			BodyPrimitives.Add(MeshPrimitive);
			const USkinnedAsset* const Asset = Character->GetMesh()->GetSkinnedAsset();
			const FReferenceSkeleton* const RefSkeleton = Asset ? &Asset->GetRefSkeleton() : nullptr;
			TArray<int32> RootIndices;
			for (const FName Bone : PassThroughBones)
			{
				const int32 Index = RefSkeleton ? RefSkeleton->FindBoneIndex(Bone) : INDEX_NONE;
				if (Index == INDEX_NONE)
				{
					UE_LOG(LogknightAI, Warning, TEXT("%s: PassThroughBones %s is not in the mesh."), *GetNameSafe(Owner), *Bone.ToString());
					continue;
				}
				RootIndices.Add(Index);
			}
			const TArray<FBodyInstance*>& Bodies = Character->GetMesh()->Bodies;
			for (int32 BodyIndex = 0; BodyIndex < Bodies.Num() && !RootIndices.IsEmpty(); ++BodyIndex)
			{
				const UBodySetup* const Setup = Bodies[BodyIndex] ? Bodies[BodyIndex]->GetBodySetup() : nullptr;
				for (int32 Bone = Setup ? RefSkeleton->FindBoneIndex(Setup->BoneName) : INDEX_NONE; Bone != INDEX_NONE; Bone = RefSkeleton->GetParentIndex(Bone))
				{
					if (RootIndices.Contains(Bone))
					{
						PassThroughBodies.Add(BodyIndex);
						break;
					}
				}
			}
		}
	}
	SetComponentTickEnabled(BodyPrimitives.Num() > 0);
}

void UknightMonsterPushOutComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* const Owner = GetOwner();
	UWorld* const World = GetWorld();
	if (!Owner || !World || PushSpeed <= 0.f)
	{
		return;
	}
	if (Owner->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()) && ICombatInterface::Execute_IsDeadBP(Owner))
	{
		return;
	}

	const float MeshPenetration = IsShallowMeshPushOut() ? ShallowMeshPenetration : 0.f;
	const bool bLying = MeshPenetration > 0.f;
	if (bLowerBlockersWhileLying && bLying && !bBlockersLowered && !Blockers.IsEmpty())
	{
		SetBlockersLowered(true);
	}
	bIgnoreBlockers = bBlockersLowered && bLying;
	bool bAnyInsideBlockers = false;
	const bool bWantPassThrough = WantsPassThroughPawns();
	if (bWantPassThrough && !bCapsulePassingThrough)
	{
		SetCapsulePassThrough(true);
	}
	bool bAnyInsideCapsule = false;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* const PlayerController = It->Get();
		ACharacter* const Character = PlayerController ? Cast<ACharacter>(PlayerController->GetPawn()) : nullptr;
		UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
		UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		if (!Movement || !Capsule)
		{
			continue;
		}
		// 캡슐이 플레이어를 통과시키는 동안에는 캡슐 안에 들어온 플레이어도 밀어낸다. 다시 막을 때 겹쳐 있으면 엔진이 한 번에 튕겨 내기 때문이다.
		const bool bInsideCapsule = bCapsulePassingThrough && IsOverlappingPrimitive(Character, MovementCapsule, 0.f);
		bAnyInsideCapsule |= bInsideCapsule;
		// 일어난 뒤 내려 둔 상자 자리에 남은 플레이어는 아래에서 몸 밖으로 밀어 내고, 모두 빠지면 다시 막는다.
		bAnyInsideBlockers |= bBlockersLowered && !bIgnoreBlockers && IsOverlappingBlockers(Character);
		FVector Direction;
		float Distance = UE_BIG_NUMBER;
		if (MeshPenetration > 0.f && !bInsideCapsule && !IsOverlappingBlockers(Character) && !IsStandingOnBody(Character))
		{
			// 엎드린 몸에는 파고든 만큼만 밀어 낸다. 계속 몸 쪽으로 걸어도 그 자리에 붙어 선다.
			if (!FindMeshPushOut(Character, MeshPenetration, Direction, Distance))
			{
				continue;
			}
		}
		else if (bInsideCapsule || IsOverlappingBody(Character, MeshPenetration) || IsStandingOnBody(Character))
		{
			Direction = GetPushDirection(Character->GetActorLocation());
			// 서 있는 몸의 메시 바디에만 파고들었으면 파고든 깊이만큼만 민다(방향은 중심선 기준 그대로, 한 프레임 최대 PushSpeed).
			// 깊이와 상관없이 PushSpeed만큼 밀면, 공격 돌진처럼 몇 cm씩 파고드는 플레이어가 프레임마다 20cm 넘게 뒤로 튄다(#507).
			// 몸이 빠르게 덮쳐 깊이 파고들면 거리가 커서 지금처럼 PushSpeed로 밀린다.
			if (!bInsideCapsule && !IsOverlappingBlockers(Character) && !IsStandingOnBody(Character))
			{
				FVector MeshDirection;
				float MeshDistance;
				if (FindMeshPushOut(Character, MeshPenetration, MeshDirection, MeshDistance))
				{
					Distance = MeshDistance;
				}
			}
		}
		else
		{
			continue;
		}

		const FVector Delta = Direction * FMath::Min(PushSpeed * DeltaTime, Distance);
		// 이미 몸과 겹친 상태라 몬스터를 무시하고 옮긴다. 벽·지형에는 그대로 막히고, 막히면 벽을 따라 미끄러진다.
		const bool bWasIgnoring = Capsule->GetMoveIgnoreActors().Contains(Owner);
		Capsule->IgnoreActorWhenMoving(Owner, true);
		FHitResult Hit;
		Movement->SafeMoveUpdatedComponent(Delta, Capsule->GetComponentQuat(), true, Hit);
		if (Hit.IsValidBlockingHit())
		{
			// 캐릭터 이동 컴포넌트에서는 protected라 기반 클래스(public)로 부른다. 가상 함수라 캐릭터용 미끄러짐이 그대로 쓰인다.
			static_cast<UMovementComponent*>(Movement)->SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
		}
		if (!bWasIgnoring)
		{
			Capsule->IgnoreActorWhenMoving(Owner, false);
		}
		UE_LOG(LogknightAI, VeryVerbose, TEXT("%s pushed %s out of its body (%.0f cm)."), *GetNameSafe(Owner), *GetNameSafe(Character), Delta.Size());
	}

	// 태그가 빠져도 플레이어가 캡슐 밖으로 나갈 때까지 기다렸다가 다시 막는다.
	if (!bWantPassThrough && bCapsulePassingThrough && !bAnyInsideCapsule)
	{
		SetCapsulePassThrough(false);
	}
	if (bBlockersLowered && !bLying && !bAnyInsideBlockers)
	{
		SetBlockersLowered(false);
	}
}

void UknightMonsterPushOutComponent::SetBlockersLowered(bool bLowered)
{
	for (UPrimitiveComponent* const Blocker : Blockers)
	{
		if (Blocker)
		{
			Blocker->SetCollisionResponseToChannel(ECC_Pawn, bLowered ? ECR_Ignore : ECR_Block);
		}
	}
	bBlockersLowered = bLowered;
	UE_LOG(LogknightAI, Verbose, TEXT("%s body blockers %s pawns."), *GetNameSafe(GetOwner()), bLowered ? TEXT("pass") : TEXT("block"));
}

bool UknightMonsterPushOutComponent::ShouldSkip(const UPrimitiveComponent* Primitive) const
{
	return bIgnoreBlockers && Blockers.Contains(Primitive);
}

bool UknightMonsterPushOutComponent::WantsPassThroughPawns() const
{
	if (!MovementCapsule || PassThroughPawnTags.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return ASC && ASC->HasAnyMatchingGameplayTags(PassThroughPawnTags);
}

void UknightMonsterPushOutComponent::SetCapsulePassThrough(bool bPassThrough)
{
	if (bPassThrough)
	{
		SavedCapsulePawnResponse = MovementCapsule->GetCollisionResponseToChannel(ECC_Pawn);
		MovementCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}
	else
	{
		MovementCapsule->SetCollisionResponseToChannel(ECC_Pawn, SavedCapsulePawnResponse);
	}
	bCapsulePassingThrough = bPassThrough;
	UE_LOG(LogknightAI, Verbose, TEXT("%s movement capsule %s pawns."), *GetNameSafe(GetOwner()), bPassThrough ? TEXT("passes through") : TEXT("blocks"));
}

bool UknightMonsterPushOutComponent::IsShallowMeshPushOut() const
{
	if (!MeshPrimitive || ShallowMeshPushOutTags.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return ASC && ASC->HasAnyMatchingGameplayTags(ShallowMeshPushOutTags);
}

bool UknightMonsterPushOutComponent::IsBonePassThrough() const
{
	if (PassThroughBodies.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return ASC && ((bPassThroughBonesOnGround && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Airborne))
		|| ASC->HasAnyMatchingGameplayTags(PassThroughBoneTags));
}

bool UknightMonsterPushOutComponent::IsOverlappingBody(const ACharacter* Character, float MeshPenetration) const
{
	const bool bSkipBones = IsBonePassThrough();
	for (const UPrimitiveComponent* const Primitive : BodyPrimitives)
	{
		if (bSkipBones && Primitive == MeshPrimitive)
		{
			if (IsOverlappingMeshBodies(Character, MeshPenetration))
			{
				return true;
			}
			continue;
		}
		if (!ShouldSkip(Primitive) && IsOverlappingPrimitive(Character, Primitive, Primitive == MeshPrimitive ? MeshPenetration : 0.f))
		{
			return true;
		}
	}
	return false;
}

bool UknightMonsterPushOutComponent::IsOverlappingBlockers(const ACharacter* Character) const
{
	for (const UPrimitiveComponent* const Primitive : BodyPrimitives)
	{
		if (Primitive != MeshPrimitive && !ShouldSkip(Primitive) && IsOverlappingPrimitive(Character, Primitive, 0.f))
		{
			return true;
		}
	}
	return false;
}

bool UknightMonsterPushOutComponent::FindMeshPushOut(const ACharacter* Character, float Penetration, FVector& OutDirection, float& OutDistance) const
{
	const USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive);
	if (!Mesh || !Mesh->IsQueryCollisionEnabled())
	{
		return false;
	}
	// IsOverlappingMeshBodies와 같은 크기로 줄인 캡슐이라, 빠져나오는 거리가 곧 허용 깊이를 넘은 만큼이다.
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius() - knightMonsterPushOut::Skin;
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight() - knightMonsterPushOut::Skin;
	const float Shrink = FMath::Clamp(Penetration, 0.f, Radius - knightMonsterPushOut::Skin);
	if (Radius - Shrink <= 0.f)
	{
		return false;
	}
	const FVector Location = Capsule->GetComponentLocation();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius - Shrink, HalfHeight - Shrink);
	const bool bSkipBones = IsBonePassThrough();
	FMTDResult Deepest;
	Deepest.Distance = 0.f;
	bool bFound = false;
	for (int32 BodyIndex = 0; BodyIndex < Mesh->Bodies.Num(); ++BodyIndex)
	{
		const FBodyInstance* const Body = Mesh->Bodies[BodyIndex];
		FMTDResult MTD;
		if (Body && !(bSkipBones && PassThroughBodies.Contains(BodyIndex)) && Body->OverlapTest(Location, Capsule->GetComponentQuat(), Shape, &MTD)
			&& (!bFound || MTD.Distance > Deepest.Distance))
		{
			Deepest = MTD;
			bFound = true;
		}
	}
	if (!bFound)
	{
		return false;
	}
	const FVector Horizontal = FVector(Deepest.Direction.X, Deepest.Direction.Y, 0.f);
	if (Horizontal.Size() < knightMonsterPushOut::MinHorizontalMTD)
	{
		OutDirection = GetPushDirection(Location);
		OutDistance = UE_BIG_NUMBER;
		return true;
	}
	OutDirection = Horizontal.GetUnsafeNormal();
	// 비스듬히 빠져나오는 몫을 수평 이동으로 채운다.
	OutDistance = Deepest.Distance / Horizontal.Size();
	return true;
}

bool UknightMonsterPushOutComponent::IsOverlappingPrimitive(const ACharacter* Character, const UPrimitiveComponent* Primitive, float Penetration) const
{
	// 죽으면 차단 상자 충돌이 꺼지는 등 도중에 바뀔 수 있어 매번 확인한다.
	if (!Primitive || !Primitive->IsQueryCollisionEnabled())
	{
		return false;
	}
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius() - knightMonsterPushOut::Skin;
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight() - knightMonsterPushOut::Skin;
	// 허용 깊이만큼 캡슐을 더 줄여서 본다. 캡슐 중심선 둘레는 남겨 깊이 들어온 것은 계속 잡는다.
	const float Shrink = FMath::Clamp(Penetration, 0.f, Radius - knightMonsterPushOut::Skin);
	if (Radius - Shrink <= 0.f)
	{
		return false;
	}
	const FVector Location = Capsule->GetComponentLocation();
	if (FVector::DistSquared(Primitive->Bounds.Origin, Location) > FMath::Square(Primitive->Bounds.SphereRadius + Radius + HalfHeight))
	{
		return false;
	}
	return Primitive->OverlapComponent(Location, Capsule->GetComponentQuat(), FCollisionShape::MakeCapsule(Radius - Shrink, HalfHeight - Shrink));
}

bool UknightMonsterPushOutComponent::IsOverlappingMeshBodies(const ACharacter* Character, float Penetration) const
{
	const USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive);
	if (!Mesh || !Mesh->IsQueryCollisionEnabled())
	{
		return false;
	}
	// IsOverlappingPrimitive와 같은 크기로 줄인 캡슐을 바디마다 따로 본다. 컴포넌트 전체 겹침에서는 바디를 뺄 수 없다.
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius() - knightMonsterPushOut::Skin;
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight() - knightMonsterPushOut::Skin;
	const float Shrink = FMath::Clamp(Penetration, 0.f, Radius - knightMonsterPushOut::Skin);
	if (Radius - Shrink <= 0.f)
	{
		return false;
	}
	const FVector Location = Capsule->GetComponentLocation();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius - Shrink, HalfHeight - Shrink);
	for (int32 BodyIndex = 0; BodyIndex < Mesh->Bodies.Num(); ++BodyIndex)
	{
		const FBodyInstance* const Body = Mesh->Bodies[BodyIndex];
		if (Body && !PassThroughBodies.Contains(BodyIndex) && Body->OverlapTest(Location, Capsule->GetComponentQuat(), Shape))
		{
			return true;
		}
	}
	return false;
}

bool UknightMonsterPushOutComponent::IsStandingOnBody(const ACharacter* Character) const
{
	const AActor* const Owner = GetOwner();
	const UPrimitiveComponent* const Base = Cast<UPrimitiveComponent>(Character->GetMovementBaseObject());
	if (Base && Base->GetOwner() == Owner)
	{
		return true;
	}
	// 떨어지는 중에 모서리에 걸치면 바닥(MovementBase)이 없어서, 발밑을 조금 쓸어 받치는 것이 몸인지 본다.
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
	const FVector Start = Capsule->GetComponentLocation();
	const FVector End = Start - FVector(0.f, 0.f, knightMonsterPushOut::StandProbe);
	const FQuat Rotation = Capsule->GetComponentQuat();
	for (UPrimitiveComponent* const Primitive : TopPrimitives)
	{
		if (!Primitive || !Primitive->IsQueryCollisionEnabled() || ShouldSkip(Primitive))
		{
			continue;
		}
		FHitResult Hit;
		// 옆면에 닿아 있는 것(처음부터 겹침)은 서 있는 것이 아니다. 아래쪽에서 받치는 면만 센다.
		if (Primitive->SweepComponent(Hit, Start, End, Rotation, Shape) && !Hit.bStartPenetrating
			&& Hit.ImpactNormal.Z > UE_KINDA_SMALL_NUMBER)
		{
			return true;
		}
	}
	return false;
}

FVector UknightMonsterPushOutComponent::GetPushDirection(const FVector& Location) const
{
	const AActor* const Owner = GetOwner();
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	const FVector Center = Owner->GetActorLocation();
	const FVector AxisPoint = FMath::ClosestPointOnSegment(Location, Center - Forward * BodyAxisHalfLength, Center + Forward * BodyAxisHalfLength);
	const FVector Away = (Location - AxisPoint).GetSafeNormal2D();
	// 중심선 바로 위에 있으면 방향이 없으므로 옆으로 민다.
	return Away.IsNearlyZero() ? Owner->GetActorRightVector().GetSafeNormal2D() : Away;
}
