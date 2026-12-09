#include "Animation/knightAnimNode_LegPlacement.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Volume.h"
#include "HAL/IConsoleManager.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "knight.h"
#include "TwoBoneIK.h"
#include "WaterBodyActor.h"

namespace knightLegPlacement
{
	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("knight.Anim.LegPlacement"), 1,
		TEXT("1 = monster feet follow the ground (knight Leg Placement anim node), 0 = off for A/B comparison."),
		ECVF_Cheat);
	static TAutoConsoleVariable<int32> CVarDraw(TEXT("knight.Anim.DrawLegPlacement"), 0,
		TEXT("1 = draw the leg placement ground traces (green hit, red miss) and locked feet (yellow)."),
		ECVF_Cheat);
	static TAutoConsoleVariable<int32> CVarFootLock(TEXT("knight.Anim.FootLock"), 1,
		TEXT("1 = planted feet stay in place while the FootLock_<foot bone> curve is on, 0 = off for A/B comparison."),
		ECVF_Cheat);
	static TAutoConsoleVariable<int32> CVarLogFootLock(TEXT("knight.Anim.LogFootLock"), 0,
		TEXT("1 = log foot lock changes (lock, release, auto step start/land) with the drift as a ratio of the leg length."),
		ECVF_Cheat);

	static TAutoConsoleVariable<int32> CVarTurnStep(TEXT("knight.Anim.TurnStep"), 1,
		TEXT("1 = feet step ahead while the body turns and over-stretched feet step instead of sliding, 0 = old behavior for A/B comparison."),
		ECVF_Cheat);

	static bool ShouldLog() { return CVarLogFootLock.GetValueOnAnyThread() != 0; }

	/** 고정·걸음 상태를 지운다. 발은 다음 디딤부터 다시 잡힌다. */
	static void ResetFootLock(FknightLegPlacementLeg& Leg)
	{
		Leg.bLocked = false;
		Leg.bWaitForLift = false;
		Leg.bStepping = false;
		Leg.LockAlpha = 0.f;
		Leg.ReleaseLift = 0.0;
		Leg.bOverReach = false;
	}
}

FName FAnimNode_knightLegPlacement::MakeFootLockCurveName(FName FootBone)
{
	return FName(*(TEXT("FootLock_") + FootBone.ToString()));
}

void FAnimNode_knightLegPlacement::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	PelvisBone.Initialize(RequiredBones);
	const FReferenceSkeleton& RefSkeleton = RequiredBones.GetReferenceSkeleton();
	for (FknightLegPlacementLeg& Leg : Legs)
	{
		Leg.FootBone.Initialize(RequiredBones);
		Leg.bChainValid = false;
		Leg.LockCurve = MakeFootLockCurveName(Leg.FootBone.BoneName);
		// 고정 상태는 여기서 지우지 않는다. 이 함수는 LOD가 바뀔 때마다 다시 불려서, 지우면 붙잡고 있던 발이 그 순간 애니메이션
		// 위치로 튄다. 체인을 못 만든 다리만 아래에서 지운다(평가를 건너뛴 동안의 초기화는 Evaluate가 따로 한다).
		// 발 -> 무릎 -> 허벅지 순서로 부모를 따라 올라가 2본 체인을 만든다. bDigitigrade면 발굽 관절에서 한 칸 위부터 센다.
		const int32 Foot = RefSkeleton.FindBoneIndex(Leg.FootBone.BoneName);
		const int32 Ankle = Leg.bDigitigrade && Foot != INDEX_NONE ? RefSkeleton.GetParentIndex(Foot) : INDEX_NONE;
		const int32 ChainEnd = Leg.bDigitigrade ? Ankle : Foot;
		const int32 Joint = ChainEnd != INDEX_NONE ? RefSkeleton.GetParentIndex(ChainEnd) : INDEX_NONE;
		const int32 Root = Joint != INDEX_NONE ? RefSkeleton.GetParentIndex(Joint) : INDEX_NONE;
		if (Root == INDEX_NONE)
		{
			knightLegPlacement::ResetFootLock(Leg);
			continue;
		}
		Leg.JointBone = FBoneReference(RefSkeleton.GetBoneName(Joint));
		Leg.RootBone = FBoneReference(RefSkeleton.GetBoneName(Root));
		Leg.AnkleBone = Leg.bDigitigrade ? FBoneReference(RefSkeleton.GetBoneName(Ankle)) : FBoneReference();
		Leg.JointBone.Initialize(RequiredBones);
		Leg.RootBone.Initialize(RequiredBones);
		Leg.AnkleBone.Initialize(RequiredBones);
		Leg.bChainValid = Leg.FootBone.IsValidToEvaluate(RequiredBones) && Leg.JointBone.IsValidToEvaluate(RequiredBones)
			&& Leg.RootBone.IsValidToEvaluate(RequiredBones) && (!Leg.bDigitigrade || Leg.AnkleBone.IsValidToEvaluate(RequiredBones));
		if (!Leg.bChainValid)
		{
			// 이 LOD에서 다리 뼈가 빠졌다. 다시 들어올 때 예전 고정 위치를 쓰지 않게 지운다.
			knightLegPlacement::ResetFootLock(Leg);
		}

		// 기준 포즈에서 허벅지(Root)와 발목의 컴포넌트 공간 거리.
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		auto RefComponentLocation = [&RefSkeleton, &RefPose](int32 Bone)
		{
			FTransform Result = FTransform::Identity;
			for (; Bone != INDEX_NONE; Bone = RefSkeleton.GetParentIndex(Bone))
			{
				Result = Result * RefPose[Bone];
			}
			return Result.GetLocation();
		};
		// bDigitigrade여도 예전처럼 발 위 두 마디 길이로 잰다. 걸음·끌림 기준(StepTriggerRatio 등)이 이 길이에 맞춰 조정돼 있다.
		Leg.LengthCS = (RefComponentLocation(Foot) - RefComponentLocation(Leg.bDigitigrade ? Joint : Root)).Size();

		// 어깨뼈: 다리 뿌리의 부모가 이 다리만의 뼈일 때만. 골반·가슴처럼 다른 발도 매달린 뼈를 돌리면 그 발까지 끌려간다.
		Leg.ShoulderBone = FBoneReference();
		const int32 Shoulder = RefSkeleton.GetParentIndex(Root);
		if (Shoulder != INDEX_NONE && Shoulder != RefSkeleton.FindBoneIndex(PelvisBone.BoneName))
		{
			bool bShared = false;
			for (const FknightLegPlacementLeg& Other : Legs)
			{
				const int32 OtherFoot = RefSkeleton.FindBoneIndex(Other.FootBone.BoneName);
				bShared |= &Other != &Leg && OtherFoot != INDEX_NONE && RefSkeleton.BoneIsChildOf(OtherFoot, Shoulder);
			}
			if (!bShared)
			{
				Leg.ShoulderBone = FBoneReference(RefSkeleton.GetBoneName(Shoulder));
				Leg.ShoulderBone.Initialize(RequiredBones);
			}
		}

		// 발 뼈의 자손(발가락·발톱). 기준 스켈레톤은 부모가 자식보다 앞에 있으니 뒤쪽만 훑는다.
		Leg.ContactBones.Reset();
		for (int32 Bone = Foot + 1; Bone < RefSkeleton.GetNum(); ++Bone)
		{
			if (RefSkeleton.BoneIsChildOf(Bone, Foot))
			{
				FBoneReference& Contact = Leg.ContactBones.Add_GetRef(FBoneReference(RefSkeleton.GetBoneName(Bone)));
				Contact.Initialize(RequiredBones);
			}
		}
	}

	// 어깨 폭: 같은 가슴(어깨뼈의 부모)에 매달린 좌우 다리끼리 짝짓고, 기준 포즈에서 가슴 공간의 어깨 관절 위치로 폭과 바깥 방향을 잡는다.
	// 골반에 바로 매달린 다리(뒷다리)는 보지 않는다.
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	const int32 PelvisRef = RefSkeleton.FindBoneIndex(PelvisBone.BoneName);
	auto RootInParent = [&](const FknightLegPlacementLeg& Leg)
	{
		const int32 Root = RefSkeleton.FindBoneIndex(Leg.RootBone.BoneName);
		const int32 Shoulder = RefSkeleton.FindBoneIndex(Leg.ShoulderBone.BoneName);
		return RefPose[Shoulder].TransformPosition(RefPose[Root].GetLocation());
	};
	for (FknightLegPlacementLeg& Leg : Legs)
	{
		Leg.ShoulderParentBone = FBoneReference();
		Leg.ShoulderHalfWidth = 0.0;
		const int32 Shoulder = Leg.ShoulderBone.BoneName.IsNone() ? INDEX_NONE : RefSkeleton.FindBoneIndex(Leg.ShoulderBone.BoneName);
		const int32 Parent = Shoulder != INDEX_NONE ? RefSkeleton.GetParentIndex(Shoulder) : INDEX_NONE;
		if (Parent == INDEX_NONE || Parent == PelvisRef)
		{
			continue;
		}
		for (const FknightLegPlacementLeg& Other : Legs)
		{
			const int32 OtherShoulder = Other.ShoulderBone.BoneName.IsNone() ? INDEX_NONE : RefSkeleton.FindBoneIndex(Other.ShoulderBone.BoneName);
			if (&Other == &Leg || OtherShoulder == INDEX_NONE || RefSkeleton.GetParentIndex(OtherShoulder) != Parent)
			{
				continue;
			}
			const FVector Mine = RootInParent(Leg);
			const FVector Theirs = RootInParent(Other);
			Leg.ShoulderMid = (Mine + Theirs) * 0.5;
			Leg.ShoulderOutward = (Mine - Theirs).GetSafeNormal();
			Leg.ShoulderHalfWidth = (Mine - Theirs).Size() * 0.5;
			Leg.ShoulderParentBone = FBoneReference(RefSkeleton.GetBoneName(Parent));
			Leg.ShoulderParentBone.Initialize(RequiredBones);
			break;
		}
	}
}

