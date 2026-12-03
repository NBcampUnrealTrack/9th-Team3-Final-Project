#include "Raid/knightRaidIntroDirector.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "knight.h"

namespace
{
	// The pressure front covers the distance between the first toe and the player's
	// boots at this world speed. The three marks release local grit as it passes.
	constexpr float DustSpeed = 2350.f;
	constexpr float DustMarkFractions[] = {.17f, .57f, .97f};
	constexpr float DustMarkOffsets[] = {65.f, -82.f, 52.f};

	bool SampleToe(const UAnimSequence& Flight, FName Toe, float Time, FTransform& ToMesh)
	{
		const FReferenceSkeleton& Ref = Flight.GetSkeleton()->GetReferenceSkeleton();
		int32 Bone = Ref.FindBoneIndex(Toe);
		if (Bone == INDEX_NONE) return false;
		const FAnimExtractContext Sample(static_cast<double>(Time));
		ToMesh = FTransform::Identity;
		for (; Bone != INDEX_NONE; Bone = Ref.GetParentIndex(Bone))
		{
			FTransform Local;
			Flight.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Sample, false);
			ToMesh = ToMesh * Local;
		}
		return true;
	}
}

void AknightRaidIntroDirector::PrepareLandingGroundOffset()
{
	const UAnimSequence* Flight = Definition->Flight;
	if (!Definition->bUseLandingShot || !Flight || !Flight->GetSkeleton()) return;
	FTransform SoleToMesh;
	if (!SampleToe(*Flight, Definition->LandingContactBone, Definition->TouchdownTime, SoleToMesh)) return;
	const FTransform MeshToBoss = Boss->GetMesh()->GetComponentTransform().GetRelativeTransform(Boss->GetActorTransform());
	const FVector Sole = (SoleToMesh * MeshToBoss * FinalTransform).TransformPosition(Definition->LandingSoleOffset);
	const FVector Up = FVector::UpVector * Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FHitResult Floor;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroLandingMark), true, Boss.Get());
	Query.AddIgnoredActor(PC->GetPawn());
	if (GetWorld()->LineTraceSingleByChannel(Floor, Sole + Up, Sole - Up, ECC_Visibility, Query)
		&& Boss->GetCharacterMovement()->IsWalkable(Floor))
	{
		// Move the skin by at most a walkable step. The arena sweep still owns the combat capsule.
		const double Limit = Boss->GetCharacterMovement()->MaxStepHeight;
		LandingGroundOffset = FMath::Clamp(Floor.ImpactPoint.Z - Sole.Z, -Limit, Limit);
		DustOrigin = Floor.ImpactPoint;
		const FVector ToPlayer = PC->GetPawn()->GetActorLocation() - DustOrigin;
		DustHeading = ToPlayer.GetSafeNormal2D();
		DustReach = ToPlayer.Size2D();
		if (DustReach > 0.f && Definition->LandingGroundMaterial)
		{
			// Warm the projection while the camera is still on the perch. The engine's
			// fallback decal covers its entire volume and must never appear on the arena.
			Definition->LandingGroundMaterial->CacheShaders();
			LandingFront = NewObject<UDecalComponent>(this);
			LandingFront->SetVisibility(false);
			LandingFrontMaterial = UMaterialInstanceDynamic::Create(Definition->LandingGroundMaterial, this);
			LandingFrontMaterial->SetVectorParameterValue(TEXT("Contact"), FLinearColor(DustOrigin));
			LandingFrontMaterial->SetVectorParameterValue(TEXT("Heading"), FLinearColor(DustHeading));
			LandingFrontMaterial->SetScalarParameterValue(TEXT("Reach"), DustReach);
			LandingFrontMaterial->SetScalarParameterValue(TEXT("Radius"), 0.f);
			LandingFrontMaterial->SetScalarParameterValue(TEXT("ContactAge"), -2.f);
			LandingFront->SetDecalMaterial(LandingFrontMaterial);
			const float Extent = DustReach + 400.f;
			LandingFront->DecalSize = FVector(430., Extent, Extent);
			LandingFront->SetWorldLocationAndRotation(DustOrigin, FRotator(-90., 0., 0.));
			LandingFront->SetFadeScreenSize(0.f);
			LandingFront->RegisterComponent();
		}
	}
}

