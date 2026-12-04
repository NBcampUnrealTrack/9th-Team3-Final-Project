#include "Tutorial/KnightTutorialEntrance.h"

#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify_PlaySound.h"
#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "Camera/knightPlayerCameraManager.h"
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
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Raid/knightRaidIntroAnimInstance.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "UObject/ConstructorHelpers.h"
#include "knight.h"

const FName UKnightTutorialEntrance::TrainerHeadBone(TEXT("Bip001-Head"));

namespace
{
	constexpr float WalkRate = .78f;
	// Planted toes travel backwards at ~82 cm/s in the in-place Cheolsan walk (AN_Cheolsan_046_Walk, scale 1).
	constexpr float StrideSpeed = 82.f;
	constexpr float CameraRise = .48f;
	constexpr float FadeHalfDuration = .21f;
	const FName LeftFoot(TEXT("Bip001-L-Toe0")), RightFoot(TEXT("Bip001-R-Toe0"));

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
	Walk = WalkClip.Object;
	Roar = RoarClip.Object;
}

float UKnightTutorialEntrance::GetWalkDuration() const
{
	return Walk ? Walk->GetPlayLength() / WalkRate : 0.f;
}

bool UKnightTutorialEntrance::Start(APlayerController& InPlayer, AknightMonsterCharacterBase& InTrainer)
{
	if (bStarted || !InPlayer.GetPawn() || !Walk || !InTrainer.GetMesh()) return false;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Camera = GetWorld()->SpawnActor<ACineCameraActor>(Params);
	if (!Camera) return false;
	Camera->Tags.Add(TEXT("Tutorial.MinotaurCamera"));
	knightCinematicCamera::ConfigureCineCamera(Camera, 53.f, 2.8f, false);
	knightCinematicCamera::ApplyCutsceneFilmLook(Camera->GetCineCameraComponent(), knightCinematicCamera::EFilmPreset::Tutorial, 2.8f, 1.25f, false);

	// The trainer is backlit inside the tunnel. This fill exists only with the shot camera.
	Fill = NewObject<UPointLightComponent>(Camera);
	Fill->SetupAttachment(Camera->GetRootComponent());
	Fill->SetMobility(EComponentMobility::Movable);
	Fill->SetIntensityUnits(ELightUnits::Lumens);
	Fill->SetIntensity(3200.f);
	Fill->SetAttenuationRadius(800.f);
	Fill->SetCastShadows(false);
	Fill->SetLightColor(FLinearColor(1.f, .87f, .72f));
	Fill->RegisterComponent();
	Fill->SetRelativeLocation(FVector(25, -85, 75));

	Player = &InPlayer;
	Trainer = &InTrainer;
	OriginalView = InPlayer.GetViewTarget();
	StartPosition = InTrainer.GetActorLocation();
	Direction = (InPlayer.GetPawn()->GetActorLocation() - StartPosition).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = InTrainer.GetActorForwardVector();
	InTrainer.SetActorRotation(Direction.Rotation());
	InTrainer.GetCharacterMovement()->StopMovementImmediately();
	USkeletalMeshComponent* Mesh = InTrainer.GetMesh();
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
	Pose(*Mesh, Walk, 0.f, 0.f);
	SmoothedHead = Mesh->GetSocketLocation(TrainerHeadBone);
	UpdateCamera(0.f);
	ViewHandoff = EViewHandoff::FadeOut;
	UE_LOG(Logknight, Display, TEXT("Tutorial entrance started: player=%s trainer=%s walk=%.2fs"),
		*InPlayer.GetPawn()->GetActorLocation().ToString(), *StartPosition.ToString(), GetWalkDuration());
	return true;
}

void UKnightTutorialEntrance::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(Dt, TickType, TickFunction);
	if (!bPlaying) return;
	if (!Trainer.IsValid() || !Player.IsValid() || !IsValid(Camera)) { Finish(true); return; }
	if (ViewHandoff != EViewHandoff::None)
	{
		TickViewHandoff(Dt);
		return;
	}

	const float Previous = Elapsed;
	Elapsed += Dt;
	const float WalkEnd = GetWalkDuration();
	const float RoarStart = WalkEnd + CameraRise;
	const float RoarLength = RoarMotion ? RoarMotion->GetPlayLength() : .7f;
	const float BlendStart = RoarStart + RoarLength;
	auto* Mesh = Trainer->GetMesh();
	const float MovingTime = FMath::Min(Elapsed, WalkEnd) - FMath::Min(Previous, WalkEnd);
	if (MovingTime > 0)
	{
		// Use normal floor and capsule sweeps, including the marked tunnel's change of floor height.
		Trainer->GetCharacterMovement()->MoveSmooth(Direction * StrideSpeed * WalkRate * Mesh->GetComponentScale().GetAbs().Y, MovingTime);
	}
	const bool bUseRoar = RoarMotion && Elapsed >= RoarStart;
	const float Sample = bUseRoar ? Elapsed - RoarStart : FMath::Min(Elapsed, WalkEnd) * WalkRate;
	Pose(*Mesh, bUseRoar ? RoarMotion.Get() : Walk.Get(), Sample, Dt);
	if (MovingTime > 0) PlaySoundsInRange(*Walk, Previous * WalkRate, FMath::Min(Elapsed, WalkEnd) * WalkRate);
	if (bUseRoar)
	{
		if (!bRoaring)
		{
			bRoaring = true;
			UKnightHapticsBridge::PlayMonsterRoar(Trainer.Get());
			if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(Player->PlayerCameraManager))
			{
				CameraManager->PlayHeavyImpactShake(0.60f);
			}
			UE_LOG(Logknight, Display, TEXT("Tutorial entrance roar: walked %.1f cm"), FVector::Dist2D(Trainer->GetActorLocation(), StartPosition));
		}
		PlaySoundsInRange(*Roar, Previous - RoarStart, Elapsed - RoarStart);
	}
	if (Elapsed >= BlendStart)
	{
		bReturning = true;
		ViewHandoff = EViewHandoff::FadeOut;
		TickViewHandoff(Elapsed - BlendStart);
	}
	else UpdateCamera(Dt);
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
}