bool FAnimNode_knightLegPlacement::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	if (knightLegPlacement::CVarEnabled.GetValueOnAnyThread() == 0 || !PelvisBone.IsValidToEvaluate(RequiredBones))
	{
		return false;
	}
	return Legs.ContainsByPredicate([](const FknightLegPlacementLeg& Leg) { return Leg.bChainValid; });
}

void FAnimNode_knightLegPlacement::PreUpdate(const UAnimInstance* InAnimInstance)
{
	SampleGround(InAnimInstance, false);
}

void FAnimNode_knightLegPlacement::SampleGround(const UAnimInstance* InAnimInstance, bool bSnap)
{
	const USkeletalMeshComponent* const Mesh = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	UWorld* const World = Mesh ? Mesh->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const float DeltaTime = World->GetDeltaSeconds();
	WorldToComponent = 1.f / FMath::Max(FMath::Abs(Mesh->GetComponentScale().Z), UE_KINDA_SMALL_NUMBER);

	// 순간이동: 옛 자리 기준의 지면 높이를 천천히 따라가거나 옛 자리에 붙잡힌 발이 늘어나면 새 자리에서 다리가 땅에 닿지 않는다.
	constexpr double TeleportDistance = 800.0;
	const FVector MeshLocation = Mesh->GetComponentLocation();
	const bool bJumped = bSnap || (bHasLastMeshLocation && FVector::DistSquared2D(MeshLocation, LastMeshLocation) > FMath::Square(TeleportDistance));
	bTeleported = bTeleported || bJumped;
	LastMeshLocation = MeshLocation;
	bHasLastMeshLocation = true;

	// 떨어지는 중이거나 꺼져 있으면 높이 차를 0으로 되돌린다.
	const ACharacter* const Character = Cast<ACharacter>(Mesh->GetOwner());
	const UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
	// 죽은 몬스터는 착지한 뒤 이동을 끈다(MOVE_None). 그때도 땅 위로 보고 발을 붙여 둔다(꺼지면 애니메이션대로 앞발이 뜬다).
	const bool bOnGround = !Movement || Movement->IsMovingOnGround() || Movement->MovementMode == MOVE_None;
	const bool bActive = knightLegPlacement::CVarEnabled.GetValueOnGameThread() != 0 && bOnGround;
	const bool bDraw = knightLegPlacement::CVarDraw.GetValueOnGameThread() != 0;
	bFootLockActive = bActive && bEnableFootLock && knightLegPlacement::CVarFootLock.GetValueOnGameThread() != 0;
	GroundSnapAlpha = bSnap ? float(bActive) : FMath::FInterpTo(GroundSnapAlpha, bActive ? 1.f : 0.f, DeltaTime, InterpSpeed);
	// 죽은 몬스터: 사망 애니메이션의 마지막 자세가 발을 땅에서 들고 있으면(흑관 앞발 약 1m) 더 넓은 범위에서 땅에 붙인다.
	ActiveGroundSnapRatio = GroundSnapRatio;
	ActiveDownPelvisSink = 0.f;
	ActiveDownCurveName = NAME_None;
	bDownFitActive = false;
	const FknightMonsterDownRagdoll* DownFitSettings = nullptr;
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Character))
	{
		if (const UknightMonsterDefinition* const Definition = Monster->GetMonsterDefinition())
		{
			const FknightMonsterDownRagdoll& Down = Definition->DownRagdoll;
			if (bActive && !Monster->IsDead() && !Down.GroundFitBones.IsEmpty() && !Down.CurveName.IsNone())
			{
				bDownFitActive = true;
				DownFitSettings = &Down;
				ActiveDownCurveName = Down.CurveName;
				DownFitMaxSink = Down.GroundFitMaxSink;
				DownFitMaxRaise = Down.GroundFitMaxRaise;
				DownFitMaxTilt = Down.GroundFitMaxTilt;
				DownFitClearance = Down.GroundFitClearance;
			}
			if (Monster->IsDead())
			{
				ActiveGroundSnapRatio = FMath::Max(GroundSnapRatio, Definition->DeadGroundSnapRatio);
			}
			else if (bActive && Definition->DownRagdoll.DownPelvisSink > 0.f && !Definition->DownRagdoll.CurveName.IsNone())
			{
				ActiveDownPelvisSink = Definition->DownRagdoll.DownPelvisSink;
				ActiveDownCurveName = Definition->DownRagdoll.CurveName;
			}
		}
	}

	// 메시 원점 = 캡슐 바닥 = 애니메이션이 가정한 평지 높이.
	const float BaseZ = Mesh->GetComponentLocation().Z;
	// 폰(플레이어)이나 자기 피직스 바디가 아니라 지형·정적 메시만 밟는다.
	const FCollisionObjectQueryParams ObjectParams(ECC_WorldStatic);
	const FCollisionQueryParams BaseQueryParams(SCENE_QUERY_STAT(knightLegPlacement), false, Mesh->GetOwner());

	for (FknightLegPlacementLeg& Leg : Legs)
	{
		float Target = 0.f;
		const int32 MeshFoot = Leg.bChainValid ? Mesh->GetBoneIndex(Leg.FootBone.BoneName) : INDEX_NONE;
		if (bActive && MeshFoot != INDEX_NONE)
		{
			// 이전 프레임의 발 위치. IK가 바꾸는 것은 주로 높이라 XY는 거의 그대로다.
			const FVector Foot = Mesh->GetBoneTransform(MeshFoot).GetLocation();
			if (bUseSampledFootprint && !Leg.ContactBones.IsEmpty())
			{
				// A large paw can bridge different heights. The greatest required lift is the toe
				// that supports it, which is not necessarily the lowest toe in the animation.
				double LowestZ = Foot.Z;
				double RequiredLift = -DBL_MAX;
				for (const FBoneReference& Contact : Leg.ContactBones)
				{
					if (!Contact.IsValidToEvaluate(Mesh->GetAnimInstance()->GetRequiredBones())) continue;
					const FVector Toe = Mesh->GetSocketLocation(Contact.BoneName);
					LowestZ = FMath::Min(LowestZ, Toe.Z);
					const FVector Start(Toe.X, Toe.Y, BaseZ + MaxStepUp);
					const FVector End(Toe.X, Toe.Y, BaseZ - MaxStepDown);
					FHitResult Hit;
					FCollisionQueryParams Query = BaseQueryParams;
					Query.bTraceComplex = true;
					if (World->LineTraceSingleByObjectType(Hit, Start, End, ObjectParams, Query)
						&& !Cast<AVolume>(Hit.GetActor()) && !Cast<AWaterBody>(Hit.GetActor()) && Hit.ImpactNormal.Z > UE_KINDA_SMALL_NUMBER)
						RequiredLift = FMath::Max(RequiredLift, Hit.ImpactPoint.Z - Toe.Z);
				}
				if (RequiredLift != -DBL_MAX)
				{
					Target = FMath::Clamp(float(LowestZ + RequiredLift - BaseZ), -MaxStepDown, MaxStepUp);
					Leg.SoleGroundOffset = Target;
					Leg.Offset = bJumped ? Target : FMath::FInterpTo(Leg.Offset, Target, DeltaTime, InterpSpeed);
					continue;
				}
			}
			const FVector Start(Foot.X, Foot.Y, BaseZ + MaxStepUp + TraceRadius);
			const FVector End(Foot.X, Foot.Y, BaseZ - MaxStepDown);
			FHitResult Hit;
			FCollisionQueryParams QueryParams(BaseQueryParams);
			bool bHit = false;
			// 밟는 땅이 아닌 WorldStatic은 건너뛰고 그 아래 땅을 찾는다.
			// - WaterBody: 이 맵에서 WorldStatic이라 첫 스윕이 호수 수면에 맞는다.
			// - 볼륨(경기장 경계 BlockingVolume 등): 몸이 캡슐보다 커서 경계 옆 경사에서는 발이 볼륨 안에 들어간다. 스윕이 볼륨 안에서
			//   시작하면 시작점(MaxStepUp 위)을 땅으로 읽어 발과 몸이 떠오른다.
			for (int32 Attempt = 0; Attempt < 16; ++Attempt)
			{
				bHit = World->SweepSingleByObjectType(Hit, Start, End, FQuat::Identity, ObjectParams,
					FCollisionShape::MakeSphere(TraceRadius), QueryParams);
				if (!bHit || !(Cast<AWaterBody>(Hit.GetActor()) || Cast<AVolume>(Hit.GetActor())))
				{
					break;
				}
				if (Attempt == 15)
				{
					bHit = false;
					break;
				}
				QueryParams.AddIgnoredActor(Hit.GetActor());
			}
			if (bHit)
			{
				Target = FMath::Clamp(static_cast<float>(Hit.ImpactPoint.Z - BaseZ), -MaxStepDown, MaxStepUp);
			}
#if ENABLE_DRAW_DEBUG
			if (bDraw)
			{
				DrawDebugLine(World, Start, bHit ? Hit.ImpactPoint : End, bHit ? FColor::Green : FColor::Red, false, -1.f, 0, 3.f);
				if (bHit)
				{
					DrawDebugSphere(World, Hit.ImpactPoint, TraceRadius, 8, FColor::Green, false, -1.f, 0, 2.f);
				}
			}
#endif
		}
		Leg.Offset = bJumped ? Target : FMath::FInterpTo(Leg.Offset, Target, DeltaTime, InterpSpeed);
		Leg.SoleGroundOffset = Leg.Offset;
	}
	if (DownFitSettings)
	{
		SampleDownFitGround(*Mesh, *DownFitSettings, BaseZ, DeltaTime, bJumped);
	}
}