void AknightRaidIntroDirector::EmitGroundDust(UNiagaraSystem* System, FVector Mark, FVector Direction, const FVector& Scale)
{
	if (!System) return;
	FHitResult Floor;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HeukgwanGroundDust), true, Boss.Get());
	Query.AddIgnoredActor(PC->GetPawn());
	const FVector Up(0., 0., 650.);
	if (GetWorld()->LineTraceSingleByChannel(Floor, Mark + Up, Mark - Up, ECC_Visibility, Query)
		&& Boss->GetCharacterMovement()->IsWalkable(Floor))
	{
		const FRotator Axis = FRotationMatrix::MakeFromZX(Floor.ImpactNormal, Direction).Rotator();
		ShotEffects.Add(UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System,
			Floor.ImpactPoint + Floor.ImpactNormal * 6., Axis, Scale, true, true, ENCPoolMethod::None, false));
	}
}

void AknightRaidIntroDirector::TickHeukgwanGroundCues(float PreviousTime, float Time)
{
	const float Lift = Definition->CloseDuration + Definition->LiftOffTime;
	auto Crossed = [PreviousTime, Time](float Cue) { return PreviousTime < Cue && Cue <= Time; };
	const bool bWeightShift = Crossed(Lift - .31f);
	const bool bLift = Crossed(Lift);
	if ((bWeightShift || bLift) && Definition->Flight && Definition->Flight->GetSkeleton())
	{
		// The projecting lip of the stair has no Visibility collision under the capsule.
		// Both hind soles are authored against its treads during this loaded pose.
		const FTransform MeshToBoss = Boss->GetMesh()->GetComponentTransform().GetRelativeTransform(Boss->GetActorTransform());
		const FTransform Perch = MeshToBoss * FTransform(LaunchRotation, WalkStart, Boss->GetActorScale3D());
		for (const double Side : {-1., 1.})
		{
			const FName Toe = Side < 0. ? TEXT("hind_toe_01_02_L") : TEXT("hind_toe_01_02_R");
			FTransform ToeToMesh;
			if (!SampleToe(*Definition->Flight, Toe, FMath::Max(0.f, Definition->LiftOffTime - .31f), ToeToMesh)) continue;
			const FVector Mark = (ToeToMesh * Perch).TransformPosition(Definition->LandingSoleOffset) + FVector::UpVector * 7.;
			const FRotator Axis = (LaunchRotation.GetRightVector() * Side - LaunchRotation.GetForwardVector() * .40).Rotation();
			auto SpawnFromToe = [&](UNiagaraSystem* System, const FVector& Scale)
			{
				if (!System) return;
				if (auto* FX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, Mark, Axis, Scale, true, true, ENCPoolMethod::None, false))
				{
					ShotEffects.Add(FX);
					UE_LOG(Logknight, Verbose, TEXT("Heukgwan perch: %s from %s at %.3fs: %s"),
						*GetNameSafe(System), *Toe.ToString(), Time, *Mark.ToCompactString());
				}
			};
			if (bWeightShift && Side < 0.) SpawnFromToe(Definition->PerchDust, FVector(.95, .95, .62));
			if (bLift)
			{
				SpawnFromToe(Definition->LandingDrift, FVector(2.05, 1.46, .87));
				// The radial sheet clears the parapet in the wide shot and lingers at the
				// last planted foot as the two shorter streaks travel in opposite directions.
				if (Side < 0.) SpawnFromToe(Definition->LandingDust, FVector(.35, .35, .70));
			}
		}
	}
	if (DustReach <= 0.f) return;
	UpdateLandingFront(Time);
	if (LandingImpactAt < 0.f) return;
	const float Radius = (Time - LandingImpactAt) * DustSpeed;
	const FVector Lateral(-DustHeading.Y, DustHeading.X, 0.);
	while (NextDustMark < UE_ARRAY_COUNT(DustMarkFractions) && Radius >= DustReach * DustMarkFractions[NextDustMark])
	{
		const float Fraction = DustMarkFractions[NextDustMark];
		const FVector GroundMark = DustOrigin + DustHeading * (DustReach * Fraction) + Lateral * DustMarkOffsets[NextDustMark];
		const float Size = FMath::Lerp(1.15f, .67f, Fraction);
		EmitGroundDust(Definition->LandingDrift, GroundMark, DustHeading, FVector(Size, Size * 1.30, Size * .44));
		UE_LOG(Logknight, Verbose, TEXT("Heukgwan entrance dust front %.0f%% at %.3fs: %s"),
			100.f * Fraction, Time, *GroundMark.ToCompactString());
		++NextDustMark;
	}
}

