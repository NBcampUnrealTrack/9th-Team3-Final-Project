#include "Raid/knightRaidIntroDirector.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Monster/knightMonsterCharacterBase.h"

void AknightRaidIntroDirector::PrepareLandingGroundOffset()
{
	const UAnimSequence* Flight = Definition->Flight;
	if (!Definition->bUseLandingShot || !Flight || !Flight->GetSkeleton()) return;
	const FReferenceSkeleton& Ref = Flight->GetSkeleton()->GetReferenceSkeleton();
	int32 Bone = Ref.FindBoneIndex(Definition->LandingContactBone);
	if (Bone == INDEX_NONE) return;
	const FAnimExtractContext Contact(static_cast<double>(Definition->TouchdownTime));
	FTransform SoleToMesh = FTransform::Identity;
	for (; Bone != INDEX_NONE; Bone = Ref.GetParentIndex(Bone))
	{
		FTransform Local;
		Flight->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Contact, false);
		SoleToMesh = SoleToMesh * Local;
	}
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
	}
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
	const float Start = FMath::Max(WalkEnd - Definition->RoarReframeDuration, Contact + Definition->LandingShakeDuration);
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
			bInRoarShot = true;
		}
		const FVector HeadAnchor = Player->GetActorTransform().TransformPosition(LocalPlayerHeadAtReframe);
		const FVector& Shift = Definition->RoarEyeOffset;
		const FVector RoarEye = HeadAnchor + Forward * Shift.X + Right * Shift.Y + FVector::UpVector * Shift.Z;
		const FVector AimMark = FinalTransform.TransformPositionNoScale(Definition->RoarAimOffset);
		const float Weight = FMath::SmoothStep(Start, FMath::Max(Start + .1f, WalkEnd), Elapsed);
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
	Focus = Landing + FVector::UpVector * (.78 * PlantedHeight);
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