void FAnimNode_knightLegPlacement::SampleDownFitGround(const USkeletalMeshComponent& Mesh, const FknightMonsterDownRagdoll& Settings,
	float BaseZ, float DeltaTime, bool bJumped)
{
	// 다운 래그돌이 피직스 에셋을 바꾸므로 에셋이 바뀔 때마다 도형을 다시 모은다. 몸통 바디는 두 에셋이 같다.
	const UPhysicsAsset* const Asset = Mesh.GetPhysicsAsset();
	const UAnimInstance* const AnimInstance = Mesh.GetAnimInstance();
	if (!Asset || !AnimInstance)
	{
		DownFitBodies.Reset();
		DownFitPhysicsAsset.Reset();
		return;
	}
	// 서 있는 동안(지난 프레임 다운 커브 0)에는 재지 않는다. 누운 첫 프레임에는 보간 없이 바로 잰 값을 쓴다.
	if (AnimInstance->GetCurveValue(Settings.CurveName) <= 0.f)
	{
		bDownFitGroundStale = true;
		return;
	}
	const bool bSnapGround = bJumped || bDownFitGroundStale;
	bDownFitGroundStale = false;
	// 바디를 하나도 못 찾아도 같은 에셋이면 다시 찾지 않는다(설정 오류일 때 매 프레임 재구성·경고 반복 방지).
	if (Asset != DownFitPhysicsAsset.Get())
	{
		DownFitBodies.Reset();
		for (const FName Bone : Settings.GroundFitBones)
		{
			const int32 BodyIndex = Asset->FindBodyIndex(Bone);
			const UBodySetup* const Setup = Asset->SkeletalBodySetups.IsValidIndex(BodyIndex) ? Asset->SkeletalBodySetups[BodyIndex].Get() : nullptr;
			if (!Setup)
			{
				UE_LOG(Logknight, Warning, TEXT("LegPlacement %s: ground fit bone %s has no body in %s."), *GetNameSafe(Mesh.GetOwner()),
					*Bone.ToString(), *GetNameSafe(Asset));
				continue;
			}
			FDownFitBody Body;
			Body.Bone = FBoneReference(Bone);
			for (const FKSphereElem& Elem : Setup->AggGeom.SphereElems)
			{
				Body.Shapes.Add({ FTransform(Elem.Center), 0, Elem.Radius, 0.f, FVector::ZeroVector });
			}
			for (const FKSphylElem& Elem : Setup->AggGeom.SphylElems)
			{
				Body.Shapes.Add({ Elem.GetTransform(), 1, Elem.Radius, Elem.Length * 0.5f, FVector::ZeroVector });
			}
			for (const FKBoxElem& Elem : Setup->AggGeom.BoxElems)
			{
				Body.Shapes.Add({ Elem.GetTransform(), 2, 0.f, 0.f, FVector(Elem.X, Elem.Y, Elem.Z) * 0.5 });
			}
			if (!Body.Shapes.IsEmpty())
			{
				DownFitBodies.Add(MoveTemp(Body));
			}
		}
		DownFitPhysicsAsset = Asset;
	}

	UWorld* const World = Mesh.GetWorld();
	const FCollisionObjectQueryParams ObjectParams(ECC_WorldStatic);
	for (FDownFitBody& Body : DownFitBodies)
	{
		Body.Bone.Initialize(AnimInstance->GetRequiredBones());
		const int32 MeshBone = Mesh.GetBoneIndex(Body.Bone.BoneName);
		if (MeshBone == INDEX_NONE)
		{
			continue;
		}
		// 지난 프레임의 바디 위치 아래 지면. 바닥 맞춤이 바꾸는 것은 주로 높이라 XY는 거의 그대로다.
		const FVector Location = Mesh.GetBoneTransform(MeshBone).GetLocation();
		const FVector Start(Location.X, Location.Y, BaseZ + MaxStepUp);
		const FVector End(Location.X, Location.Y, BaseZ - MaxStepDown);
		FCollisionQueryParams Query(SCENE_QUERY_STAT(knightDownFit), true, Mesh.GetOwner());
		float Target = 0.f;
		for (int32 Attempt = 0; Attempt < 16; ++Attempt)
		{
			FHitResult Hit;
			if (!World->LineTraceSingleByObjectType(Hit, Start, End, ObjectParams, Query))
			{
				break;
			}
			// 다리와 같이 물 표면과 경기장 경계 볼륨은 바닥으로 보지 않는다.
			if (Cast<AWaterBody>(Hit.GetActor()) || Cast<AVolume>(Hit.GetActor()))
			{
				Query.AddIgnoredActor(Hit.GetActor());
				continue;
			}
			Target = FMath::Clamp(static_cast<float>(Hit.ImpactPoint.Z - BaseZ), -MaxStepDown, MaxStepUp);
			break;
		}
		Body.GroundOffset = bSnapGround ? Target : FMath::FInterpTo(Body.GroundOffset, Target, DeltaTime, InterpSpeed);
	}
}

void FAnimNode_knightLegPlacement::UpdateInternal(const FAnimationUpdateContext& Context)
{
	FAnimNode_SkeletalControlBase::UpdateInternal(Context);
	FootLockDeltaTime = Context.GetDeltaTime();
	++UpdatesSinceEvaluate;
}

FVector FAnimNode_knightLegPlacement::PredictFootWorld(const FVector& AnimFootWorld, const FTransform& ComponentToWorld, float Time) const
{
	// 애니메이션 발은 몸에 붙어 있으니, 몸이 Time초 동안 돌고 움직인 만큼 같이 옮긴다.
	const FVector Pivot = ComponentToWorld.GetLocation();
	const FVector Rotated = FQuat(FVector::UpVector, FMath::DegreesToRadians(ComponentYawRate * Time)).RotateVector(AnimFootWorld - Pivot);
	return Pivot + Rotated + ComponentVelocity * Time;
}

void FAnimNode_knightLegPlacement::BeginFootRelease(FknightLegPlacementLeg& Leg, const FVector& AnimFootWorld, double Lift)
{
	Leg.bLocked = false;
	Leg.bStepping = false;
	Leg.ReleaseLift = Lift;
	const double Speed = FMath::Max(LegLengthWorld(Leg) * FootLockReleaseSpeed, 1.0);
	Leg.ReleaseTime = FMath::Max(FootLockReleaseTime, static_cast<float>(FVector::Dist2D(Leg.LockedLocation, AnimFootWorld) / Speed));
}

