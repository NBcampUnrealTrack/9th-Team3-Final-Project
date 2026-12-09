#include "Monster/knightMonsterPushOutComponent.h"
#include "Monster/knightMonsterPushOutMath.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Character/knightMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Monster/knightMonsterBodyBlockerComponent.h"
#include "Interfaces/CombatInterface.h"
#include "Misc/App.h"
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
	// 사망 중 공중에서 떨어지거나 쓰러지기 전에 머리 위 몸체에 덮이지 않도록 검사 캡슐 위쪽만 연장하는 높이(cm).
	constexpr float DeadVerticalExtent = 400.f;
	// 사망한 시체의 다리·날개와 몸통 사이에 갇히지 않도록 몸 중심선 바깥 방향과의 최소 내적.
	constexpr float DeadMinOutwardDot = 0.2f;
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
	LyingPlayerTags.AddTag(knightGameplayTags::State_HitReact_Knockdown);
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
			AddTickPrerequisiteComponent(Character->GetMesh());
			MeshTransformHandle = Character->GetMesh()->TransformUpdated.AddWeakLambda(this,
				[this](USceneComponent*, EUpdateTransformFlags, ETeleportType Teleport)
				{
					if (Teleport != ETeleportType::None)
					{
						ResetBodyPoseHistory();
					}
				});
			PhysicsCreatedHandle = Character->GetMesh()->RegisterOnPhysicsCreatedDelegate(
				FOnSkelMeshPhysicsCreated::CreateUObject(this, &ThisClass::ResetBodyPoseHistory));
			BodyPrimitives.Add(MeshPrimitive);
			const USkinnedAsset* const Asset = Character->GetMesh()->GetSkinnedAsset();
			const FReferenceSkeleton* const RefSkeleton = Asset ? &Asset->GetRefSkeleton() : nullptr;
			const TArray<FBodyInstance*>& Bodies = Character->GetMesh()->Bodies;
			// 뼈 목록(그 아래 뼈 포함)에 붙은 메시 바디 번호를 모은다. PassThroughBones·ShallowPushBones 공용.
			auto CollectBodies = [&](const TArray<FName>& Roots, const TCHAR* Label, TSet<int32>& OutBodies)
			{
				TArray<int32> RootIndices;
				for (const FName Bone : Roots)
				{
					const int32 Index = RefSkeleton ? RefSkeleton->FindBoneIndex(Bone) : INDEX_NONE;
					if (Index == INDEX_NONE)
					{
						UE_LOG(LogknightAI, Warning, TEXT("%s: %s %s is not in the mesh."), *GetNameSafe(Owner), Label, *Bone.ToString());
						continue;
					}
					RootIndices.Add(Index);
				}
				for (int32 BodyIndex = 0; BodyIndex < Bodies.Num() && !RootIndices.IsEmpty(); ++BodyIndex)
				{
					const UBodySetup* const Setup = Bodies[BodyIndex] ? Bodies[BodyIndex]->GetBodySetup() : nullptr;
					for (int32 Bone = Setup ? RefSkeleton->FindBoneIndex(Setup->BoneName) : INDEX_NONE; Bone != INDEX_NONE; Bone = RefSkeleton->GetParentIndex(Bone))
					{
						if (RootIndices.Contains(Bone))
						{
							OutBodies.Add(BodyIndex);
							break;
						}
					}
				}
			};
			CollectBodies(PassThroughBones, TEXT("PassThroughBones"), PassThroughBodies);
			CollectBodies(ShallowPushBones, TEXT("ShallowPushBones"), ShallowBodies);
			CollectBodies(HeadForwardPushBones, TEXT("HeadForwardPushBones"), HeadForwardBodies);
			CollectBodies(SideLockPushBones, TEXT("SideLockPushBones"), SideLockBodies);
		}
	}
	SetComponentTickEnabled(BodyPrimitives.Num() > 0);
}

void UknightMonsterPushOutComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive))
	{
		Mesh->TransformUpdated.Remove(MeshTransformHandle);
		Mesh->UnregisterOnPhysicsCreatedDelegate(PhysicsCreatedHandle);
		RemoveTickPrerequisiteComponent(Mesh);
	}
	ResetBodyPoseHistory();
	Super::EndPlay(EndPlayReason);
}

void UknightMonsterPushOutComponent::ResetBodyPoseHistory()
{
	PreviousBodyPoses.Reset();
	SampledMesh.Reset();
	SampledPhysicsAsset.Reset();
}

void UknightMonsterPushOutComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* const Owner = GetOwner();
	UWorld* const World = GetWorld();
	if (!Owner || !World || PushSpeed <= 0.f)
	{
		PreviousBodyPoses.Reset();
		return;
	}
	const bool bDead = IsOwnerDead();

	// Air turns already ignore pawns with the movement capsule. Keep the separate body recovery
	// from carrying a player along with an ambush, including the turn into the next pass.
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
	if (!bDead && ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_AmbushFlight))
	{
		ResetBodyPoseHistory();
		return;
	}

	USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive);
	TArray<FBodyPoseSample> CurrentBodyPoses;
	if (!bDead && Mesh && Mesh->IsQueryCollisionEnabled() && SurfaceRecoveryTime > 0.f)
	{
		if (SampledMesh.Get() != Mesh->GetSkinnedAsset() || SampledPhysicsAsset.Get() != Mesh->GetPhysicsAsset()
			|| PreviousBodyPoses.Num() != Mesh->Bodies.Num())
		{
			PreviousBodyPoses.Reset();
		}
		SampledMesh = Mesh->GetSkinnedAsset();
		SampledPhysicsAsset = Mesh->GetPhysicsAsset();
		CurrentBodyPoses.SetNum(Mesh->Bodies.Num());
		for (int32 Index = 0; Index < Mesh->Bodies.Num(); ++Index)
		{
			const FBodyInstance* const Body = Mesh->Bodies[Index];
			if (Body && Body->IsValidBodyInstance())
			{
				CurrentBodyPoses[Index].Body = Body;
				CurrentBodyPoses[Index].Transform = Body->GetUnrealWorldTransform();
			}
		}
	}

	const float MeshPenetration = IsShallowMeshPushOut() ? ShallowMeshPenetration : 0.f;
	const bool bLying = !bDead && MeshPenetration > 0.f;
	if (!bDead && bLowerBlockersWhileLying && bLying && !bBlockersLowered && !Blockers.IsEmpty())
	{
		SetBlockersLowered(true);
	}
	bIgnoreBlockers = !bDead && bBlockersLowered && bLying;
	bool bAnyInsideBlockers = false;
	const bool bWantPassThrough = !bDead && WantsPassThroughPawns();
	if (bWantPassThrough && !bCapsulePassingThrough)
	{
		SetCapsulePassThrough(true);
	}
	// 몸으로 덮치는 공격(BodyDrop 착지, 구르기) 중에는 차단 상자도 내린다. 상자는 캡슐을 따라 순간이동하듯 옮겨져
	// 구르던 플레이어 캡슐 안에 겹쳐 들어오고, 캐릭터 이동이 그 겹침을 상자 윗면 쪽으로 풀어 몬스터 위에 올라탔다.
	// 내려 두면 겹친 플레이어는 아래 상자 내부 처리로 옆으로만 밀려 나가고, 태그가 빠지고 모두 빠진 뒤 다시 막는다.
	if (bWantPassThrough && bLowerBlockersWhilePassingThrough && !bBlockersLowered && !Blockers.IsEmpty())
	{
		SetBlockersLowered(true);
	}
	if (bLying && bCapsulePassingThrough)
	{
		bPassedThroughWhileLying = true;
	}
	// 처치 연출(히트스톱·슬로모션) 중에도 플레이어가 제때 시체 바깥으로 빠져나오도록 실제 프레임 시간과 즉시 탈출을 사용한다.
	const float EffectiveDeltaTime = bDead ? FMath::Clamp(FMath::Max(DeltaTime, static_cast<float>(FApp::GetDeltaTime())), 0.f, 0.05f) : DeltaTime;
	const float RecoveryTime = bDead ? 0.f : SurfaceRecoveryTime;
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
		// 캡슐이 플레이어를 통과시키는 동안이나 사망 후에는 캡슐 안에 들어온 플레이어도 밀어낸다.
		// 단, 엎드려 있는 동안(다운·탈진 착지)은 캡슐 대신 누운 몸 바디로만 민다. 선 자세 그대로 남은 캡슐(잔향 지름 5.3m)이
		// 몸이 없는 빈자리에서도 길을 막았다. 일어나 태그가 빠진 뒤 캡슐 안에 남은 플레이어는 이때 밀어낸다.
		const bool bOverlapsCapsule = (bCapsulePassingThrough || bDead) && IsOverlappingPrimitive(Character, MovementCapsule, 0.f);
		bAnyInsideCapsule |= bOverlapsCapsule;
		const bool bInsideCapsule = bOverlapsCapsule && (bDead || !bLying);
		// 일어난 뒤 내려 둔 상자 자리에 남은 플레이어는 아래에서 몸 밖으로 밀어 내고, 모두 빠지면 다시 막는다.
		const bool bInsideBlockers = IsOverlappingBlockers(Character);
		bAnyInsideBlockers |= bBlockersLowered && !bIgnoreBlockers && bInsideBlockers;
		FVector Direction;
		float Distance = UE_BIG_NUMBER;
		float ApproachSpeed = 0.f;
		bool bShallowBody = false;
		// 누운 플레이어는 닿은 몸이 움직이는 방향으로 끌려가지 않게 옆으로만 민다(아래 GetLyingPushDirection).
		const bool bPlayerLying = !bDead && IsPlayerLying(Character);
		FVector DragVelocity = FVector::ZeroVector;
		if (!bInsideCapsule && !bInsideBlockers && !IsStandingOnBody(Character))
		{
			// 평상시에도 탈출 방향과 거리를 함께 사용한다. 다운 중 허용 깊이는 그대로 적용한다.
			// 유효한 겹침이 없으면 중심선 방향으로 대체해 밀지 않고 바로 멈춘다.
			int32 BodyIndex = INDEX_NONE;
			if (!FindMeshPushOut(Character, MeshPenetration, Direction, Distance, BodyIndex, bShallowBody))
			{
				continue;
			}
			if (bPlayerLying && PreviousBodyPoses.IsValidIndex(BodyIndex) && CurrentBodyPoses.IsValidIndex(BodyIndex))
			{
				// 닿은 바디(발)가 플레이어 자리에서 움직이는 속도. 겹침 깊이와 상관없이 구한다.
				const FBodyPoseSample& Current = CurrentBodyPoses[BodyIndex];
				const FBodyPoseSample& Previous = PreviousBodyPoses[BodyIndex];
				if (Current.Body && Current.Body == Previous.Body)
				{
					knightMonsterPushOut::TrySurfaceVelocity(Previous.Transform, Current.Transform, Capsule->GetComponentLocation(),
						EffectiveDeltaTime, DragVelocity);
				}
			}
			// 얕게 미는 뼈(머리·목)는 머리 표면 방향과 몸 중심선 바깥 방향을 ShallowBoneOutwardBlend만큼 섞어 민다.
			// 표면 방향만 쓰면 고개를 휘두르는 쪽으로 옮겨지다 앞다리에 닿아 튕겨 나갔고,
			// 바깥 방향만 쓰면 브레스 중 고개를 돌릴 때 정면(브레스 쪽)으로 밀려났다.
			// 섞은 방향이 몸 안쪽을 향하면 안쪽 성분을 뺀다(앞다리 쪽으로 들어가지 않게).
			// 머리·목(HeadForwardPushBones)은 머리가 향한 쪽으로 민다. 브레스처럼 머리 앞이 위험한 공격 중에는 아래 섞는 방향을 쓴다.
			FVector HeadForward;
			if (bShallowBody && !bDead && HeadForwardBodies.Contains(BodyIndex) && !IsHeadSurfacePushActive() && GetHeadForward(HeadForward))
			{
				Direction = HeadForward;
			}
			else if (bShallowBody && !bDead)
			{
				const FVector Outward = GetPushDirection(Character->GetActorLocation());
				FVector Mixed = FMath::Lerp(Direction, Outward, FMath::Clamp(ShallowBoneOutwardBlend, 0.f, 1.f)).GetSafeNormal2D();
				const float Inward = FVector::DotProduct(Mixed, Outward);
				if (Inward < 0.f)
				{
					Mixed = (Mixed - Outward * Inward).GetSafeNormal2D();
				}
				Direction = Mixed.IsNearlyZero() ? Outward : Mixed;
			}
			if (bSmoothMeshPushOut && !bDead)
			{
				// 울퉁불퉁한 몸(머리 등)에서는 빠져나가는 방향이 프레임마다 좌우로 바뀌어 플레이어가 옆으로 튄다.
				// 직전 방향에 조금씩만 섞어 한 방향으로 밀려나게 하고, 깊이 파묻혔으면 처음 정한 방향으로 끝까지 민다.
				const bool bDeep = DeepPushOutDepth > 0.f && Distance >= DeepPushOutDepth;
				Direction = SmoothPushDirection(Character, Direction, bDeep, SideLockBodies.Contains(BodyIndex));
			}
			// 다운·기상 복원 및 수평 탈출 방향을 구하지 못한 접촉은 1차 처리를 유지한다.
			// 얕게 미는 뼈(머리)는 움직이는 속도를 더하지 않는다. 더하면 고개를 돌릴 때 그 속도로 플레이어를 끌고 간다.
			if (!bDead && !bLying && !bBlockersLowered && !bShallowBody && Distance < MaxSurfacePenetration
				&& PreviousBodyPoses.IsValidIndex(BodyIndex) && CurrentBodyPoses.IsValidIndex(BodyIndex))
			{
				const FBodyPoseSample& Current = CurrentBodyPoses[BodyIndex];
				const FBodyPoseSample& Previous = PreviousBodyPoses[BodyIndex];
				FVector Point, Velocity;
				if (Current.Body && Current.Body == Previous.Body
					&& Current.Body->GetDistanceToBody(Capsule->GetComponentLocation(), Point) > UE_KINDA_SMALL_NUMBER
					&& knightMonsterPushOut::TrySurfaceVelocity(Previous.Transform, Current.Transform, Point, EffectiveDeltaTime, Velocity))
				{
					ApproachSpeed = FMath::Max(0.f, FVector::DotProduct(Velocity, Direction));
				}
			}
		}
		else
		{
			// 차단 영역 내부와 윗면에서 밀어 내리는 동작은 기존 방향과 속도를 유지한다.
			Direction = GetPushDirection(Character->GetActorLocation());
			// 차단 상자·통과 중인 캡슐 안은 깊이 파묻힌 것이다. 메시 쪽과 방향을 이어 붙여야 둘이 번갈아 반대로 밀지 않는다.
			if (bSmoothMeshPushOut && !bDead)
			{
				Direction = SmoothPushDirection(Character, Direction, true);
			}
		}

		if (bPlayerLying && LyingPlayerPushSpeed > 0.f)
		{
			// 옆으로 비켜 나는 거리는 빠져나가는 방향의 겹침 깊이와 다르다. 겹쳐 있는 동안 매 프레임 LyingPlayerPushSpeed만큼 옮긴다.
			Direction = GetLyingPushDirection(Character, Direction, DragVelocity);
			ApproachSpeed = 0.f;
			Distance = LyingPlayerPushSpeed * EffectiveDeltaTime;
		}

		// 일어난 뒤 캡슐 안에 남은 플레이어는 천천히 민다(한 번에 밀면 훅 밀쳐진다).
		const bool bLyingCapsuleExit = !bPlayerLying && bInsideCapsule && !bDead && bPassedThroughWhileLying && LyingCapsuleExitPushSpeed > 0.f;
		const float Speed = bPlayerLying && LyingPlayerPushSpeed > 0.f ? LyingPlayerPushSpeed
			: (bLyingCapsuleExit ? LyingCapsuleExitPushSpeed : (bShallowBody ? ShallowBonePushSpeed : PushSpeed));
		const float MoveDistance = knightMonsterPushOut::ContactMoveDistance(Distance, ApproachSpeed, EffectiveDeltaTime,
			Speed, RecoveryTime, MaxSurfacePenetration);
		const FVector Delta = Direction * MoveDistance;
		if (bLyingCapsuleExit)
		{
			// 느리게 미는 동안 몸 쪽으로 걸어 들어가면 다시 파고들어 떨리니, 몸 쪽 속도와 이동 입력을 줄인다.
			const FVector Out = Direction.GetSafeNormal2D();
			if (!Movement->HasAnimRootMotion() && !Movement->CurrentRootMotion.HasActiveRootMotionSources())
			{
				const float Along = FVector::DotProduct(Movement->Velocity, Out);
				if (Along < 0.f)
				{
					Movement->Velocity -= Out * Along;
				}
			}
			if (PushInputHoldTime > 0.f)
			{
				if (UknightMovementComponent* const KnightMovement = Cast<UknightMovementComponent>(Movement))
				{
					KnightMovement->BlockMoveInput(Out, PushInputHoldTime, PushInputScale);
				}
			}
		}
		if (bSmoothMeshPushOut && !bInsideCapsule && !bInsideBlockers && Distance < UE_BIG_NUMBER)
		{
			const FVector Out = Direction.GetSafeNormal2D();
			// 몸 쪽으로 파고드는 속도 성분을 없앤다(벽에 막힌 것처럼). 메시 바디는 플레이어를 막지 않아서, 그대로 두면 매 프레임 다시 파고든다.
			// 루트 모션 중에는 애니메이션이 속도를 덮어써서 건드리지 않는다.
			if (!Movement->HasAnimRootMotion() && !Movement->CurrentRootMotion.HasActiveRootMotionSources())
			{
				const float Along = FVector::DotProduct(Movement->Velocity, Out);
				if (Along < 0.f)
				{
					Movement->Velocity -= Out * Along;
				}
			}
			// 밀리는 중에 계속 움직이면 다시 파고들어 떨린다. 밀려나는 동안과 그 직후에는 이동 입력을 줄인다.
			if (PushInputHoldTime > 0.f)
			{
				if (UknightMovementComponent* const KnightMovement = Cast<UknightMovementComponent>(Movement))
				{
					KnightMovement->BlockMoveInput(Out, PushInputHoldTime, PushInputScale);
				}
			}
		}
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

	// 모든 플레이어가 같은 프레임 쌍을 사용한다. 접촉이 없어도 기록을 갱신한다.
	if (bDead)
	{
		PreviousBodyPoses.Reset();
		return;
	}
	PreviousBodyPoses = MoveTemp(CurrentBodyPoses);

	// 태그가 빠져도 플레이어가 캡슐 밖으로 나갈 때까지 기다렸다가 다시 막는다.
	if (!bWantPassThrough && bCapsulePassingThrough && !bAnyInsideCapsule)
	{
		SetCapsulePassThrough(false);
	}
	if (bBlockersLowered && !bLying && !bWantPassThrough && !bAnyInsideBlockers)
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
		bPassedThroughWhileLying = false;
	}
	bCapsulePassingThrough = bPassThrough;
	UE_LOG(LogknightAI, Verbose, TEXT("%s movement capsule %s pawns."), *GetNameSafe(GetOwner()), bPassThrough ? TEXT("passes through") : TEXT("blocks"));
}