void AknightRaidIntroDirector::UpdateLandingFront(float Time)
{
	const float PredictedContact = Definition->CloseDuration + Definition->LandingTime();
	const float Age = LandingImpactAt >= 0.f ? Time - LandingImpactAt : FMath::Min(Time - PredictedContact, -.001f);
	const float Duration = (DustReach + 450.f) / DustSpeed;
	if (Age < -1.05f || !LandingFront) return;
	if (Age > Duration)
	{
		StopHeukgwanGroundCues();
		return;
	}
	LandingFrontMaterial->SetScalarParameterValue(TEXT("ContactAge"), Age);
	LandingFrontMaterial->SetScalarParameterValue(TEXT("Radius"), FMath::Max(Age, 0.f) * DustSpeed);
	if (!LandingFront->IsVisible() && Definition->LandingGroundMaterial->IsComplete())
		LandingFront->SetVisibility(true);
}

void AknightRaidIntroDirector::StopHeukgwanGroundCues()
{
	if (LandingFront) LandingFront->DestroyComponent();
	LandingFront = nullptr;
	LandingFrontMaterial = nullptr;
}

void AknightRaidIntroDirector::ApplyLandingMeshOffset(double Height)
{
	if (FMath::IsNearlyEqual(Height, AppliedLandingOffset, 0.001)) return;
	Boss->GetMesh()->AddWorldOffset(FVector::UpVector * (Height - AppliedLandingOffset), false, nullptr, ETeleportType::TeleportPhysics);
	AppliedLandingOffset = Height;
}