void FAnimNode_knightLegPlacement::UpdateFootLockState(FknightLegPlacementLeg& Leg, bool bPlanted, const FVector& AnimFootWorld,
	const FTransform& ComponentToWorld)
{
	if (!bPlanted)
	{
		Leg.bWaitForLift = false;
	}
	const double ComponentYaw = ComponentToWorld.Rotator().Yaw;

	if (Leg.bStepping)
	{
		Leg.StepElapsed += FootLockDeltaTime;
		const float Lead = StepLead * StepDuration;
		if (!bPlanted)
		{
			// 애니메이션이 발을 들거나 다른 동작으로 넘어가면, 지금 위치와 높이에서 걸음을 멈추고 애니메이션에 넘긴다.
			const float Progress = FMath::Clamp(Leg.StepElapsed / StepDuration, 0.f, 1.f);
			const float StepAlpha = FMath::SmoothStep(0.f, 1.f, Progress);
			Leg.LockedLocation = FMath::Lerp(Leg.StepFrom, PredictFootWorld(AnimFootWorld, ComponentToWorld, FMath::Max(0.f, StepDuration - Leg.StepElapsed) + Lead), static_cast<double>(StepAlpha));
			Leg.LockedYaw = Leg.StepFromYaw + StepAlpha * FRotator::NormalizeAxis(ComponentYaw + ComponentYawRate * Lead - Leg.StepFromYaw);
			BeginFootRelease(Leg, AnimFootWorld, FMath::Sin(Progress * UE_PI) * Leg.LengthCS * StepHeightRatio);
		}
		else if (Leg.StepElapsed >= StepDuration)
		{
			// 착지. 몸이 계속 돈다고 보고 조금 앞에 디뎠으니 다음 걸음까지 여유가 생긴다.
			Leg.LockedLocation = PredictFootWorld(AnimFootWorld, ComponentToWorld, Lead);
			Leg.LockedYaw = ComponentYaw + ComponentYawRate * Lead;
			Leg.bStepping = false;
			UE_CLOG(knightLegPlacement::ShouldLog(), Logknight, Log, TEXT("FootLock %s: step landed."), *Leg.FootBone.BoneName.ToString());
		}
	}
	else if (Leg.bLocked)
	{
		if (!bPlanted)
		{
			BeginFootRelease(Leg, AnimFootWorld, 0.0);
		}
		else if (!bAutoStepActive && FVector::Dist2D(Leg.LockedLocation, AnimFootWorld) > LegLengthWorld(Leg) * MaxFootLockStretch)
		{
			// 다리가 닿지 않는 거리(걸음을 못 뗀 경우). 붙잡고 있으면 다리가 펴진 채 끌리니 풀고, 다음 디딤까지 기다린다.
			UE_CLOG(knightLegPlacement::ShouldLog(), Logknight, Log, TEXT("FootLock %s: over-stretched, released (yaw rate %.0f deg/s)."),
				*Leg.FootBone.BoneName.ToString(), ComponentYawRate);
			BeginFootRelease(Leg, AnimFootWorld, 0.0);
			Leg.bWaitForLift = true;
		}
	}
	else if (bPlanted && !Leg.bWaitForLift)
	{
		// 풀리던 중이면 지금 보이는 위치(고정과 애니메이션 사이)에서 다시 잡아야 발이 튀지 않는다.
		const float Blend = GetLockBlend(Leg);
		Leg.LockedLocation = FMath::Lerp(AnimFootWorld, Leg.LockedLocation, static_cast<double>(Blend));
		Leg.LockedYaw = ComponentYaw + Blend * FRotator::NormalizeAxis(Leg.LockedYaw - ComponentYaw);
		Leg.LockAlpha = 1.f;
		Leg.ReleaseLift = 0.0;
		Leg.bLocked = true;
		UE_CLOG(knightLegPlacement::ShouldLog(), Logknight, Log, TEXT("FootLock %s: lock (yaw rate %.0f deg/s)."), *Leg.FootBone.BoneName.ToString(), ComponentYawRate);
	}

	if (!Leg.bLocked)
	{
		Leg.LockAlpha = Leg.ReleaseTime > 0.f ? FMath::Max(0.f, Leg.LockAlpha - FootLockDeltaTime / Leg.ReleaseTime) : 0.f;
	}
}

float FAnimNode_knightLegPlacement::GetLockBlend(const FknightLegPlacementLeg& Leg) const
{
	return bSmoothFootRelease ? FMath::SmoothStep(0.f, 1.f, Leg.LockAlpha) : Leg.LockAlpha;
}

void FAnimNode_knightLegPlacement::ApplyFootLock(const FknightLegPlacementLeg& Leg, const FVector& AnimFootWorld, const FTransform& ComponentToWorld,
	FVector& InOutEffectorCS, double& OutYawCorrection) const
{
	if (Leg.LockAlpha <= 0.f)
	{
		return;
	}
	const double ComponentYaw = ComponentToWorld.Rotator().Yaw;
	FVector TargetWorld = Leg.LockedLocation;
	double TargetYaw = Leg.LockedYaw;
	// 걷던 중에 풀렸으면 든 높이도 풀기와 함께 내린다.
	double Lift = Leg.ReleaseLift;
	if (Leg.bStepping)
	{
		// 시작점에서 착지 예상점까지 부드럽게 옮기며 가운데에서 가장 높이 든다. 착지점은 몸을 따라 매 프레임 다시 잡는다.
		const float Progress = FMath::Clamp(Leg.StepElapsed / StepDuration, 0.f, 1.f);
		const float StepAlpha = FMath::SmoothStep(0.f, 1.f, Progress);
		const float Lead = StepLead * StepDuration;
		const FVector Landing = PredictFootWorld(AnimFootWorld, ComponentToWorld, StepDuration - Leg.StepElapsed + Lead);
		TargetWorld = FMath::Lerp(Leg.StepFrom, Landing, static_cast<double>(StepAlpha));
		TargetYaw = Leg.StepFromYaw + StepAlpha * FRotator::NormalizeAxis(ComponentYaw + ComponentYawRate * Lead - Leg.StepFromYaw);
		Lift = FMath::Sin(Progress * UE_PI) * Leg.LengthCS * StepHeightRatio;
	}

	// 높이는 지면 맞추기 몫이라 XY만 붙잡는다. 컴포넌트는 요만 도니 컴포넌트 XY 평면 = 월드 수평면이다.
	const FVector TargetCS = ComponentToWorld.InverseTransformPosition(FVector(TargetWorld.X, TargetWorld.Y, AnimFootWorld.Z));
	const float Blend = GetLockBlend(Leg);
	InOutEffectorCS.X = FMath::Lerp(InOutEffectorCS.X, TargetCS.X, static_cast<double>(Blend));
	InOutEffectorCS.Y = FMath::Lerp(InOutEffectorCS.Y, TargetCS.Y, static_cast<double>(Blend));
	InOutEffectorCS.Z += Leg.bStepping ? Lift : Lift * Blend;
	// 몸이 돈 만큼 발을 반대로 돌려 월드 방향을 유지한다. 상한을 넘으면 발목이 정강이 대비 비틀리지 않게 그만큼은 몸을 따라 돈다.
	double YawOffset = FRotator::NormalizeAxis(TargetYaw - ComponentYaw);
	if (MaxFootLockYaw > 0.f)
	{
		YawOffset = FMath::Clamp(YawOffset, -static_cast<double>(MaxFootLockYaw), static_cast<double>(MaxFootLockYaw));
	}
	OutYawCorrection = Blend * YawOffset;
}

