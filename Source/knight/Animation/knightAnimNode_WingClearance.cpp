#include "Animation/knightAnimNode_WingClearance.h"

#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Algo/MinElement.h"
#include "Algo/Reverse.h"

namespace knightWingClearance
{
	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("knight.Anim.WingClearance"), 1,
		TEXT("1 = flying monsters lift their wings to keep the tips above the ground (knight Wing Clearance anim node), 0 = off."),
		ECVF_Cheat);
	static TAutoConsoleVariable<int32> CVarDraw(TEXT("knight.Anim.DrawWingClearance"), 0,
		TEXT("1 = draw the wing obstacle probes (shoulder to tip) and the wall/rock planes found by the knight Wing Clearance anim node."),
		ECVF_Cheat);
}

void FAnimNode_knightWingClearance::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	for (FknightWingClearanceWing& Wing : Wings)
	{
		Wing.RootBone.Initialize(RequiredBones);
		for (FBoneReference& Tip : Wing.TipBones)
		{
			Tip.Initialize(RequiredBones);
		}
		Wing.LiftRotation = FQuat::Identity;
		Wing.AvoidRotation = FQuat::Identity;
		Wing.RawTipsCS.Reset();
		Wing.ObstaclesWorld.Reset();
		Wing.ObstaclesCS.Reset();
	}
	TailRootBone.Initialize(RequiredBones);
	TailTipBone.Initialize(RequiredBones);
}

bool FAnimNode_knightWingClearance::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	if (knightWingClearance::CVarEnabled.GetValueOnAnyThread() == 0 || !bGroundValid)
	{
		return false;
	}
	return (TailRootBone.IsValidToEvaluate(RequiredBones) && TailTipBone.IsValidToEvaluate(RequiredBones))
		|| Wings.ContainsByPredicate([&RequiredBones](const FknightWingClearanceWing& Wing)
		{
			return Wing.RootBone.IsValidToEvaluate(RequiredBones) && !Wing.TipBones.IsEmpty();
		});
}

void FAnimNode_knightWingClearance::PreUpdate(const UAnimInstance* InAnimInstance)
{
	const USkeletalMeshComponent* const Mesh = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	const ACharacter* const Character = Mesh ? Cast<ACharacter>(Mesh->GetOwner()) : nullptr;
	const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	bGroundValid = Capsule != nullptr;
	if (!bGroundValid)
	{
		return;
	}
	// 바닥 = 캡슐 바닥. 메시는 호버로 바닥 아래까지 내려가 있을 수 있으니 메시 원점이 아니라 캡슐로 잰다.
	WorldToComponent = 1.0 / FMath::Max(FMath::Abs(Mesh->GetComponentScale().Z), UE_KINDA_SMALL_NUMBER);
	const double GroundZ = Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
	// 호버는 이 포즈가 나온 뒤에 메시 높이를 바꾼다. 지난 틱만큼 또 바꾼다고 보고 바꾼 뒤의 메시 높이로 잰다.
	if (!Hover.IsValid())
	{
		Hover = Character->FindComponentByClass<UknightMonsterHoverComponent>();
	}
	const double HoverDelta = Hover.IsValid() ? Hover->GetLastHeightDelta() : 0.0;
	GroundCS = (GroundZ - Mesh->GetComponentLocation().Z - HoverDelta) * WorldToComponent;
	ForwardCS = Mesh->GetComponentTransform().InverseTransformVectorNoScale(Character->GetActorForwardVector());
	const UWorld* const World = Mesh->GetWorld();
	TailGroundCS = GroundCS;
	if (World && !TailTipOffset.IsNearlyZero() && Mesh->GetBoneIndex(TailTipBone.BoneName) != INDEX_NONE)
	{
		// WindLeap은 포즈가 나온 뒤 타이머로 메시만 내린다. 갱신 사이의 정지 프레임도 있어
		// 캡슐에 대한 실제 메시 하강량을 최근 두 프레임에서 구한다.
		if (TailSampleFrame != GFrameCounter)
		{
			const double Height = Mesh->GetComponentLocation().Z - Capsule->GetComponentLocation().Z;
			const double Delta = Height - PreviousMeshHeight.Get(Height);
			TailMeshDelta = FMath::Min3(0.0, Delta, PreviousMeshDelta);
			PreviousMeshHeight = Height;
			PreviousMeshDelta = Delta;
			TailSampleFrame = GFrameCounter;
		}
		TailGroundCS += (HoverDelta - TailMeshDelta) * WorldToComponent;
		TailTipFloorCS = FPlane(FVector(0, 0, TailGroundCS), FVector::UpVector);
		const FVector Tip = Mesh->GetSocketTransform(TailTipBone.BoneName).TransformPosition(TailTipOffset);
		const FVector Center(Tip.X, Tip.Y, GroundZ);
		const FVector Reach(0, 0, Capsule->GetScaledCapsuleHalfHeight() * 2.0);
		FHitResult Hit;
		if (World->LineTraceSingleByObjectType(Hit, Center + Reach, Center - Reach, FCollisionObjectQueryParams(ECC_WorldStatic),
			FCollisionQueryParams(SCENE_QUERY_STAT(knightTailTipGround), false, Character)) && Hit.ImpactNormal.Z > 0.7)
		{
			const FTransform& MeshTransform = Mesh->GetComponentTransform();
			const FVector Floor = MeshTransform.InverseTransformPosition(Hit.ImpactPoint - FVector(0, 0, TailMeshDelta));
			const FVector Normal = MeshTransform.InverseTransformVectorNoScale(Hit.ImpactNormal).GetSafeNormal();
			TailTipFloorCS = FPlane(Floor, Normal);
		}
	}
	FindObstacles(*Mesh, *Character, World ? World->GetDeltaSeconds() : 0.f);
}

