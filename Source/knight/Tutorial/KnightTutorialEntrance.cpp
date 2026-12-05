#include "Tutorial/KnightTutorialEntrance.h"

#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify_PlaySound.h"
#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Combat/KnightHapticsBridge.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Input/knightInputBufferComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Raid/knightRaidIntroAnimInstance.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "UObject/ConstructorHelpers.h"
#include "knight.h"

const FName UKnightTutorialEntrance::TrainerHeadBone(TEXT("Bip001-Head"));

namespace
{
	// Source seconds in AN_Cheolsan_046_Walk, measured on the skinned soles.
	constexpr float WarningContact = 1.533333f;
	constexpr float HeroContact = .70f;
	constexpr float EndOfStep = 1.15f;
	constexpr float WalkRate = .60f;
	constexpr float ApproachSpeed = 112.f; // cm per source second at unit mesh scale
	constexpr float WarningLead = .24f;
	constexpr float FaceRise = 1.25f;
	constexpr float FaceHold = .52f;
	constexpr float FadeHalfDuration = .21f;
	const FName LeftFoot(TEXT("Bip001-L-Toe0")), RightFoot(TEXT("Bip001-R-Toe0"));

	// Centre of the loaded hoof's LOD0 contact patch, in its two skinning bones'
	// local spaces. Locking the toe pivot alone lets the sole skate as the ankle rolls.
	FVector PlantedSole(const USkeletalMeshComponent& Mesh)
	{
		const FVector FootPoint = Mesh.GetSocketTransform(TEXT("Bip001-L-Foot")).TransformPosition(FVector(13.950, -34.382, 5.432));
		const FVector ToePoint = Mesh.GetSocketTransform(LeftFoot).TransformPosition(FVector(-14.590, 8.031, -1.438));
		return FMath::Lerp(FootPoint, ToePoint, .44995);
	}

	void Pose(USkeletalMeshComponent& Mesh, UAnimSequence* Clip, float Time, float Delta)
	{
		if (auto* Anim = Cast<UknightRaidIntroAnimInstance>(Mesh.GetAnimInstance()))
		{
			Anim->Sample(Clip, Time, Delta);
			Mesh.TickAnimation(0.f, false);
			Mesh.RefreshBoneTransforms();
			Mesh.UpdateBounds();
			Mesh.MarkRenderDynamicDataDirty();
		}
	}
}

