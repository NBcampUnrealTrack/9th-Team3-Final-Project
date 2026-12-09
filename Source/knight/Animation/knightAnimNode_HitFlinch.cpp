#include "Animation/knightAnimNode_HitFlinch.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Monster/knightMonsterCharacterBase.h"

namespace knightHitFlinch
{
	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("knight.Anim.HitFlinch"), 1,
		TEXT("1 = monsters flinch toward the hit side on every hit (knight Hit Flinch anim node), 0 = off."),
		ECVF_Cheat);
}

void FAnimNode_knightHitFlinch::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);
	Source.Initialize(Context);
	Sequence = nullptr;
	Alpha = 0.f;
	PunchBone = NAME_None;
	PunchNow = 0.f;
}

void FAnimNode_knightHitFlinch::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
}

void FAnimNode_knightHitFlinch::PreUpdate(const UAnimInstance* InAnimInstance)
{
	const USkeletalMeshComponent* const Mesh = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	const AknightMonsterCharacterBase* const Monster = Mesh ? Cast<AknightMonsterCharacterBase>(Mesh->GetOwner()) : nullptr;
	if (!Monster)
	{
		return;
	}
	const FknightHitFlinchState& State = Monster->GetHitFlinch();
	if (State.PunchCount != PunchSeenCount)
	{
		PunchSeenCount = State.PunchCount;
		PunchBone = State.PunchBone;
		PunchAxis = State.PunchAxis;
		PunchAngle = State.PunchAngle;
		PunchDuration = FMath::Max(State.PunchDuration, 0.05f);
		PunchParentShare = State.PunchParentShare;
		PunchTime = 0.f;
	}
	if (State.Count == SeenCount)
	{
		return;
	}
	SeenCount = State.Count;
	Sequence = State.Sequence;
	PreservedBone = State.PreservedBone;
	Strength = State.Strength;
	PlayRate = State.PlayRate;
	BlendIn = State.BlendIn;
	BlendOut = State.BlendOut;
	Time = 0.f;
}

void FAnimNode_knightHitFlinch::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	Source.Update(Context);
	PunchNow = 0.f;
	if (!PunchBone.IsNone())
	{
		PunchTime += Context.GetDeltaTime();
		const float T = PunchTime / PunchDuration;
		if (T >= 1.f)
		{
			PunchBone = NAME_None;
		}
		else
		{
			// 맞는 순간 빠르게 젖혀지고(앞 20%), 그 뒤 살짝 되튀며 원래 자세로 가라앉는다.
			constexpr float Peak = 0.2f;
			const float Weight = T < Peak ? FMath::Sin(HALF_PI * T / Peak)
				: FMath::Exp(-4.f * (T - Peak)) * FMath::Cos(2.f * PI * 1.1f * (T - Peak)) * (1.f - T) / (1.f - Peak);
			PunchNow = PunchAngle * Weight;
		}
	}
	Alpha = 0.f;
	if (!Sequence)
	{
		return;
	}
	Time += Context.GetDeltaTime() * PlayRate;
	const float Length = Sequence->GetPlayLength();
	if (Time >= Length)
	{
		Sequence = nullptr;
		return;
	}
	const float In = BlendIn > 0.f ? FMath::Min(1.f, Time / BlendIn) : 1.f;
	const float Out = BlendOut > 0.f ? FMath::Min(1.f, (Length - Time) / BlendOut) : 1.f;
	Alpha = Strength * In * Out;
}