void FAnimNode_knightLegPlacement::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();

	struct FLegPose
	{
		FCompactPoseBoneIndex Root;
		FCompactPoseBoneIndex Joint;
		FCompactPoseBoneIndex Foot;
		FTransform RootCS;
		FTransform JointCS;
		FTransform FootCS;
		/** 컴포넌트 공간 단위의 지면 높이 차. */
		double Offset;
		/** 골반을 옮기기 전 애니메이션의 발 높이와, 접지 붙이기로 내릴(음수면 올릴) 높이. */
		double AnimFootZ;
		double GroundSnap;
		FknightLegPlacementLeg* Leg;
		/** 애니메이션에서 발 뼈가 접지점(가장 낮은 발가락)보다 높은 만큼. 다운 바닥 맞춤에서 발을 바닥 위로 받칠 때 쓴다. */
		double FootAboveContact = 0.0;
		/** bDigitigrade 다리의 발굽 관절(IK 끝 뼈). 아니면 INDEX_NONE. */
		FCompactPoseBoneIndex Ankle = FCompactPoseBoneIndex(INDEX_NONE);
		FTransform AnkleCS = FTransform::Identity;
	};

	// LOD 등으로 평가를 건너뛰었으면 그동안 몸이 움직였으니 이전 고정 위치를 버린다.
	const bool bResetFootLock = UpdatesSinceEvaluate > 1 || bTeleported;
	UpdatesSinceEvaluate = 0;
	bTeleported = false;

	const float DownAlpha = (!ActiveDownCurveName.IsNone() && (ActiveDownPelvisSink > 0.f || bDownFitActive))
		? FMath::Clamp(Output.Curve.Get(ActiveDownCurveName), 0.f, 1.f)
		: 0.f;
	const double DownSinkCS = static_cast<double>(ActiveDownPelvisSink * DownAlpha) * WorldToComponent;
	const float EffectiveGroundSnapAlpha = GroundSnapAlpha * (1.f - DownAlpha);
	// 누워 있는 동안은 지면 높이 차도 쓰지 않는다. 발이 공중에 들린 채 지난 프레임 발 위치로 땅을 찾으면, 골반을 옮길 때마다 발 밑 땅이
	// 바뀌어 다시 골반을 옮긴다(언덕에서 몸이 땅속을 들락날락함, 평지에서는 높이 차가 0이라 드러나지 않음).
	const double FloorOffsetScale = 1.0 - DownAlpha;

	TArray<FLegPose, TInlineAllocator<4>> Poses;
	for (FknightLegPlacementLeg& Leg : Legs)
	{
		if (bResetFootLock)
		{
			knightLegPlacement::ResetFootLock(Leg);
		}
		if (!Leg.bChainValid)
		{
			continue;
		}
		const FCompactPoseBoneIndex Root = Leg.RootBone.GetCompactPoseIndex(BoneContainer);
		const FCompactPoseBoneIndex Joint = Leg.JointBone.GetCompactPoseIndex(BoneContainer);
		const FCompactPoseBoneIndex Foot = Leg.FootBone.GetCompactPoseIndex(BoneContainer);
		const FTransform FootCS = Output.Pose.GetComponentSpaceTransform(Foot);

		// 접지 붙이기: 애니메이션이 가정한 땅은 컴포넌트 Z = 0. 접지점이 그 근처면 땅에 붙이고, 높을수록 덜 붙여 든 발은 그대로 둔다.
		double GroundSnap = 0.0;
		double LowestContactZ = FootCS.GetLocation().Z;
		for (const FBoneReference& Contact : Leg.ContactBones)
		{
			if (Contact.IsValidToEvaluate(BoneContainer))
			{
				LowestContactZ = FMath::Min(LowestContactZ, Output.Pose.GetComponentSpaceTransform(Contact.GetCompactPoseIndex(BoneContainer)).GetLocation().Z);
			}
		}
		const double SnapRange = Leg.LengthCS * ActiveGroundSnapRatio;
		if (SnapRange > UE_KINDA_SMALL_NUMBER && EffectiveGroundSnapAlpha > 0.f)
		{
			double ContactZ = FootCS.GetLocation().Z;
			for (const FBoneReference& Contact : Leg.ContactBones)
			{
				if (Contact.IsValidToEvaluate(BoneContainer))
				{
					ContactZ = FMath::Min(ContactZ, Output.Pose.GetComponentSpaceTransform(Contact.GetCompactPoseIndex(BoneContainer)).GetLocation().Z);
				}
			}
			const double Clearance = ContactZ - Leg.SoleOffset;
			GroundSnap = Clearance * (1.0 - FMath::SmoothStep(SnapRange, SnapRange * 2.0, FMath::Abs(Clearance))) * EffectiveGroundSnapAlpha;
		}
		Poses.Add({ Root, Joint, Foot, Output.Pose.GetComponentSpaceTransform(Root), Output.Pose.GetComponentSpaceTransform(Joint),
			FootCS, Leg.Offset * WorldToComponent * FloorOffsetScale, FootCS.GetLocation().Z, GroundSnap, &Leg,
			FootCS.GetLocation().Z - LowestContactZ });
		if (Leg.bDigitigrade)
		{
			Poses.Last().Ankle = Leg.AnkleBone.GetCompactPoseIndex(BoneContainer);
			Poses.Last().AnkleCS = Output.Pose.GetComponentSpaceTransform(Poses.Last().Ankle);
		}
	}
	if (Poses.IsEmpty())
	{
		return;
	}

	// 1) 골반: 발밑 지면 평면 z = a*x + b*y + c (x, y = 발 위치, z = 높이 차)에 맞춰 내리고 기울인다.
	const FCompactPoseBoneIndex PelvisIndex = PelvisBone.GetCompactPoseIndex(BoneContainer);
	const FTransform PelvisOld = Output.Pose.GetComponentSpaceTransform(PelvisIndex);
	const FVector PelvisLocation = PelvisOld.GetLocation();
	FTransform PelvisNew = PelvisOld;

	bool bPlaneFound = false;
	if (Poses.Num() >= 3)
	{
		// 최소제곱 정규방정식 3x3을 크라메르 공식으로 푼다. 발이 한 줄로 서 있으면 행렬식이 0에 가까워 건너뛴다.
		double Sxx = 0, Sxy = 0, Syy = 0, Sx = 0, Sy = 0, Sxz = 0, Syz = 0, Sz = 0;
		for (const FLegPose& Pose : Poses)
		{
			// 골반 기준 좌표로 풀어 수치 오차를 줄인다.
			const double X = Pose.FootCS.GetLocation().X - PelvisLocation.X;
			const double Y = Pose.FootCS.GetLocation().Y - PelvisLocation.Y;
			Sxx += X * X; Sxy += X * Y; Syy += Y * Y; Sx += X; Sy += Y;
			Sxz += X * Pose.Offset; Syz += Y * Pose.Offset; Sz += Pose.Offset;
		}
		const double N = Poses.Num();
		auto Det3 = [](double A, double B, double C, double D, double E, double F, double G, double H, double I)
		{
			return A * (E * I - F * H) - B * (D * I - F * G) + C * (D * H - E * G);
		};
		const double Det = Det3(Sxx, Sxy, Sx, Sxy, Syy, Sy, Sx, Sy, N);
		if (FMath::Abs(Det) > UE_KINDA_SMALL_NUMBER * FMath::Max(1.0, Sxx * Syy * N))
		{
			const double A = Det3(Sxz, Sxy, Sx, Syz, Syy, Sy, Sz, Sy, N) / Det;
			const double B = Det3(Sxx, Sxz, Sx, Sxy, Syz, Sy, Sx, Sz, N) / Det;
			const double C = Det3(Sxx, Sxy, Sxz, Sxy, Syy, Syz, Sx, Sy, Sz) / Det;
			bPlaneFound = true;

			// 골반 바로 아래의 평면 높이만큼 내린다(골반 기준 좌표라 c가 곧 그 높이).
			PelvisNew.AddToTranslation(FVector(0.0, 0.0, C));

			const FVector Normal = FVector(-A, -B, 1.0).GetSafeNormal();
			FQuat Tilt = FQuat::FindBetweenNormals(FVector::UpVector, Normal);
			FVector Axis;
			double Angle = 0.0;
			Tilt.ToAxisAndAngle(Axis, Angle);
			Angle = FMath::Min(Angle, static_cast<double>(FMath::DegreesToRadians(MaxBodyTilt))) * BodyTiltWeight;
			if (Angle > UE_KINDA_SMALL_NUMBER)
			{
				// 컴포넌트 공간에서 골반 위치를 축으로 돌린다.
				PelvisNew.SetRotation(FQuat(Axis, Angle) * PelvisOld.GetRotation());
			}
		}
	}
	if (!bPlaneFound)
	{
		// 2족이거나 발이 한 줄이면 가장 낮은 발만큼만 내린다. 높은 쪽 다리는 IK로 굽힌다.
		double Lowest = TNumericLimits<double>::Max();
		for (const FLegPose& Pose : Poses)
		{
			Lowest = FMath::Min(Lowest, Pose.Offset);
		}
		PelvisNew.AddToTranslation(FVector(0.0, 0.0, Lowest));
	}
	if (DownSinkCS > 0.0)
	{
		PelvisNew.AddToTranslation(FVector(0.0, 0.0, -DownSinkCS));
	}
	const bool bDownFit = bDownFitActive && DownAlpha > UE_KINDA_SMALL_NUMBER && ApplyDownFit(Output, PelvisOld, DownAlpha, PelvisNew);
	OutBoneTransforms.Add(FBoneTransform(PelvisIndex, PelvisNew));

	// 2) 다리: 골반이 움직인 만큼 체인을 옮긴 뒤, 발을 원래 높이 + 지면 높이 차로 IK.
	// 자식의 새 컴포넌트 공간 = 자식 * 골반^-1 * 새 골반 (다리 체인은 모두 골반의 자손이다).
	const FTransform PelvisDelta = PelvisOld.Inverse() * PelvisNew;
	const FTransform& ComponentToWorld = Output.AnimInstanceProxy->GetComponentTransform();
#if ENABLE_ANIM_DRAW_DEBUG
	const bool bDraw = knightLegPlacement::CVarDraw.GetValueOnAnyThread() != 0;