void UKnightTutorialEntrance::PlaySoundsInRange(UAnimSequenceBase& Track, float From, float To)
{
	// The pose sampler suppresses gameplay notifies. Dispatch just the authored audio cues
	// across the complete time interval, including on a slow frame that crosses a contact.
	for (const FAnimNotifyEvent& Event : Track.Notifies)
	{
		const auto* Audio = Cast<UAnimNotify_PlaySound>(Event.Notify);
		if (!Audio || !Audio->Sound || Event.GetTriggerTime() <= From || Event.GetTriggerTime() > To) continue;
		const bool bStep = &Track == Walk.Get();
		auto* Mesh = Trainer->GetMesh();
		const FVector Left = Mesh->GetSocketLocation(LeftFoot);
		const FVector Right = Mesh->GetSocketLocation(RightFoot);
		const FVector At = bStep ? (Left.Z < Right.Z ? Left : Right) : Mesh->GetSocketLocation(TrainerHeadBone);
		UGameplayStatics::PlaySoundAtLocation(this, Audio->Sound, At, Audio->VolumeMultiplier, Audio->PitchMultiplier);
		UE_LOG(Logknight, Display, TEXT("Tutorial entrance cue %s source=%.3f elapsed=%.3f at=%s"),
			*GetNameSafe(Audio->Sound), Event.GetTriggerTime(), Elapsed, *At.ToString());
	}
}

void UKnightTutorialEntrance::UpdateCamera(float Dt)
{
	auto* Mesh = Trainer->GetMesh();
	const FVector Feet = (Mesh->GetSocketLocation(LeftFoot) + Mesh->GetSocketLocation(RightFoot)) * .5;
	const FVector Ground = Trainer->GetCharacterMovement()->GetActorFeetLocation();
	const float H = Trainer->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 2.f;
	const FVector Side(-Direction.Y, Direction.X, 0);
	const FVector HeadPosition = Mesh->GetSocketLocation(TrainerHeadBone);
	SmoothedHead = FMath::Lerp(SmoothedHead, HeadPosition, 1.f - FMath::Exp(-7.f * Dt));
	const FVector LowFocus(Feet.X, Feet.Y, FMath::Max(Ground.Z + H * .09f, Feet.Z));
	const FVector HighFocus = SmoothedHead + FVector::UpVector * H * .05f;
	const float RiseLinear = FMath::Clamp((Elapsed - GetWalkDuration()) / FMath::Max(CameraRise, 0.01f), 0.f, 1.f);
	const float Rise = FMath::SmoothStep(0.f, 1.f, RiseLinear);
	const FVector Focus = FMath::Lerp(LowFocus, HighFocus, Rise);
	const FVector LowEye = LowFocus + H * (.60f * Direction + .23f * Side + .025f * FVector::UpVector);
	// Keep the lens below, and to one side of, the authored longitudinal ceiling pipe
	// even when the roar throws the head up. Track the face with the look direction only.
	const FVector HighEye = Ground + H * (.77f * Direction + .55f * Side + .65f * FVector::UpVector);
	FVector Eye = FMath::Lerp(LowEye, HighEye, Rise);
	UCineCameraComponent* const CineComp = Camera->GetCineCameraComponent();
	knightCinematicCamera::SetCinematicFOV(CineComp, FMath::Lerp(53.f, 68.f, Rise));
	FCollisionQueryParams Query(SCENE_QUERY_STAT(TutorialEntranceCamera), false, Trainer.Get());
	Query.AddIgnoredActor(Player->GetPawn());
	Query.AddIgnoredActor(Camera);
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, LowEye, Eye, FQuat::Identity, ECC_Camera,
		FCollisionShape::MakeSphere(10.f), Query) && !Hit.bStartPenetrating)
		Eye = Hit.Location + Hit.Normal * 3.f;
	if (GetWorld()->SweepSingleByChannel(Hit, Focus, Eye, FQuat::Identity, ECC_Camera,
		FCollisionShape::MakeSphere(10.f), Query) && !Hit.bStartPenetrating)
		Eye = Hit.Location + Hit.Normal * 3.f;
	const TArray<const AActor*> IgnoredForFloor = { Trainer.Get(), Player->GetPawn(), Camera.Get() };
	Eye = knightCinematicCamera::ClampToSafeSpace(GetWorld(), Focus, Eye, IgnoredForFloor, 50.f, 20.f);
	Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
	knightCinematicCamera::UpdateManualFocus(CineComp, Eye, Focus);
}

void UKnightTutorialEntrance::Finish(bool bNotify)
{
	if (!bPlaying) return;
	bPlaying = false;
	SetComponentTickEnabled(false);
	if (Trainer.IsValid())
	{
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