bool UknightMonsterPushOutComponent::IsOwnerDead() const
{
	const AActor* const Owner = GetOwner();
	return Owner && Owner->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()) && ICombatInterface::Execute_IsDeadBP(Owner);
}

bool UknightMonsterPushOutComponent::IsShallowMeshPushOut() const
{
	if (IsOwnerDead() || !MeshPrimitive || ShallowMeshPushOutTags.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return ASC && ASC->HasAnyMatchingGameplayTags(ShallowMeshPushOutTags);
}

bool UknightMonsterPushOutComponent::IsBonePassThrough() const
{
	if (IsOwnerDead() || PassThroughBodies.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return ASC && ((bPassThroughBonesOnGround && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Airborne))
		|| ASC->HasAnyMatchingGameplayTags(PassThroughBoneTags));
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

bool UknightMonsterPushOutComponent::FindMeshPushOut(const ACharacter* Character, float Penetration, FVector& OutDirection, float& OutDistance, int32& OutBodyIndex,
	bool& bOutShallowBody) const
{
	OutBodyIndex = INDEX_NONE;
	bOutShallowBody = false;
	const USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive);
	if (!Mesh || !Mesh->IsQueryCollisionEnabled())
	{
		return false;
	}
	// 접촉 여유와 다운 중 허용 깊이만큼 줄인 캡슐로 검사한다.
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius() - knightMonsterPushOut::Skin;
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight() - knightMonsterPushOut::Skin;
	const float Shrink = FMath::Clamp(Penetration, 0.f, Radius - knightMonsterPushOut::Skin);
	if (Radius - Shrink <= 0.f)
	{
		return false;
	}
	const bool bDead = IsOwnerDead();
	const float VerticalExtend = bDead ? knightMonsterPushOut::DeadVerticalExtent : 0.f;
	const float QueryHalfHeight = FMath::Max(HalfHeight - Shrink, 1.f) + VerticalExtend * 0.5f;
	const FVector Location = Capsule->GetComponentLocation() + FVector(0.f, 0.f, VerticalExtend * 0.5f);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius - Shrink, QueryHalfHeight);
	// 얕게 미는 뼈(ShallowPushBones)는 ShallowBonePenetration만큼 더 줄인 캡슐로 본다. 죽으면 다른 바디와 같다.
	const float ShallowShrink = FMath::Clamp(FMath::Max(Penetration, ShallowBonePenetration), 0.f, Radius - knightMonsterPushOut::Skin);
	const bool bUseShallow = !bDead && !ShallowBodies.IsEmpty() && Radius - ShallowShrink > 0.f;
	const FCollisionShape ShallowShape = FCollisionShape::MakeCapsule(FMath::Max(Radius - ShallowShrink, 1.f),
		FMath::Max(HalfHeight - ShallowShrink, 1.f) + VerticalExtend * 0.5f);
	const bool bSkipBones = IsBonePassThrough();
	FMTDResult Deepest;
	Deepest.Distance = 0.f;
	bool bFound = false;
	for (int32 BodyIndex = 0; BodyIndex < Mesh->Bodies.Num(); ++BodyIndex)
	{
		const FBodyInstance* const Body = Mesh->Bodies[BodyIndex];
		const bool bShallow = ShallowBodies.Contains(BodyIndex);
		if (bShallow && !bDead && !bUseShallow)
		{
			continue;
		}
		FMTDResult MTD;
		if (Body && !(bSkipBones && PassThroughBodies.Contains(BodyIndex))
			&& Body->OverlapTest(Location, Capsule->GetComponentQuat(), bShallow && bUseShallow ? ShallowShape : Shape, &MTD)
			&& MTD.Distance > UE_KINDA_SMALL_NUMBER && (!bFound || MTD.Distance > Deepest.Distance))
		{
			Deepest = MTD;
			OutBodyIndex = BodyIndex;
			bOutShallowBody = bShallow && bUseShallow;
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
	if (bDead)
	{
		const FVector Away = GetPushDirection(Character->GetActorLocation());
		if (FVector::DotProduct(OutDirection, Away) < knightMonsterPushOut::DeadMinOutwardDot)
		{
			OutDirection = Away;
			OutDistance = UE_BIG_NUMBER;
		}
	}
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

FVector UknightMonsterPushOutComponent::SmoothPushDirection(ACharacter* Character, const FVector& NewDirection, bool bDeep, bool bSideLockBody)
{
	const UWorld* const World = GetWorld();
	if (!Character || !World)
	{
		return NewDirection;
	}
	const double Now = World->GetTimeSeconds();
	FPushMemory& Memory = PushMemories.FindOrAdd(Character);
	const bool bRecent = Now - Memory.Time < PushDirectionMemory && !Memory.Direction.IsNearlyZero();
	if (!bRecent)
	{
		// 한동안 안 밀렸으면 새 접촉이다.
		Memory.bDeep = false;
		Memory.SideLockDirection = FVector::ZeroVector;
	}
	// 가는 바디(꼬리)에 처음 닿은 쪽을 기억한다. 이미 다른 바디에 밀리던 중이면 그 방향이 플레이어가 온 쪽이다.
	if (bSideLockBody && Memory.SideLockDirection.IsNearlyZero())
	{
		Memory.SideLockDirection = (bRecent ? Memory.Direction : NewDirection).GetSafeNormal2D();
	}
	FVector Result = NewDirection;
	if (Memory.bDeep || bDeep)
	{
		// 깊이 파묻힌 동안은 처음 정한 방향을 몸 밖으로 나올 때까지 쓴다.
		// 그 방향이 몸 중심선 쪽을 향하면 몸을 가로질러야 해서, 중심선 바깥 방향으로 바꾼다.
		const FVector Candidate = bRecent ? Memory.Direction : NewDirection;
		const FVector CenterOut = GetPushDirection(Character->GetActorLocation());
		Result = FVector::DotProduct(Candidate, CenterOut) >= 0.f ? Candidate : CenterOut;
	}
	else if (bRecent)
	{
		const FVector Blended = FMath::Lerp(Memory.Direction, NewDirection, PushDirectionBlend).GetSafeNormal2D();
		if (!Blended.IsNearlyZero())
		{
			Result = Blended;
		}
	}
	// 공격으로 전진해 가는 바디 가운데를 넘으면 빠져나가는 방향이 건너편으로 뒤집힌다. 처음 닿은 쪽으로 되돌려 민다.
	if (bSideLockBody && !Memory.SideLockDirection.IsNearlyZero() && FVector::DotProduct(Result, Memory.SideLockDirection) < 0.f)
	{
		Result = Memory.SideLockDirection;
	}
	Memory.Direction = Result;
	Memory.Time = Now;
	Memory.bDeep = Memory.bDeep || bDeep;
	return Result;
}

bool UknightMonsterPushOutComponent::GetHeadForward(FVector& OutForward) const
{
	const USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive);
	if (!Mesh || HeadAxisBaseBone.IsNone() || HeadAxisTipBone.IsNone()
		|| Mesh->GetBoneIndex(HeadAxisBaseBone) == INDEX_NONE || Mesh->GetBoneIndex(HeadAxisTipBone) == INDEX_NONE)
	{
		return false;
	}
	OutForward = (Mesh->GetBoneLocation(HeadAxisTipBone) - Mesh->GetBoneLocation(HeadAxisBaseBone)).GetSafeNormal2D();
	return !OutForward.IsNearlyZero();
}

bool UknightMonsterPushOutComponent::IsHeadSurfacePushActive() const
{
	if (HeadSurfacePushAbilityTags.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (!ASC)
	{
		return false;
	}
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.IsActive() && Spec.Ability && Spec.Ability->GetAssetTags().HasAny(HeadSurfacePushAbilityTags))
		{
			return true;
		}
	}
	return false;
}

bool UknightMonsterPushOutComponent::IsPlayerLying(const ACharacter* Character) const
{
	if (!Character || LyingPlayerTags.IsEmpty())
	{
		return false;
	}
	const UAbilitySystemComponent* const PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Character);
	return PlayerASC && PlayerASC->HasAnyMatchingGameplayTags(LyingPlayerTags);
}

