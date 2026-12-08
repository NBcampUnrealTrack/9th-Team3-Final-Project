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
#include "knight.h"

namespace
{
	constexpr float MinGuardLead = .20f;

	// Distance a moving hit sphere stays outside the defender's current upright capsule. Zero or less is contact.
	float CapsuleGap(const ACharacter& Defender, const FVector& From, const FVector& To, float Radius)
	{
		const auto* Capsule = Defender.GetCapsuleComponent();
		const float R = Capsule->GetScaledCapsuleRadius();
		const FVector Axis = Capsule->GetUpVector() * (Capsule->GetScaledCapsuleHalfHeight() - R);
		const FVector Center = Capsule->GetComponentLocation();
		FVector OnTrace, OnCapsule;
		FMath::SegmentDistToSegmentSafe(From, To, Center - Axis, Center + Axis, OnTrace, OnCapsule);
		return float(FVector::Dist(OnTrace, OnCapsule)) - (R + Radius);
	}

	bool ReachesCapsule(const ACharacter& Defender, const FVector& From, const FVector& To, float Radius)
	{
		return CapsuleGap(Defender, From, To, Radius) <= 0.f;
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
	if (!Anim || !Montage || Montage->SlotAnimTracks.IsEmpty() || !Anim->Montage_IsPlaying(Montage))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: guard forecast skipped (montage %s not playing)."), *GetName(), *GetNameSafe(Montage));
		return false;
	}
	const float Now = Anim->Montage_GetPosition(Montage);
	float First = UE_BIG_NUMBER;
	for (const auto& Event : Montage->Notifies)
		if (Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass))
			First = FMath::Min(First, Event.GetTriggerTime());
	if (First == UE_BIG_NUMBER || Now >= First)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: guard forecast skipped (now %.3f >= first trace %.3f)."), *GetName(), Now, First);
		return false;
	}
	SecondsToImpact = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, Now, First, PlayRate);
	if (SecondsToImpact < MinGuardLead)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: guard forecast skipped (lead %.3fs < %.3fs; now %.3f, first %.3f)."), *GetName(), SecondsToImpact, MinGuardLead, Now, First);
		return false;
	}

	const FVector ToTarget = Defender.GetActorLocation() - Owner->GetActorLocation();
	const FVector Planned = PlannedLunge(*Owner, ToTarget, LungeReach, LungeMaxDistance);
	const FTransform RootNow = RootMotionRootAt(*Montage, Now);
	// 돌진하는 동안에는 애니 루트 모션을 버린다(StartLunge의 PushIgnoreAnimRootMotion). 그 구간의 이동은 빼고 본다.
	const float LungeStartPosition = UknightAnimNotifyState_PlayRate::GetMontagePosition(*Montage, LungeStartTime, PlayRate);
	const float LungeEndPosition = UknightAnimNotifyState_PlayRate::GetMontagePosition(*Montage, LungeEndTime, PlayRate);
	auto IgnoredRootMotion = [&](float Position)
	{
		const float From = FMath::Max(Now, LungeStartPosition), To = FMath::Min(Position, LungeEndPosition);
		if (Planned.IsNearlyZero() || To <= From) return FVector::ZeroVector;
		return Mesh->GetComponentTransform().TransformVector(RootMotionRootAt(*Montage, To).GetLocation() - RootMotionRootAt(*Montage, From).GetLocation());
	};
	// Sample the swing without travel first. The body's travel (lunge + root motion) is then clipped where the
	// swinging body would reach a wall: an outstretched arm stops the body earlier than the windup pose does.
	struct FSwingSample { FVector Base, Tip, Travel; float Radius; int32 Points; bool bFirst; };
	TArray<FSwingSample, TInlineAllocator<64>> Samples;
	const float NowSeconds = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, Now, PlayRate);
	const FVector OwnerOrigin = Owner->GetActorLocation();
	for (const auto& Event : Montage->Notifies)
	{
		const auto* Window = Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass);
		if (!Window || !FMath::IsNearlyEqual(First, Event.GetTriggerTime())) continue;
		const auto& Trace = Window->GetTraceParams();
		if (!Trace.MeshComponentTag.IsNone()) continue;
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Event.GetDuration() * 60.f));
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Position = First + Event.GetDuration() * Step / Steps;
			const auto* Segment = Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(Position);
			const auto* Sequence = Segment ? Cast<UAnimSequence>(Segment->GetAnimReference()) : nullptr;
			if (!Sequence) break;
			const FAnimExtractContext Context(double(Segment->ConvertTrackPosToAnimPos(Position)));
			const FTransform RootThen = RootMotionRootAt(*Montage, Position);
			FVector Base, Tip, Moved;
			if (!BoneAt(*Mesh, *Sequence, Context, Trace.StartSocket, RootThen, Base) || !BoneAt(*Mesh, *Sequence, Context, Trace.EndSocket, RootThen, Tip) ||
				!BoneAt(*Mesh, *Sequence, Context, Trace.EndSocket, RootNow, Moved)) break;
			const float Seconds = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, Position, PlayRate);
			const float ExtraYaw = PredictRemainingStartTurnYaw(Defender, FMath::Max(0.f, Seconds - NowSeconds));
			FVector RootTravel = Moved - Tip - IgnoredRootMotion(Position);
			if (!FMath::IsNearlyZero(ExtraYaw))
			{
				Base = OwnerOrigin + (Base - OwnerOrigin).RotateAngleAxis(ExtraYaw, FVector::UpVector);
				Tip = OwnerOrigin + (Tip - OwnerOrigin).RotateAngleAxis(ExtraYaw, FVector::UpVector);
				RootTravel = RootTravel.RotateAngleAxis(ExtraYaw, FVector::UpVector);
			}
			const FVector Travel = RootTravel + LungeAt(Planned, LungeStartTime, LungeEndTime, Seconds);
			Samples.Add({Base, Tip, FVector(Travel.X, Travel.Y, 0.f), Trace.Radius, FMath::Clamp(Trace.BladeSamples, 2, 16), Step == 0});
		}
	}
	if (Samples.IsEmpty())
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: guard forecast skipped (no swing samples at %.3f)."), *GetName(), First);
		return false;
	}
	FVector FarTravel = FVector::ZeroVector;
	for (const auto& Sample : Samples)
		if (Sample.Travel.SizeSquared2D() > FarTravel.SizeSquared2D()) FarTravel = Sample.Travel;
	float AllowedTravel = FarTravel.Size2D();
	if (const auto* Movement = Cast<UknightMonsterMovementComponent>(Owner->GetCharacterMovement()); Movement && AllowedTravel > 1.f)
	{
		const FVector Direction = FarTravel.GetSafeNormal2D();
		float SwingReach = 0.f;
		for (const auto& Sample : Samples)
			SwingReach = FMath::Max(SwingReach, float(FMath::Max(FVector::DotProduct(Sample.Tip - Owner->GetActorLocation(), Direction), FVector::DotProduct(Sample.Base - Owner->GetActorLocation(), Direction))));
		AllowedTravel = Movement->PredictStraightRootMotion(FarTravel, SwingReach).Size2D();
	}
	// 실제 공격에서는 몬스터 캡슐이 수비자 캡슐에 막혀 그 이상 지나가지 않는다.
	if (const UCapsuleComponent* const OwnerCapsule = Owner->GetCapsuleComponent();
		OwnerCapsule && Defender.GetCapsuleComponent() && AllowedTravel > 0.f && !FarTravel.IsNearlyZero())
	{
		const FVector Direction = FarTravel.GetSafeNormal2D();
		const FVector ToDefender2D(ToTarget.X, ToTarget.Y, 0.f);
		const float Along = static_cast<float>(FVector::DotProduct(ToDefender2D, Direction));
		const float CombinedRadius = OwnerCapsule->GetScaledCapsuleRadius() + Defender.GetCapsuleComponent()->GetScaledCapsuleRadius();
		const float PerpSq = static_cast<float>(ToDefender2D.SizeSquared2D()) - FMath::Square(Along);
		if (Along > 0.f && PerpSq < FMath::Square(CombinedRadius))
		{
			const float CapsuleStop = FMath::Max(0.f, Along - FMath::Sqrt(FMath::Max(0.f, FMath::Square(CombinedRadius) - PerpSq)));
			AllowedTravel = FMath::Min(AllowedTravel, CapsuleStop);
		}
	}

	float ClosestGap = UE_BIG_NUMBER;
	TArray<FVector, TInlineAllocator<16>> Previous;
	for (const auto& Sample : Samples)
	{
		const FVector Offset = Sample.Travel.GetClampedToMaxSize2D(AllowedTravel);
		if (Sample.bFirst) Previous.SetNumUninitialized(Sample.Points);
		for (int32 I = 0; I < Sample.Points; ++I)
		{
			const FVector Point = FMath::Lerp(Sample.Base, Sample.Tip, float(I) / (Sample.Points - 1)) + Offset;
			const float Gap = CapsuleGap(Defender, Sample.bFirst ? Point : Previous[I], Point, Sample.Radius);
			if (Gap <= 0.f) return true;
			ClosestGap = FMath::Min(ClosestGap, Gap);
			Previous[I] = Point;
		}
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: guard forecast misses %s by %.0f cm (travel %.0f of %.0f cm, range %.0f cm)."), *GetName(), *Defender.GetName(),
		ClosestGap, AllowedTravel, FarTravel.Size2D(), ToTarget.Size2D());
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
