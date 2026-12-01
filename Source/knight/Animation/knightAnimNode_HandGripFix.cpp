#include "Animation/knightAnimNode_HandGripFix.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "TwoBoneIK.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogKnightHandGrip, Log, All);

namespace knightHandGripFix
{
	static TAutoConsoleVariable<int32> CVarLog(TEXT("knight.Anim.HandGripFix.Log"), 0,
		TEXT("1 = log the Knight Hand Grip Fix wrist values every frame (elbow bend, wrist bend, forearm swing, forearm twist) to find jitter."),
		ECVF_Cheat);

	/** 비틀림 각이 반 바퀴(±180도)에 가까울수록 0으로 줄인다. ±180도를 넘나들 때 부호가 뒤집혀 비틀림 뼈가 튀는 것을 막는다. */
	static float FadeNearHalfTurn(float AngleRad)
	{
		return AngleRad * (1.f - FMath::SmoothStep(FMath::DegreesToRadians(120.f), PI, FMath::Abs(AngleRad)));
	}

	/**
	 * 왼손 IK 앞 노드가 IK 뒤 노드에 넘기는 왼팔 자리(쇄골 기준 손목 XYZ, 팔꿈치 XYZ)와 이번 프레임에 넘겼는지(1).
	 * 두 노드 사이의 왼손 IK가 왼팔을 옮기므로, IK 뒤 노드가 애니메이션의 왼팔로 되돌릴 때 쓴다.
	 */
	static const FName* RawLeftArmCurves()
	{
		static const FName Names[7] = {
			FName(TEXT("KnightGripRaw_WristX")), FName(TEXT("KnightGripRaw_WristY")), FName(TEXT("KnightGripRaw_WristZ")),
			FName(TEXT("KnightGripRaw_ElbowX")), FName(TEXT("KnightGripRaw_ElbowY")), FName(TEXT("KnightGripRaw_ElbowZ")),
			FName(TEXT("KnightGripRaw_Valid")) };
		return Names;
	}

	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("knight.Anim.HandGripFix"), 1,
		TEXT("1 = fix the retargeted hands and wrists (hand rotation offset, grip kept on the hilt, hilt middle grip, forearm twist, wrist straighten, two-handed left hand) in the Knight Hand Grip Fix anim node, 0 = off for A/B comparison."),
		ECVF_Cheat);
}

FAnimNode_knightHandGripFix::FAnimNode_knightHandGripFix()
	: RightHand(TEXT("hand_r"))
	, LeftHand(TEXT("hand_l"))
	, RightForearmTwist(TEXT("lowerarm_twist_01_r"))
	, LeftForearmTwist(TEXT("lowerarm_twist_01_l"))
	, HandleBone(TEXT("weapon_bone_r"))
{
	KeepComponentSpaceBones.Add(FBoneReference(TEXT("weapon_bone_r")));
}

void FAnimNode_knightHandGripFix::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	RightHand.Initialize(RequiredBones);
	LeftHand.Initialize(RequiredBones);
	RightForearmTwist.Initialize(RequiredBones);
	LeftForearmTwist.Initialize(RequiredBones);
	HandleBone.Initialize(RequiredBones);
	for (FBoneReference& Bone : KeepComponentSpaceBones)
	{
		Bone.Initialize(RequiredBones);
	}

	auto BuildFingers = [&](TArray<FknightHandGripFingerChain>& Out, const TCHAR* Side)
	{
		Out.Reset();
		static const TCHAR* Names[] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
		for (const TCHAR* Name : Names)
		{
			FknightHandGripFingerChain Chain;
			for (int32 Joint = 1; Joint <= 3; ++Joint)
			{
				FBoneReference Bone(FName(*FString::Printf(TEXT("%s_%02d_%s"), Name, Joint, Side)));
				Bone.Initialize(RequiredBones);
				Chain.Joints.Add(Bone);
			}
			Out.Add(MoveTemp(Chain));
		}
	};
	BuildFingers(RightFingers, TEXT("r"));
	BuildFingers(LeftFingers, TEXT("l"));
}

bool FAnimNode_knightHandGripFix::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	return knightHandGripFix::CVarEnabled.GetValueOnAnyThread() != 0
		&& (RightHand.IsValidToEvaluate(RequiredBones) || LeftHand.IsValidToEvaluate(RequiredBones));
}

void FAnimNode_knightHandGripFix::PreUpdate(const UAnimInstance* InAnimInstance)
{
	// 가드 정도(애님 인스턴스 변수). 블루프린트 float는 double, C++ float는 float 속성이다.
	GuardBlend = 0.f;
	if (InAnimInstance && !GuardBlendVariableName.IsNone())
	{
		if (const FDoubleProperty* const DoubleProperty = FindFProperty<FDoubleProperty>(InAnimInstance->GetClass(), GuardBlendVariableName))
		{
			GuardBlend = FMath::Clamp((float)DoubleProperty->GetPropertyValue_InContainer(InAnimInstance), 0.f, 1.f);
		}
		else if (const FFloatProperty* const FloatProperty = FindFProperty<FFloatProperty>(InAnimInstance->GetClass(), GuardBlendVariableName))
		{
			GuardBlend = FMath::Clamp(FloatProperty->GetPropertyValue_InContainer(InAnimInstance), 0.f, 1.f);
		}
	}

	// 짧게 놓는 구간: 지금 몽타주의 손 놓기 커브가 '놓기'인데 ShortReleaseIgnoreTime 안에 '잡기'로 돌아오는지 미리 본다.
	bHoldShortRelease = false;
	if (InAnimInstance && ShortReleaseIgnoreTime > 0.f && !GripOffCurveName.IsNone())
	{
		const FAnimMontageInstance* const Instance = InAnimInstance->GetActiveMontageInstance();
		const UAnimMontage* const Montage = Instance ? Instance->Montage.Get() : nullptr;
		if (Montage && !Montage->SlotAnimTracks.IsEmpty())
		{
			const FAnimTrack& Track = Montage->SlotAnimTracks[0].AnimTrack;
			auto CurveAt = [&Track, this](float TrackTime) -> float
			{
				const FAnimSegment* const Segment = Track.GetSegmentAtTime(TrackTime);
				const UAnimSequenceBase* const Anim = Segment ? Segment->GetAnimReference().Get() : nullptr;
				return Anim ? Anim->EvaluateCurveData(GripOffCurveName, FAnimExtractContext((double)Segment->ConvertTrackPosToAnimPos(TrackTime))) : 0.f;
			};
			const float Position = Instance->GetPosition();
			if (CurveAt(Position) >= 0.5f)
			{
				const float Rate = FMath::Max(FMath::Abs(Instance->GetPlayRate() * Montage->RateScale), 0.01f);
				const float Ahead = ShortReleaseIgnoreTime * Rate;
				constexpr int32 Steps = 8;
				for (int32 Step = 1; Step <= Steps; ++Step)
				{
					const float Time = Position + Ahead * Step / Steps;
					if (Time > Montage->GetPlayLength())
					{
						break;
					}
					if (CurveAt(Time) < 0.5f)
					{
						bHoldShortRelease = true;
						break;
					}
				}
			}
		}
	}

	// 손 소켓에 붙은 무기 메시를 찾아 손잡이 위·아래 끝을 칼 뼈 기준으로 구한다(게임 스레드).
	bHiltValid = false;
	bBladeValid = false;
	const USkeletalMeshComponent* const SkelMesh = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	const USkeletalMeshSocket* const Socket = SkelMesh ? SkelMesh->GetSocketByName(WeaponSocket) : nullptr;
	if (!Socket || Socket->BoneName != HandleBone.BoneName)
	{
		return;
	}
	for (const TObjectPtr<USceneComponent>& Child : SkelMesh->GetAttachChildren())
	{
		const UMeshComponent* const Weapon = Cast<UMeshComponent>(Child.Get());
		if (!Weapon || Weapon->GetAttachSocketName() != WeaponSocket || !Weapon->ComponentHasTag(WeaponComponentTag))
		{
			continue;
		}
		const UObject* Asset = nullptr;
		if (const UStaticMeshComponent* const StaticMesh = Cast<UStaticMeshComponent>(Weapon))
		{
			Asset = StaticMesh->GetStaticMesh();
		}
		else if (const USkinnedMeshComponent* const Skinned = Cast<USkinnedMeshComponent>(Weapon))
		{
			Asset = Skinned->GetSkinnedAsset();
		}
		const FknightWeaponHilt* Hilt = &DefaultHilt;
		for (const FknightWeaponHilt& Entry : WeaponHilts)
		{
			if (Entry.Mesh && Entry.Mesh == Asset)
			{
				Hilt = &Entry;
				break;
			}
		}
		// 무기 메시 → 소켓(워크벤치 위치·회전) → 칼 뼈.
		const FTransform MeshInBone = Weapon->GetRelativeTransform() * Socket->GetSocketLocalTransform();
		HiltTop = MeshInBone.TransformPosition(FVector(0.f, 0.f, Hilt->Top));
		HiltBottom = MeshInBone.TransformPosition(FVector(0.f, 0.f, Hilt->Bottom));
		bHiltValid = FVector::DistSquared(HiltTop, HiltBottom) > 1.f;

		// 칼날(가드 아래팔 받치기): 메시 Z = 칼끝 방향, 메시 Y = 칼날 면 방향(무기 메시 모두 날 폭이 X, 두께가 Y).
		BladeOrigin = MeshInBone.GetLocation();
		BladeAxis = MeshInBone.TransformVectorNoScale(FVector::UpVector).GetSafeNormal();
		BladeNormal = MeshInBone.TransformVectorNoScale(FVector::RightVector).GetSafeNormal();
		BladeHalfThickness = Hilt->BladeHalfThickness;
		if (BladeHalfThickness < 0.f)
		{
			FBox Box(ForceInit);
			if (const UStaticMesh* const StaticAsset = Cast<UStaticMesh>(Asset))
			{
				Box = StaticAsset->GetBoundingBox();
			}
			else if (const USkeletalMesh* const SkeletalAsset = Cast<USkeletalMesh>(Asset))
			{
				Box = SkeletalAsset->GetBounds().GetBox();
			}
			BladeHalfThickness = Box.IsValid
				? (float)(FMath::Max(FMath::Abs(Box.Min.Y), FMath::Abs(Box.Max.Y)) * FMath::Abs(MeshInBone.GetScale3D().Y)) : 0.f;
		}
		bBladeValid = !BladeAxis.IsNearlyZero() && !BladeNormal.IsNearlyZero();
		return;
	}
}

