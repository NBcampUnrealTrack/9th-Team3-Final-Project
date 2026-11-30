#include "Camera/knightCameraMode_LockOn.h"

#include "Combat/knightTargetLockComponent.h"
#include "GameFramework/Actor.h"

UknightCameraMode_LockOn::UknightCameraMode_LockOn()
{
	ArmLength = 380.f;
	FieldOfView = 82.f;
	PivotLagSpeed = 8.f;
}

void UknightCameraMode_LockOn::OnActivation()
{
	Super::OnActivation();
	CurrentExtraArm = 0.f;
	CurrentExtraHeight = 0.f;
	CurrentExtraFOV = 0.f;
	CurrentElevationAlpha = 0.f;
}

float UknightCameraMode_LockOn::GetArmLength(const FRotator& ViewRotation) const
{
	const float NormalizedPitch = FRotator::NormalizeAxis(ViewRotation.Pitch);
	const float EffectiveLookUpScale = FMath::Lerp(LookUpArmScale, FMath::Max(LookUpArmScale, 0.92f), CurrentElevationAlpha);
	const float UpScale = NormalizedPitch > 0.f
		? FMath::Lerp(1.f, EffectiveLookUpScale, FMath::Clamp(NormalizedPitch / 40.f, 0.f, 1.f))
		: 1.f;
	// 비행·도약 보스를 올려다볼 때는 기본 3인칭의 상향 줌인(0.55배 축소)을 완화해 공중 보스가 화면 밖으로 잘리지 않게 한다.
	// 바닥·수면 침투 방지는 UpdateView의 MinCameraZ와 OcclusionHandler 수면 클램핑이 보장한다.
	const float PitchScaledBaseArm = Super::GetArmLength(ViewRotation);
	const float BaseArm = FMath::Lerp(PitchScaledBaseArm, FMath::Max(PitchScaledBaseArm, ArmLength), CurrentElevationAlpha * 0.85f);
	const float EffectiveMaxArm = FMath::Lerp(MaxArmLength, FMath::Max(MaxArmLength, MaxElevatedArmLength), CurrentElevationAlpha);
	return FMath::Min(BaseArm + CurrentExtraArm * UpScale, EffectiveMaxArm);
}

void UknightCameraMode_LockOn::UpdateView(float DeltaTime)
{
	float TargetExtraArm = 0.f;
	float TargetExtraHeight = 0.f;
	float TargetExtraFOV = 0.f;
	float TargetElevationAlpha = 0.f;

	const AActor* const Owner = GetTargetActor();
	const UknightTargetLockComponent* const TargetLock = Owner ? Owner->FindComponentByClass<UknightTargetLockComponent>() : nullptr;
	FVector LockedLocation;
	if (TargetLock && TargetLock->GetLockedCameraLocation(LockedLocation))
	{
		const float Radius = TargetLock->GetLockedTargetRadius();
		const float Distance = FVector::Dist2D(Owner->GetActorLocation(), LockedLocation);
		const float Elevation = FMath::Max(0.f, static_cast<float>(LockedLocation.Z - Owner->GetActorLocation().Z) - ElevationStartHeight);
		const float ElevationArm = FMath::Min(Elevation * ArmPerElevation, MaxElevationExtraArm);
		TargetExtraArm = Radius * ArmPerTargetRadius + Distance * ArmPerDistance + ElevationArm;
		TargetExtraHeight = Radius * PivotHeightPerTargetRadius;
		TargetExtraFOV = FMath::Min(Elevation * FOVPerElevation, MaxElevationExtraFOV);
		TargetElevationAlpha = MaxElevationExtraFOV > KINDA_SMALL_NUMBER
			? FMath::Clamp(TargetExtraFOV / MaxElevationExtraFOV, 0.f, 1.f)
			: FMath::Clamp(Elevation / 600.f, 0.f, 1.f);
	}

	CurrentExtraArm = FMath::FInterpTo(CurrentExtraArm, TargetExtraArm, DeltaTime, FramingInterpSpeed);
	CurrentExtraHeight = FMath::FInterpTo(CurrentExtraHeight, TargetExtraHeight, DeltaTime, FramingInterpSpeed);
	CurrentExtraFOV = FMath::FInterpTo(CurrentExtraFOV, TargetExtraFOV, DeltaTime, FramingInterpSpeed);
	CurrentElevationAlpha = FMath::FInterpTo(CurrentElevationAlpha, TargetElevationAlpha, DeltaTime, FramingInterpSpeed);

	const FVector BasePivotOffset = PivotOffset;
	PivotOffset.Z += CurrentExtraHeight;
	Super::UpdateView(DeltaTime);
	PivotOffset = BasePivotOffset;
	View.FieldOfView = FMath::Clamp(View.FieldOfView + CurrentExtraFOV, 5.f, 130.f);
}
