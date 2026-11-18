#include "Raid/knightRaidIntroAnimInstance.h"
#include "Animation/AnimSingleNodeInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseSnapshot.h"
#include "Components/SkeletalMeshComponent.h"

namespace KnightRaidIntroAnimation
{
struct FProxy : FAnimSingleNodeInstanceProxy
{
	explicit FProxy(UAnimInstance* Instance) : FAnimSingleNodeInstanceProxy(Instance) {}
	FPoseSnapshot From;
	float BlendTime = 1.f;
	virtual bool Evaluate(FPoseContext& Output) override
	{
		const bool Result = FAnimSingleNodeInstanceProxy::Evaluate(Output);
		if (From.bIsValid && BlendTime < .22f)
		{
			const float Alpha = FMath::SmoothStep(0.f, .22f, BlendTime);
			for (FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				const int32 MeshIndex = Output.Pose.GetBoneContainer().MakeMeshPoseIndex(Bone).GetInt();
				if (From.LocalTransforms.IsValidIndex(MeshIndex))
				{
					FTransform Blended;
					Blended.Blend(From.LocalTransforms[MeshIndex], Output.Pose[Bone], Alpha);
					Output.Pose[Bone] = Blended;
				}
			}
		}
		return Result;
	}
};
}

FAnimInstanceProxy* UknightRaidIntroAnimInstance::CreateAnimInstanceProxy()
{
	return new KnightRaidIntroAnimation::FProxy(this);
}

void UknightRaidIntroAnimInstance::Sample(UAnimSequence* Sequence, float Time, float DeltaSeconds)
{
	auto& Proxy = GetProxyOnGameThread<KnightRaidIntroAnimation::FProxy>();
	if (GetCurrentAsset() != Sequence)
	{
		if (GetCurrentAsset()) { GetSkelMeshComponent()->SnapshotPose(Proxy.From); Proxy.BlendTime = 0.f; }
		SetAnimationAsset(Sequence, false, 1.f);
	}
	Proxy.BlendTime += DeltaSeconds;
	SetPlaying(false);
	SetPosition(FMath::Clamp(Time, 0.f, Sequence->GetPlayLength()), false);
}
