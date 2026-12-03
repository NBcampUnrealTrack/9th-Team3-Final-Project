#include "Raid/knightRaidIntroDirector.h"

#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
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
	const FVector BreathOffset(0., -10., 6.);
	const FRotator BreathRotation(11.142893, -90.905341, 0.);

	UPointLightComponent* MakeFirelight(AActor* Owner, FName Name, const FVector& Mark, float Radius, float SourceRadius)
	{
		auto* Light = NewObject<UPointLightComponent>(Owner, Name, RF_Transient);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetWorldLocation(Mark);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(0.f);
		Light->SetAttenuationRadius(Radius);
		Light->SetSourceRadius(SourceRadius);
		Light->SetLightColor(FLinearColor(1.f, .255f, .054f));
		Light->SetCastShadows(false);
		Light->SetIndirectLightingIntensity(0.f);
		Light->SetVolumetricScatteringIntensity(0.f);
		Light->SetSpecularScale(.32f);
		Light->RegisterComponent();
		return Light;
	}
}

void AknightRaidIntroDirector::UpdateJanyeolFirelight(float PoseTime)
{
	// Clip time is shared with the actual roar. The ember in the throat catches first,
	// then the jet briefly becomes the key on the downward-facing armour and the sand.
	const float Decay = 1.f - FMath::SmoothStep(5.92f, 6.22f, PoseTime);
	const float Heat = Decay * (.32f * FMath::SmoothStep(ThroatGlowPose, 5.46f, PoseTime)
		+ .68f * FMath::SmoothStep(5.52f, 5.86f, PoseTime));
	if (Heat <= 0.f)
	{
		StopJanyeolLights();
		return;
	}
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	const FTransform Head = Mesh->GetSocketTransform(Definition->HeadBone);
	const FVector Nozzle = Head.TransformPosition(BreathOffset);
	const FVector Jet = Head.TransformVectorNoScale(BreathRotation.Vector()).GetSafeNormal();
	const FVector Mouth = Nozzle + Jet * 32.;
	if (!JanyeolJawLight)
		JanyeolJawLight = MakeFirelight(this, TEXT("EntranceJawFirelight"), Mouth, 445.f, 56.f);
	JanyeolJawLight->SetWorldLocation(Mouth);
	JanyeolJawLight->SetIntensity(520.f * Heat);

	const float Spill = Decay * FMath::SmoothStep(5.55f, 5.84f, PoseTime);
	if (Spill > 0.f && !JanyeolSandLight)
	{
		const FVector Toes = .5 * (Mesh->GetSocketLocation(TEXT("front_toes_L")) + Mesh->GetSocketLocation(TEXT("front_toes_R")));
		FHitResult Hit;
		FCollisionQueryParams Trace(SCENE_QUERY_STAT(JanyeolEntranceFireSpill), false, Boss.Get());
		if (GetWorld()->LineTraceSingleByObjectType(Hit, Toes + FVector::UpVector * 230., Toes - FVector::UpVector * 500.,
			FCollisionObjectQueryParams(ECC_WorldStatic), Trace))
		{
			const FVector Mark = Hit.ImpactPoint + Hit.ImpactNormal * 155.;
			JanyeolSandLight = MakeFirelight(this, TEXT("EntranceSandFirelight"), Mark, 560.f, 88.f);
		}
	}
	if (JanyeolSandLight) JanyeolSandLight->SetIntensity(365.f * Spill);
}

void AknightRaidIntroDirector::StopJanyeolLights()
{
	if (JanyeolJawLight) { JanyeolJawLight->DestroyComponent(); JanyeolJawLight = nullptr; }
	if (JanyeolSandLight) { JanyeolSandLight->DestroyComponent(); JanyeolSandLight = nullptr; }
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
					FRotationMatrix::MakeFromZ(Floor.ImpactNormal).Rotator(), FVector(1.0, 1.0, .43), true, true, ENCPoolMethod::None));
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
	UpdateJanyeolFirelight(Definition->RoarStartTime + (Time - WalkEnd) * Definition->RoarPlayRate);
	if (Crossed(AtRoarPose(FlameStartPose)) && Time < EndFlame && Definition->RoarFlame)
	{
		// Copy the VFX-only socket transform from AM_Janyeol_Breath. Dispatching
		// its montage would also run the combat notify tracks.
		const FName Head = Definition->HeadBone;
		JanyeolFlame = UNiagaraFunctionLibrary::SpawnSystemAttached(Definition->RoarFlame, Mesh, Head,
			BreathOffset, BreathRotation, EAttachLocation::KeepRelativeOffset, true, false, ENCPoolMethod::None, false);
		if (JanyeolFlame.IsValid())
		{
			JanyeolFlame->SetEmitterEnable(TEXT("Embers"), false);
			JanyeolFlame->Activate();
		}
		ShotEffects.Add(JanyeolFlame);
		UE_LOG(Logknight, Log, TEXT("Janyeol entrance ignition at %.3fs on %s (%s)"), Time, *Head.ToString(), *GetNameSafe(JanyeolFlame.Get()));
	}
	// The combat jet emits embers continuously. Open this emitter for only the peak
	// of the shot and allow the few sparks already emitted to finish their own lives.
	if (Crossed(AtRoarPose(5.76f)) && Time < AtRoarPose(5.96f) && JanyeolFlame.IsValid())
		JanyeolFlame->SetEmitterEnable(TEXT("Embers"), true);
	if (Crossed(AtRoarPose(5.96f)) && JanyeolFlame.IsValid())
		JanyeolFlame->SetEmitterEnable(TEXT("Embers"), false);
	if (Crossed(AtRoarPose(5.64f)) && Time < AtRoarPose(5.97f) && Definition->RoarHeat)
	{
		JanyeolHeat = UNiagaraFunctionLibrary::SpawnSystemAttached(Definition->RoarHeat, Mesh, Definition->HeadBone,
			BreathOffset, BreathRotation, EAttachLocation::KeepRelativeOffset, true, true, ENCPoolMethod::None, false);
		ShotEffects.Add(JanyeolHeat);
	}
	if (Crossed(AtRoarPose(5.97f)) && JanyeolHeat.IsValid()) JanyeolHeat->Deactivate();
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
	if (bInitial)
	{
		FPostProcessSettings& Grade = Camera->GetCineCameraComponent()->PostProcessSettings;
		Grade.bOverride_ColorGainMidtones = true;
		Grade.ColorGainMidtones = FVector4(.97, .93, 1.0, 1.0);
		Grade.bOverride_ColorSaturationMidtones = true;
		Grade.ColorSaturationMidtones = FVector4(1., 1., 1., .92);
	}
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
	const float RoarTime = WalkTime - Travel;
	const float RoarPose = Definition->RoarStartTime + RoarTime * Definition->RoarPlayRate;
	const float Push = FMath::SmoothStep(ThroatGlowPose, AudibleIgnitionPose, RoarPose);
	if (Push <= 0.f) return;

	// Move with the first light inside the mouth. The final sightline is fixed
	// to the planted body, with space ahead of the jaw for the fire stream.
	const FVector JawFrame = BodyMark + Facing.RotateVector(Definition->FocusOffset + FVector(245., 0., 56.));
	const FVector RoarEye = BodyMark + Facing.RotateVector(Definition->RoarOffset);
	const FVector HeroEye = RoarEye + (JawFrame - RoarEye).GetSafeNormal() * 58.;
	Eye = FMath::Lerp(Eye, HeroEye, Push);
	Aim = FMath::Lerp(Aim, JawFrame, Push);
	FOV -= 5.f * Push;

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