UKnightTutorialEntrance::UKnightTutorialEntrance()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	static ConstructorHelpers::FObjectFinder<UAnimSequence> WalkClip(TEXT("/Game/Knight/Creatures/Cheolsan/Animations/AN_Cheolsan_046_Walk"));
	static ConstructorHelpers::FObjectFinder<UAnimMontage> RoarClip(TEXT("/Game/Knight/Creatures/Minotaur/Montages/AM_Minotaur_Roar"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> IdleClip(TEXT("/Game/Knight/Creatures/Cheolsan/Animations/AN_Cheolsan_014_Idle"));
	Walk = WalkClip.Object;
	Idle = IdleClip.Object;
	Footfall.LoadAssets();
	Roar = RoarClip.Object;
}

float UKnightTutorialEntrance::GetWalkDuration() const
{
	return Walk ? (Walk->GetPlayLength() - WarningContact + EndOfStep) / WalkRate : 0.f;
}

bool UKnightTutorialEntrance::Start(APlayerController& InPlayer, AknightMonsterCharacterBase& InTrainer, const AActor* TunnelExit)
{
	if (bStarted || !InPlayer.GetPawn() || !Walk || !Idle || !InTrainer.GetMesh()) return false;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Camera = GetWorld()->SpawnActor<ACineCameraActor>(Params);
	if (!Camera) return false;
	Camera->Tags.Add(TEXT("Tutorial.MinotaurCamera"));
	knightCinematicCamera::ConfigureCineCamera(Camera, 19.f, 5.6f, true);
	auto* Lens = Camera->GetCineCameraComponent();
	Lens->Filmback.SensorHeight = Lens->Filmback.SensorWidth / 2.39f;
	knightCinematicCamera::ApplyCutsceneFilmLook(Lens, knightCinematicCamera::EFilmPreset::Tutorial, 5.6f, 0.f, false);

	// A broad practical fill travels between two lighting marks only at the picture cut.
	Fill = NewObject<UPointLightComponent>(Camera);
	Fill->SetupAttachment(Camera->GetRootComponent());
	Fill->SetMobility(EComponentMobility::Movable);
	Fill->SetIntensityUnits(ELightUnits::Lumens);
	Fill->SetAbsolute(true, false, false);
	Fill->SetIntensity(6200.f);
	Fill->SetSpecularScale(.35f);
	Fill->SetSourceRadius(85.f);
	Fill->SetAttenuationRadius(1050.f);
	Fill->SetCastShadows(false);
	Fill->SetLightColor(FLinearColor(1.f, .87f, .72f));
	Fill->RegisterComponent();


	Player = &InPlayer;
	Trainer = &InTrainer;
	OriginalView = InPlayer.GetViewTarget();
	StartPosition = InTrainer.GetActorLocation();
	Direction = (InPlayer.GetPawn()->GetActorLocation() - StartPosition).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = InTrainer.GetActorForwardVector();
	// Cross the opening before turning to discover the player. A straight approach
	// projects both feet at nearly the same screen X throughout the doorway shot.
	const float CrossingYaw = TunnelExit && FVector::DotProduct(StartPosition - TunnelExit->GetActorLocation(),
		TunnelExit->GetActorRightVector()) > 0.f ? 47.f : -47.f;
	StrideDirection = Direction.RotateAngleAxis(CrossingYaw, FVector::UpVector);
	InTrainer.SetActorRotation(StrideDirection.Rotation());
	InTrainer.GetCharacterMovement()->StopMovementImmediately();
	USkeletalMeshComponent* Mesh = InTrainer.GetMesh();
	OriginalMeshLocation = Mesh->GetRelativeLocation();
	// The movement capsule rides just above the collision floor. The Cheolsan walk's
	// lowest loaded sole sits 0.15 source cm above the mesh datum at full weight.
	const FVector Datum = Mesh->GetComponentLocation();
	FHitResult Floor;
	FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(TutorialStanceFloor), false, &InTrainer);
	GroundQuery.AddIgnoredActor(InPlayer.GetPawn());
	if (GetWorld()->LineTraceSingleByObjectType(Floor, Datum + FVector::UpVector * 40.f, Datum - FVector::UpVector * 40.f,
		FCollisionObjectQueryParams(ECC_WorldStatic), GroundQuery) && Floor.ImpactNormal.Z > .7f)
	{
		const double Gap = Datum.Z + .15 * Mesh->GetComponentScale().GetAbs().Z - Floor.ImpactPoint.Z;
		Mesh->AddWorldOffset(-FVector::UpVector * FMath::Clamp(Gap, 0., 4.));
	}
	PreviousAnimClass = Mesh->GetAnimClass();
	Mesh->SetAnimInstanceClass(UknightRaidIntroAnimInstance::StaticClass());
	if (Roar && !Roar->SlotAnimTracks.IsEmpty() && !Roar->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty())
		RoarMotion = Cast<UAnimSequence>(Roar->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference());

	bPreviousCursor = InPlayer.bShowMouseCursor;
	InPlayer.bShowMouseCursor = false;
	InPlayer.SetIgnoreMoveInput(true);
	InPlayer.SetIgnoreLookInput(true);
	InPlayer.FlushPressedKeys();
	InPlayer.GetPawn()->ConsumeMovementInputVector();
	if (auto* Movement = InPlayer.GetPawn()->GetMovementComponent()) Movement->StopMovementImmediately();
	if (auto* Buffer = InPlayer.GetPawn()->FindComponentByClass<UknightInputBufferComponent>()) Buffer->ClearBuffer();
	if (auto* ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InPlayer.GetPawn())))
	{
		ASC->ClearAbilityInput();
		ASC->AddLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		BlockedInput = ASC;
	}

	bStarted = bPlaying = true;
	SetComponentTickEnabled(true);
	Pose(*Mesh, Walk, WarningContact, 0.f);
	SetUpDoorwayShot(TunnelExit);
	UpdateCamera();
	Footfall.PlayWarning(InTrainer, InPlayer, Mesh->GetSocketLocation(RightFoot));
	UE_LOG(Logknight, Display, TEXT("Tutorial entrance warning: source=%.3f trainer=%s lens=%s"), WarningContact,
		*StartPosition.ToString(), *DoorwayEye.ToString());
	return true;
}

