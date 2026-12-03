#include "Raid/knightRaidIntroDirector.h"

#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "knight.h"

namespace
{
	// Clip seconds. In the alarm sequence the jaw opens from 5.55, reaches its
	// first maximum at 5.90 and closes at 6.39. Keep the fire on this first breath.
	// The authored breath emitter needs about 0.7 s to produce a full jet.
	// Start its particles on the intake so the jet peaks on the open jaw.
	constexpr float FlameStartPose = 5.30f;
	constexpr float AudibleIgnitionPose = 5.55f;
	constexpr float EndFlamePose = 6.24f;
	constexpr float FootPlantPhase = 1.30f / (2.f + 1.f / 3.f);
}

void AknightRaidIntroDirector::TickJanyeolCues(float PreviousTime, float Time)
{
	const float Travel = Definition->TravelDuration();
	const float WalkEnd = Definition->CloseDuration + Travel;
	const auto Crossed = [PreviousTime, Time](float Marker) { return PreviousTime < Marker && Marker <= Time; };
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	if (EffectiveWalkCycles >= FootPlantPhase &&
		Crossed(Definition->CloseDuration + Travel * FootPlantPhase / EffectiveWalkCycles) && Time < WalkEnd)
	{
		const FVector Toe = Mesh->GetSocketLocation(TEXT("front_toes_L"));
		FHitResult Floor;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(JanyeolEntrancePlant), false, Boss.Get());
		if (GetWorld()->LineTraceSingleByObjectType(Floor, Toe + FVector::UpVector * 100., Toe - FVector::UpVector * 300.,
			FCollisionObjectQueryParams(ECC_WorldStatic), Query))
		{
			if (Definition->StepDust)
				ShotEffects.Add(UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Definition->StepDust, Floor.ImpactPoint,
					FRotationMatrix::MakeFromZ(Floor.ImpactNormal).Rotator(), FVector(1.35), true, true, ENCPoolMethod::None));
			if (Definition->StepSound)
				ShotSounds.Add(UGameplayStatics::SpawnSoundAtLocation(this, Definition->StepSound, Floor.ImpactPoint));
			UE_LOG(Logknight, Log, TEXT("Janyeol entrance forepaw planted at %.3fs: %s"), Time, *Floor.ImpactPoint.ToCompactString());
		}
	}

	const auto AtRoarPose = [this, WalkEnd](float PoseTime)
	{
		return WalkEnd + (PoseTime - Definition->RoarStartTime) / Definition->RoarPlayRate;
	};
	const float EndFlame = AtRoarPose(EndFlamePose);
	if (Crossed(AtRoarPose(FlameStartPose)) && Time < EndFlame && Definition->RoarFlame)
	{
		// Copy the VFX-only socket transform from AM_Janyeol_Breath. Dispatching
		// its montage would also run the combat notify tracks.
		const FName Head = Definition->HeadBone;
		JanyeolFlame = UNiagaraFunctionLibrary::SpawnSystemAttached(Definition->RoarFlame, Mesh, Head,
			FVector(0., -10., 6.), FRotator(11.142893, -90.905341, 0.), EAttachLocation::KeepRelativeOffset,
			true, true, ENCPoolMethod::None, false);
		ShotEffects.Add(JanyeolFlame);
		UE_LOG(Logknight, Log, TEXT("Janyeol entrance ignition at %.3fs on %s (%s)"), Time, *Head.ToString(), *GetNameSafe(JanyeolFlame.Get()));
	}
	if (Crossed(AtRoarPose(AudibleIgnitionPose)) && Time < EndFlame && Definition->RoarFlameSound)
	{
		JanyeolFlameAudio = UGameplayStatics::SpawnSoundAttached(Definition->RoarFlameSound, Mesh, Definition->HeadBone,
			FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true, .48f);
		ShotSounds.Add(JanyeolFlameAudio);
	}
	if (Crossed(EndFlame))
	{
		if (JanyeolFlame.IsValid()) JanyeolFlame->Deactivate();
		if (JanyeolFlameAudio.IsValid()) JanyeolFlameAudio->FadeOut(.22f, 0.f);
	}
}

void AknightRaidIntroDirector::FrameJanyeol(float DeltaSeconds, bool bInitial, FVector& Eye, FVector& Aim, float& FOV)
{
	const FQuat Facing = FinalTransform.GetRotation();
	const FVector OpeningEye = InitialHead + Facing.RotateVector(Definition->CloseOffset);
	const FVector OpeningAim = InitialHead + Facing.RotateVector(Definition->FocusOffset);
	const float WalkTime = Elapsed - Definition->CloseDuration;
	const float Travel = Definition->TravelDuration();
	const float WalkPhase = FMath::Clamp(WalkTime / Travel, 0.f, 1.f);
	const float Pan = FMath::SmoothStep(.17f, .95f, WalkPhase);
	const float Follow = FMath::SmoothStep(.49f, 1.f, WalkPhase);
	const FVector BodyMark = InitialHead + Boss->GetActorLocation() - WalkStart;
	// Leave the low camera on its mark as the forepaw passes closest to us.
	// The shoulder settles onto it before the lens moves round to the jaw.
	const FVector SideEye = BodyMark + Facing.RotateVector(Definition->WideOffset);
	Eye = FMath::Lerp(OpeningEye, SideEye, Follow);
	Aim = FMath::Lerp(OpeningAim, Aim, Pan);
	FOV = FMath::Lerp(Definition->FieldOfView, Definition->FieldOfView - 4.f, Follow);
	if (WalkTime < Travel) return;

	const float RoarTime = WalkTime - Travel;
	const float Gather = FMath::SmoothStep(0.f, .44f, RoarTime);
	const FVector HeroEye = BodyMark + Facing.RotateVector(Definition->RoarOffset);
	Eye = FMath::Lerp(SideEye, HeroEye, Gather);
	// Frame ahead of the mouth; the bright jet crosses the image instead of
	// projecting directly over the boss. Hold the lens through ignition and peak.
	Aim += Facing.GetForwardVector() * (260.f * Gather);
	const float Reveal = FMath::SmoothStep(1.85f, Definition->RoarDuration - .30f, RoarTime);
	if (Reveal > 0.f)
	{
		const FVector PlayerEye = PC->GetPawn()->GetPawnViewLocation();
		const FVector ToBoss = (BodyMark - PlayerEye).GetSafeNormal2D();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, ToBoss);
		const FVector ReverseEye = PlayerEye - ToBoss * 360. + Right * 135. + FVector::UpVector * 42.;
		Eye = FMath::Lerp(Eye, ReverseEye, Reveal);
		Aim = FMath::Lerp(Aim, FMath::Lerp(BodyMark, PlayerEye, .20), Reveal);
		FOV = FMath::Lerp(FOV, 68.f, Reveal);
	}
}