void FAnimNode_knightHitFlinch::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);
	if (knightHitFlinch::CVarEnabled.GetValueOnAnyThread() == 0)
	{
		return;
	}
	ApplyBonePunch(Output);
	if (!Sequence || Alpha <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	FPoseContext HitPose(Output);
	FPoseContext BasePose(Output);
	FAnimationPoseData HitData(HitPose);
	FAnimationPoseData BaseData(BasePose);
	Sequence->GetAnimationPose(HitData, FAnimExtractContext(static_cast<double>(Time)));
	Sequence->GetAnimationPose(BaseData, FAnimExtractContext(0.0));

	// 루트(이동)는 그대로 두고, 피격 애니메이션의 커브(발 고정 등)도 더하지 않는다. 몸의 움찔만 얹는다.
	const FCompactPoseBoneIndex RootIndex(0);
	HitPose.Pose[RootIndex] = BasePose.Pose[RootIndex];
	// 반사 음파에 움찔하는 중에도 발사 소켓의 컴포넌트 공간 위치·방향은 원래 공격 포즈를 따른다.
	if (!PreservedBone.IsNone())
	{
		const FBoneContainer& Bones = HitPose.Pose.GetBoneContainer();
		const int32 PoseIndex = Bones.GetPoseBoneIndexForBoneName(PreservedBone);
		if (PoseIndex != INDEX_NONE)
		{
			for (FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(PoseIndex)); Bone.IsValid(); Bone = Bones.GetParentBoneIndex(Bone))
			{
				HitPose.Pose[Bone] = BasePose.Pose[Bone];
			}
		}
	}
	FAnimationRuntime::ConvertPoseToAdditive(HitPose.Pose, BasePose.Pose);
	HitPose.Curve.Empty();
	HitPose.CustomAttributes.Empty();

	FAnimationPoseData OutputData(Output);
	FAnimationRuntime::AccumulateLocalSpaceAdditivePose(OutputData, HitData, Alpha);
	Output.Pose.NormalizeRotations();
}

void FAnimNode_knightHitFlinch::ApplyBonePunch(FPoseContext& Output) const
{
	if (PunchBone.IsNone() || FMath::IsNearlyZero(PunchNow, 0.01f) || PunchAxis.IsNearlyZero())
	{
		return;
	}
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 PoseIndex = Bones.GetPoseBoneIndexForBoneName(PunchBone);
	if (PoseIndex == INDEX_NONE)
	{
		return;
	}
	const FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(PoseIndex));
	if (!Bone.IsValid() || Bone.GetInt() == 0)
	{
		return;
	}
	const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
	// 부모가 루트면 몸 전체가 돌아가므로 맞은 뼈만 젖힌다.
	const bool bShare = Parent.IsValid() && Parent.GetInt() > 0;
	const float ParentAngle = bShare ? PunchNow * PunchParentShare : 0.f;
	const float BoneAngle = PunchNow - ParentAngle;

	// 컴포넌트 공간 회전 D를 뼈에 걸려면 로컬 회전을 (부모 컴포넌트 회전)^-1 * D * (부모 컴포넌트 회전) * 로컬로 바꾼다.
	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);
	auto Rotate = [&Output, &CSPose](FCompactPoseBoneIndex Target, FCompactPoseBoneIndex TargetParent, const FQuat& ParentPreRotation, const FQuat& Delta)
	{
		const FQuat ParentCS = ParentPreRotation * CSPose.GetComponentSpaceTransform(TargetParent).GetRotation();
		FTransform& Local = Output.Pose[Target];
		Local.SetRotation((ParentCS.Inverse() * Delta * ParentCS * Local.GetRotation()).GetNormalized());
	};
	const FVector Axis = PunchAxis.GetSafeNormal();
	const FQuat ParentDelta(Axis, FMath::DegreesToRadians(ParentAngle));
	if (bShare)
	{
		Rotate(Parent, Bones.GetParentBoneIndex(Parent), FQuat::Identity, ParentDelta);
	}
	// 부모를 돌린 만큼 맞은 뼈의 부모 컴포넌트 회전도 바뀌었다.
	Rotate(Bone, Parent, bShare ? ParentDelta : FQuat::Identity, FQuat(Axis, FMath::DegreesToRadians(BoneAngle)));
}

void FAnimNode_knightHitFlinch::GatherDebugData(FNodeDebugData& DebugData)
{
	DebugData.AddDebugItem(FString::Printf(TEXT("HitFlinch(%s, %.2f s, alpha %.2f)"), *GetNameSafe(Sequence), Time, Alpha));
	Source.GatherDebugData(DebugData);
}