void FAnimNode_knightWingClearance::FindObstacles(const USkeletalMeshComponent& Mesh, const ACharacter& Character, float WorldDeltaTime)
{
	UWorld* const World = Mesh.GetWorld();
	const FTransform& ComponentTransform = Mesh.GetComponentTransform();
	const bool bDraw = knightWingClearance::CVarDraw.GetValueOnGameThread() != 0;
	const UPrimitiveComponent* const Capsule = Character.GetCapsuleComponent();
	const ECollisionChannel PawnChannel = Capsule ? Capsule->GetCollisionObjectType() : ECC_Pawn;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	// 기믹 바위(AknightMonsterCrystal)의 메시는 Destructible이다.
	Objects.AddObjectTypesToQuery(ECC_Destructible);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightWingClearance), false, &Character);
	const auto* const Monster = Cast<AknightMonsterCharacterBase>(&Character);
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const bool bAvoid = bAvoidObstacles && (!Definition || Definition->bWingAvoidObstacles);

	for (FknightWingClearanceWing& Wing : Wings)
	{
		Wing.ObstaclesCS.Reset();
		if (!bAvoid || !World || Wing.RawTipsCS.IsEmpty())
		{
			Wing.ObstaclesWorld.Reset();
			continue;
		}
		// 보정 전(애니메이션 그대로) 날개로 찾는다. 접은 날개로 찾으면 벽을 못 찾아 다시 펴졌다가 또 접힌다.
		const FVector Root = ComponentTransform.TransformPosition(Wing.RawRootCS);
		TArray<FPlane, TInlineAllocator<4>> Found;
		for (const FVector& TipCS : Wing.RawTipsCS)
		{
			const FVector Tip = ComponentTransform.TransformPosition(TipCS);
			const FVector Reach = Tip - Root;
			const double Length = Reach.Size();
			if (Length <= UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FVector End = Tip + Reach / Length * ObstacleClearance;
			TArray<FHitResult> Hits;
			World->SweepMultiByObjectType(Hits, Root, End, FQuat::Identity, Objects, FCollisionShape::MakeSphere(ObstacleProbeRadius), Params);
			const FHitResult* Blocking = nullptr;
			for (const FHitResult& Hit : Hits)
			{
				// 어깨가 이미 겹친 것, 바닥·천장, 몬스터를 막지 않는 것(풀, 물, 부서진 바위)은 넘긴다.
				const UPrimitiveComponent* const HitComponent = Hit.GetComponent();
				if (Hit.bStartPenetrating || FMath::Abs(Hit.ImpactNormal.Z) > 0.7f || !HitComponent)
				{
					continue;
				}
				if (const AknightMonsterCrystal* const Rock = Cast<AknightMonsterCrystal>(Hit.GetActor()))
				{
					if (!Rock->BlocksMonster(Character))
					{
						continue;
					}
				}
				else if (HitComponent->GetCollisionResponseToChannel(PawnChannel) != ECR_Block)
				{
					continue;
				}
				Blocking = &Hit;
				break;
			}
			if (bDraw)
			{
				DrawDebugLine(World, Root, Blocking ? Blocking->ImpactPoint : End, Blocking ? FColor::Red : FColor::Green, false, -1.f, 0, 2.f);
			}
			if (!Blocking)
			{
				continue;
			}
			const FVector Normal = FVector(Blocking->ImpactNormal.X, Blocking->ImpactNormal.Y, 0.0).GetSafeNormal();
			if (Normal.IsNearlyZero())
			{
				continue;
			}
			// 거의 같은 방향의 면은 하나로 합치고, 날개 쪽으로 더 나온 면을 남긴다.
			const FPlane Plane(Blocking->ImpactPoint, Normal);
			FPlane* const Same = Found.FindByPredicate([&Normal](const FPlane& Other) { return FVector::DotProduct(Other.GetNormal(), Normal) > 0.9; });
			if (!Same)
			{
				if (Found.Num() < 4)
				{
					Found.Add(Plane);
				}
			}
			else if (Same->PlaneDot(Blocking->ImpactPoint) > 0.0)
			{
				*Same = Plane;
			}
		}
		if (!Found.IsEmpty())
		{
			Wing.ObstaclesWorld = Found;
			Wing.ObstacleAge = 0.f;
		}
		else
		{
			Wing.ObstacleAge += WorldDeltaTime;
			if (Wing.ObstacleAge > ObstacleHoldTime)
			{
				Wing.ObstaclesWorld.Reset();
			}
		}
		for (const FPlane& Plane : Wing.ObstaclesWorld)
		{
			const FVector Origin = Plane.GetNormal() * Plane.W;
			const FVector PointCS = ComponentTransform.InverseTransformPosition(Origin);
			const FVector NormalCS = ComponentTransform.InverseTransformVectorNoScale(Plane.GetNormal()).GetSafeNormal();
			Wing.ObstaclesCS.Add(FPlane(PointCS, NormalCS));
			if (bDraw)
			{
				const FVector Center = FVector::PointPlaneProject(Root, Plane);
				DrawDebugSolidPlane(World, Plane, Center, FVector2D(150.f, 150.f), FColor(255, 60, 60, 60), false, -1.f);
			}
		}
	}
}

