#include "Monster/knightCollapseAfterglowComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"

namespace
{
const FName WingRoot[] = {TEXT("wing_root_L"), TEXT("wing_root_R")};
const FName Elbow[] = {TEXT("forearm_L"), TEXT("forearm_R")};
const FName Paw[] = {TEXT("front_paw_L"), TEXT("front_paw_R")};
constexpr float AfterglowDuration = 1.55f;
}

UknightCollapseAfterglowComponent::UknightCollapseAfterglowComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	SetCastShadow(false);
	bReceivesDecals = false;
}

void UknightCollapseAfterglowComponent::Play(USkeletalMeshComponent& Body, UStaticMesh& Card, const FVector& Feet)
{
	auto* Glow = NewObject<UknightCollapseAfterglowComponent>(Body.GetOwner(), NAME_None, RF_Transient);
	Glow->SetupAttachment(&Body);
	Glow->SetAbsolute(false, true, true);
	Glow->SetStaticMesh(&Card);
	Glow->SetNumCustomDataFloats(1);
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Glow->AddInstance(FTransform::Identity);
		Glow->SetCustomDataValue(Index, 0, float(Index));
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FVector At = Body.GetSocketLocation(Paw[Side]);
		const FVector Floor(At.X, At.Y, Feet.Z);
		FHitResult Hit;
		const bool bHit = Body.GetWorld()->LineTraceSingleByChannel(Hit, Floor + FVector::UpVector * 180.,
		    Floor - FVector::UpVector * 300., ECC_WorldStatic, FCollisionQueryParams(SCENE_QUERY_STAT(CollapseAfterglow), false, Body.GetOwner()));
		Glow->Ground[Side] = bHit ? FPlane(Hit.ImpactPoint, Hit.ImpactNormal) : FPlane(Floor, FVector::UpVector);
	}
	Glow->RegisterComponent();
	Glow->AddTickPrerequisiteComponent(&Body);
	Glow->UpdatePose(Body);
}

void UknightCollapseAfterglowComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTick)
{
	Super::TickComponent(DeltaTime, TickType, ThisTick);
	Elapsed += DeltaTime;
	const auto* Boss = Cast<AknightMonsterCharacterBase>(GetOwner());
	const auto* Body = Cast<USkeletalMeshComponent>(GetAttachParent());
	if (Elapsed >= AfterglowDuration || !Body || !Boss ||
	    (Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Active && Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::ExecutionReady))
	{
		DestroyComponent();
		return;
	}
	UpdatePose(*Body);
}

void UknightCollapseAfterglowComponent::UpdatePose(const USkeletalMeshComponent& Body)
{
	SetCustomPrimitiveDataFloat(0, Elapsed);
	const auto* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector View = Camera ? Camera->GetCameraLocation() : GetOwner()->GetActorLocation() + GetOwner()->GetActorForwardVector() * 2000.;
	auto PlaceWisp = [&](int32 Index, const FVector& Start, const FVector& End, float Width)
	{
		const FVector Mid = (Start + End) * .5;
		const FQuat Rotation = FRotationMatrix::MakeFromXZ(End - Start, View - Mid).ToQuat();
		UpdateInstanceTransform(Index, FTransform(Rotation, Mid, FVector(FVector::Distance(Start, End), Width, 100.) / 100.), true);
	};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FVector Root = Body.GetSocketLocation(WingRoot[Side]);
		const FVector Out = (Root - Body.GetSocketLocation(WingRoot[1 - Side])).GetSafeNormal2D();
		// One compact vent under each folded wing. The tips never travel across the arena.
		PlaceWisp(Side, Root - FVector::UpVector * 90., Root + Out * 590. - FVector::UpVector * 205., 178.f);

		const FVector Foot = Body.GetSocketLocation(Paw[Side]);
		const FVector Contact = FVector::PointPlaneProject(Foot, Ground[Side]) + Ground[Side].GetNormal() * 6.;
		const float Drain = FMath::SmoothStep(.08f, .82f, Elapsed);
		const FVector High = FMath::Lerp(Body.GetSocketLocation(Elbow[Side]), Foot, .82f * Drain);
		const FVector NearSurface = (View - High).GetSafeNormal() * 34.;
		PlaceWisp(2 + Side, High + Out * 24. + NearSurface, FMath::Lerp(Foot, Contact, Drain) + Out * 18., 188.f - 62.f * Drain);

		const FQuat GroundRotation = FRotationMatrix::MakeFromZX(Ground[Side].GetNormal(), GetOwner()->GetActorForwardVector()).ToQuat();
		UpdateInstanceTransform(4 + Side, FTransform(GroundRotation, Contact, FVector(3.7, 2.8, 1.)), true, Side == 1);
	}
}
