#include "Raid/knightRaidIntroDirector.h"

#include "Animation/AnimSequence.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Sound/SoundBase.h"
#include "knight.h"

namespace
{
	// Downstroke of AN_Janhyang_V2_026_run: wing_ray1_04_L at source time 0.5833 s.
	// The pose is in-place. Travel moves the live boss, including its root, through the shot.
	constexpr float SkimPhase = 14.f / 32.f;
	const FVector SkimTipCS(-13.83, -38.55, 24.17);

	FVector PassDirection(const FVector& Start, const FTransform& End)
	{
		return (End.GetLocation() - Start).GetSafeNormal2D(UE_SMALL_NUMBER, End.GetRotation().GetForwardVector());
	}

	FVector PassRoot(const FVector& Start, const FVector& End, float Phase)
	{
		return FMath::Lerp(Start, End, FMath::SmoothStep(0.f, 1.f, Phase));
	}
}

void AknightRaidIntroDirector::PrepareJanhyangPass()
{
	const FVector End = FinalTransform.GetLocation();
	const FVector ToPlayer = (PC->GetPawn()->GetActorLocation() - End).GetSafeNormal2D();
	if (!ToPlayer.IsNearlyZero())
	{
		FinalTransform.SetRotation(ToPlayer.Rotation().Quaternion());
	}
	Boss->SetActorRotation(PassDirection(WalkStart, FinalTransform).Rotation(), ETeleportType::TeleportPhysics);
}

void AknightRaidIntroDirector::SampleJanhyangPass(float TravelTime)
{
	const float Phase = FMath::Clamp(TravelTime / Definition->WalkDuration, 0.f, 1.f);
	const FVector End = FinalTransform.GetLocation();
	const FQuat Heading = PassDirection(WalkStart, FinalTransform).Rotation().Quaternion();
	const FQuat Facing = FQuat::Slerp(Heading, FinalTransform.GetRotation(), FMath::SmoothStep(.63f, 1.f, Phase));
	FVector Root = PassRoot(WalkStart, End, Phase);
	// Shape one descending and rising wing sweep. Use the mesh's actual scale and
	// capsule offset so the downstroke meets the lake even if the placed boss moves.
	const FVector TipOffset = Heading.RotateVector(Boss->GetMesh()->GetRelativeTransform().TransformPosition(SkimTipCS)
		* Boss->GetActorScale3D());
	const FVector NominalTip = Root + TipOffset;
	float SurfaceZ = 0.f;
	if (UknightWaterRippleSubsystem::FindWaterSurface(GetWorld(), NominalTip, SurfaceZ))
	{
		const float Dip = FMath::SmoothStep(0.f, SkimPhase, Phase) * (1.f - FMath::SmoothStep(SkimPhase, 1.f, Phase));
		// A placed mesh may already sit lower than the sampled contact pose. Correct
		// in either direction so the wing skims the surface instead of burying the body.
		Root.Z += (SurfaceZ - NominalTip.Z) * Dip;
	}
	Boss->SetActorLocationAndRotation(Root, Facing, false, nullptr, ETeleportType::TeleportPhysics);
	Pose(Definition->Walk, Phase * Definition->Walk->GetPlayLength());
}