double FAnimNode_knightWingClearance::ObstacleMargin(const FknightWingClearanceWing& Wing, const FVector& Pivot, const FQuat& Rotation,
	TConstArrayView<FVector> Offsets) const
{
	// 가장 벽에 가까운 끝이 벽 면 바깥으로 ObstacleClearance보다 얼마나 더 떨어져 있는지(음수면 모자람). 컴포넌트 공간 단위.
	const double ClearanceCS = ObstacleClearance * WorldToComponent;
	double Margin = TNumericLimits<double>::Max();
	for (const FPlane& Plane : Wing.ObstaclesCS)
	{
		for (const FVector& Offset : Offsets)
		{
			Margin = FMath::Min(Margin, Plane.PlaneDot(Pivot + Rotation.RotateVector(Offset)) - ClearanceCS);
		}
	}
	return Margin;
}

FQuat FAnimNode_knightWingClearance::FindAvoidRotation(const FknightWingClearanceWing& Wing, const FVector& Pivot, const FVector& LiftAxis,
	TConstArrayView<FVector> Offsets, const FQuat& Current) const
{
	if (Wing.ObstaclesCS.IsEmpty() || ObstacleMargin(Wing, Pivot, FQuat::Identity, Offsets) >= 0.0)
	{
		return FQuat::Identity;
	}
	// 접는 축 = 수직축. 날개 끝들이 몸 뒤쪽으로 가는 방향으로만 접는다(앞으로 접으면 목·머리를 뚫는다).
	FVector Spread = FVector::ZeroVector;
	for (const FVector& Offset : Offsets)
	{
		Spread += FVector(Offset.X, Offset.Y, 0.0);
	}
	const FVector Forward = FVector(ForwardCS.X, ForwardCS.Y, 0.0).GetSafeNormal();
	const double FoldSign = FVector::DotProduct(FVector::CrossProduct(FVector::UpVector, Spread), Forward) > 0.0 ? -1.0 : 1.0;
	const FVector FoldAxis = FVector::UpVector * FoldSign;
	const bool bCanLift = !LiftAxis.IsNearlyZero();

	// 방법마다 비켜 가는 가장 작은 각도(2도 단위)를 찾는다: 위로 들기, 뒤로 접기, 다 접은 채로 들기.
	// 그중 지금 회전에 가장 가까운 것을 쓴다. 가장 작은 각도만 고르면 날개가 움직이는 동안 들기와 접기가 번갈아 뽑혀 날개가 위아래로 튄다.
	FQuat Best = FQuat::Identity;
	double BestMargin = ObstacleMargin(Wing, Pivot, FQuat::Identity, Offsets);
	FQuat Chosen = FQuat::Identity;
	double ChosenDistance = TNumericLimits<double>::Max();
	bool bFound = false;
	auto Consider = [&](const FQuat& Rotation)
	{
		const double Margin = ObstacleMargin(Wing, Pivot, Rotation, Offsets);
		if (Margin > BestMargin)
		{
			Best = Rotation;
			BestMargin = Margin;
		}
		if (Margin < 0.0)
		{
			return false;
		}
		const double Distance = Current.AngularDistance(Rotation);
		if (Distance < ChosenDistance)
		{
			Chosen = Rotation;
			ChosenDistance = Distance;
			bFound = true;
		}
		return true;
	};
	auto Search = [&](TFunctionRef<FQuat(double)> Make, float MaxAngle)
	{
		for (float Angle = 2.f; Angle <= MaxAngle; Angle += 2.f)
		{
			if (Consider(Make(FMath::DegreesToRadians(Angle))))
			{
				return;
			}
		}
	};
	if (bCanLift)
	{
		Search([&](double Radians) { return FQuat(LiftAxis, Radians); }, MaxLiftAngle);
	}
	Search([&](double Radians) { return FQuat(FoldAxis, Radians); }, MaxFoldAngle);
	if (bCanLift)
	{
		const FQuat Folded(FoldAxis, FMath::DegreesToRadians(MaxFoldAngle));
		Search([&](double Radians) { return FQuat(LiftAxis, Radians) * Folded; }, MaxLiftAngle);
	}
	return bFound ? Chosen : Best;
}