#endif

	// 3) 발 고정. 걸음 착지점을 내다보려고 몸의 속도와 회전 속도를 잰다.
	const double ComponentYaw = ComponentToWorld.Rotator().Yaw;
	if (bHasPrevComponent && !bResetFootLock && FootLockDeltaTime > UE_KINDA_SMALL_NUMBER)
	{
		// 걸음 착지점 예측에만 쓰니 짧게 평활한다. 몽타주가 시작·끝나는 프레임에는 몸 회전 속도가 한 프레임만 튀는데(0 -> 90°/s),
		// 몸 중심에서 먼 앞발은 그 한 프레임에 착지점이 수 m 옮겨졌다가 돌아와 발이 깜빡인다.
		FVector RawVelocity = (ComponentToWorld.GetLocation() - PrevComponentLocation) / FootLockDeltaTime;
		RawVelocity.Z = 0.0;
		const double RawYawRate = FRotator::NormalizeAxis(ComponentYaw - PrevComponentYaw) / FootLockDeltaTime;
		const double Blend = MotionSmoothTime > 0.f ? 1.0 - FMath::Exp(-FootLockDeltaTime / MotionSmoothTime) : 1.0;
		ComponentVelocity = FMath::Lerp(ComponentVelocity, RawVelocity, Blend);
		ComponentYawRate = FMath::Lerp(ComponentYawRate, RawYawRate, Blend);
	}
	else
	{
		ComponentVelocity = FVector::ZeroVector;
		ComponentYawRate = 0.0;
	}
	PrevComponentLocation = ComponentToWorld.GetLocation();
	PrevComponentYaw = ComponentYaw;
	bHasPrevComponent = true;

	// 자동 발 딛기를 쓸 수 있는 프레임이면, 너무 끌린 발은 풀지 않고 아래에서 바로 옮겨 딛는다.
	const bool bTurnStep = knightLegPlacement::CVarTurnStep.GetValueOnAnyThread() != 0;
	const bool bCanAutoStep = bEnableAutoStep && bFootLockActive && ComponentVelocity.SizeSquared2D() <= FMath::Square(MaxAutoStepSpeed);
	bAutoStepActive = bCanAutoStep && bTurnStep;

	TArray<FVector, TInlineAllocator<4>> AnimFeetWorld;
	for (FLegPose& Pose : Poses)
	{
		Pose.RootCS = Pose.RootCS * PelvisDelta;
		Pose.JointCS = Pose.JointCS * PelvisDelta;
		Pose.FootCS = Pose.FootCS * PelvisDelta;
		Pose.AnkleCS = Pose.AnkleCS * PelvisDelta;
		AnimFeetWorld.Add(ComponentToWorld.TransformPosition(Pose.FootCS.GetLocation()));
		// 섞인 모든 포즈가 디딘 상태(커브 ≈ 1)일 때만 고정한다. 몽타주 블렌드가 시작되면 바로 풀기 시작해서
		// 발 이동이 포즈 블렌드와 함께 일어나고, 블렌드 중간 자세에서 고정하지 않는다. 공중이거나 꺼져 있으면 푼다.
		const bool bPlanted = bFootLockActive && DownAlpha <= KINDA_SMALL_NUMBER && Output.Curve.Get(Pose.Leg->LockCurve) > 0.99f;
		UpdateFootLockState(*Pose.Leg, bPlanted, AnimFeetWorld.Last(), ComponentToWorld);
	}

	if (bCanAutoStep)
	{
		// 다리 길이 대비 가장 많이 끌린 발부터 걸음을 뗀다. 같이 드는 발은 대각선이어야 몸이 버틴다.
		auto Drift = [&](int32 Index)
		{
			const FknightLegPlacementLeg& Leg = *Poses[Index].Leg;
			return FVector::Dist2D(Leg.LockedLocation, AnimFeetWorld[Index]) / FMath::Max(LegLengthWorld(Leg), 1.0);
		};
		// 몸이 돌고 있으면 TurnStepLookAhead초 뒤의 끌림을 본다. 몸 중심에서 먼 발(흑관 앞발 약 7.5 m)은 끌림이 빨리 커져서,
		// 지금 끌림만 보면 대각선 차례를 기다리는 사이 MaxFootLockStretch를 넘는다. 회전만 내다보고 이동은 보지 않는다
		// (걷기·달리기는 애니메이션이 발을 옮긴다).
		const FQuat LookAheadTurn(FVector::UpVector, FMath::DegreesToRadians(ComponentYawRate * (bTurnStep ? TurnStepLookAhead : 0.f)));
		const FVector Pivot = ComponentToWorld.GetLocation();
		auto PredictedDrift = [&](int32 Index)
		{
			const FknightLegPlacementLeg& Leg = *Poses[Index].Leg;
			const FVector Predicted = Pivot + LookAheadTurn.RotateVector(AnimFeetWorld[Index] - Pivot);
			return FVector::Dist2D(Leg.LockedLocation, Predicted) / FMath::Max(LegLengthWorld(Leg), 1.0);
		};
		// 다리가 닿지 않을 만큼 끌린 발은 풀면 미끄러지니(대기 애니메이션은 발을 들지 않아 다시 잡히지 않는다) 순서를 무시하고 바로 옮긴다.
		// 옮길 수 없는 프레임(다른 발이 모두 떠 있음)에는 고정한 채 다리가 닿는 데까지만 뻗는다.
		auto MustStep = [&](int32 Index) { return bTurnStep && Drift(Index) > MaxFootLockStretch; };
		auto IsDiagonal = [&](int32 A, int32 B)
		{
			const FVector PA = Poses[A].FootCS.GetLocation() - PelvisNew.GetLocation();
			const FVector PB = Poses[B].FootCS.GetLocation() - PelvisNew.GetLocation();
			return PA.X * PB.X < 0.0 && PA.Y * PB.Y < 0.0;
		};
		// 몸이 돌아 고정한 발목이 비틀림 상한 가까이 가면, 거리로는 아직 버틸 만해도 미리 옮겨 딛는다.
		auto IsYawOverLimit = [&](const FknightLegPlacementLeg& Leg)
		{
			return MaxFootLockYaw > 0.f && FMath::Abs(FRotator::NormalizeAxis(Leg.LockedYaw - ComponentYaw)) > MaxFootLockYaw * 0.8;
		};
		TArray<int32, TInlineAllocator<4>> Stepping;
		TArray<int32, TInlineAllocator<4>> Candidates;
		for (int32 Index = 0; Index < Poses.Num(); ++Index)
		{
			const FknightLegPlacementLeg& Leg = *Poses[Index].Leg;
			if (Leg.bStepping)
			{
				Stepping.Add(Index);
			}
			else if (Leg.bLocked && (PredictedDrift(Index) > StepTriggerRatio || Leg.bOverReach || IsYawOverLimit(Leg)))
			{
				Candidates.Add(Index);
			}
		}
		Candidates.Sort([&](int32 A, int32 B) { return PredictedDrift(A) > PredictedDrift(B); });
		for (const int32 Index : Candidates)
		{
			// 강제로 옮겨도 한 발은 땅에 남긴다. 네 발이 다 뜨면 몸이 떠 보인다.
			const bool bForce = MustStep(Index) && Stepping.Num() + 1 < Poses.Num();
			if (!bForce
				&& (Stepping.Num() >= MaxSimultaneousSteps
					|| Stepping.ContainsByPredicate([&](int32 Other) { return !IsDiagonal(Index, Other); })))
			{
				continue;
			}
			FknightLegPlacementLeg& Leg = *Poses[Index].Leg;
			Leg.bStepping = true;
			Leg.StepElapsed = 0.f;
			Leg.StepFrom = Leg.LockedLocation;
			Leg.StepFromYaw = Leg.LockedYaw;
			Stepping.Add(Index);
			UE_CLOG(knightLegPlacement::ShouldLog(), Logknight, Log, TEXT("FootLock %s: step (drift %.2f, predicted %.2f, yaw rate %.0f deg/s)."),
				*Leg.FootBone.BoneName.ToString(), Drift(Index), PredictedDrift(Index), ComponentYawRate);
		}
	}

	for (int32 PoseIndex = 0; PoseIndex < Poses.Num(); ++PoseIndex)
	{
		FLegPose& Pose = Poses[PoseIndex];
		// 목표 = 애니메이션 높이 + 지면 높이 차. 골반이 옮긴 발 높이에는 이미 지면 평면 몫이 들어 있어 기준으로 쓰면 두 번 더해진다.
		const double FloorOffset = bUseSampledFootprint ? Pose.Leg->SoleGroundOffset * WorldToComponent * FloorOffsetScale : Pose.Offset;
		double DesiredFootZ = Pose.AnimFootZ - Pose.GroundSnap + FloorOffset - DownSinkCS;
		if (bDownFit)
		{
			// 바닥 맞춤 중: 발은 몸과 같이 내려가되(들린 발은 들린 채), 접지점이 바닥 아래로 들어가면 바닥까지만 받친다.
			const double MovedFootZ = Pose.FootCS.GetLocation().Z;
			const double MinFootZ = Pose.Leg->Offset * WorldToComponent + Pose.Leg->SoleOffset + Pose.FootAboveContact;
			DesiredFootZ = FMath::Lerp(DesiredFootZ, FMath::Max(MovedFootZ, MinFootZ), static_cast<double>(DownAlpha));
		}
		FTransform RootCS = Pose.RootCS;
		FTransform JointCS = Pose.JointCS;
		FTransform FootCS = Pose.FootCS;

		FVector Effector = FootCS.GetLocation();
		if (bUseSampledFootprint)
		{
			const FTransform& SampledFoot = Output.Pose.GetComponentSpaceTransform(Pose.Foot);
			FootCS.SetRotation(SampledFoot.GetRotation());
			Effector = SampledFoot.GetLocation();
		}
		Effector.Z = DesiredFootZ;

		const FVector UnlockedEffector = Effector;
		double YawCorrection = 0.0;
		ApplyFootLock(*Pose.Leg, AnimFeetWorld[PoseIndex], ComponentToWorld, Effector, YawCorrection);
		if (YawCorrection != 0.0)
		{
			FootCS.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(YawCorrection)) * FootCS.GetRotation());
		}
