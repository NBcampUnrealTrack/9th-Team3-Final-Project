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
#include "HAL/IConsoleManager.h"
#include "Monster/knightMonsterBodyBlockerComponent.h"
#include "Interfaces/CombatInterface.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

/**
 * 시험용 콘솔 값(방식을 정하면 컴포넌트 칸으로 옮긴다). 플레이어가 몬스터 몸에서 밀려날 때의 느낌을 바꿔 본다.
 * knight.PushOut.LaunchMode  0 = 지금 방식(위치만 옮김), 1 = 밀려난 뒤 관성, 2 = 깊이 겹치면 속도로 밀어냄
 */
namespace knightMonsterPushOutCVars
{
	static TAutoConsoleVariable<int32> LaunchMode(TEXT("knight.PushOut.LaunchMode"), 0,
		TEXT("0 = 위치만 옮김(지금 방식), 1 = 밀려난 뒤 관성으로 조금 미끄러짐, 2 = 깊이 겹치면 속도로 쭉 밀어냄"));
	static TAutoConsoleVariable<float> CarryScale(TEXT("knight.PushOut.CarryScale"), 0.6f,
		TEXT("방식 1: 밀어낸 속도 중 플레이어에게 넘기는 비율"));
	static TAutoConsoleVariable<float> CarryMaxSpeed(TEXT("knight.PushOut.CarryMaxSpeed"), 700.f,
		TEXT("방식 1: 넘기는 속도의 상한(cm/s)"));
	static TAutoConsoleVariable<float> LaunchDepth(TEXT("knight.PushOut.LaunchDepth"), 20.f,
		TEXT("방식 2: 이 깊이(cm) 이상 겹치면 위치를 옮기는 대신 속도로 밀어낸다"));
	static TAutoConsoleVariable<float> LaunchSpeed(TEXT("knight.PushOut.LaunchSpeed"), 900.f,
		TEXT("방식 2: 밀어내는 속도(cm/s)"));
	static TAutoConsoleVariable<float> FollowScale(TEXT("knight.PushOut.FollowScale"), 1.2f,
		TEXT("방식 3: 다가오는 몸 표면 속도에 곱해 플레이어 속도로 준다(1보다 크면 몸보다 조금 빨리 물러남)"));
	static TAutoConsoleVariable<float> FollowExtra(TEXT("knight.PushOut.FollowExtra"), 150.f,
		TEXT("방식 3: 표면 속도에 더해 주는 속도(cm/s). 몸이 멈춰 있어도 이만큼은 밀려난다"));
	static TAutoConsoleVariable<float> FollowMaxSpeed(TEXT("knight.PushOut.FollowMaxSpeed"), 1500.f,
		TEXT("방식 3: 주는 속도의 상한(cm/s)"));
	static TAutoConsoleVariable<float> DirectionBlend(TEXT("knight.PushOut.DirectionBlend"), 0.2f,
		TEXT("방식 4: 새 밀어내는 방향을 직전 방향에 섞는 비율(0 = 직전 방향 유지, 1 = 새 방향 그대로)"));
	static TAutoConsoleVariable<float> InputHold(TEXT("knight.PushOut.InputHold"), 0.15f,
		TEXT("방식 4: 밀려난 뒤 이동 입력을 막아 두는 시간(초). 0이면 입력을 막지 않는다"));
	static TAutoConsoleVariable<float> InputScale(TEXT("knight.PushOut.InputScale"), 0.3f,
		TEXT("방식 4: 밀려나는 동안 남기는 이동 입력 비율(0 = 못 움직임, 1 = 그대로). 몸 쪽으로 가는 입력은 항상 버린다"));
	static TAutoConsoleVariable<int32> Debug(TEXT("knight.PushOut.Debug"), 0,
		TEXT("1이면 밀어내는 프레임마다 로그(LogknightAI)를 남긴다"));
}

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
	if (Owner->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()) && ICombatInterface::Execute_IsDeadBP(Owner))
	{
		PreviousBodyPoses.Reset();
		return;
	}

	USkeletalMeshComponent* const Mesh = Cast<USkeletalMeshComponent>(MeshPrimitive);
	TArray<FBodyPoseSample> CurrentBodyPoses;
	if (Mesh && Mesh->IsQueryCollisionEnabled() && SurfaceRecoveryTime > 0.f)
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
		const bool bInsideBlockers = IsOverlappingBlockers(Character);
		bAnyInsideBlockers |= bBlockersLowered && !bIgnoreBlockers && bInsideBlockers;
		FVector Direction;
		float Distance = UE_BIG_NUMBER;
		float ApproachSpeed = 0.f;
		if (!bInsideCapsule && !bInsideBlockers && !IsStandingOnBody(Character))
		{
			// 평상시에도 탈출 방향과 거리를 함께 사용한다. 다운 중 허용 깊이는 그대로 적용한다.
			// 유효한 겹침이 없으면 중심선 방향으로 대체해 밀지 않고 바로 멈춘다.
			int32 BodyIndex = INDEX_NONE;
			if (!FindMeshPushOut(Character, MeshPenetration, Direction, Distance, BodyIndex))
			{
				// 시험용 방식 1: 겹침이 풀리는 순간 밀려나던 속도를 넘긴다.
				ReleaseCarry(Character);
				continue;
			}
			if (knightMonsterPushOutCVars::LaunchMode.GetValueOnGameThread() == 4)
			{
				// 방식 4: 울퉁불퉁한 몸(머리 등)에서는 빠져나가는 방향이 프레임마다 좌우로 바뀌어 플레이어가 옆으로 튄다.
				// 직전 방향에 조금씩만 섞어 한 방향으로 밀려나게 한다.
				const double Now = World->GetTimeSeconds();
				TPair<FVector, double>& Last = LastPushDirections.FindOrAdd(Character, TPair<FVector, double>(FVector::ZeroVector, -1.0));
				if (Now - Last.Value < 0.25 && !Last.Key.IsNearlyZero())
				{
					const FVector Blended = FMath::Lerp(Last.Key, Direction, knightMonsterPushOutCVars::DirectionBlend.GetValueOnGameThread()).GetSafeNormal2D();
					if (!Blended.IsNearlyZero())
					{
						Direction = Blended;
					}
				}
				Last = TPair<FVector, double>(Direction, Now);
			}
			// 다운·기상 복원 및 수평 탈출 방향을 구하지 못한 접촉은 1차 처리를 유지한다.
			if (!bLying && !bBlockersLowered && Distance < MaxSurfacePenetration
				&& PreviousBodyPoses.IsValidIndex(BodyIndex) && CurrentBodyPoses.IsValidIndex(BodyIndex))
			{
				const FBodyPoseSample& Current = CurrentBodyPoses[BodyIndex];
				const FBodyPoseSample& Previous = PreviousBodyPoses[BodyIndex];
				FVector Point, Velocity;
				if (Current.Body && Current.Body == Previous.Body
					&& Current.Body->GetDistanceToBody(Capsule->GetComponentLocation(), Point) > UE_KINDA_SMALL_NUMBER
					&& knightMonsterPushOut::TrySurfaceVelocity(Previous.Transform, Current.Transform, Point, DeltaTime, Velocity))
				{
					ApproachSpeed = FMath::Max(0.f, FVector::DotProduct(Velocity, Direction));
				}
			}
		}
		else
		{
			// 차단 영역 내부와 윗면에서 밀어 내리는 동작은 기존 방향과 속도를 유지한다.
			Direction = GetPushDirection(Character->GetActorLocation());
		}

		const float MoveDistance = knightMonsterPushOut::ContactMoveDistance(Distance, ApproachSpeed, DeltaTime,
			PushSpeed, SurfaceRecoveryTime, MaxSurfacePenetration);
		const FVector Delta = Direction * MoveDistance;
		// --- 시험용(knight.PushOut.LaunchMode) ---
		const int32 LaunchMode = knightMonsterPushOutCVars::LaunchMode.GetValueOnGameThread();
		// 루트 모션 중에는 속도를 넣어도 애니메이션이 덮어써서 지금 방식(위치 옮김)을 그대로 쓴다.
		const bool bCanUseVelocity = Movement->IsMovingOnGround() && !Movement->HasAnimRootMotion() && !Movement->CurrentRootMotion.HasActiveRootMotionSources();
		const bool bMeshContact = !bInsideCapsule && !bInsideBlockers && Distance < UE_BIG_NUMBER;
		if (knightMonsterPushOutCVars::Debug.GetValueOnGameThread() != 0)
		{
			UE_LOG(LogknightAI, Log, TEXT("PUSHOUT mode=%d mesh=%d capsule=%d blockers=%d depth=%.1f approach=%.0f move=%.1f speed=%.0f canVel=%d"),
				LaunchMode, bMeshContact, bInsideCapsule, bInsideBlockers, Distance < UE_BIG_NUMBER ? Distance : -1.f, ApproachSpeed, MoveDistance,
				Movement->Velocity.Size2D(), bCanUseVelocity);
		}
		if (LaunchMode == 4 && bMeshContact && !Movement->HasAnimRootMotion() && !Movement->CurrentRootMotion.HasActiveRootMotionSources())
		{
			// 방식 4: 몸 쪽으로 파고드는 속도 성분을 없앤다(벽에 막힌 것처럼). 메시 바디는 플레이어를 막지 않아서, 그대로 두면 매 프레임 다시 파고든다.
			const FVector Out = Direction.GetSafeNormal2D();
			const float Along = FVector::DotProduct(Movement->Velocity, Out);
			if (Along < 0.f)
			{
				Movement->Velocity -= Out * Along;
			}
		}
		if (LaunchMode == 4 && bMeshContact && knightMonsterPushOutCVars::InputHold.GetValueOnGameThread() > 0.f)
		{
			// 밀리는 중에 계속 움직이면 다시 파고들어 떨린다. 밀려나는 동안과 그 직후에는 이동 입력을 막는다.
			if (UknightMovementComponent* const KnightMovement = Cast<UknightMovementComponent>(Movement))
			{
				KnightMovement->BlockMoveInput(Direction, knightMonsterPushOutCVars::InputHold.GetValueOnGameThread(),
					knightMonsterPushOutCVars::InputScale.GetValueOnGameThread());
			}
		}
		if (LaunchMode == 3 && bMeshContact && bCanUseVelocity)
		{
			// 방식 3: 다가오는 몸 표면과 같은 속도(조금 더 빠르게)를 플레이어에게 줘서, 매 프레임 위치를 고쳐 떨리는 대신 몸에 밀려 걷듯 물러나게 한다.
			// 남은 겹침은 아래 위치 옮기기가 그대로 푼다.
			const FVector Out = Direction.GetSafeNormal2D();
			const float Target = FMath::Min(ApproachSpeed * knightMonsterPushOutCVars::FollowScale.GetValueOnGameThread()
				+ knightMonsterPushOutCVars::FollowExtra.GetValueOnGameThread(), knightMonsterPushOutCVars::FollowMaxSpeed.GetValueOnGameThread());
			const float Along = FVector::DotProduct(Movement->Velocity, Out);
			if (Along < Target)
			{
				Movement->Velocity += Out * (Target - Along);
			}
		}
		if (LaunchMode == 2 && bMeshContact && bCanUseVelocity && Distance >= knightMonsterPushOutCVars::LaunchDepth.GetValueOnGameThread())
		{
			// 방식 2: 깊이 겹쳤으면 위치를 한 번에 옮기지 않고, 빠져나가는 방향 속도를 줘서 쭉 밀려 나오게 한다.
			const FVector Out = Direction.GetSafeNormal2D() * knightMonsterPushOutCVars::LaunchSpeed.GetValueOnGameThread();
			Movement->Velocity = FVector(Out.X, Out.Y, Movement->Velocity.Z);
			continue;
		}
		if (LaunchMode == 1 && bMeshContact && DeltaTime > UE_KINDA_SMALL_NUMBER && MoveDistance > 0.f)
		{
			// 방식 1: 이번 프레임에 밀어낸 속도를 기억해 둔다.
			const float Speed = FMath::Min(MoveDistance / DeltaTime, knightMonsterPushOutCVars::CarryMaxSpeed.GetValueOnGameThread());
			CarryVelocities.Add(Character, Direction.GetSafeNormal2D() * Speed * knightMonsterPushOutCVars::CarryScale.GetValueOnGameThread());
		}
		else
		{
			CarryVelocities.Remove(Character);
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
	PreviousBodyPoses = MoveTemp(CurrentBodyPoses);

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

void UknightMonsterPushOutComponent::ReleaseCarry(ACharacter* Character)
{
	FVector Carry;
	if (!CarryVelocities.RemoveAndCopyValue(Character, Carry))
	{
		return;
	}
	UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (Movement && Movement->IsMovingOnGround() && !Movement->HasAnimRootMotion() && !Movement->CurrentRootMotion.HasActiveRootMotionSources())
	{
		const FVector Horizontal = (FVector(Movement->Velocity.X, Movement->Velocity.Y, 0.f) + Carry)
			.GetClampedToMaxSize(FMath::Max(knightMonsterPushOutCVars::CarryMaxSpeed.GetValueOnGameThread(), Movement->Velocity.Size2D()));
		Movement->Velocity = FVector(Horizontal.X, Horizontal.Y, Movement->Velocity.Z);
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

bool UknightMonsterPushOutComponent::FindMeshPushOut(const ACharacter* Character, float Penetration, FVector& OutDirection, float& OutDistance, int32& OutBodyIndex) const
{
	OutBodyIndex = INDEX_NONE;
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
			&& MTD.Distance > UE_KINDA_SMALL_NUMBER && (!bFound || MTD.Distance > Deepest.Distance))
		{
			Deepest = MTD;
			OutBodyIndex = BodyIndex;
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
