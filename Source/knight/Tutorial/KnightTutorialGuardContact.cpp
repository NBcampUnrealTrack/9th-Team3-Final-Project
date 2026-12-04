// Read-only forecasts at authored windup markers. The real abilities still resolve every hit.
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterChargeRam.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterLeapSlam.h"
#include "Animation/knightAnimNotify_MeleeArea.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Components/CapsuleComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "Monster/knightMonsterMovementComponent.h"

namespace
{
	constexpr float MinGuardLead = .20f;

	// Compare a moving hit sphere to the defender's current upright capsule.
	bool ReachesCapsule(const ACharacter& Defender, const FVector& From, const FVector& To, float Radius)
	{
		const auto* Capsule = Defender.GetCapsuleComponent();
		const float R = Capsule->GetScaledCapsuleRadius();
		const FVector Axis = Capsule->GetUpVector() * (Capsule->GetScaledCapsuleHalfHeight() - R);
		const FVector Center = Capsule->GetComponentLocation();
		FVector OnTrace, OnCapsule;
		FMath::SegmentDistToSegmentSafe(From, To, Center - Axis, Center + Axis, OnTrace, OnCapsule);
		return FVector::DistSquared(OnTrace, OnCapsule) <= FMath::Square(R + Radius);
	}

	FVector StraightTravel(const ACharacter& Owner, const FVector& Planned)
	{
		const auto* Movement = Cast<UknightMonsterMovementComponent>(Owner.GetCharacterMovement());
		return Movement ? Movement->PredictStraightRootMotion(Planned) : FVector::ZeroVector;
	}

	FVector PlannedLunge(const ACharacter& Owner, const FVector& ToTarget, float Reach, float MaxTravel)
	{
		const float Travel = FMath::Clamp(float(ToTarget.Size2D()) - Reach, 0.f, MaxTravel);
		const FVector Planned = ToTarget.GetSafeNormal2D() * Travel;
		const FVector Allowed = StraightTravel(Owner, Planned);
		// A wall may redirect the body during the swing. In that case only count a strike
		// which already reaches from here, without relying on a future slide along the wall.
		return Allowed.Equals(Planned, 1.) ? Planned : FVector::ZeroVector;
	}

	FVector LungeAt(const FVector& Planned, float Start, float End, float Time)
	{
		if (Time <= Start || End <= Start) return FVector::ZeroVector;
		return Planned * FMath::Clamp((Time - Start) / (End - Start), 0.f, 1.f);
	}

	// Root bone pose of the montage at a track position. Root motion clips report how far the body will have moved
	// (the live mesh keeps the root locked at the reference pose while the capsule follows it).
	FTransform RootMotionRootAt(const UAnimMontage& Montage, float Position)
	{
		const auto* Segment = Montage.SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(Position);
		const auto* Sequence = Segment ? Cast<UAnimSequence>(Segment->GetAnimReference()) : nullptr;
		const USkeleton* Skeleton = Sequence ? Sequence->GetSkeleton() : nullptr;
		if (!Skeleton) return FTransform::Identity;
		if (!Sequence->bEnableRootMotion) return Skeleton->GetReferenceSkeleton().GetRefBonePose()[0];
		FTransform Root;
		Sequence->GetBoneTransform(Root, FSkeletonPoseBoneIndex(0), FAnimExtractContext(double(Segment->ConvertTrackPosToAnimPos(Position))), false);
		return Root;
	}

	// RootNow: the montage root at the current position, so a root motion clip's travel from now on is counted.
	bool BoneAt(const USkeletalMeshComponent& Mesh, const UAnimSequence& Sequence, const FAnimExtractContext& Context, FName Bone,
		const FTransform& RootNow, FVector& Out)
	{
		const USkeleton* Skeleton = Sequence.GetSkeleton();
		if (!Skeleton || !Mesh.GetSkeletalMeshAsset() || Mesh.GetSkeletalMeshAsset()->GetSkeleton() != Skeleton) return false;
		const auto& Ref = Skeleton->GetReferenceSkeleton();
		int32 Index = Ref.FindBoneIndex(Bone);
		if (Index == INDEX_NONE) return false;
		FTransform Transform;
		while (Index > 0)
		{
			FTransform Local;
			Sequence.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Index), Context, false);
			Transform = Transform * Local;
			Index = Ref.GetParentIndex(Index);
		}
		FTransform Root = Ref.GetRefBonePose()[0];
		if (Sequence.bEnableRootMotion)
		{
			FTransform RootThen;
			Sequence.GetBoneTransform(RootThen, FSkeletonPoseBoneIndex(0), Context, false);
			Root = RootThen * RootNow.Inverse() * Root;
		}
		Out = Mesh.GetComponentTransform().TransformPosition((Transform * Root).GetLocation());
		return true;
	}
}

bool UknightGameplayAbility_MonsterMeleeAttack::PredictGuardContact(const ACharacter& Defender) const
{
	float SecondsToImpact;
	return PredictGuardSwing(Defender, SecondsToImpact);
}