#if ENABLE_ANIM_DRAW_DEBUG
		if (bDraw && Pose.Leg->LockAlpha > 0.f)
		{
			Output.AnimInstanceProxy->AnimDrawDebugSphere(ComponentToWorld.TransformPosition(Effector), TraceRadius, 8,
				Pose.Leg->bStepping ? FColor::Cyan : Pose.Leg->bLocked ? FColor::Yellow : FColor::Orange, false, -1.f, 2.f);
		}
#endif
		// 발 고정이 끌어 간 발 쪽으로 어깨뼈를 먼저 일부 돌린다. 위팔 하나가 다 꺾지 않고 어깨와 나눠 진다.
		// 다리 체인은 어깨뼈와 함께 옮기되, 발 회전은 고정한 방향을 그대로 쓴다(IK는 끝 뼈 회전을 바꾸지 않는다).
		if ((ShoulderFollow > 0.f || MinShoulderWidth > 0.f) && Pose.Leg->ShoulderBone.IsValidToEvaluate(BoneContainer))
		{
			const FCompactPoseBoneIndex ShoulderIndex = Pose.Leg->ShoulderBone.GetCompactPoseIndex(BoneContainer);
			const FTransform ShoulderOld = Output.Pose.GetComponentSpaceTransform(ShoulderIndex) * PelvisDelta;
			const FVector Pivot = ShoulderOld.GetLocation();
			auto Limited = [](const FQuat& Rotation, double Scale, float MaxDegrees)
			{
				FVector Axis;
				double Angle = 0.0;
				Rotation.ToAxisAndAngle(Axis, Angle);
				Angle = FMath::Min(Angle * Scale, static_cast<double>(FMath::DegreesToRadians(MaxDegrees)));
				return Angle > UE_KINDA_SMALL_NUMBER ? FQuat(Axis, Angle) : FQuat::Identity;
			};
			// 어깨 폭: 애니메이션이 어깨 관절을 가슴 안쪽으로 말아 넣었으면, 모자란 폭만큼 바깥으로 밀어 낼 방향으로 어깨뼈를 돌린다.
			FQuat Widen = FQuat::Identity;
			if (MinShoulderWidth > 0.f && Pose.Leg->ShoulderHalfWidth > UE_KINDA_SMALL_NUMBER && Pose.Leg->ShoulderParentBone.IsValidToEvaluate(BoneContainer))
			{
				const FTransform ParentCS = Output.Pose.GetComponentSpaceTransform(Pose.Leg->ShoulderParentBone.GetCompactPoseIndex(BoneContainer)) * PelvisDelta;
				const FVector RootInParent = ParentCS.InverseTransformPosition(RootCS.GetLocation());
				const double Width = FVector::DotProduct(RootInParent - Pose.Leg->ShoulderMid, Pose.Leg->ShoulderOutward);
				const double Deficit = Pose.Leg->ShoulderHalfWidth * MinShoulderWidth - Width;
				if (Deficit > 0.0)
				{
					const FVector Target = ParentCS.TransformPosition(RootInParent + Pose.Leg->ShoulderOutward * Deficit);
					Widen = Limited(FQuat::FindBetweenVectors(RootCS.GetLocation() - Pivot, Target - Pivot), 1.0, MaxShoulderWidthAngle);
				}
			}
			const FQuat Drag = ShoulderFollow > 0.f
				? Limited(FQuat::FindBetweenVectors(UnlockedEffector - Pivot, Effector - Pivot), ShoulderFollow, MaxShoulderAngle) : FQuat::Identity;
			const FQuat Turn = Drag * Widen;
			if (Turn.GetAngle() > UE_KINDA_SMALL_NUMBER)
			{
				FTransform ShoulderNew = ShoulderOld;
				ShoulderNew.SetRotation(Turn * ShoulderOld.GetRotation());
				const FTransform ShoulderDelta = ShoulderOld.Inverse() * ShoulderNew;
				RootCS = RootCS * ShoulderDelta;
				JointCS = JointCS * ShoulderDelta;
				// 위치만 옮긴다. IK가 아래 마디 길이를 발목-팔꿈치 거리로 재기 때문이다.
				FootCS.SetLocation(ShoulderDelta.TransformPosition(FootCS.GetLocation()));
				OutBoneTransforms.Add(FBoneTransform(ShoulderIndex, ShoulderNew));
			}
		}
		// IK 끝 뼈. 지행 다리면 발굽 관절이고, 발 목표에서 발굽 관절-발 마디(애니메이션 모양, 발 고정이 돌린 만큼 같이 돌림)를 뺀 곳을 노린다.
		// 그러면 발을 붙잡는 보정을 허벅지·정강이가 나눠 지고, 발굽 관절 각도는 애니메이션대로 남는다.
		const bool bAnkle = Pose.Ankle.IsValid();
		FTransform EndCS = FootCS;
		FVector LowerSegment = FVector::ZeroVector;
		if (bAnkle)
		{
			const FQuat YawQuat(FVector::UpVector, FMath::DegreesToRadians(YawCorrection));
			EndCS = Pose.AnkleCS;
			EndCS.SetRotation(YawQuat * EndCS.GetRotation());
			LowerSegment = YawQuat.RotateVector(Pose.FootCS.GetLocation() - Pose.AnkleCS.GetLocation());
			Effector -= LowerSegment;
		}
		const FVector UnlockedEnd = bAnkle ? UnlockedEffector - (Pose.FootCS.GetLocation() - Pose.AnkleCS.GetLocation()) : UnlockedEffector;

		// 다리를 끝까지 펴지 않는다. 애니메이션의 뻗은 길이를 넘는 만큼만, 최대 길이(MaxLegExtension)에 가까워질수록 덜 늘린다.
		// 닿지 못한 만큼은 발이 덜 내려가거나(접지) 몸 쪽으로 끌려온다(고정). 고정된 발은 다음 프레임에 걸음을 뗀다.
		const FVector RootLocation = RootCS.GetLocation();
		const double ChainLength = (JointCS.GetLocation() - RootLocation).Size() + (EndCS.GetLocation() - JointCS.GetLocation()).Size();
		Pose.Leg->bOverReach = false;
		if (MaxLegExtension < 1.f && ChainLength > UE_KINDA_SMALL_NUMBER)
		{
			const double AnimReach = (EndCS.GetLocation() - RootLocation).Size();
			const double MaxReach = FMath::Max(AnimReach, ChainLength * MaxLegExtension);
			const FVector ToEffector = Effector - RootLocation;
			const double Desired = ToEffector.Size();
			if (Desired > AnimReach && Desired > UE_KINDA_SMALL_NUMBER)
			{
				const double Span = MaxReach - AnimReach;
				const double Reach = Span > UE_KINDA_SMALL_NUMBER
					? AnimReach + Span * (1.0 - FMath::Exp(-(Desired - AnimReach) / Span))
					: FMath::Min(Desired, MaxReach);
				Effector = RootLocation + ToEffector * (Reach / Desired);
				// 걸음은 발 고정이 늘린 거리만 줄일 수 있다. 다리가 이미 펴진 자세에서 바닥이 낮아 생긴 모자람(높이 차)까지 세면,
				// 제자리에 서 있어도 딛고 나서 또 모자라 발을 계속 들었다 놓는다(흑관 대기 자세).
				const double UnlockedDesired = (UnlockedEnd - RootLocation).Size();
				Pose.Leg->bOverReach = Pose.Leg->bLocked && Desired - Reach > ChainLength * 0.02
					&& Desired - UnlockedDesired > ChainLength * 0.02;
			}
		}

		// 무릎이 원래 굽은 쪽을 유지하도록, 엉덩이-발 선에서 무릎 쪽으로 밀어 낸 점을 무릎 목표로 쓴다.
		// 애니메이션 다리가 거의 펴져 굽은 쪽이 흐리면 마지막으로 분명했던 방향을 쓴다.
		// bPoleFollowsLockedFoot면 엉덩이-발 선을 실제로 디딜 위치(Effector)로 그어, 고정된 발이 멀리 끌려도 굽는 면이 다리 축을 따라간다.
		const FVector Axis = ((bPoleFollowsLockedFoot ? Effector : EndCS.GetLocation()) - RootLocation).GetSafeNormal();
		const FVector JointOffset = JointCS.GetLocation() - RootLocation;
		const FVector Bend = JointOffset - Axis * FVector::DotProduct(JointOffset, Axis);
		if (Bend.Size() > ChainLength * 0.02)
		{
			Pose.Leg->LastBendDirCS = Bend.GetUnsafeNormal();
		}
		const FVector BendDir = !Pose.Leg->LastBendDirCS.IsNearlyZero() ? Pose.Leg->LastBendDirCS : Bend.GetSafeNormal();
		const FVector JointTarget = JointCS.GetLocation() + BendDir * ChainLength;
		AnimationCore::SolveTwoBoneIK(RootCS, JointCS, EndCS, JointTarget, Effector, false, 1.0, 1.0);

		OutBoneTransforms.Add(FBoneTransform(Pose.Root, RootCS));
		OutBoneTransforms.Add(FBoneTransform(Pose.Joint, JointCS));
		if (bAnkle)
		{
			// 발은 발굽 관절에 붙은 채 따라간다(발 회전은 발 고정이 정한 방향 그대로).
			OutBoneTransforms.Add(FBoneTransform(Pose.Ankle, EndCS));
			FootCS.SetLocation(EndCS.GetLocation() + LowerSegment);
		}
		else
		{
			FootCS = EndCS;
		}
		OutBoneTransforms.Add(FBoneTransform(Pose.Foot, FootCS));
	}
	OutBoneTransforms.Sort(FCompareBoneTransformIndex());
}

