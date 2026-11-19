#include "Raid/knightRaidIntroAnimInstance.h"
#include "Animation/AnimSingleNodeInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseSnapshot.h"
#include "Animation/AnimClassInterface.h"
#include "Animation/knightAnimNode_LegPlacement.h"
#include "Components/SkeletalMeshComponent.h"

namespace KnightRaidIntroAnimation
{
FAnimNode_knightLegPlacement* FindPlacement(UAnimInstance* Instance)
{
	const IAnimClassInterface* Graph = Instance ? IAnimClassInterface::GetFromClass(Instance->GetClass()) : nullptr;
	if (!Graph) return nullptr;
	for (const FStructProperty* Property : Graph->GetAnimNodeProperties())
		if (Property->Struct == FAnimNode_knightLegPlacement::StaticStruct())
			return Property->ContainerPtrToValuePtr<FAnimNode_knightLegPlacement>(Instance);
	return nullptr;
}

struct FProxy : FAnimSingleNodeInstanceProxy
{
	explicit FProxy(UAnimInstance* Instance) : FAnimSingleNodeInstanceProxy(Instance) {}
	FPoseSnapshot From;
	float BlendTime = 1.f;
	TUniquePtr<FAnimNode_knightLegPlacement> LegPlacement;
	FPoseSnapshot RawSample;
	TOptional<uint16> GroundBoneSerial;
	bool bApplyPlacement = false;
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
		if (bApplyPlacement && LegPlacement->IsValidToEvaluate(GetSkeleton(), Output.Pose.GetBoneContainer()))
		{
			FComponentSpacePoseContext ComponentPose(this);
			ComponentPose.Pose.InitPose(Output.Pose);
			ComponentPose.Curve = Output.Curve;
			TArray<FBoneTransform> Adjustments;
			LegPlacement->EvaluateSkeletalControl_AnyThread(ComponentPose, Adjustments);
			ComponentPose.Pose.LocalBlendCSBoneTransforms(Adjustments, 1.f);
			FCSPose<FCompactPose>::ConvertComponentPosesToLocalPosesSafe(ComponentPose.Pose, Output.Pose);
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
	Proxy.bApplyPlacement = false;
	if (GetCurrentAsset() != Sequence)
	{
		if (GetCurrentAsset())
		{
			if (Proxy.LegPlacement) Proxy.From = Proxy.RawSample;
			else GetSkelMeshComponent()->SnapshotPose(Proxy.From);
			Proxy.BlendTime = 0.f;
		}
		SetAnimationAsset(Sequence, false, 1.f);
	}
	Proxy.BlendTime += DeltaSeconds;
	SetPlaying(false);
	SetPosition(FMath::Clamp(Time, 0.f, Sequence->GetPlayLength()), false);
}

void UknightRaidIntroAnimInstance::UseCombatLegPlacement(TSubclassOf<UAnimInstance> CombatClass)
{
	if (const auto* Defaults = KnightRaidIntroAnimation::FindPlacement(CombatClass.GetDefaultObject()))
	{
		// Copy authored settings from the class default, never the live graph's cached bones or foot locks.
		auto& Proxy = GetProxyOnGameThread<KnightRaidIntroAnimation::FProxy>();
		Proxy.LegPlacement = MakeUnique<FAnimNode_knightLegPlacement>(*Defaults);
		Proxy.LegPlacement->bUseSampledFootprint = true;
		// The in-place walk carries its supporting toes slightly higher than the combat idle.
		Proxy.LegPlacement->GroundSnapRatio = FMath::Max(.16f, Defaults->GroundSnapRatio);
		Proxy.LegPlacement->bEnableFootLock = false; // The sampled stride and the director own horizontal travel.
	}
}

void UknightRaidIntroAnimInstance::PrimeCombatGround(USkeletalMeshComponent& Mesh)
{
	// Initialize the restored graph at the actual endpoint before handing it to AI/movement.
	Mesh.TickAnimation(0.f, false);
	Mesh.RefreshBoneTransforms();
	if (auto* Legs = KnightRaidIntroAnimation::FindPlacement(Mesh.GetAnimInstance()))
	{
		Legs->SampleGround(Mesh.GetAnimInstance(), true);
		Mesh.RefreshBoneTransforms();
	}
}

void UknightRaidIntroAnimInstance::GroundSample(bool bSnapGround)
{
	auto& Proxy = GetProxyOnGameThread<KnightRaidIntroAnimation::FProxy>();
	if (!Proxy.LegPlacement || !Proxy.GetRequiredBones().IsValid()) return;
	const FBoneContainer& Bones = Proxy.GetRequiredBones();
	const bool bFirstSample = !Proxy.GroundBoneSerial.IsSet() || Proxy.GroundBoneSerial.GetValue() != Bones.GetSerialNumber();
	if (bFirstSample)
	{
		Proxy.LegPlacement->InitializeBoneReferences(Bones);
		Proxy.GroundBoneSerial = Bones.GetSerialNumber();
	}
	// Trace at the current uncorrected feet on the game thread. Crossfades also start from this raw pose,
	// so the new frame receives terrain correction once even when switching from walk to roar.
	auto* Mesh = GetSkelMeshComponent();
	Mesh->SnapshotPose(Proxy.RawSample);
	Proxy.LegPlacement->SampleGround(this, bFirstSample || bSnapGround);
	Proxy.LegPlacement->UpdateInternal(FAnimationUpdateContext(&Proxy, GetWorld()->GetDeltaSeconds()));
	Proxy.bApplyPlacement = true;
	Mesh->RefreshBoneTransforms();
}