void FAnimNode_knightHandGripFix::UpdateInternal(const FAnimationUpdateContext& Context)
{
	FAnimNode_SkeletalControlBase::UpdateInternal(Context);
	CachedDeltaTime = Context.GetDeltaTime();
	const float Target = bTwoHanded ? 1.f : 0.f;
	TwoHandAlpha = TwoHandBlendTime > KINDA_SMALL_NUMBER
		? FMath::FInterpConstantTo(TwoHandAlpha, Target, Context.GetDeltaTime(), 1.f / TwoHandBlendTime)
		: Target;
}

void FAnimNode_knightHandGripFix::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();

	// 손가락 마디들의 가운데.
	auto FingerCenter = [&](const TArray<FknightHandGripFingerChain>& Fingers, TFunctionRef<FVector(FCompactPoseBoneIndex)> GetLocation, FVector& Out) -> bool
	{
		FVector Sum = FVector::ZeroVector;
		int32 Count = 0;
		for (const FknightHandGripFingerChain& Chain : Fingers)
		{
			for (const FBoneReference& Joint : Chain.Joints)
			{
				if (Joint.IsValidToEvaluate(BoneContainer))
				{
					Sum += GetLocation(Joint.GetCompactPoseIndex(BoneContainer));
					++Count;
				}
			}
		}
		if (Count == 0)
		{
			return false;
		}
		Out = Sum / Count;
		return true;
	};

	// 손잡이 축(컴포넌트 공간): 손잡이 아래 끝에서 칼끝 쪽 방향. 무기 손잡이 구간을 모르면 칼 뼈 자리·HandleAxis, 길이 0.
	auto HiltLine = [&](const FTransform& Handle, FVector& Origin, FVector& Dir, float& Length) -> bool
	{
		if (bHiltValid)
		{
			Origin = Handle.TransformPosition(HiltBottom);
			const FVector Top = Handle.TransformPosition(HiltTop);
			Length = FVector::Dist(Origin, Top);
			Dir = (Top - Origin) / Length;
			return true;
		}
		Origin = Handle.GetLocation();
		Dir = Handle.GetRotation().RotateVector(HandleAxis).GetSafeNormal();
		Length = 0.f;
		return !Dir.IsNearlyZero();
	};

	// ---------------------------------------------------------------------------------------------
	// IK 뒤 노드: 왼손 손목 펴기, 양손 자세 왼손 자리·손가락.
	// 여러 단계가 같은 뼈를 고치므로 고친 뼈만 Modified에 두고, 나머지는 원래 부모 기준 자리를 유지한 채로 계산한다.
	// ---------------------------------------------------------------------------------------------
	if (bAfterHandIK)
	{
		TMap<int32, FTransform> Modified;
		auto OldCS = [&](FCompactPoseBoneIndex Index) { return Output.Pose.GetComponentSpaceTransform(Index); };
		TFunction<bool(FCompactPoseBoneIndex, FTransform&)> Resolve;
		Resolve = [&](FCompactPoseBoneIndex Index, FTransform& Out) -> bool
		{
			if (const FTransform* Found = Modified.Find(Index.GetInt()))
			{
				Out = *Found;
				return true;
			}
			const FCompactPoseBoneIndex ParentIndex = BoneContainer.GetParentBoneIndex(Index);
			FTransform ParentNew;
			if (ParentIndex.GetInt() == INDEX_NONE || !Resolve(ParentIndex, ParentNew))
			{
				Out = OldCS(Index);
				return false;
			}
			Out = OldCS(Index).GetRelativeTransform(OldCS(ParentIndex)) * ParentNew;
			return true;
		};
		auto GetCS = [&](FCompactPoseBoneIndex Index)
		{
			FTransform Result;
			Resolve(Index, Result);
			return Result;
		};
		auto GetLocation = [&](FCompactPoseBoneIndex Index) { return GetCS(Index).GetLocation(); };

		// 손을 Target 자리·HandRotation 회전으로 두고 위팔·아래팔을 2본 IK로 맞춘다(팔꿈치 굽힘 방향은 그대로).
		auto SolveArm = [&](FCompactPoseBoneIndex HandIndex, const FVector& Target, const FQuat& HandRotation)
		{
			const FCompactPoseBoneIndex ForearmIndex = BoneContainer.GetParentBoneIndex(HandIndex);
			const FCompactPoseBoneIndex UpperIndex = ForearmIndex.GetInt() != INDEX_NONE ? BoneContainer.GetParentBoneIndex(ForearmIndex) : FCompactPoseBoneIndex(INDEX_NONE);
			if (UpperIndex.GetInt() == INDEX_NONE)
			{
				return;
			}
			FTransform Upper = GetCS(UpperIndex);
			FTransform Forearm = GetCS(ForearmIndex);
			FTransform Hand = GetCS(HandIndex);
			const FVector Shoulder = Upper.GetLocation();
			const FVector Elbow = Forearm.GetLocation();
			const FVector Wrist = Hand.GetLocation();
			const FVector Pole = Elbow + (Elbow - (Shoulder + Wrist) * 0.5f);
			FVector NewElbow;
			FVector NewWrist;
			AnimationCore::SolveTwoBoneIK(Shoulder, Elbow, Wrist, Pole, Target, NewElbow, NewWrist,
				FVector::Dist(Shoulder, Elbow), FVector::Dist(Elbow, Wrist), false, 1.f, 1.f);
			Upper.SetRotation((FQuat::FindBetweenNormals((Elbow - Shoulder).GetSafeNormal(), (NewElbow - Shoulder).GetSafeNormal()) * Upper.GetRotation()).GetNormalized());
			Forearm.SetRotation((FQuat::FindBetweenNormals((Wrist - Elbow).GetSafeNormal(), (NewWrist - NewElbow).GetSafeNormal()) * Forearm.GetRotation()).GetNormalized());
			Forearm.SetLocation(NewElbow);
			Hand.SetRotation(HandRotation);
			Hand.SetLocation(NewWrist);
			Modified.Add(UpperIndex.GetInt(), Upper);
			Modified.Add(ForearmIndex.GetInt(), Forearm);
			Modified.Add(HandIndex.GetInt(), Hand);
		};

		FVector HiltOrigin = FVector::ZeroVector;
		FVector HiltDir = FVector::ZeroVector;
		float HiltLength = 0.f;
		const bool bUseHandle = HandleBone.IsValidToEvaluate(BoneContainer)
			&& HiltLine(OldCS(HandleBone.GetCompactPoseIndex(BoneContainer)), HiltOrigin, HiltDir, HiltLength);

		// 왼손이 손잡이를 쥔 정도: 한 손으로 휘두르는 구간(GripOffCurveName 커브)에서는 놓는다.
		float GripOff = GripOffCurveName.IsNone() ? 0.f : FMath::Clamp(Output.Curve.Get(GripOffCurveName), 0.f, 1.f);
		// 쥐고 있는 중이면 곧 다시 잡을 짧은 '놓기'는 건너뛴다(ShortReleaseIgnoreTime). 이미 놓았으면 커브대로 다시 잡는다.
		if (bHoldShortRelease && GripOnAlpha > 0.5f)
		{
			GripOff = 0.f;
		}
		// 다시 잡을 때(쥔 정도가 올라갈 때)는 손이 떨어진 거리만큼 천천히(GripOnBlendTime까지) 옮겨, 손이 칼로 순간이동하지 않게 한다.
		const float GripOnTarget = 1.f - GripOff;
		float GripBlendTime = GripOffBlendTime;
		if (GripOnTarget > GripOnAlpha && GripOnBlendTime > GripOffBlendTime)
		{
			GripBlendTime = (MaxRegripSpeed > 0.f && RegripDistance >= 0.f)
				? FMath::Clamp(RegripDistance / MaxRegripSpeed, GripOffBlendTime, GripOnBlendTime)
				: GripOnBlendTime;
		}
		GripOnAlpha = GripBlendTime > KINDA_SMALL_NUMBER
			? FMath::FInterpConstantTo(GripOnAlpha, GripOnTarget, CachedDeltaTime, 1.f / GripBlendTime)
			: GripOnTarget;
		const float GripOnEased = bEaseGripBlend ? FMath::SmoothStep(0.f, 1.f, GripOnAlpha) : GripOnAlpha;
		// 가드 중(GuardBlend)에는 왼팔을 들어온 자세(가드용 왼손 IK가 칼날에 둔 왼손) 그대로 둔다.
		const float KeepIncoming = GuardBlend;
		const bool bKeepIncoming = KeepIncoming >= 0.999f;
		const float GripBlend = TwoHandAlpha * GripOnEased;
		const float LeftGripWeight = GripBlend * (1.f - KeepIncoming);
		if (GripBlend <= 0.f)
		{
			// 손잡이를 놓고 있는 동안은 거리를 재지 않는다(다시 잡기 첫 프레임은 GripOnBlendTime으로 천천히 출발).
			RegripDistance = -1.f;
		}

		if (bFixLeftHand && LeftHand.IsValidToEvaluate(BoneContainer))
		{
			const FCompactPoseBoneIndex HandIndex = LeftHand.GetCompactPoseIndex(BoneContainer);
			const FCompactPoseBoneIndex ForearmIndex = BoneContainer.GetParentBoneIndex(HandIndex);
			const FTransform& HandRef = BoneContainer.GetRefPoseTransform(HandIndex);
			const FVector ForearmAxis = HandRef.GetTranslation().GetSafeNormal();
			if (ForearmIndex.GetInt() != INDEX_NONE && !ForearmAxis.IsNearlyZero())
			{
				const FCompactPoseBoneIndex UpperIndex = BoneContainer.GetParentBoneIndex(ForearmIndex);
				const FTransform IncomingHand = GetCS(HandIndex);
				bool bRestored = false;

				// 0. 양손 자세면 왼팔을 왼손 IK 앞 자리(첫 노드가 커브로 넘긴 쇄골 기준 손목·팔꿈치)로 되돌린다.
				//    쥔 자리는 아래 2에서 다시 잡으므로, 손잡이를 놓는 구간(GripOffCurveName)에는 애니메이션의 왼팔이 남는다.
				//    왼손 IK는 손 회전(컴포넌트 공간)을 그대로 두므로 위팔·아래팔 방향과 손목·팔꿈치 자리만 되돌린다.
				if (TwoHandAlpha > 0.f && !bKeepIncoming && UpperIndex.GetInt() != INDEX_NONE)
				{
					const FCompactPoseBoneIndex ClavicleIndex = BoneContainer.GetParentBoneIndex(UpperIndex);
					const FName* RawNames = knightHandGripFix::RawLeftArmCurves();
					if (ClavicleIndex.GetInt() != INDEX_NONE && Output.Curve.Get(RawNames[6]) > 0.5f)
					{
						const FTransform Clavicle = GetCS(ClavicleIndex);
						const FVector RawWrist = Clavicle.TransformPosition(FVector(Output.Curve.Get(RawNames[0]), Output.Curve.Get(RawNames[1]), Output.Curve.Get(RawNames[2])));
						const FVector RawElbow = Clavicle.TransformPosition(FVector(Output.Curve.Get(RawNames[3]), Output.Curve.Get(RawNames[4]), Output.Curve.Get(RawNames[5])));
						FTransform Upper = GetCS(UpperIndex);
						FTransform Forearm = GetCS(ForearmIndex);
						FTransform Hand = GetCS(HandIndex);
						const FVector Shoulder = Upper.GetLocation();
						Upper.SetRotation((FQuat::FindBetweenVectors(Forearm.GetLocation() - Shoulder, RawElbow - Shoulder) * Upper.GetRotation()).GetNormalized());
						Forearm.SetRotation((FQuat::FindBetweenVectors(Hand.GetLocation() - Forearm.GetLocation(), RawWrist - RawElbow) * Forearm.GetRotation()).GetNormalized());
						Forearm.SetLocation(RawElbow);
						Hand.SetLocation(RawWrist);
						Modified.Add(UpperIndex.GetInt(), Upper);
						Modified.Add(ForearmIndex.GetInt(), Forearm);
						Modified.Add(HandIndex.GetInt(), Hand);
						bRestored = true;
					}
				}

				// 1. 왼손 손목 펴기: 손 자리는 그대로, 손이 원하는 아래팔 방향을 실제 아래팔 방향 쪽으로 돌린다(손을 손목에서 돌림).
				FTransform Hand = GetCS(HandIndex);
				FQuat HandRotation = Hand.GetRotation();
				const FVector ForearmDir = (Hand.GetLocation() - GetCS(ForearmIndex).GetLocation()).GetSafeNormal();
				const FVector HandExpects = HandRotation.RotateVector(HandRef.GetRotation().Inverse().RotateVector(ForearmAxis)).GetSafeNormal();
				if (WristStraightenRatio > 0.f && !ForearmDir.IsNearlyZero() && !HandExpects.IsNearlyZero())
				{
					// 손목이 아주 크게 꺾인 순간은 펴는 방향이 불안정해 튀므로 줄이고, MaxForearmSwing을 넘지 않게 한다.
					const float FullAngle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((float)FVector::DotProduct(HandExpects, ForearmDir), -1.f, 1.f)));
					const float Fade = 1.f - FMath::SmoothStep(WristFadeStartAngle, WristFadeEndAngle, FullAngle);
					const float SwingAngle = FMath::Min(FullAngle * WristStraightenRatio, MaxForearmSwing) * Fade;
					const FVector SwingAxis = FVector::CrossProduct(HandExpects, ForearmDir).GetSafeNormal();
					const FQuat TargetWorld = SwingAngle > 0.f && !SwingAxis.IsNearlyZero()
						? FQuat(SwingAxis, FMath::DegreesToRadians(SwingAngle)) : FQuat::Identity;
					// 손 기준 회전으로 바꿔 시간에 따라 부드럽게 따라간다(오른쪽과 같은 이유).
					const FQuat Base = HandRotation;
					const FQuat TargetLocal = (Base.Inverse() * TargetWorld * Base).GetNormalized();
					FQuat& SmoothedLocal = SmoothedSwing[1];
					const float Follow = SwingSmoothingSpeed > 0.f ? 1.f - FMath::Exp(-SwingSmoothingSpeed * CachedDeltaTime) : 1.f;
					SmoothedLocal = FQuat::Slerp(SmoothedLocal, TargetLocal, Follow).GetNormalized();
					HandRotation = (Base * SmoothedLocal).GetNormalized();
				}

				// 2. 양손 자세: 왼손 쥔 자리를 오른손 쥔 자리 바로 아래(폼멜 쪽) 손잡이 축 위에 둔다(원본 애니와 같은 순서).
				//    손잡이가 손바닥을 지나는 방향은 원본 쥔 방향 쪽으로 LeftGripAxisKeep만큼 되돌린다(손잡이 축을 도는 회전은 그대로).
				//    팔은 MaxArmReach까지만 편다. 닿지 않으면 쥔 자리를 폼멜 쪽(HandHalfWidth)까지 내리고,
				//    그래도 모자라면 오른손·칼을 왼쪽 어깨 쪽으로 MaxWeaponPull까지 끌어당긴다.
				FVector RightCenter;
				const FVector GripAxisLocal = LeftGripAxis.GetSafeNormal();
				if (bUseHandle && GripBlend > 0.f && !bKeepIncoming && UpperIndex.GetInt() != INDEX_NONE && !GripAxisLocal.IsNearlyZero()
					&& FingerCenter(RightFingers, GetLocation, RightCenter))
				{
					const FQuat Aligned = (FQuat::FindBetweenNormals(HandRotation.RotateVector(GripAxisLocal), HiltDir) * HandRotation).GetNormalized();
					const FQuat GripRotation = FQuat::Slerp(HandRotation, Aligned, LeftGripAxisKeep).GetNormalized();
					const FVector GripOffset = GripRotation.RotateVector(LeftGripPoint);

					double Preferred = FVector::DotProduct(RightCenter - HiltOrigin, HiltDir) - LeftGripSpacing;
					double Lowest = Preferred;
					if (HiltLength > 0.f)
					{
						Preferred = FMath::Max(Preferred, (double)HandHalfWidth);
						Lowest = HandHalfWidth;
					}
					const FVector Shoulder = GetLocation(UpperIndex);
					const FVector Elbow = GetLocation(ForearmIndex);
					const double Reach = (FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Hand.GetLocation())) * MaxArmReach;
					// 손잡이 축 위 Along 자리를 쥐면 손목 = HiltOrigin + HiltDir * Along - GripOffset.
					// 어깨에서 Reach 안에 드는 Along 구간 [-B - Root, -B + Root]에서 Preferred에 가장 가까운 자리(폼멜 쪽으로만 내린다).
					const FVector Base = HiltOrigin - GripOffset - Shoulder;
					const double B = FVector::DotProduct(Base, HiltDir);
					const double Disc = B * B - (Base.SizeSquared() - Reach * Reach);
					const double Along = Disc >= 0.
						? FMath::Clamp(FMath::Min(Preferred, -B + FMath::Sqrt(Disc)), Lowest, Preferred)
						: FMath::Clamp(-B, Lowest, Preferred);
					FVector WristTarget = HiltOrigin + HiltDir * Along - GripOffset;

					// 그래도 닿지 않으면 모자란 만큼 오른손(칼째)을 왼쪽 어깨 쪽으로 옮긴다. 오른팔도 MaxArmReach까지만 편다
					// (이미 더 펴져 있으면 지금보다 더 펴지 않는다).
					const double Shortfall = FVector::Dist(WristTarget, Shoulder) - Reach;
					double PullLength = 0.;
					if (Shortfall > 0. && MaxWeaponPull > 0.f && RightHand.IsValidToEvaluate(BoneContainer))
					{
						const FCompactPoseBoneIndex RightHandIndex = RightHand.GetCompactPoseIndex(BoneContainer);
						const FCompactPoseBoneIndex RightForearmIndex = BoneContainer.GetParentBoneIndex(RightHandIndex);
						const FCompactPoseBoneIndex RightUpperIndex = RightForearmIndex.GetInt() != INDEX_NONE
							? BoneContainer.GetParentBoneIndex(RightForearmIndex) : FCompactPoseBoneIndex(INDEX_NONE);
						if (RightUpperIndex.GetInt() != INDEX_NONE)
						{
							FVector Pull = (Shoulder - WristTarget).GetSafeNormal() * (FMath::Min(Shortfall, (double)MaxWeaponPull) * LeftGripWeight);
							const FTransform RightHandCS = GetCS(RightHandIndex);
							const FVector RightShoulder = GetLocation(RightUpperIndex);
							const FVector RightElbow = GetLocation(RightForearmIndex);
							const FVector RightWrist = RightHandCS.GetLocation();
							const double RightReach = FMath::Max(
								(FVector::Dist(RightShoulder, RightElbow) + FVector::Dist(RightElbow, RightWrist)) * MaxArmReach,
								FVector::Dist(RightShoulder, RightWrist));
							// |RightWrist + Pull * K - RightShoulder| <= RightReach 인 가장 큰 K(0~1).
							const FVector ToWrist = RightWrist - RightShoulder;
							const double QA = Pull.SizeSquared();
							const double QB = FVector::DotProduct(ToWrist, Pull);
							const double QC = ToWrist.SizeSquared() - RightReach * RightReach;
							if (QA > KINDA_SMALL_NUMBER && QA + 2. * QB + QC > 0.)
							{
								Pull *= FMath::Clamp((-QB + FMath::Sqrt(FMath::Max(QB * QB - QA * QC, 0.))) / QA, 0., 1.);
							}
							if (!Pull.IsNearlyZero())
							{
								SolveArm(RightHandIndex, RightWrist + Pull, RightHandCS.GetRotation());
								HiltOrigin += Pull;
								WristTarget += Pull;
								PullLength = Pull.Size();
							}
						}
					}
					if (knightHandGripFix::CVarLog.GetValueOnAnyThread() != 0)
					{
						UE_LOG(LogKnightHandGrip, Log, TEXT("[HandGrip] L grip: weight %.2f along %.1f preferred %.1f short %.1f pull %.1f"),
							LeftGripWeight, Along, Preferred, Shortfall, PullLength);
					}
					// 다음 프레임 다시 잡는 시간을 정할 거리(애니메이션 손 자리 ~ 쥔 자리).
					RegripDistance = FVector::Dist(Hand.GetLocation(), WristTarget);
					// 쥔 자리와 애니메이션 자리 사이(GripBlend), 그다음 가드로 들어온 자리 쪽(KeepIncoming).
					// 직선 대신 어깨를 중심으로 돌아서 옮긴다(bArcGripBlend): 손이 몸통을 지나가지 않게.
					FVector GripWrist = FMath::Lerp(Hand.GetLocation(), WristTarget, (double)GripBlend);
					const FVector FromShoulder = Hand.GetLocation() - Shoulder;
					const FVector ToShoulder = WristTarget - Shoulder;
					if (bArcGripBlend && GripBlend < 1.f && !FromShoulder.IsNearlyZero() && !ToShoulder.IsNearlyZero())
					{
						const FQuat Turn = FQuat::FindBetweenNormals(FromShoulder.GetSafeNormal(), ToShoulder.GetSafeNormal());
						const FVector Dir = FQuat::Slerp(FQuat::Identity, Turn, GripBlend).RotateVector(FromShoulder.GetSafeNormal());
						GripWrist = Shoulder + Dir * FMath::Lerp(FromShoulder.Size(), ToShoulder.Size(), (double)GripBlend);
					}
					const FQuat GripHand = FQuat::Slerp(HandRotation, GripRotation, GripBlend).GetNormalized();
					SolveArm(HandIndex,
						FMath::Lerp(GripWrist, IncomingHand.GetLocation(), (double)KeepIncoming),
						FQuat::Slerp(GripHand, IncomingHand.GetRotation(), KeepIncoming).GetNormalized());
				}
				else if (bRestored && KeepIncoming > 0.f)
				{
					// 손잡이를 놓은 채 가드로 넘어가는 중: 애니메이션 자리에서 들어온 자리 쪽으로.
					SolveArm(HandIndex,
						FMath::Lerp(Hand.GetLocation(), IncomingHand.GetLocation(), (double)KeepIncoming),
						FQuat::Slerp(HandRotation, IncomingHand.GetRotation(), KeepIncoming).GetNormalized());
				}
				else if (!HandRotation.Equals(Hand.GetRotation()))
				{
					Hand.SetRotation(HandRotation);
					Modified.Add(HandIndex.GetInt(), Hand);
				}

				// 4. 가드 아래팔 받치기: 왼쪽 아래팔 전체를 칼날 면(어깨 쪽)에 붙인다. 팔꿈치는 칼끝 쪽, 손목은 날밑 쪽.
				//    아래팔 장갑은 팔꿈치 쪽이 굵고 손목 쪽이 가늘어서, 아래팔 뼈 축을 팔꿈치는 칼날 가운데 면에서
				//    (칼날 두께 절반 + ForearmRadius), 손목은 (칼날 두께 절반 + WristRadius) 떨어지게 둔다(장갑 겉면이 칼날 면에 나란히 닿는다).
				//    팔꿈치는 칼날 가운데 줄 위(팔꿈치 높이)에서 어깨와 위팔 길이만큼 떨어진 칼끝 쪽 점, 손목은 거기서 날밑 쪽으로 아래팔 길이.
				const float BraceWeight = bGuardForearmBrace && bBladeValid && HandleBone.IsValidToEvaluate(BoneContainer) ? GuardBlend : 0.f;
				if (BraceWeight > 0.f && UpperIndex.GetInt() != INDEX_NONE)
				{
					const FTransform Handle = GetCS(HandleBone.GetCompactPoseIndex(BoneContainer));
					const FVector BladeCenter = Handle.TransformPosition(BladeOrigin);
					const FVector Along = Handle.TransformVectorNoScale(BladeAxis).GetSafeNormal();
					FVector Face = FVector::VectorPlaneProject(Handle.TransformVectorNoScale(BladeNormal), Along).GetSafeNormal();
					FTransform Upper = GetCS(UpperIndex);
					FTransform Forearm = GetCS(ForearmIndex);
					FTransform BraceHand = GetCS(HandIndex);
					const FVector Shoulder = Upper.GetLocation();
					const FVector UpperLocal = Forearm.GetRelativeTransform(Upper).GetTranslation();
					const FVector ForearmLocal = BraceHand.GetRelativeTransform(Forearm).GetTranslation();
					const double UpperLength = FVector::Dist(Shoulder, Forearm.GetLocation());
					const double ForearmLength = FVector::Dist(Forearm.GetLocation(), BraceHand.GetLocation());
					if (!Along.IsNearlyZero() && !Face.IsNearlyZero() && UpperLength > KINDA_SMALL_NUMBER && ForearmLength > KINDA_SMALL_NUMBER)
					{
						// 어깨가 있는 쪽 칼날 면. 어깨가 칼날 면에 거의 붙어 있으면(2cm 안) 지난 쪽을 그대로 쓴다.
						const FVector ToShoulder = Shoulder - BladeCenter;
						const double ShoulderSide = FVector::DotProduct(ToShoulder, Face);
						if (BraceSide == 0.f || FMath::Abs(ShoulderSide) > 2.)
						{
							BraceSide = ShoulderSide >= 0. ? 1.f : -1.f;
						}
						Face *= BraceSide;
						const FVector Across = FVector::CrossProduct(Along, Face);
						const double ElbowLift = BladeHalfThickness + ForearmRadius;
						const double WristLift = BladeHalfThickness + WristRadius;
						const FVector ElbowLine = BladeCenter + Face * ElbowLift;

						// 팔꿈치: 팔꿈치 높이의 선 위에서 어깨와 위팔 길이만큼 떨어진 두 점 중 칼끝 쪽. 위팔이 선에 닿지 않으면 선 쪽으로 편다.
						const double ShoulderAlong = FVector::DotProduct(ToShoulder, Along);
						const double ShoulderHeight = FVector::DotProduct(ToShoulder, Face) - ElbowLift;
						const double ShoulderAcross = FVector::DotProduct(ToShoulder, Across);
						const double Rest = UpperLength * UpperLength - ShoulderHeight * ShoulderHeight - ShoulderAcross * ShoulderAcross;
						const FVector ElbowTarget = Rest >= 0.
							? ElbowLine + Along * (ShoulderAlong + FMath::Sqrt(Rest))
							: Shoulder + (ElbowLine + Along * ShoulderAlong - Shoulder).GetSafeNormal() * UpperLength;

						// 손목: 칼날 가운데 줄 위 손목 높이, 팔꿈치에서 날밑 쪽으로 아래팔 길이.
						// 날밑에 BraceMinWristAlong보다 가까우면 손목을 그 자리에서 몸 쪽으로 띄워 아래팔을 기울인다.
						const FVector ElbowFromCenter = ElbowTarget - BladeCenter;
						const double ElbowAlong = FVector::DotProduct(ElbowFromCenter, Along);
						const double ElbowHeight = FVector::DotProduct(ElbowFromCenter, Face);
						const double WristDrop = ElbowHeight - WristLift;
						const double ElbowAcross = FVector::DotProduct(ElbowFromCenter, Across);
						const double WristAlong = ElbowAlong - FMath::Sqrt(FMath::Max(ForearmLength * ForearmLength - WristDrop * WristDrop - ElbowAcross * ElbowAcross, 0.));
						FVector WristTarget = BladeCenter + Face * WristLift + Along * WristAlong;
						if (bHiltValid)
						{
							const double MinWristAlong = FVector::DotProduct(Handle.TransformPosition(HiltTop) - BladeCenter, Along) + BraceMinWristAlong;
							if (WristAlong < MinWristAlong)
							{
								const double Span = FMath::Clamp(ElbowAlong - MinWristAlong, 0., ForearmLength);
								WristTarget = BladeCenter + Face * ElbowHeight + Along * (ElbowAlong - Span)
									+ Face * FMath::Sqrt(ForearmLength * ForearmLength - Span * Span);
							}
						}
						WristTarget = ElbowTarget + (WristTarget - ElbowTarget).GetSafeNormal() * ForearmLength;
						const FVector BraceForearmDir = (WristTarget - ElbowTarget).GetSafeNormal();
						const FVector BraceUpperDir = (ElbowTarget - Shoulder).GetSafeNormal();

						// 팔꿈치 굽힘 축 = 위팔·아래팔이 이루는 면의 수직(굽는 쪽이 양). 두 뼈 모두 이 축에 맞춰 돌려 팔꿈치가 비틀리지 않게 한다.
						const FVector Hinge = FVector::CrossProduct(BraceForearmDir, -BraceUpperDir).GetSafeNormal();
						if (!BraceForearmDir.IsNearlyZero() && !BraceUpperDir.IsNearlyZero() && !Hinge.IsNearlyZero())
						{
							const FTransform& ForearmRef = BoneContainer.GetRefPoseTransform(ForearmIndex);
							const FVector UpperHingeLocal = ForearmRef.GetRotation().RotateVector(ElbowHingeAxis);
							const FQuat UpperTarget = (FRotationMatrix::MakeFromXY(BraceUpperDir, Hinge).ToQuat()
								* FRotationMatrix::MakeFromXY(UpperLocal, UpperHingeLocal).ToQuat().Inverse()).GetNormalized();
							const FQuat ForearmTarget = (FRotationMatrix::MakeFromXY(BraceForearmDir, Hinge).ToQuat()
								* FRotationMatrix::MakeFromXY(ForearmLocal, ElbowHingeAxis).ToQuat().Inverse()).GetNormalized();
							// 손: 아래팔과 곧은 손(기본 자세의 손목 회전)을 칼날과 나란하게(날밑 쪽) 손목에서 조금 젖힌다.
							// 아래팔이 손목 쪽으로 칼날에 다가가는 만큼(몇 도) 손이 칼날 면을 파고들지 않는다. 손목이 날밑 때문에
							// 몸 쪽으로 기운 때처럼 많이 젖혀야 하면 MaxBraceWristBend까지만 젖힌다.
							constexpr float MaxBraceWristBend = 20.f;
							const FQuat StraightHand = (ForearmTarget * HandRef.GetRotation()).GetNormalized();
							const FQuat ToBlade = FQuat::FindBetweenNormals(BraceForearmDir, -Along);
							const float WristBend = FMath::RadiansToDegrees(ToBlade.GetAngle());
							const FQuat HandBend = WristBend > MaxBraceWristBend ? FQuat::Slerp(FQuat::Identity, ToBlade, MaxBraceWristBend / WristBend) : ToBlade;
							const FQuat HandTarget = (HandBend * StraightHand).GetNormalized();

							// GuardBlend만큼 섞고, 뼈 길이는 그대로 두도록 위팔 → 아래팔 → 손 순서로 자리를 다시 잡는다.
							Upper.SetRotation(FQuat::Slerp(Upper.GetRotation(), UpperTarget, BraceWeight).GetNormalized());
							Forearm.SetRotation(FQuat::Slerp(Forearm.GetRotation(), ForearmTarget, BraceWeight).GetNormalized());
							Forearm.SetLocation(Upper.TransformPosition(UpperLocal));
							BraceHand.SetRotation(FQuat::Slerp(BraceHand.GetRotation(), HandTarget, BraceWeight).GetNormalized());
							BraceHand.SetLocation(Forearm.TransformPosition(ForearmLocal));
							Modified.Add(UpperIndex.GetInt(), Upper);
							Modified.Add(ForearmIndex.GetInt(), Forearm);
							Modified.Add(HandIndex.GetInt(), BraceHand);

							if (knightHandGripFix::CVarLog.GetValueOnAnyThread() != 0)
							{
								UE_LOG(LogKnightHandGrip, Log, TEXT("[HandGrip] L brace: weight %.2f shoulder along %.1f height %.1f elbow along %.1f height %.1f wrist along %.1f height %.1f"),
									BraceWeight, ShoulderAlong, ShoulderHeight, ElbowAlong, ElbowHeight,
									FVector::DotProduct(WristTarget - BladeCenter, Along), FVector::DotProduct(WristTarget - BladeCenter, Face));
							}
						}
					}
				}

				// 아래팔 비틀림: 손이 아래팔 축으로 기본 자세에서 돈 만큼의 일부를 비틀림 뼈에 준다.
				if (ForearmTwistRatio > 0.f && LeftForearmTwist.IsValidToEvaluate(BoneContainer))
				{
					const FCompactPoseBoneIndex TwistIndex = LeftForearmTwist.GetCompactPoseIndex(BoneContainer);
					if (BoneContainer.GetParentBoneIndex(TwistIndex) == ForearmIndex)
					{
						const FTransform Forearm = GetCS(ForearmIndex);
						FQuat Delta = GetCS(HandIndex).GetRelativeTransform(Forearm).GetRotation() * HandRef.GetRotation().Inverse();
						Delta.EnforceShortestArcWith(FQuat::Identity);
						FTransform TwistLocal = BoneContainer.GetRefPoseTransform(TwistIndex);
						TwistLocal.SetRotation((FQuat(ForearmAxis, knightHandGripFix::FadeNearHalfTurn(Delta.GetTwistAngle(ForearmAxis)) * ForearmTwistRatio) * TwistLocal.GetRotation()).GetNormalized());
						Modified.Add(TwistIndex.GetInt(), TwistLocal * Forearm);
					}
				}
			}
		}

		// 3. 손가락 감기(꽉 쥐기): 세 마디를 FingerCurlWeights 비율로 함께 굽히되, 손가락의 어느 부분도
		//    손잡이 축에 MinFingerDistance보다 가까워지기 직전까지(손잡이에 닿을 때까지) 굽힌다. 굽히는 축 = 마디 X, 음의 방향이 손바닥 쪽.
		//    굽히기만 하고 펴지는 않는다. 애니메이션에서 이미 닿아 있는 손가락은 그대로 둔다.
		auto CurlFingers = [&](const TArray<FknightHandGripFingerChain>& Fingers, float Weight, int32 Slot)
		{
			if (Weight <= 0.f || MaxFingerCurl <= 0.f)
			{
				return;
			}
			auto DistToHandle = [&](const FVector& Point) { return FVector::VectorPlaneProject(Point - HiltOrigin, HiltDir).Size(); };
			auto Turn = [](FTransform& Joint, const FQuat& Rotation, const FVector& Pivot)
			{
				Joint.SetLocation(Pivot + Rotation.RotateVector(Joint.GetLocation() - Pivot));
				Joint.SetRotation((Rotation * Joint.GetRotation()).GetNormalized());
			};
			struct FGripFinger
			{
				FCompactPoseBoneIndex Index[3] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) };
				FTransform Base[3];
			};
			// Curl(도)만큼 굽힌 세 마디와 그때 손끝 자리. 손가락 뼈는 자식 쪽이 -Y다.
			auto Bend = [&](const FGripFinger& Finger, float Curl, FTransform& J0, FTransform& J1, FTransform& J2) -> FVector
			{
				J0 = Finger.Base[0];
				J1 = Finger.Base[1];
				J2 = Finger.Base[2];
				FVector Tip = J2.TransformPosition(FVector(0.f, -FingerTipLength, 0.f));
				const FQuat Q0(J0.GetRotation().GetAxisX(), -FMath::DegreesToRadians(Curl * FingerCurlWeights.X));
				J0.SetRotation((Q0 * J0.GetRotation()).GetNormalized());
				Turn(J1, Q0, J0.GetLocation());
				Turn(J2, Q0, J0.GetLocation());
				Tip = J0.GetLocation() + Q0.RotateVector(Tip - J0.GetLocation());
				const FQuat Q1(J1.GetRotation().GetAxisX(), -FMath::DegreesToRadians(Curl * FingerCurlWeights.Y));
				J1.SetRotation((Q1 * J1.GetRotation()).GetNormalized());
				Turn(J2, Q1, J1.GetLocation());
				Tip = J1.GetLocation() + Q1.RotateVector(Tip - J1.GetLocation());
				const FQuat Q2(J2.GetRotation().GetAxisX(), -FMath::DegreesToRadians(Curl * FingerCurlWeights.Z));
				J2.SetRotation((Q2 * J2.GetRotation()).GetNormalized());
				return J2.GetLocation() + Q2.RotateVector(Tip - J2.GetLocation());
			};

			// 손가락에서 손잡이 축에 가장 가까운 거리(마디 02·03, 손끝, 그 사이 가운데들).
			auto ClosestToHandle = [&](const FTransform& J0, const FTransform& J1, const FTransform& J2, const FVector& Tip)
			{
				const FVector Points[] = { J1.GetLocation(), J2.GetLocation(), Tip,
					(J0.GetLocation() + J1.GetLocation()) * 0.5f, (J1.GetLocation() + J2.GetLocation()) * 0.5f, (J2.GetLocation() + Tip) * 0.5f };
				double Closest = TNumericLimits<double>::Max();
				for (const FVector& Point : Points)
				{
					Closest = FMath::Min(Closest, (double)DistToHandle(Point));
				}
				return Closest;
			};

			const float FingerFollow = FingerSmoothingSpeed > 0.f ? 1.f - FMath::Exp(-FingerSmoothingSpeed * CachedDeltaTime) : 1.f;
			for (int32 FingerIndex = 0; FingerIndex < Fingers.Num() && FingerIndex < 4; ++FingerIndex)
			{
				const FknightHandGripFingerChain& Chain = Fingers[FingerIndex];
				if (Chain.Joints.Num() != 3 || !Chain.Joints[0].IsValidToEvaluate(BoneContainer)
					|| !Chain.Joints[1].IsValidToEvaluate(BoneContainer) || !Chain.Joints[2].IsValidToEvaluate(BoneContainer))
				{
					continue;
				}
				FGripFinger Finger;
				for (int32 K = 0; K < 3; ++K)
				{
					Finger.Index[K] = Chain.Joints[K].GetCompactPoseIndex(BoneContainer);
					Finger.Base[K] = GetCS(Finger.Index[K]);
				}
				FTransform J0;
				FTransform J1;
				FTransform J2;
				// 닿기 직전까지 더 굽힐 각도: 2도씩 찾은 뒤 이분 탐색으로 다듬어 연속으로 바뀌게 한다
				// (2도 계단이면 손과 손잡이 사이가 조금만 바뀌어도 손가락이 떨렸다). 손잡이에서 멀거나 이미 닿아 있으면 0.
				float Safe = 0.f;
				if (DistToHandle(Finger.Base[0].GetLocation()) <= MaxGripDistance)
				{
					FVector Tip = Bend(Finger, 0.f, J0, J1, J2);
					if (ClosestToHandle(J0, J1, J2, Tip) >= MinFingerDistance)
					{
						float Unsafe = -1.f;
						for (float Next = 2.f; Next <= MaxFingerCurl; Next += 2.f)
						{
							Tip = Bend(Finger, Next, J0, J1, J2);
							if (ClosestToHandle(J0, J1, J2, Tip) < MinFingerDistance)
							{
								Unsafe = Next;
								break;
							}
							Safe = Next;
						}
						if (Unsafe > 0.f)
						{
							for (int32 Step = 0; Step < 8; ++Step)
							{
								const float Mid = (Safe + Unsafe) * 0.5f;
								Tip = Bend(Finger, Mid, J0, J1, J2);
								(ClosestToHandle(J0, J1, J2, Tip) < MinFingerDistance ? Unsafe : Safe) = Mid;
							}
						}
					}
				}
				// 시간에 따라 부드럽게(FingerSmoothingSpeed).
				float& Smoothed = SmoothedCurl[Slot][FingerIndex];
				Smoothed = FMath::Lerp(Smoothed, Safe, FingerFollow);
				const float Curl = Smoothed * Weight;
				if (Curl <= 0.01f)
				{
					continue;
				}
				Bend(Finger, Curl, J0, J1, J2);
				Modified.Add(Finger.Index[0].GetInt(), J0);
				Modified.Add(Finger.Index[1].GetInt(), J1);
				Modified.Add(Finger.Index[2].GetInt(), J2);
			}
		};
		if (bUseHandle)
		{
			if (bHiltValid)
			{
				CurlFingers(RightFingers, 1.f, 0);
			}
			if (bFixLeftHand)
			{
				CurlFingers(LeftFingers, LeftGripWeight, 1);
			}
		}

		for (const TPair<int32, FTransform>& Pair : Modified)
		{
			OutBoneTransforms.Add(FBoneTransform(FCompactPoseBoneIndex(Pair.Key), Pair.Value));
		}
		OutBoneTransforms.Sort(FCompareBoneTransformIndex());
		return;
	}

	// ---------------------------------------------------------------------------------------------
	// 왼손 IK 앞 노드: 손 회전 오프셋, 손목 펴기, 칼 뼈(쥔 자리 유지·손잡이 가운데), 아래팔 비틀림.
	// ---------------------------------------------------------------------------------------------
	auto OldLocation = [&](FCompactPoseBoneIndex Index) { return Output.Pose.GetComponentSpaceTransform(Index).GetLocation(); };
	// 왼팔을 고친 뒤 자리(손목·팔꿈치)와 쇄골. IK 뒤 노드에 커브로 넘긴다.
	bool bRawLeftArm = false;
	FVector RawLeftWrist = FVector::ZeroVector;
	FVector RawLeftElbow = FVector::ZeroVector;
	FCompactPoseBoneIndex RawLeftClavicle(INDEX_NONE);
	auto FixArm = [&](const FBoneReference& Hand, const FRotator& Offset, const FBoneReference& Twist, const TArray<FknightHandGripFingerChain>& Fingers, int32 Slot)
	{
		if (!Hand.IsValidToEvaluate(BoneContainer))
		{
			return;
		}
		const FCompactPoseBoneIndex HandIndex = Hand.GetCompactPoseIndex(BoneContainer);
		const FCompactPoseBoneIndex ForearmIndex = BoneContainer.GetParentBoneIndex(HandIndex);
		if (ForearmIndex.GetInt() == INDEX_NONE)
		{
			return;
		}
		const FTransform ForearmOld = Output.Pose.GetComponentSpaceTransform(ForearmIndex);
		const FTransform HandOld = Output.Pose.GetComponentSpaceTransform(HandIndex);
		const FTransform& HandRef = BoneContainer.GetRefPoseTransform(HandIndex);
		// 기본 자세에서 팔꿈치 → 손목 방향(아래팔 기준). 아래팔 축이자 비틀림 축이다.
		const FVector ForearmAxis = HandRef.GetTranslation().GetSafeNormal();
		if (ForearmAxis.IsNearlyZero())
		{
			return;
		}

		// 1. 손 회전 오프셋(리타겟 어긋남). 손 기준으로 오프셋을 먼저 적용한다.
		FTransform HandNew = HandOld;
		HandNew.SetRotation((HandOld.GetRotation() * Offset.Quaternion()).GetNormalized());

		// 2. 손목 펴기: 손 회전은 그대로 두고, 아래팔을 팔꿈치 기준으로 손이 원하는 아래팔 방향 쪽으로 돌린다.
		//    손이 원하는 아래팔 방향 = 지금 손 회전으로 본 기본 자세의 아래팔 방향.
		FTransform ForearmNew = ForearmOld;
		bool bForearmChanged = false;
		const FVector Elbow = ForearmOld.GetLocation();
		const FVector CurrentDir = (HandOld.GetLocation() - Elbow).GetSafeNormal();
		const FCompactPoseBoneIndex UpperIndex = BoneContainer.GetParentBoneIndex(ForearmIndex);
		const FVector UpperDir = UpperIndex.GetInt() != INDEX_NONE
			? Elbow - Output.Pose.GetComponentSpaceTransform(UpperIndex).GetLocation() : FVector::ZeroVector;
		// 팔꿈치 굽힘 각(도). 굽힘 축(아래팔 기준 ElbowHingeAxis)에 수직인 면에 위팔·아래팔 방향을 놓고 잰다. 음수 = 뒤로 꺾임.
		// 두 방향 사이 각(항상 양수)으로는 팔이 거의 펴졌을 때 뒤로 꺾인 것과 조금 굽힌 것을 구분하지 못한다.
		auto SignedElbowBend = [this, &UpperDir, &Elbow](const FQuat& ForearmRotation, const FVector& Wrist, FVector& OutHinge) -> float
		{
			OutHinge = ForearmRotation.RotateVector(ElbowHingeAxis).GetSafeNormal();
			const FVector UpperPlanar = FVector::VectorPlaneProject(UpperDir, OutHinge);
			const FVector ForePlanar = FVector::VectorPlaneProject(Wrist - Elbow, OutHinge);
			if (OutHinge.IsNearlyZero() || UpperPlanar.IsNearlyZero() || ForePlanar.IsNearlyZero())
			{
				return 180.f;
			}
			return FMath::RadiansToDegrees(FMath::Atan2(
				(float)FVector::DotProduct(FVector::CrossProduct(UpperPlanar, ForePlanar), OutHinge), (float)FVector::DotProduct(UpperPlanar, ForePlanar)));
		};
		FVector HingeIn = FVector::ZeroVector;
		const float ElbowBendIn = SignedElbowBend(ForearmOld.GetRotation(), HandOld.GetLocation(), HingeIn);
		// 팔꿈치 각 상태: 첫 프레임이거나 프레임 간격이 이상하면(멈춤·순간 이동) 지금 값으로 맞춘다.
		const bool bElbowReset = !bElbowBendValid[Slot] || CachedDeltaTime <= 0.f || CachedDeltaTime > 0.2f;
		auto FollowAt = [this](float Speed) { return Speed > 0.f ? 1.f - FMath::Exp(-Speed * CachedDeltaTime) : 1.f; };
		float& ElbowBendInSmoothed = SmoothedElbowBendIn[Slot];
		ElbowBendInSmoothed = bElbowReset ? ElbowBendIn : FMath::Lerp(ElbowBendInSmoothed, ElbowBendIn, FollowAt(ElbowSmoothingSpeed));
		float LogWrist = 0.f, LogFactor = 1.f, LogTarget = 0.f, LogSmoothed = 0.f;
		const FVector DesiredDir = HandNew.GetRotation().RotateVector(HandRef.GetRotation().Inverse().RotateVector(ForearmAxis)).GetSafeNormal();
		if (WristStraightenRatio > 0.f && !CurrentDir.IsNearlyZero() && !DesiredDir.IsNearlyZero())
		{
			// 손목이 아주 크게 꺾인 순간(빠른 공격)은 펴는 방향이 불안정해 팔이 튀므로 큰 각도일수록 줄여 0으로 보내고,
			// 아래팔을 MaxForearmSwing보다 많이 돌리지 않는다.
			const float FullAngle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((float)FVector::DotProduct(CurrentDir, DesiredDir), -1.f, 1.f)));
			const float Fade = 1.f - FMath::SmoothStep(WristFadeStartAngle, WristFadeEndAngle, FullAngle);
			float SwingAngle = FMath::Min(FullAngle * WristStraightenRatio, MaxForearmSwing) * Fade;
			const FVector SwingAxis = FVector::CrossProduct(CurrentDir, DesiredDir).GetSafeNormal();
			// 팔이 거의 펴진 동안(팔꿈치 각 MinElbowBend ~ MinElbowBend + ElbowSoftRange)은 목표를 부드럽게 줄여 0으로 보낸다.
			// 펴는 회전이 아래 2-0 팔꿈치 한계와 맞서지 않게 하려는 것이다. 팔꿈치 각은 떨리므로 시간에 따라 따라간 값으로 정한다.
			// (예전에는 부드럽게 한 뒤에도 '팔꿈치 각 - MinElbowBend'로 바로 잘랐는데, 그 한계가 애니메이션의 팔꿈치 떨림을 그대로 따라
			//  펴는 회전이 프레임마다 0~15도를 오갔다.)
			const float ElbowFactor = ElbowSoftRange > 0.f ? FMath::SmoothStep(MinElbowBend, MinElbowBend + ElbowSoftRange, ElbowBendInSmoothed) : 1.f;
			SwingAngle *= ElbowFactor;
			LogWrist = FullAngle;
			LogFactor = ElbowFactor;
			LogTarget = SwingAngle;
			const FQuat TargetWorld = SwingAngle > 0.f && !SwingAxis.IsNearlyZero()
				? FQuat(SwingAxis, FMath::DegreesToRadians(SwingAngle)) : FQuat::Identity;
			// 시간에 따라 부드럽게: 아래팔 기준(아래팔과 함께 도는) 회전으로 바꿔 SwingSmoothingSpeed로 따라간다.
			// 공격처럼 팔이 빠르게 도는 동안 목표가 프레임마다 크게 바뀌어도(한 프레임 10~20도) 손·칼이 꿈틀대지 않게 한다.
			const FQuat ForearmRotation = ForearmOld.GetRotation();
			const FQuat TargetLocal = (ForearmRotation.Inverse() * TargetWorld * ForearmRotation).GetNormalized();
			FQuat& SmoothedLocal = SmoothedSwing[Slot];
			const float Follow = SwingSmoothingSpeed > 0.f ? 1.f - FMath::Exp(-SwingSmoothingSpeed * CachedDeltaTime) : 1.f;
			SmoothedLocal = FQuat::Slerp(SmoothedLocal, TargetLocal, Follow).GetNormalized();
			const FQuat Swing = (ForearmRotation * SmoothedLocal * ForearmRotation.Inverse()).GetNormalized();
			LogSmoothed = FMath::RadiansToDegrees((float)Swing.GetAngle());
			if (!Swing.Equals(FQuat::Identity, 1.e-5f))
			{
				ForearmNew.SetRotation((Swing * ForearmRotation).GetNormalized());
				HandNew.SetLocation(Elbow + Swing.RotateVector(HandOld.GetLocation() - Elbow));
				bForearmChanged = true;
			}
		}

		// 2-0. 팔꿈치 펴짐 한계: 기사 한손 공격 애니메이션(리타겟)은 칼을 내린 마무리 동작에서 오른팔이 거의 펴진 채
		//      팔꿈치가 -8~+13도를 오가며 뒤로 꺾였다 굽혔다 한다(공격 2·3번). 대기로 돌아갈 때 팔꿈치가 떨리던 원인.
		//      굽힘 각 b가 MinElbowBend + ElbowSoftRange보다 작으면 MinElbowBend + ElbowSoftRange * exp((b - MinElbowBend) / ElbowSoftRange - 1)로 바꾼다.
		//      그 각에서 기울기 1로 이어지고 펴질수록 MinElbowBend에 다가가므로 뒤로 꺾이지 않고, 펴진 쪽의 떨림은 작아진다
		//      (MinElbowBend 5, ElbowSoftRange 12이면 -8~+13도 → 5.6~13.3도).
		//      아래팔을 굽힘 축으로 돌리고 손 자리는 따라 옮긴다(손 회전은 그대로).
		//      거의 펴진 구간(MinElbowBend + ElbowSoftRange 아래, MinElbowBend + 2 * ElbowSoftRange까지 줄어듦)에서는 바꾼 각을
		//      ElbowSmoothingSpeed로 따라가고, 각은 MaxElbowSpeed(도/초)보다 빨리 바뀌지 않게 해 휘두를 때 한두 프레임 튀는 팔꿈치를 줄인다.
		float ElbowBendOut = ElbowBendIn;
		if (ElbowSoftRange > 0.f && UpperIndex.GetInt() != INDEX_NONE)
		{
			FVector Hinge = FVector::ZeroVector;
			const float Bend = SignedElbowBend(ForearmNew.GetRotation(), HandNew.GetLocation(), Hinge);
			ElbowBendOut = Bend;
			if (Bend > -90.f && Bend < 179.f)
			{
				const float Knee = MinElbowBend + ElbowSoftRange;
				const float Limited = Bend < Knee ? MinElbowBend + ElbowSoftRange * FMath::Exp((Bend - MinElbowBend) / ElbowSoftRange - 1.f) : Bend;
				float& State = SmoothedElbowBend[Slot];
				if (bElbowReset)
				{
					State = Limited;
				}
				else
				{
					const float NearStraight = 1.f - FMath::SmoothStep(Knee, Knee + ElbowSoftRange, Limited);
					const float Follow = FMath::Lerp(1.f, FollowAt(ElbowSmoothingSpeed), NearStraight);
					float Step = (Limited - State) * Follow;
					if (MaxElbowSpeed > 0.f)
					{
						const float MaxStep = MaxElbowSpeed * CachedDeltaTime;
						Step = FMath::Clamp(Step, -MaxStep, MaxStep);
					}
					State += Step;
				}
				bElbowBendValid[Slot] = true;
				if (!FMath::IsNearlyEqual(State, Bend, 0.01f))
				{
					const FQuat BendBack(Hinge, FMath::DegreesToRadians(State - Bend));
					ForearmNew.SetRotation((BendBack * ForearmNew.GetRotation()).GetNormalized());
					HandNew.SetLocation(Elbow + BendBack.RotateVector(HandNew.GetLocation() - Elbow));
					bForearmChanged = true;
				}
				ElbowBendOut = State;
			}
			else
			{
				bElbowBendValid[Slot] = false;
			}
		}
		if (Slot == 1 && UpperIndex.GetInt() != INDEX_NONE)
		{
			RawLeftClavicle = BoneContainer.GetParentBoneIndex(UpperIndex);
			RawLeftWrist = HandNew.GetLocation();
			RawLeftElbow = Elbow;
			bRawLeftArm = RawLeftClavicle.GetInt() != INDEX_NONE;
		}
		if (knightHandGripFix::CVarLog.GetValueOnAnyThread() != 0)
		{
			UE_LOG(LogKnightHandGrip, Log, TEXT("[HandGrip] %s swing: elbow %.1f wrist %.1f factor %.2f target %.1f smoothed %.1f elbowOut %.1f"),
				Slot == 0 ? TEXT("R") : TEXT("L"), ElbowBendIn, LogWrist, LogFactor, LogTarget, LogSmoothed, ElbowBendOut);
		}
		if (bForearmChanged)
		{
			OutBoneTransforms.Add(FBoneTransform(ForearmIndex, ForearmNew));
		}
		OutBoneTransforms.Add(FBoneTransform(HandIndex, HandNew));

		// 2-1. 손가락 마디 정리: 기본 자세 기준 회전을 크기는 그대로 굽힘 축(X) 하나로 모은다(옆으로 꺾임·비틀림 제거).
		//      회전축이 X에서 60도 넘게 벗어난 만큼은 굽힘으로 세지 않는다. 손바닥 뼈(손의 자식)는 손을 따라간다.
		//      뒤로 젖혀지는 쪽(양의 X)은 없앤다. 마디마다 네 손가락 굽힘을 평균 쪽으로 FingerCurlEvenness만큼 맞춰 한 손가락만 튀어나오지 않게 한다.
		if (FingerHingeCleanup > 0.f)
		{
			struct FCleanJoint
			{
				FCompactPoseBoneIndex Index = FCompactPoseBoneIndex(INDEX_NONE);
				FTransform Local;
				FQuat Ref = FQuat::Identity;
				FVector::FReal Curl = 0.;
			};
			struct FCleanFinger
			{
				FCompactPoseBoneIndex Palm = FCompactPoseBoneIndex(INDEX_NONE);
				FCleanJoint Joints[3];
			};
			TArray<FCleanFinger, TInlineAllocator<4>> Clean;
			for (const FknightHandGripFingerChain& Chain : Fingers)
			{
				bool bValid = Chain.Joints.Num() == 3;
				for (const FBoneReference& Joint : Chain.Joints)
				{
					bValid &= Joint.IsValidToEvaluate(BoneContainer);
				}
				if (!bValid)
				{
					continue;
				}
				FCleanFinger Finger;
				Finger.Palm = BoneContainer.GetParentBoneIndex(Chain.Joints[0].GetCompactPoseIndex(BoneContainer));
				if (Finger.Palm.GetInt() == INDEX_NONE || BoneContainer.GetParentBoneIndex(Finger.Palm) != HandIndex)
				{
					continue;
				}
				FTransform ParentOld = Output.Pose.GetComponentSpaceTransform(Finger.Palm);
				for (int32 K = 0; K < 3; ++K)
				{
					FCleanJoint& Joint = Finger.Joints[K];
					Joint.Index = Chain.Joints[K].GetCompactPoseIndex(BoneContainer);
					const FTransform JointOld = Output.Pose.GetComponentSpaceTransform(Joint.Index);
					Joint.Local = JointOld.GetRelativeTransform(ParentOld);
					Joint.Ref = BoneContainer.GetRefPoseTransform(Joint.Index).GetRotation();
					FQuat Delta = Joint.Ref.Inverse() * Joint.Local.GetRotation();
					Delta.EnforceShortestArcWith(FQuat::Identity);
					FVector Axis;
					FVector::FReal Angle = 0.;
					Delta.ToAxisAndAngle(Axis, Angle);
					Joint.Curl = FMath::Min(0., FMath::Sign(Axis.X) * Angle * FMath::Min(1., FMath::Abs(Axis.X) / 0.5));
					ParentOld = JointOld;
				}
				Clean.Add(Finger);
			}
			if (Clean.Num() > 1 && FingerCurlEvenness > 0.f)
			{
				for (int32 K = 0; K < 3; ++K)
				{
					FVector::FReal Mean = 0.;
					for (const FCleanFinger& Finger : Clean)
					{
						Mean += Finger.Joints[K].Curl;
					}
					Mean /= Clean.Num();
					for (FCleanFinger& Finger : Clean)
					{
						Finger.Joints[K].Curl = FMath::Lerp(Finger.Joints[K].Curl, Mean, (FVector::FReal)FingerCurlEvenness);
					}
				}
			}
			for (FCleanFinger& Finger : Clean)
			{
				FTransform ParentNew = Output.Pose.GetComponentSpaceTransform(Finger.Palm).GetRelativeTransform(HandOld) * HandNew;
				for (FCleanJoint& Joint : Finger.Joints)
				{
					const FQuat Hinge = Joint.Ref * FQuat(FVector::XAxisVector, Joint.Curl);
					Joint.Local.SetRotation(FQuat::Slerp(Joint.Local.GetRotation(), Hinge, FingerHingeCleanup).GetNormalized());
					const FTransform JointNew = Joint.Local * ParentNew;
					OutBoneTransforms.Add(FBoneTransform(Joint.Index, JointNew));
					ParentNew = JointNew;
				}
			}
		}

		// 3. 칼 뼈: 방향은 애니메이션 그대로.
		//    손잡이 뼈는 쥔 자리(손가락들 가운데에서 가장 가까운 손잡이 축 위 점)가 손과 함께 움직이도록 옮기고,
		//    손잡이 가운데 쥐기면 그 자리에 손잡이 가운데(양손이면 왼손 자리를 남긴 곳)가 오도록 축을 따라 더 옮긴다.
		//    그 밖의 뼈나 쥔 자리를 못 구하면 손이 옮겨간 만큼만 옮긴다.
		const FVector HandMove = HandNew.GetLocation() - HandOld.GetLocation();
		const FCompactPoseBoneIndex HandleIndex = HandleBone.IsValidToEvaluate(BoneContainer) ? HandleBone.GetCompactPoseIndex(BoneContainer) : FCompactPoseBoneIndex(INDEX_NONE);
		for (const FBoneReference& Bone : KeepComponentSpaceBones)
		{
			if (Bone.IsValidToEvaluate(BoneContainer))
			{
				const FCompactPoseBoneIndex Index = Bone.GetCompactPoseIndex(BoneContainer);
				if (BoneContainer.GetParentBoneIndex(Index) == HandIndex)
				{
					FTransform Kept = Output.Pose.GetComponentSpaceTransform(Index);
					FVector Move = HandMove;
					FVector Origin = FVector::ZeroVector;
					FVector Dir = FVector::ZeroVector;
					float Length = 0.f;
					FVector Center = FVector::ZeroVector;
					// 무기를 들었으면 손바닥 고정점(RightGripPoint), 아니면 손가락 가운데에서 가장 가까운 손잡이 축 위 점.
					const bool bUsePalmPoint = bHiltValid;
					if (bKeepGripOnHandle && Index == HandleIndex && HiltLine(Kept, Origin, Dir, Length)
						&& (bUsePalmPoint || FingerCenter(Fingers, OldLocation, Center)))
					{
						const FVector PalmOld = bUsePalmPoint ? HandOld.TransformPosition(RightGripPoint) : Center;
						const float GripAlong = FVector::DotProduct(PalmOld - Origin, Dir);
						const FVector Grip = Origin + Dir * GripAlong;
						// 손잡이 축 위 Grip 점이 손을 돌린 뒤의 손바닥 점(고정점이면 그 점, 아니면 Grip이 손과 함께 옮겨간 자리)에 오게 한다.
						const FVector PalmNew = HandNew.TransformPosition(HandOld.InverseTransformPosition(bUsePalmPoint ? PalmOld : Grip));
						Move = PalmNew - Grip;
						if (bSlideGripToHiltMiddle && Length > 2.f * HandHalfWidth)
						{
							const float Middle = Length * 0.5f;
							// 양손: 오른손(위)·왼손(아래, LeftGripSpacing) 한 쌍의 가운데를 손잡이 가운데에 둔다.
							// 손잡이가 짧으면 두 손이 손잡이 안에 들도록 맞춘다.
							const float Lowest = HandHalfWidth + LeftGripSpacing;
							const float Highest = Length - HandHalfWidth;
							const float TwoHanded = Lowest <= Highest
								? FMath::Clamp(Middle + LeftGripSpacing * 0.5f, Lowest, Highest)
								: (Lowest + Highest) * 0.5f;
							const float TargetAlong = FMath::Lerp(Middle, TwoHanded, TwoHandAlpha);
							Move += Dir * (GripAlong - TargetAlong);
						}
					}
					Kept.AddToTranslation(Move);
					OutBoneTransforms.Add(FBoneTransform(Index, Kept));
				}
			}
		}

		// 4. 아래팔 비틀림: 손이 아래팔 축으로 기본 자세에서 돈 만큼의 일부를 비틀림 뼈에 준다(새 아래팔 기준).
		if (ForearmTwistRatio > 0.f && Twist.IsValidToEvaluate(BoneContainer))
		{
			const FCompactPoseBoneIndex TwistIndex = Twist.GetCompactPoseIndex(BoneContainer);
			if (BoneContainer.GetParentBoneIndex(TwistIndex) == ForearmIndex)
			{
				const FQuat HandLocal = HandNew.GetRelativeTransform(ForearmNew).GetRotation();
				FQuat Delta = HandLocal * HandRef.GetRotation().Inverse();
				Delta.EnforceShortestArcWith(FQuat::Identity);
				// 비틀림도 시간에 따라 부드럽게(손목 펴기의 두 배 빠르기). 반 바퀴 근처에서는 0으로 줄여 두었으므로 값이 이어진다.
				const float RawTwist = Delta.GetTwistAngle(ForearmAxis);
				const float TwistFollow = SwingSmoothingSpeed > 0.f ? 1.f - FMath::Exp(-2.f * SwingSmoothingSpeed * CachedDeltaTime) : 1.f;
				float& SmoothedTwistAngle = SmoothedTwist[Slot];
				SmoothedTwistAngle = FMath::Lerp(SmoothedTwistAngle, knightHandGripFix::FadeNearHalfTurn(RawTwist), TwistFollow);
				const float TwistAngle = SmoothedTwistAngle;
				if (knightHandGripFix::CVarLog.GetValueOnAnyThread() != 0)
				{
					UE_LOG(LogKnightHandGrip, Log, TEXT("[HandGrip] %s twist: raw %.1f applied %.1f"),
						Slot == 0 ? TEXT("R") : TEXT("L"), FMath::RadiansToDegrees(RawTwist), FMath::RadiansToDegrees(TwistAngle * ForearmTwistRatio));
				}
				FTransform TwistLocal = Output.Pose.GetComponentSpaceTransform(TwistIndex).GetRelativeTransform(ForearmOld);
				TwistLocal.SetRotation((FQuat(ForearmAxis, TwistAngle * ForearmTwistRatio) * TwistLocal.GetRotation()).GetNormalized());
				OutBoneTransforms.Add(FBoneTransform(TwistIndex, TwistLocal * ForearmNew));
			}
		}
	};
	if (bFixRightHand)
	{
		FixArm(RightHand, RightHandOffset, RightForearmTwist, RightFingers, 0);
	}
	if (bFixLeftHand)
	{
		FixArm(LeftHand, LeftHandOffset, LeftForearmTwist, LeftFingers, 1);
	}

	// 왼손 IK 뒤 노드가 왼팔을 IK 앞 자리로 되돌릴 수 있게, 고친 왼팔의 손목·팔꿈치 자리(쇄골 기준)를 커브로 넘긴다.
	if (bRawLeftArm)
	{
		const FTransform Clavicle = Output.Pose.GetComponentSpaceTransform(RawLeftClavicle);
		const FVector Wrist = Clavicle.InverseTransformPosition(RawLeftWrist);
		const FVector ElbowInClavicle = Clavicle.InverseTransformPosition(RawLeftElbow);
		const FName* RawNames = knightHandGripFix::RawLeftArmCurves();
		Output.Curve.Set(RawNames[0], (float)Wrist.X);
		Output.Curve.Set(RawNames[1], (float)Wrist.Y);
		Output.Curve.Set(RawNames[2], (float)Wrist.Z);
		Output.Curve.Set(RawNames[3], (float)ElbowInClavicle.X);
		Output.Curve.Set(RawNames[4], (float)ElbowInClavicle.Y);
		Output.Curve.Set(RawNames[5], (float)ElbowInClavicle.Z);
		Output.Curve.Set(RawNames[6], 1.f);
	}

	OutBoneTransforms.Sort(FCompareBoneTransformIndex());
}