void UKnightTutorialEntrance::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(Dt, TickType, TickFunction);
	if (!bPlaying) return;
	if (!Trainer.IsValid() || !Player.IsValid() || !Player->GetPawn() || !IsValid(Camera)) { Finish(true); return; }
	Footfall.Tick(Dt);
	if (!bDoorwayVisible && ViewHandoff == EViewHandoff::None)
	{
		WarningElapsed += Dt;
		if (WarningElapsed <= WarningLead) return;
		ViewHandoff = EViewHandoff::FadeOut;
		Dt = WarningElapsed - WarningLead;
	}
	if (ViewHandoff != EViewHandoff::None)
	{
		TickViewHandoff(Dt);
		return;
	}

	const float Previous = Elapsed;
	Elapsed += Dt;
	const float WalkEnd = GetWalkDuration();
	const float RoarStart = WalkEnd + FaceRise + FaceHold;
	const float RoarLength = RoarMotion ? RoarMotion->GetPlayLength() : 1.f;
	USkeletalMeshComponent* Mesh = Trainer->GetMesh();
	const float PreviousSource = WarningContact + FMath::Min(Previous, WalkEnd) * WalkRate;
	const float Source = WarningContact + FMath::Min(Elapsed, WalkEnd) * WalkRate;
	const float Plant = Walk->GetPlayLength() + HeroContact;

	if (Previous < WalkEnd)
	{
		// Sweep to the *contact pose* before sampling the rest of a long frame. After contact
		// the supporting hoof determines capsule travel as weight moves onto it.
		auto AdvanceStep = [&](float From, float To)
		{
			if (To <= From) return;
			const FVector OldSole = PlantedSole(*Mesh);
			Pose(*Mesh, Walk, FMath::Fmod(To, Walk->GetPlayLength()), (To - From) / WalkRate);
			FVector Travel = StrideDirection * ((To - From) * ApproachSpeed * Mesh->GetComponentScale().GetAbs().X);
			if (From >= Plant)
			{
				Travel = OldSole - PlantedSole(*Mesh);
				Travel.Z = 0.;
			}
			Trainer->GetCharacterMovement()->MoveSmooth(Travel / (To - From), To - From);
		};

		if (!bPlanted && Source >= Plant)
		{
			AdvanceStep(PreviousSource, Plant);
			bPlanted = true;
			const FVector Hoof = PlantedSole(*Mesh);
			Footfall.PlayPlant(*Trainer, *Player, Hoof);
			UE_LOG(Logknight, Display, TEXT("Tutorial entrance plant: source=%.3f shot=%.3f at=%s"), HeroContact, Elapsed, *Hoof.ToString());
			AdvanceStep(Plant, Source);
		}
		else AdvanceStep(PreviousSource, Source);
	}
	if (Elapsed >= RoarStart && RoarMotion)
	{
		if (!bRoaring)
		{
			bRoaring = true;
			UKnightHapticsBridge::PlayMonsterRoar(Trainer.Get());
			UE_LOG(Logknight, Display, TEXT("Tutorial entrance roar: shot=%.3f travelled=%.1f cm"), Elapsed, FVector::Dist2D(Trainer->GetActorLocation(), StartPosition));
		}
		Pose(*Mesh, RoarMotion, Elapsed - RoarStart, Dt);
		PlaySoundsInRange(*Roar, Previous - RoarStart, Elapsed - RoarStart);
	}
	else if (Elapsed >= WalkEnd)
	{
		Pose(*Mesh, Idle, Elapsed - WalkEnd, Dt);
		if (!bFaceShot)
			Direction = (Player->GetPawn()->GetActorLocation() - Trainer->GetActorLocation()).GetSafeNormal2D();
		const FVector OldSole = PlantedSole(*Mesh);
		const float Turn = FMath::SmoothStep(0.f, .86f, Elapsed - WalkEnd);
		Trainer->SetActorRotation(FQuat::Slerp(StrideDirection.Rotation().Quaternion(), Direction.Rotation().Quaternion(), Turn));
		FVector PivotTravel = OldSole - PlantedSole(*Mesh);
		PivotTravel.Z = 0.;
		if (Dt > SMALL_NUMBER && !PivotTravel.IsNearlyZero())
			Trainer->GetCharacterMovement()->MoveSmooth(PivotTravel / Dt, Dt);
	}

	UpdateCamera();
	if (Elapsed >= RoarStart + RoarLength)
	{
		bReturning = true;
		ViewHandoff = EViewHandoff::FadeOut;
		TickViewHandoff(Elapsed - RoarStart - RoarLength);
	}
}