bool FAnimNode_knightLegPlacement::ApplyDownFit(FComponentSpacePoseContext& Output, const FTransform& PelvisOld, float FitAlpha, FTransform& InOutPelvis) const
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();
	// 지금까지 옮긴 골반 몫을 몸통 바디에도 반영한다(누워 있는 동안은 지면 높이 차를 쓰지 않아 보통 그대로다).
	const FTransform PelvisDelta = PelvisOld.Inverse() * InOutPelvis;

	// 1) 바디마다 도형의 가장 낮은 점과, 그 점이 지면보다 높은 만큼(컴포넌트 공간).
	struct FLow
	{
		FVector Point;
		double Clearance;
	};
	TArray<FLow, TInlineAllocator<8>> Lows;
	for (const FDownFitBody& Body : DownFitBodies)
	{
		if (!Body.Bone.IsValidToEvaluate(BoneContainer))
		{
			continue;
		}
		const FTransform BoneCS = Output.Pose.GetComponentSpaceTransform(Body.Bone.GetCompactPoseIndex(BoneContainer)) * PelvisDelta;
		FVector Lowest(0.0, 0.0, TNumericLimits<double>::Max());
		for (const FDownFitShape& Shape : Body.Shapes)
		{
			const FTransform ShapeCS = Shape.Local * BoneCS;
			const FVector Center = ShapeCS.GetLocation();
			double Below = Shape.Radius;
			if (Shape.Type == 1)
			{
				Below += FMath::Abs(ShapeCS.GetUnitAxis(EAxis::Z).Z) * Shape.HalfLength;
			}
			else if (Shape.Type == 2)
			{
				Below = FMath::Abs(ShapeCS.GetUnitAxis(EAxis::X).Z) * Shape.HalfExtent.X + FMath::Abs(ShapeCS.GetUnitAxis(EAxis::Y).Z) * Shape.HalfExtent.Y
					+ FMath::Abs(ShapeCS.GetUnitAxis(EAxis::Z).Z) * Shape.HalfExtent.Z;
			}
			if (Center.Z - Below < Lowest.Z)
			{
				Lowest = FVector(Center.X, Center.Y, Center.Z - Below);
			}
		}
		if (Lowest.Z < TNumericLimits<double>::Max())
		{
			Lows.Add({ Lowest, Lowest.Z - (Body.GroundOffset + DownFitClearance) * WorldToComponent });
		}
	}
	if (Lows.IsEmpty())
	{
		return false;
	}

	// 2) 기울기: 아래면 높이를 앞뒤 축에 대해 직선으로 맞추고, 그 기울기만큼 몸을 돌려 지면과 나란히 한다.
	// 몸통 바디는 대개 등뼈를 따라 한 줄이라 좌우 기울기는 정할 수 없다. 가장 먼 두 점을 잇는 수평 축만 쓴다.
	const FVector Pivot = InOutPelvis.GetLocation();
	FQuat Tilt = FQuat::Identity;
	if (Lows.Num() >= 2 && DownFitMaxTilt > 0.f)
	{
		FVector Axis = FVector::ZeroVector;
		double Longest = 0.0;
		for (int32 A = 0; A < Lows.Num(); ++A)
		{
			for (int32 B = A + 1; B < Lows.Num(); ++B)
			{
				const FVector Between = (Lows[B].Point - Lows[A].Point) * FVector(1.0, 1.0, 0.0);
				if (Between.SizeSquared() > Longest)
				{
					Longest = Between.SizeSquared();
					Axis = Between;
				}
			}
		}
		if (Longest > UE_KINDA_SMALL_NUMBER)
		{
			Axis.Normalize();
			double Ss = 0.0, S = 0.0, Sc = 0.0, C = 0.0;
			for (const FLow& Low : Lows)
			{
				const double Along = FVector::DotProduct(Low.Point - Pivot, Axis);
				Ss += Along * Along;
				S += Along;
				Sc += Along * Low.Clearance;
				C += Low.Clearance;
			}
			const double N = Lows.Num();
			const double Det = N * Ss - S * S;
			if (FMath::Abs(Det) > UE_KINDA_SMALL_NUMBER)
			{
				const double Slope = (N * Sc - S * C) / Det;
				const FVector Normal = FVector(-Slope * Axis.X, -Slope * Axis.Y, 1.0).GetSafeNormal();
				FVector RotationAxis;
				double Angle = 0.0;
				FQuat::FindBetweenNormals(Normal, FVector::UpVector).ToAxisAndAngle(RotationAxis, Angle);
				Angle = FMath::Min(Angle, static_cast<double>(FMath::DegreesToRadians(DownFitMaxTilt)));
				if (Angle > UE_KINDA_SMALL_NUMBER)
				{
					Tilt = FQuat(RotationAxis, Angle);
				}
			}
		}
	}

	// 3) 돌린 뒤 가장 낮은 점이 지면에 닿게 내린다(묻혀 있으면 올린다).
	double MinClearance = TNumericLimits<double>::Max();
	for (const FLow& Low : Lows)
	{
		const FVector Turned = Pivot + Tilt.RotateVector(Low.Point - Pivot);
		MinClearance = FMath::Min(MinClearance, Low.Clearance + (Turned.Z - Low.Point.Z));
	}
	const double Shift = -FMath::Clamp(MinClearance, -static_cast<double>(DownFitMaxRaise) * WorldToComponent,
		static_cast<double>(DownFitMaxSink) * WorldToComponent);

	// 4) 다운 커브만큼 섞는다. 쓰러지는 끝과 일어나기 직전에 서서히 붙고 떨어진다.
	InOutPelvis.SetRotation(FQuat::Slerp(FQuat::Identity, Tilt, FitAlpha) * InOutPelvis.GetRotation());
	InOutPelvis.AddToTranslation(FVector(0.0, 0.0, Shift * FitAlpha));
#if ENABLE_ANIM_DRAW_DEBUG
	if (knightLegPlacement::CVarDraw.GetValueOnAnyThread() != 0)
	{
		const FTransform& ComponentToWorld = Output.AnimInstanceProxy->GetComponentTransform();
		for (const FLow& Low : Lows)
		{
			Output.AnimInstanceProxy->AnimDrawDebugSphere(ComponentToWorld.TransformPosition(Low.Point), 25.f, 8, FColor::Magenta, false, -1.f, 2.f);
		}
	}
#endif
	return true;
}
