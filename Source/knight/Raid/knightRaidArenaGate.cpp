#include "Raid/knightRaidArenaGate.h"
#include "knightCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/PlayerController.h"

namespace
{
	void SetupQueryBox(UBoxComponent* Box, ECollisionResponse PawnResponse)
	{
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionObjectType(ECC_WorldStatic);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(ECC_Pawn, PawnResponse);
		Box->SetGenerateOverlapEvents(PawnResponse == ECR_Overlap);
		Box->SetHiddenInGame(true);
	}
}

AknightRaidArenaGate::AknightRaidArenaGate()
{
	PrimaryActorTick.bCanEverTick = false;

	Wall = CreateDefaultSubobject<UBoxComponent>(TEXT("Wall"));
	SetRootComponent(Wall);
	SetupQueryBox(Wall, ECR_Block);
	// Keeps the AI navmesh from leading monsters out through the entrance.
	Wall->SetCanEverAffectNavigation(true);
	Wall->ShapeColor = FColor(80, 230, 255);

	PassSensor = CreateDefaultSubobject<UBoxComponent>(TEXT("PassSensor"));
	PassSensor->SetupAttachment(Wall);
	SetupQueryBox(PassSensor, ECR_Overlap);
	PassSensor->SetCanEverAffectNavigation(false);
	PassSensor->ShapeColor = FColor(120, 120, 255);
	PassSensor->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::OnPassSensor);

	CloseZone = CreateDefaultSubobject<UBoxComponent>(TEXT("CloseZone"));
	CloseZone->SetupAttachment(Wall);
	SetupQueryBox(CloseZone, ECR_Overlap);
	CloseZone->SetCanEverAffectNavigation(false);
	CloseZone->ShapeColor = FColor(255, 200, 80);
	CloseZone->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::OnCloseZone);
}

void AknightRaidArenaGate::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	const FVector WallExtent = WallSize.ComponentMax(FVector(10.f)) * .5f;
	Wall->SetBoxExtent(WallExtent);
	// Wide enough on both faces that the player is let through before the capsule can touch the wall.
	PassSensor->SetBoxExtent(WallExtent + FVector(250.f, 0.f, 0.f));
	const FVector ZoneExtent = CloseZoneSize.ComponentMax(FVector(10.f)) * .5f;
	CloseZone->SetBoxExtent(ZoneExtent);
	CloseZone->SetRelativeLocation(FVector(-(WallExtent.X + CloseZoneGap + ZoneExtent.X), 0.f, ZoneExtent.Z - WallExtent.Z));
}

AknightCharacter* AknightRaidArenaGate::AsLocalPlayer(AActor* Actor, UPrimitiveComponent* Component) const
{
	AknightCharacter* Player = Cast<AknightCharacter>(Actor);
	const APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
	return PC && Component == Player->GetCapsuleComponent() ? Player : nullptr;
}

void AknightRaidArenaGate::OnPassSensor(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	int32, bool, const FHitResult&)
{
	if (bClosed) return;
	if (AknightCharacter* Player = AsLocalPlayer(OtherActor, OtherComponent))
		Player->GetCapsuleComponent()->IgnoreComponentWhenMoving(Wall, true);
}

void AknightRaidArenaGate::OnCloseZone(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	int32, bool, const FHitResult&)
{
	if (bClosed) return;
	AknightCharacter* Player = AsLocalPlayer(OtherActor, OtherComponent);
	if (!Player) return;
	bClosed = true;
	Player->GetCapsuleComponent()->IgnoreComponentWhenMoving(Wall, false);
	PassSensor->SetGenerateOverlapEvents(false);
	CloseZone->SetGenerateOverlapEvents(false);
}