bool UknightGameplayAbility_MonsterMeleeAttack::PredictGuardSwing(const ACharacter& Defender, float& SecondsToImpact) const
{
	const auto* Owner = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const auto* Mesh = Owner ? Owner->GetMesh() : nullptr;
	const auto* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Anim || !Montage || Montage->SlotAnimTracks.IsEmpty() || !Anim->Montage_IsPlaying(Montage)) return false;
	const float Now = Anim->Montage_GetPosition(Montage);
	float First = UE_BIG_NUMBER;
	for (const auto& Event : Montage->Notifies)
		if (Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass))
			First = FMath::Min(First, Event.GetTriggerTime());
	if (First == UE_BIG_NUMBER || Now >= First) return false;
	SecondsToImpact = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, Now, First, PlayRate);
	if (SecondsToImpact < MinGuardLead) return false;

	const FVector ToTarget = Defender.GetActorLocation() - Owner->GetActorLocation();
	const FVector Planned = PlannedLunge(*Owner, ToTarget, LungeReach, LungeMaxDistance);
	const FTransform RootNow = RootMotionRootAt(*Montage, Now);
	for (const auto& Event : Montage->Notifies)
	{
		const auto* Window = Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass);
		if (!Window || !FMath::IsNearlyEqual(First, Event.GetTriggerTime())) continue;
		const auto& Trace = Window->GetTraceParams();
		if (!Trace.MeshComponentTag.IsNone()) continue;
		const int32 Points = FMath::Clamp(Trace.BladeSamples, 2, 16);
		TArray<FVector, TInlineAllocator<16>> Previous;
		Previous.SetNumUninitialized(Points);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Event.GetDuration() * 60.f));
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Position = First + Event.GetDuration() * Step / Steps;
			const auto* Segment = Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(Position);
			const auto* Sequence = Segment ? Cast<UAnimSequence>(Segment->GetAnimReference()) : nullptr;
			if (!Sequence) break;
			const FAnimExtractContext Context(double(Segment->ConvertTrackPosToAnimPos(Position)));
			FVector Base, Tip;
			if (!BoneAt(*Mesh, *Sequence, Context, Trace.StartSocket, RootNow, Base) || !BoneAt(*Mesh, *Sequence, Context, Trace.EndSocket, RootNow, Tip)) break;
			const float Seconds = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, Position, PlayRate);
			const FVector Offset = LungeAt(Planned, LungeStartTime, LungeEndTime, Seconds);
			for (int32 I = 0; I < Points; ++I)
			{
				const FVector Sample = FMath::Lerp(Base, Tip, float(I) / (Points - 1)) + Offset;
				if (ReachesCapsule(Defender, Step ? Previous[I] : Sample, Sample, Trace.Radius)) return true;
				Previous[I] = Sample;
			}
		}
	}
	return false;
}

bool UknightGameplayAbility_MonsterAreaAttack::PredictGuardContact(const ACharacter& Defender) const
{
	const auto* Owner = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Owner || !Impacts.IsEmpty() || !AreaSocket.IsNone() || bTrackGroundPoint ||
		bAimSweep || bAimSweepArc || bLungeStarted || WindupTime - Elapsed < MinGuardLead) return false;
	const FVector ToTarget = Defender.GetActorLocation() - Owner->GetActorLocation();
	const FVector Center = GetAreaCenter() + LungeAt(PlannedLunge(*Owner, ToTarget, AreaOffset.X, LungeMaxDistance), LungeStartTime, LungeEndTime, WindupTime);
	return IsInsideCone(*Owner, Defender.GetActorLocation(), Defender.GetCapsuleComponent()->GetScaledCapsuleRadius()) &&
		ReachesCapsule(Defender, Center, Center, AreaRadius);
}

bool UknightGameplayAbility_MonsterLeapSlam::PredictGuardContact(const ACharacter& Defender) const
{
	// Perfect guard immunity differs from normal guard immunity. Use the committed landing
	// point for a blockable slam even when the attack cannot be parried.
	const auto* Owner = GetAvatarActorFromActorInfo();
	if (!Owner || !Montage || Phase != EPhase::Hang || HangTime - PhaseTime + DiveTime < MinGuardLead) return false;
	FTransform Landing = Owner->GetActorTransform();
	Landing.SetLocation(LandLocation);
	for (const auto& Event : Montage->Notifies)
	{
		if (const auto* Impact = Cast<UknightAnimNotify_MeleeArea>(Event.Notify))
		{
			const FVector Center = Landing.TransformPosition(Impact->GetAreaOffset());
			return ReachesCapsule(Defender, Center, Center, Impact->GetAreaRadius());
		}
	}
	return false;
}

bool UknightGameplayAbility_MonsterChargeRam::PredictGuardContact(const ACharacter& Defender) const
{
	const auto* Owner = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Owner || !Montage || bDashing || bFinished ||
		GetWorld()->GetTimeSeconds() - GetLastActivationTime() > PawSeconds - MinGuardLead) return false;
	const FVector ToTarget = Defender.GetActorLocation() - Owner->GetActorLocation();
	const FVector Travel = StraightTravel(*Owner, ToTarget.GetSafeNormal2D() * FMath::Clamp(float(ToTarget.Size2D()) + OvershootDistance, MinDashDistance, MaxDashDistance));
	for (const auto& Event : Montage->Notifies)
	{
		const auto* Window = Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass);
		if (!Window) continue;
		const auto& Trace = Window->GetTraceParams();
		const auto* Mesh = Owner->GetMesh();
		const FVector Base = Mesh->GetSocketLocation(Trace.StartSocket), Tip = Mesh->GetSocketLocation(Trace.EndSocket);
		const int32 Points = FMath::Clamp(Trace.BladeSamples, 2, 16);
		for (int32 I = 0; I < Points; ++I)
		{
			const FVector Sample = FMath::Lerp(Base, Tip, float(I) / (Points - 1));
			if (ReachesCapsule(Defender, Sample, Sample + Travel, Trace.Radius)) return true;
		}
	}
	return false;
}