void UKnightTutorialEntrance::TickViewHandoff(float Dt)
{
	// The chambers are separated by walls. Switch on a distinct, fully covered frame
	// even when a hitch advances past an entire fade.
	if (ViewHandoff == EViewHandoff::CoveredCut)
	{
		AActor* Target = bReturning ? OriginalView.Get() : Camera.Get();
		APawn* Pawn = Player->GetPawn();
		if (!Target) Target = Pawn;
		if (bReturning && Pawn && Target == Pawn && Trainer.IsValid())
		{
			// Turn the gameplay boom on the covered frame so the door jamb clears
			// the trainer even when the player entered along the side of the tunnel.
			FRotator Facing = Player->GetControlRotation();
			Facing.Yaw = (Trainer->GetActorLocation() - Pawn->GetActorLocation()).Rotation().Yaw;
			Player->SetControlRotation(Facing);
		}
		Player->SetViewTarget(Target);
		ViewHandoff = EViewHandoff::FadeIn;
		return;
	}

	const bool bFadingOut = ViewHandoff == EViewHandoff::FadeOut;
	FadeElapsed += Dt;
	const float Progress = FMath::SmoothStep(0.f, FadeHalfDuration, FadeElapsed);
	auto* Manager = Player->PlayerCameraManager.Get();
	if (Manager)
	{
		Manager->SetManualCameraFade(bFadingOut ? Progress : 1.f - Progress, FLinearColor::Black, false);
		bOwnsCameraFade = true;
	}
	if (FadeElapsed < FadeHalfDuration) return;

	FadeElapsed = 0.f;
	if (bFadingOut)
	{
		ViewHandoff = EViewHandoff::CoveredCut;
		return;
	}
	if (Manager) Manager->StopCameraFade();
	bOwnsCameraFade = false;
	ViewHandoff = EViewHandoff::None;
	if (bReturning) Finish(true);
	else bDoorwayVisible = true;
}

void UKnightTutorialEntrance::PlaySoundsInRange(UAnimSequenceBase& Track, float From, float To)
{
	// Dispatch only authored voice cues. A long frame also includes each crossed notify.
	for (const FAnimNotifyEvent& Event : Track.Notifies)
	{
		const auto* Audio = Cast<UAnimNotify_PlaySound>(Event.Notify);
		if (!Audio || !Audio->Sound || Event.GetTriggerTime() <= From || Event.GetTriggerTime() > To) continue;
		const FVector At = Trainer->GetMesh()->GetSocketLocation(TrainerHeadBone);
		Footfall.PlayVoice(*Trainer, Audio->Sound, At, Audio->VolumeMultiplier, Audio->PitchMultiplier);
		UE_LOG(Logknight, Display, TEXT("Tutorial entrance cue %s source=%.3f elapsed=%.3f at=%s"),
			*GetNameSafe(Audio->Sound), Event.GetTriggerTime(), Elapsed, *At.ToString());
	}
}

void UKnightTutorialEntrance::SetUpDoorwayShot(const AActor* TunnelExit)
{
	const FVector Ground = Trainer->GetCharacterMovement()->GetActorFeetLocation();
	const FVector Mouth = TunnelExit ? TunnelExit->GetActorLocation() : Player->GetPawn()->GetActorLocation();
	const FVector Out = TunnelExit ? TunnelExit->GetActorForwardVector().GetSafeNormal2D() : -Direction;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Out);
	const float Side = FVector::DotProduct(StartPosition - Mouth, Right) < 0.f ? -1.f : 1.f;
	// The placed trigger is centred above the tunnel floor. Trace from inside its bore:
	// tracing down from above the vault would place the lens on the roof.
	FVector Centre = Mouth - Out * 126.f;
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(TutorialDoorwayLens), false, Trainer.Get());
	Query.AddIgnoredActor(Player->GetPawn());
	Query.AddIgnoredActor(Camera);
	const bool bHasFloor = GetWorld()->LineTraceSingleByChannel(Hit, Centre, Centre - FVector::UpVector * 450.f, ECC_Visibility, Query);
	Centre.Z = (bHasFloor ? Hit.ImpactPoint.Z : Ground.Z) + 84.f;
	// Frame the actual hoof in the starting and contact poses. The camera remains
	// fixed while it clears the jamb during the swing and takes the weight.
	USkeletalMeshComponent* Mesh = Trainer->GetMesh();
	const FVector First = PlantedSole(*Mesh);
	Pose(*Mesh, Walk, HeroContact, 0.f);
	const float RunUp = (Walk->GetPlayLength() - WarningContact + HeroContact) * ApproachSpeed * Mesh->GetComponentScale().GetAbs().X;
	const FVector Contact = PlantedSole(*Mesh) + StrideDirection * RunUp;
	Pose(*Mesh, Walk, WarningContact, 0.f);
	const FVector RevealLine = FMath::Lerp(First, Contact, .56f) + FVector::UpVector * 26.f;
	DoorwayAim = FMath::Lerp(First, Contact, .70f) + FVector::UpVector * 97.f;
	DoorwayEye = Centre;
	Fill->SetWorldLocation(Ground + Direction * 325.f - FVector::CrossProduct(FVector::UpVector, Direction) * 165.f
		+ FVector::UpVector * 150.f);
	for (float Offset = 136.f; Offset >= -96.f; Offset -= 3.f)
	{
		const FVector Eye = Centre + Side * Right * Offset;
		if (!GetWorld()->OverlapBlockingTestByChannel(Eye, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Query)
			&& !GetWorld()->LineTraceTestByChannel(Eye, RevealLine, ECC_Camera, Query)
			&& !GetWorld()->LineTraceTestByChannel(Eye, Contact + FVector::UpVector * 5.f, ECC_Camera, Query))
		{
			DoorwayEye = Eye;
			break;
		}
	}
}