void AknightRaidIntroDirector::FrameLanding(float WalkEnd, FVector& Eye, FVector& CollisionOrigin)
{
	const APawn* Player = PC->GetPawn();
	const auto* Capsule = Cast<UCapsuleComponent>(Player->GetRootComponent());
	const double HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : Player->GetSimpleCollisionHalfHeight();
	const FVector Feet = Player->GetActorLocation() - FVector::UpVector * HalfHeight;
	const FVector Landing = FinalTransform.GetLocation() - FVector::UpVector * Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Forward = (Landing - Feet).GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector Offset = Definition->ShoulderOffset;
	const FVector Pivot = Feet + FVector::UpVector * Offset.Z;
	const FVector ShoulderEye = Pivot + Forward * Offset.X + Right * Offset.Y;
	int32 Width = 0, Height = 0;
	PC->GetViewportSize(Width, Height);
	const double ShotAspect = FMath::Max(2.39, static_cast<double>(Width) / FMath::Max(Height, 1));
	const float Contact = LandingImpactAt >= 0.f ? LandingImpactAt : Definition->CloseDuration + Definition->LandingTime();
	// As the shadow enters the landing shot, separate the cool plates from the warmer
	// silt. Only this cine camera owns the grade; its outgoing POV blends with gameplay.
	FPostProcessSettings& Grade = Camera->GetCineCameraComponent()->PostProcessSettings;
	const float ShadowGrade = FMath::SmoothStep(Contact - 1.15f, Contact, Elapsed);
	Grade.bOverride_ColorGainShadows = true;
	Grade.ColorGainShadows = FVector4(1. + .025 * ShadowGrade, 1., 1. + .075 * ShadowGrade, 1.);
	// Hold the Knight's wide shoulder shot through foot contact, the kick and leg compression.
	// The cut's source clock follows the landing pose even while the performance is slowed.
	constexpr float CompressionHold = .45f;
	const float Start = FMath::Max(WalkEnd - Definition->RoarReframeDuration,
		Contact + FMath::Max(CompressionHold, Definition->LandingShakeDuration));
	if (Elapsed >= Start)
	{
		if (!bInRoarShot)
		{
			const auto* Knight = Cast<ACharacter>(Player);
			const auto* Mesh = Knight ? Knight->GetMesh() : nullptr;
			const FVector Head = Mesh && Mesh->DoesSocketExist(Definition->PlayerRoarSocket)
				? Mesh->GetSocketLocation(Definition->PlayerRoarSocket) : Player->GetPawnViewLocation();
			LocalPlayerHeadAtReframe = Player->GetActorTransform().InverseTransformPosition(Head);
			RoarBlendFrom = Camera->GetActorTransform();
			RoarBlendFromFOV = Camera->GetCameraComponent()->FieldOfView;
			RoarPushEndsAt = Start + FMath::Max(.90f, Definition->RoarReframeDuration);
			bInRoarShot = true;
		}
		const FVector HeadAnchor = Player->GetActorTransform().TransformPosition(LocalPlayerHeadAtReframe);
		const FVector& Shift = Definition->RoarEyeOffset;
		const FVector RoarEye = HeadAnchor + Forward * Shift.X + Right * Shift.Y + FVector::UpVector * Shift.Z;
		const FVector AimMark = FinalTransform.TransformPositionNoScale(Definition->RoarAimOffset);
		const float Weight = FMath::SmoothStep(Start, RoarPushEndsAt, Elapsed);
		Eye = FMath::Lerp(RoarBlendFrom.GetLocation(), RoarEye, Weight);
		CollisionOrigin = FMath::Lerp(Pivot, HeadAnchor, Weight);
		// Blend sightlines at the same subject depth. At full weight the world-space
		// target and lens are independent of both characters' animated bones.
		const FVector StartAim = RoarBlendFrom.GetLocation() + RoarBlendFrom.GetRotation().GetForwardVector()
			* FVector::Dist(RoarBlendFrom.GetLocation(), AimMark);
		Focus = FMath::Lerp(StartAim, AimMark, Weight);
		const double Lens = FMath::RadiansToDegrees(2. * FMath::Atan(ShotAspect / 2.39
			* FMath::Tan(FMath::DegreesToRadians(Definition->RoarShotFOV * .5))));
		knightCinematicCamera::SetCinematicFOV(Camera->GetCineCameraComponent(), static_cast<float>(FMath::Lerp<double>(RoarBlendFromFOV, Lens, Weight)));
		return;
	}

	// Plant the camera on the empty mark before the descending body enters from above.
	// Use the floor and the landed capsule to compose the whole impact, not the airborne
	// head. The player silhouette and horizon remain still as a reference for the fall.
	Eye = ShoulderEye;
	CollisionOrigin = Pivot;
	const double PlantedHeight = Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	// Hold the fixed sightline high enough for the outstretched neck at first contact.
	// Angle the mark up by about 6.5 degrees at any player-to-landing distance.
	const double Headroom = .115 * FVector::Dist2D(ShoulderEye, Landing);
	Focus = Landing + FVector::UpVector * (.78 * PlantedHeight + Headroom);
	const double Lens = FMath::RadiansToDegrees(2. * FMath::Atan(ShotAspect / 2.39
		* FMath::Tan(FMath::DegreesToRadians(Definition->ShoulderFOV * .5))));
	knightCinematicCamera::SetCinematicFOV(Camera->GetCineCameraComponent(), static_cast<float>(Lens));
}