void FAnimNode_knightWingClearance::UpdateInternal(const FAnimationUpdateContext& Context)
{
	FAnimNode_SkeletalControlBase::UpdateInternal(Context);
	DeltaTime = Context.GetDeltaTime();
}

void FAnimNode_knightWingClearance::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();
	const double MinTipZ = GroundCS + Clearance * WorldToComponent;

	// 몸 정중선: 날개가 둘 이상이면 어깨들의 가운데(좌우 대칭), 하나면 그 날개의 부모 뼈를 지난다.
	FVector MidlineOrigin = FVector::ZeroVector;
	int32 RootCount = 0;
	for (const FknightWingClearanceWing& Wing : Wings)
	{
		if (Wing.RootBone.IsValidToEvaluate(BoneContainer))
		{
			MidlineOrigin += Output.Pose.GetComponentSpaceTransform(Wing.RootBone.GetCompactPoseIndex(BoneContainer)).GetLocation();
			++RootCount;
		}
	}
	MidlineOrigin = RootCount > 0 ? MidlineOrigin / RootCount : MidlineOrigin;

	for (FknightWingClearanceWing& Wing : Wings)
	{
		if (!Wing.RootBone.IsValidToEvaluate(BoneContainer))
		{
			continue;
		}
		const FCompactPoseBoneIndex RootIndex = Wing.RootBone.GetCompactPoseIndex(BoneContainer);
		const FCompactPoseBoneIndex ParentIndex = BoneContainer.GetParentBoneIndex(RootIndex);
		if (ParentIndex == INDEX_NONE)
		{
			continue;
		}
		const FTransform RootCS = Output.Pose.GetComponentSpaceTransform(RootIndex);
		const FVector Pivot = RootCS.GetLocation();

		// 날갯짓 축 = 몸의 앞뒤 축. 몸통(어깨의 부모)에서 어깨로 가는 수평 방향과 수직축에 모두 수직이다.
		// 날개 끝들은 부채꼴로 퍼져 있어서, 가장 낮은 끝 방향으로 축을 잡으면 다른 끝이 덜 올라간다.
		FVector Lateral = Pivot - Output.Pose.GetComponentSpaceTransform(ParentIndex).GetLocation();
		Lateral.Z = 0.0;
		const FVector Axis = FVector::CrossProduct(Lateral, FVector::UpVector).GetSafeNormal();
		if (Axis.IsNearlyZero())
		{
			continue;
		}

		TArray<FVector, TInlineAllocator<16>> TipOffsets;
		for (const FBoneReference& Tip : Wing.TipBones)
		{
			if (Tip.IsValidToEvaluate(BoneContainer))
			{
				TipOffsets.Add(Output.Pose.GetComponentSpaceTransform(Tip.GetCompactPoseIndex(BoneContainer)).GetLocation() - Pivot);
			}
		}
		if (TipOffsets.IsEmpty())
		{
			continue;
		}

		// 정중선 검사에 쓰는 뼈: 날개 끝과 그 부모(날개 막 가운데). 막은 끝보다 안쪽에서 먼저 반대쪽에 닿기도 한다.
		const FVector MidlinePivot = RootCount > 1 ? MidlineOrigin : Output.Pose.GetComponentSpaceTransform(ParentIndex).GetLocation();
		const FVector Outward = FVector(Pivot.X - MidlinePivot.X, Pivot.Y - MidlinePivot.Y, 0.0).GetSafeNormal();
		TArray<FVector, TInlineAllocator<16>> MidlineOffsets;
		TArray<double, TInlineAllocator<16>> MidlineLimits;
		if (MidlineClearance >= 0.f && !Outward.IsNearlyZero())
		{
			for (const FBoneReference& Tip : Wing.TipBones)
			{
				if (!Tip.IsValidToEvaluate(BoneContainer))
				{
					continue;
				}
				const FCompactPoseBoneIndex TipIndex = Tip.GetCompactPoseIndex(BoneContainer);
				const FCompactPoseBoneIndex TipParent = BoneContainer.GetParentBoneIndex(TipIndex);
				MidlineOffsets.Add(Output.Pose.GetComponentSpaceTransform(TipIndex).GetLocation() - Pivot);
				if (TipParent != INDEX_NONE && TipParent != RootIndex)
				{
					MidlineOffsets.Add(Output.Pose.GetComponentSpaceTransform(TipParent).GetLocation() - Pivot);
				}
			}
			// 애니메이션이 이미 선 안쪽이면 그 자리까지만 허용한다(보정이 더 넘기지만 않게).
			for (const FVector& Offset : MidlineOffsets)
			{
				MidlineLimits.Add(FMath::Min(MidlineClearance * WorldToComponent, FVector::DotProduct(Pivot + Offset - MidlinePivot, Outward)) - UE_KINDA_SMALL_NUMBER);
			}
		}
		auto StaysOnSide = [&](const FQuat& Rotation)
		{
			for (int32 Index = 0; Index < MidlineOffsets.Num(); ++Index)
			{
				if (FVector::DotProduct(Pivot + Rotation.RotateVector(MidlineOffsets[Index]) - MidlinePivot, Outward) < MidlineLimits[Index])
				{
					return false;
				}
			}
			return true;
		};
		// 천천히 풀리는 회전(Released)이 정중선을 넘으면, 지금 꼭 필요한 회전(Needed) 쪽으로 넘지 않는 데까지 당긴다.
		// IsAllowed는 바닥·벽 조건이다. Needed는 정중선을 넘어도 쓴다(바닥·벽을 뚫는 것보다 낫다).
		auto KeepOnSide = [&](const FQuat& Needed, const FQuat& Released, TFunctionRef<FQuat(const FQuat&)> ToTotal, TFunctionRef<bool(const FQuat&)> IsAllowed)
		{
			if (MidlineOffsets.IsEmpty() || StaysOnSide(ToTotal(Released)))
			{
				return Released;
			}
			for (int32 Step = 9; Step > 0; --Step)
			{
				const FQuat Candidate = FQuat::Slerp(Needed, Released, Step * 0.1f);
				if (IsAllowed(Candidate) && StaysOnSide(ToTotal(Candidate)))
				{
					return Candidate;
				}
			}
			return Needed;
		};
		// 게임 스레드가 다음 프레임에 이 자세(애니메이션 그대로)로 벽을 찾는다.
		Wing.RawRootCS = Pivot;
		Wing.RawTipsCS.Reset();
		for (const FVector& Offset : TipOffsets)
		{
			Wing.RawTipsCS.Add(Pivot + Offset);
		}
		auto LowestTipZ = [&](const FQuat& Rotation)
		{
			double Lowest = TNumericLimits<double>::Max();
			for (const FVector& Offset : TipOffsets)
			{
				Lowest = FMath::Min(Lowest, Pivot.Z + Rotation.RotateVector(Offset).Z);
			}
			return Lowest;
		};
		// 이 축으로 모든 끝이 바닥 위에 오는 가장 작은 각도(1도 단위). 못 찾으면 최대 각도.
		auto FindLift = [&](const FVector& LiftAxis, bool& bOutClear)
		{
			for (float Angle = 0.f; ; Angle = FMath::Min(Angle + 1.f, MaxLiftAngle))
			{
				const FQuat Rotation(LiftAxis, FMath::DegreesToRadians(Angle));
				bOutClear = LowestTipZ(Rotation) >= MinTipZ;
				if (bOutClear || Angle >= MaxLiftAngle)
				{
					return Rotation;
				}
			}
		};
		bool bClear = true;
		FQuat Needed = FindLift(Axis, bClear);
		if (!bClear)
		{
			// 앞뒤 축으로는 안 올라간다. 가장 낮은 끝을 바로 위로 드는 축(끝의 수평 방향 x 수직축)으로 돌린다.
			const FVector* const LowestOffset = Algo::MinElementBy(TipOffsets, [](const FVector& Offset) { return Offset.Z; });
			const FVector TipAxis = FVector::CrossProduct(FVector(LowestOffset->X, LowestOffset->Y, 0.0), FVector::UpVector).GetSafeNormal();
			bool bTipClear = false;
			const FQuat TipNeeded = TipAxis.IsNearlyZero() ? Needed : FindLift(TipAxis, bTipClear);
			if (bTipClear || LowestTipZ(TipNeeded) > LowestTipZ(Needed))
			{
				Needed = TipNeeded;
			}
		}

		// 바로 올리고 천천히 내린다. 다음 날갯짓에서도 든 채로 시작해 날갯짓이 작아진다.
		// 지금 든 회전에서 필요한 회전 쪽으로 ReleaseSpeed만큼 옮겨 보고, 그래도 끝이 바닥 위면 그만큼만 내린다.
		const float Gap = FMath::RadiansToDegrees(static_cast<float>(Wing.LiftRotation.AngularDistance(Needed)));
		const FQuat Released = Gap > KINDA_SMALL_NUMBER
			? FQuat::Slerp(Wing.LiftRotation, Needed, FMath::Min(1.f, ReleaseSpeed * DeltaTime / Gap)) : Needed;
		auto AboveGround = [&](const FQuat& Rotation) { return LowestTipZ(Rotation) >= FMath::Min(MinTipZ, LowestTipZ(Needed)); };
		Wing.LiftRotation = AboveGround(Released)
			? KeepOnSide(Needed, Released, [](const FQuat& Lift) { return Lift; }, AboveGround) : Needed;
		Wing.LiftRotation.Normalize();

		// 벽·바위: 바닥에서 든 날개 끝을 기준으로, 면에서 떨어지게 더 들거나 몸 뒤로 접는다. 피할 때도 속도를 제한한다.
		TArray<FVector, TInlineAllocator<16>> LiftedOffsets;
		for (const FVector& Offset : TipOffsets)
		{
			LiftedOffsets.Add(Wing.LiftRotation.RotateVector(Offset));
		}
		const FQuat AvoidNeeded = FindAvoidRotation(Wing, Pivot, Axis, LiftedOffsets, Wing.AvoidRotation);
		const float AvoidGap = FMath::RadiansToDegrees(static_cast<float>(Wing.AvoidRotation.AngularDistance(AvoidNeeded)));
		auto StepToward = [&](float Speed)
		{
			return AvoidGap > KINDA_SMALL_NUMBER
				? FQuat::Slerp(Wing.AvoidRotation, AvoidNeeded, FMath::Min(1.f, Speed * DeltaTime / AvoidGap)) : AvoidNeeded;
		};
		const FQuat AvoidReleased = StepToward(ReleaseSpeed);
		auto ClearOfObstacles = [&](const FQuat& Rotation)
		{
			return Wing.ObstaclesCS.IsEmpty()
				|| ObstacleMargin(Wing, Pivot, Rotation, LiftedOffsets) >= FMath::Min(0.0, ObstacleMargin(Wing, Pivot, AvoidNeeded, LiftedOffsets));
		};
		const FQuat Lift = Wing.LiftRotation;
		// 풀어도 안 닿으면 ReleaseSpeed로 풀고, 닿으면 피하는 쪽으로 ObstacleAvoidSpeed만큼 옮긴다(한 프레임에 필요한 각도로 뛰지 않는다).
		Wing.AvoidRotation = ClearOfObstacles(AvoidReleased)
			? KeepOnSide(StepToward(FMath::Max(ObstacleAvoidSpeed, ReleaseSpeed)), AvoidReleased, [&Lift](const FQuat& Avoid) { return Avoid * Lift; }, ClearOfObstacles)
			: StepToward(FMath::Max(ObstacleAvoidSpeed, ReleaseSpeed));
		Wing.AvoidRotation.Normalize();

		const FQuat Total = Wing.AvoidRotation * Wing.LiftRotation;
		if (Total.GetAngle() <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		FTransform Lifted = RootCS;
		Lifted.SetRotation(Total * RootCS.GetRotation());
		OutBoneTransforms.Add(FBoneTransform(RootIndex, Lifted));
	}
	LiftTail(Output, OutBoneTransforms);
	OutBoneTransforms.Sort(FCompareBoneTransformIndex());
}