void UKnightTutorialEntrance::UpdateCamera()
{
	const float WalkEnd = GetWalkDuration();
	const FVector Ground = Trainer->GetCharacterMovement()->GetActorFeetLocation();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Direction);
	const float Height = Trainer->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 2.f;
	if (!bFaceShot && Elapsed >= WalkEnd)
	{
		bFaceShot = true;
		// The threat shifts the head forward and right. These marks are fixed for the
		// whole shot, so the animated jaw and horns never drive the tripod.
		ChestAim = Ground + Height * (.12f * Direction + .05f * Right + .44f * FVector::UpVector);
		FaceAim = Ground + Height * (.28f * Direction + .20f * Right + .68f * FVector::UpVector);
		FaceEye = Ground + Height * (1.33f * Direction + .93f * Right + .48f * FVector::UpVector);
		FCollisionQueryParams Query(SCENE_QUERY_STAT(TutorialPortraitLens), false, Trainer.Get());
		Query.AddIgnoredActor(Player->GetPawn());
		Query.AddIgnoredActor(Camera);
		FHitResult Hit;
		if (GetWorld()->SweepSingleByChannel(Hit, FaceAim, FaceEye, FQuat::Identity,
			ECC_Camera, FCollisionShape::MakeSphere(13.f), Query) && !Hit.bStartPenetrating)
			FaceEye = Hit.Location;
		Fill->SetWorldLocation(Ground + Height * (.99f * Direction - .25f * Right + .85f * FVector::UpVector));
		Fill->SetIntensity(10500.f);
		UE_LOG(Logknight, Display, TEXT("Tutorial entrance portrait: lens=%s face=%s"), *FaceEye.ToString(), *FaceAim.ToString());
	}
	const float Reveal = FMath::SmoothStep(0.f, FaceRise, Elapsed - WalkEnd);
	const FVector Focus = bFaceShot ? FMath::Lerp(ChestAim, FaceAim, Reveal) : DoorwayAim;
	const FVector Eye = bFaceShot ? FaceEye : DoorwayEye;
	UCineCameraComponent* Lens = Camera->GetCineCameraComponent();
	knightCinematicCamera::SetCinematicFOV(Lens, bFaceShot ? FMath::Lerp(72.f, 67.f, Reveal) : 19.f);
	Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
	knightCinematicCamera::UpdateManualFocus(Lens, Eye, Focus);
}

void UKnightTutorialEntrance::Finish(bool bNotify)
{
	if (!bPlaying) return;
	bPlaying = false;
	SetComponentTickEnabled(false);
	Footfall.Stop();
	if (Trainer.IsValid())
	{
		Trainer->GetMesh()->SetRelativeLocation(OriginalMeshLocation);
		Trainer->GetMesh()->SetAnimInstanceClass(PreviousAnimClass);
		Trainer->GetCharacterMovement()->StopMovementImmediately();
	}
	if (Player.IsValid())
	{
		if (bOwnsCameraFade && Player->PlayerCameraManager) Player->PlayerCameraManager->StopCameraFade();
		Player->SetViewTarget(OriginalView.IsValid() ? OriginalView.Get() : Player->GetPawn());
		Player->SetIgnoreLookInput(false);
		Player->SetIgnoreMoveInput(false);
		Player->bShowMouseCursor = bPreviousCursor;
		Player->FlushPressedKeys();
	}
	if (BlockedInput.IsValid()) BlockedInput->RemoveLooseGameplayTag(knightGameplayTags::State_InputBlocked);
	if (Camera) Camera->Destroy();
	Fill = nullptr;
	Camera = nullptr;
	if (bNotify) OnFinished.Broadcast();
}

void UKnightTutorialEntrance::Abort()
{
	Finish(false);
}

void UKnightTutorialEntrance::EndPlay(const EEndPlayReason::Type Reason)
{
	Abort();
	Super::EndPlay(Reason);
}