void AknightRaidIntroDirector::FrameTakeoff(const FVector& Eye, float Weight, float DeltaSeconds)
{
	const FVector Heading = (Focus - Eye).GetSafeNormal2D();
	const USkeletalMeshComponent* Mesh = Boss->GetMesh();
	const FTransform& MeshTransform = Mesh->GetComponentTransform();
	const double Distance = FVector::Dist(Eye, Focus);
	const double Aim = FMath::Atan2(Focus.Z - Eye.Z, (Focus - Eye).Dot(Heading));
	double Top = Aim, Bottom = Aim;
	auto Include = [&](const FVector& Point)
	{
		const FVector Offset = Point - Eye;
		const double Angle = FMath::Atan2(Offset.Z, Offset.Dot(Heading));
		Top = FMath::Max(Top, Angle);
		Bottom = FMath::Min(Bottom, Angle);
	};
	// Fixed skeletal bounds miss the tips of the raised wings. Fit the evaluated
	// pose after resolving lens collision, retaining the step as a scale reference.
	for (const FTransform& Bone : Mesh->GetComponentSpaceTransforms())
		Include(MeshTransform.TransformPosition(Bone.GetTranslation()));
	const double Lift = FMath::Max(0., Boss->GetActorLocation().Z - WalkStart.Z);
	const double HalfHeight = Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector StartTread = WalkStart + LaunchRotation.RotateVector(FVector(310., 0., -HalfHeight));
	const FVector UnderBody = Boss->GetActorLocation() - HalfHeight * FVector::UpVector;
	const double ReleaseTread = FMath::SmoothStep(FlightApexProgress * .55, FlightApexProgress, FlightPathProgress);
	Include(FMath::Lerp(StartTread + .22 * Lift * FVector::UpVector, UnderBody, ReleaseTread));
	const double Margin = FMath::DegreesToRadians(2.0);
	// Frame visible skin, including the muzzle and the wing membranes beyond the
	// skeleton. Lead the tilt before the impulse so they clear the top letterbox
	// even on the fast frames immediately following toe-off.
	const double ToeOff = Definition->CloseDuration + Definition->LiftOffTime;
	const double LaunchLead = FMath::SmoothStep(ToeOff - .12, ToeOff + .16, static_cast<double>(Elapsed));
	Top += Margin + FMath::DegreesToRadians(15.) * LaunchLead;
	Bottom -= Margin;
	int32 Width, Height;
	PC->GetViewportSize(Width, Height);
	const double Aspect = FMath::Max(2.39, Height > 0 ? static_cast<double>(Width) / Height : 2.39);
	const double RequiredFOV = FMath::RadiansToDegrees(2. * FMath::Atan(Aspect * FMath::Tan(.5 * (Top - Bottom))));
	const double Lens = FMath::Max<double>(Definition->FieldOfView, RequiredFOV);
	auto* CameraComponent = Camera->GetCameraComponent();
	double FOV = FMath::Max(Lens, FMath::FInterpTo<double>(CameraComponent->FieldOfView, Lens, DeltaSeconds, 3.));
	const double HalfAngle = FMath::Atan(FMath::Tan(FMath::DegreesToRadians(.5 * FOV)) / Aspect);
	const double Pitch = FMath::Clamp(Aim, Top - HalfAngle, Bottom + HalfAngle);
	const FRotator Look(FMath::RadiansToDegrees(Pitch), Heading.Rotation().Yaw, 0.);
	const FVector Forward = Look.Vector(), Right(-Heading.Y, Heading.X, 0.);
	double WingSpan = 0.;
	for (const FTransform& Bone : Mesh->GetComponentSpaceTransforms())
	{
		const FVector Offset = MeshTransform.TransformPosition(Bone.GetTranslation()) - Eye;
		WingSpan = FMath::Max(WingSpan, FMath::Abs(Offset.Dot(Right)) / FMath::Max(1., Offset.Dot(Forward)));
	}
	FOV = FMath::Max(FOV, FMath::RadiansToDegrees(2. * (FMath::Atan(WingSpan) + Margin)));
	Focus = FMath::Lerp(Focus, Eye + Distance * Look.Vector(), Weight);
	knightCinematicCamera::SetCinematicFOV(Camera->GetCineCameraComponent(), static_cast<float>(FMath::Lerp<double>(Definition->FieldOfView, FOV, Weight)));
}