void FAnimNode_knightWingClearance::LiftTail(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) const
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();
	if (!TailRootBone.IsValidToEvaluate(BoneContainer) || !TailTipBone.IsValidToEvaluate(BoneContainer))
	{
		return;
	}
	// 끝에서 부모를 따라 뿌리까지 올라가 사슬을 만든다. 뿌리에 닿지 않으면 쓰지 않는다.
	const FCompactPoseBoneIndex RootIndex = TailRootBone.GetCompactPoseIndex(BoneContainer);
	TArray<FCompactPoseBoneIndex, TInlineAllocator<16>> Chain;
	for (FCompactPoseBoneIndex Index = TailTipBone.GetCompactPoseIndex(BoneContainer); Index != INDEX_NONE; Index = BoneContainer.GetParentBoneIndex(Index))
	{
		Chain.Add(Index);
		if (Index == RootIndex)
		{
			break;
		}
	}
	if (Chain.Num() < 2 || Chain.Last() != RootIndex)
	{
		return;
	}
	Algo::Reverse(Chain);
	TArray<FTransform, TInlineAllocator<16>> Transforms;
	for (const FCompactPoseBoneIndex Index : Chain)
	{
		Transforms.Add(Output.Pose.GetComponentSpaceTransform(Index));
	}
	if (!TailTipOffset.IsNearlyZero())
	{
		const FVector Tip = Transforms.Last().TransformPosition(TailTipOffset);
		Transforms.Emplace(Tip);
	}

	const double MinZ = TailGroundCS + TailClearance * WorldToComponent;
	int32 FirstLifted = INDEX_NONE;
	for (int32 i = 0; i + 1 < Transforms.Num(); ++i)
	{
		const FVector Pivot = Transforms[i].GetLocation();
		const FVector Offset = Transforms[i + 1].GetLocation() - Pivot;
		const bool bSurfaceTip = i + 1 == Chain.Num();
		const FVector Up = bSurfaceTip ? TailTipFloorCS.GetNormal() : FVector::UpVector;
		const double Target = bSurfaceTip ? TailTipClearance * WorldToComponent - TailTipFloorCS.PlaneDot(Pivot) : MinZ - Pivot.Z;
		if (FVector::DotProduct(Offset, Up) >= Target)
		{
			continue;
		}
		// 다음 뼈가 뻗은 수평 방향으로 세운다. 바로 아래로 늘어졌으면 앞 뼈에서 이 뼈로 오는 방향(꼬리 뒤쪽)으로 세운다.
		FVector Horizontal = FVector::VectorPlaneProject(Offset, Up);
		if (Horizontal.IsNearlyZero() && i > 0)
		{
			const FVector Back = Pivot - Transforms[i - 1].GetLocation();
			Horizontal = FVector::VectorPlaneProject(Back, Up);
		}
		const FVector Axis = FVector::CrossProduct(Horizontal, Up).GetSafeNormal();
		if (Axis.IsNearlyZero())
		{
			continue;
		}
		// 축에 수직인 성분 U를 돌려서 바닥 법선 방향 높이가 Target에 닿는 가장 작은 각도를 구한다.
		const FVector U = Offset - Axis * FVector::DotProduct(Offset, Axis);
		const FVector W = FVector::CrossProduct(Axis, U);
		const double LiftStart = FVector::DotProduct(U, Up);
		const double LiftQuarterTurn = FVector::DotProduct(W, Up);
		const double R = FMath::Sqrt(FMath::Square(LiftStart) + FMath::Square(LiftQuarterTurn));
		if (R <= UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const double Angle = FMath::Atan2(LiftQuarterTurn, LiftStart) - FMath::Acos(FMath::Clamp(Target / R, -1.0, 1.0));
		if (Angle <= 0.0)
		{
			continue;
		}
		// 이 뼈를 돌리면 아래 뼈들도 함께 돈다.
		const FQuat Lift(Axis, Angle);
		Transforms[i].SetRotation(Lift * Transforms[i].GetRotation());
		for (int32 j = i + 1; j < Transforms.Num(); ++j)
		{
			Transforms[j].SetLocation(Pivot + Lift.RotateVector(Transforms[j].GetLocation() - Pivot));
			Transforms[j].SetRotation(Lift * Transforms[j].GetRotation());
		}
		if (FirstLifted == INDEX_NONE)
		{
			FirstLifted = i;
		}
	}
	for (int32 i = FirstLifted; FirstLifted != INDEX_NONE && i < Chain.Num(); ++i)
	{
		OutBoneTransforms.Add(FBoneTransform(Chain[i], Transforms[i]));
	}
}