void AknightRaidIntroDirector::TickJanhyangCues(float PreviousTime, float Time)
{
	const float PassStart = Definition->CloseDuration;
	const float RushTime = PassStart + Definition->WalkDuration * .13f;
	if (PreviousTime < RushTime && Time >= RushTime && Definition->WaterPassSound)
	{
		ShotSounds.Add(UGameplayStatics::SpawnSoundAttached(Definition->WaterPassSound, Boss->GetMesh()));
	}
	const float ContactTime = PassStart + Definition->WalkDuration * SkimPhase;
	if (PreviousTime >= ContactTime || Time < ContactTime) return;

	// Reconstruct the actual contact frame if a render hitch stepped over it.
	// Never drop an effect onto a dry bank or at the capsule's later position.
	const FVector End = FinalTransform.GetLocation();
	const FRotator Heading = PassDirection(WalkStart, FinalTransform).Rotation();
	const FVector TipOffset = Boss->GetMesh()->GetRelativeTransform().TransformPosition(SkimTipCS) * Boss->GetActorScale3D();
	FVector Contact = PassRoot(WalkStart, End, SkimPhase) + Heading.RotateVector(TipOffset);
	float SurfaceZ = 0.f;
	if (!UknightWaterRippleSubsystem::FindWaterSurface(GetWorld(), Contact, SurfaceZ)) return;
	Contact.Z = SurfaceZ;
	if (auto* Ripples = GetWorld()->GetSubsystem<UknightWaterRippleSubsystem>())
		Ripples->AddImpulse(Contact, 165.f, -13.f);
	if (Definition->WaterPassSplash)
	{
		ShotEffects.Add(UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Definition->WaterPassSplash,
			Contact, Heading, FVector(1.3f), true, true, ENCPoolMethod::None, false));
	}
	UE_LOG(Logknight, Log, TEXT("Janhyang encounter wing skim: %.3fs, water contact %s"), ContactTime, *Contact.ToCompactString());
}

void AknightRaidIntroDirector::FrameJanhyang(float, bool, FVector& Eye, FVector& Aim, float& FOV)
{
	const FVector End = FinalTransform.GetLocation();
	const FVector Travel = PassDirection(WalkStart, FinalTransform);
	FVector Side(-Travel.Y, Travel.X, 0.);
	const FVector ToPlayer = FinalTransform.GetRotation().GetForwardVector();
	if (FVector::DotProduct(Side, ToPlayer) < 0.) Side *= -1.;

	const float Phase = FMath::Clamp((Elapsed - Definition->CloseDuration) / Definition->WalkDuration, 0.f, 1.f);
	// The camera is planted while the wing crosses the sight line. The late pan
	// catches up with the body after contact, leaving the wake visible behind it.
	const float Pan = FMath::SmoothStep(.42f, .98f, Phase);
	const FVector Rail = FMath::Lerp(Definition->CloseOffset, Definition->WideOffset, Pan);
	const FVector Anchor = FMath::Lerp(WalkStart, End, FMath::Lerp(.22, .80, static_cast<double>(Pan)));
	Eye = Anchor + Travel * Rail.X + Side * Rail.Y;
	float WaterZ = 0.f;
	if (!UknightWaterRippleSubsystem::FindWaterSurface(GetWorld(), Eye, WaterZ))
		WaterZ = WalkStart.Z - Boss->GetSimpleCollisionHalfHeight();
	Eye.Z = WaterZ + Rail.Z;
	const FVector CloseFocus = Aim;
	Aim = FMath::Lerp(WalkStart, End, FMath::Lerp(.22, 1., static_cast<double>(Pan)));
	// Frame the entire raised wing against the sky, keeping the lake in the bottom third.
	Aim.Z = FMath::Lerp(static_cast<double>(WaterZ), InitialHead.Z, .64) + Definition->CloseOffset.Z * 2.5;
	const float Finish = FMath::SmoothStep(Definition->CloseDuration + Definition->WalkDuration * .82f,
		Definition->CloseDuration + Definition->WalkDuration + 1.1f, Elapsed);
	// End on the player's side of the action, looking into the face after it turns.
	FVector ShoulderSide(-ToPlayer.Y, ToPlayer.X, 0.);
	if (FVector::DotProduct(ShoulderSide, Side) < 0.) ShoulderSide *= -1.;
	FVector FinalEye = End + ToPlayer * Definition->RoarOffset.X + ShoulderSide * Definition->RoarOffset.Y;
	FinalEye.Z = WaterZ + Definition->RoarOffset.Z;
	Eye = FMath::Lerp(Eye, FinalEye, Finish);
	Aim = FMath::Lerp(Aim, FVector(CloseFocus.X, CloseFocus.Y, FMath::Lerp(static_cast<double>(WaterZ), CloseFocus.Z, .82)), Finish);

	const float Opening = FMath::SmoothStep(0.f, .6f, Elapsed);
	FOV = Definition->FieldOfView + 5.f * (1.f - Opening) + 3.f * Pan - 8.f * Finish;
}