FVector UknightMonsterPushOutComponent::GetLyingPushDirection(ACharacter* Character, const FVector& EscapeDirection, const FVector& DragVelocity)
{
	const AActor* const Owner = GetOwner();
	FVector Drag = DragVelocity;
	if (Drag.Size2D() < LyingDragMinSpeed)
	{
		Drag = Owner->GetVelocity();
	}
	Drag.Z = 0.0;
	if (Drag.Size() < LyingDragMinSpeed)
	{
		// 닿은 몸이 거의 멈춰 있으면 끌려갈 일이 없다. 원래 빠져나가는 방향으로 천천히 민다.
		const FVector Escape = EscapeDirection.GetSafeNormal2D();
		return Escape.IsNearlyZero() ? GetPushDirection(Character->GetActorLocation()) : Escape;
	}
	Drag.Normalize();
	// 끌고 가는 방향의 왼쪽(+1)·오른쪽(-1). 몬스터 중심에서 플레이어가 있는 쪽으로 비켜 내야 몸 밑으로 들어가지 않는다.
	const FVector Left(-Drag.Y, Drag.X, 0.0);
	const double Lateral = FVector::DotProduct(Character->GetActorLocation() - Owner->GetActorLocation(), Left);
	FPushMemory& Memory = PushMemories.FindOrAdd(Character);
	// 중심선 근처(10cm)에서는 직전에 고른 쪽을 지킨다. 프레임마다 좌우가 바뀌면 제자리에서 떨린다.
	if (FMath::Abs(Lateral) > 10.0 || Memory.LyingSide == 0.f)
	{
		Memory.LyingSide = Lateral >= 0.0 ? 1.f : -1.f;
	}
	return Left * Memory.LyingSide;
}

FVector UknightMonsterPushOutComponent::GetPushDirection(const FVector& Location) const
{
	const AActor* const Owner = GetOwner();
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	FVector Center = Owner->GetActorLocation();
	if (IsOwnerDead())
	{
		if (const USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive))
		{
			FVector Sum = FVector::ZeroVector;
			int32 Count = 0;
			for (const FBodyInstance* const Body : Mesh->Bodies)
			{
				if (Body && Body->IsValidBodyInstance())
				{
					Sum += Body->GetUnrealWorldTransform().GetLocation();
					++Count;
				}
			}
			if (Count > 0)
			{
				Center = Sum / static_cast<float>(Count);
			}
		}
	}
	const FVector AxisPoint = FMath::ClosestPointOnSegment(Location, Center - Forward * BodyAxisHalfLength, Center + Forward * BodyAxisHalfLength);
	const FVector Away = (Location - AxisPoint).GetSafeNormal2D();
	// 중심선 바로 위에 있으면 방향이 없으므로 옆으로 민다.
	return Away.IsNearlyZero() ? Owner->GetActorRightVector().GetSafeNormal2D() : Away;
}
