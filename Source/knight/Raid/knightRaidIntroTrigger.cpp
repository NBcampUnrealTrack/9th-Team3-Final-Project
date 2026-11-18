#include "Raid/knightRaidIntroTrigger.h"
#include "Raid/knightRaidGameMode.h"
#include "knightCharacter.h"
#include "Components/SphereComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

AknightRaidIntroTrigger::AknightRaidIntroTrigger()
{
	PrimaryActorTick.bCanEverTick = false;
	Detection = CreateDefaultSubobject<USphereComponent>(TEXT("ApproachRange"));
	SetRootComponent(Detection);
	Detection->InitSphereRadius(DetectionRadius);
	Detection->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Detection->SetCollisionObjectType(ECC_WorldDynamic);
	Detection->SetCollisionResponseToAllChannels(ECR_Ignore);
	Detection->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Detection->SetGenerateOverlapEvents(true);
	Detection->SetHiddenInGame(true);
	Detection->SetCanEverAffectNavigation(false);
	Detection->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::OnApproach);
}

void AknightRaidIntroTrigger::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Detection->SetSphereRadius(FMath::Max(100.f, DetectionRadius));
}

float AknightRaidIntroTrigger::GetDetectionRadius() const { return Detection->GetScaledSphereRadius(); }
bool AknightRaidIntroTrigger::ContainsPlayer(const AknightCharacter* Player) const
{
	return bArmed && Player && Detection->IsOverlappingComponent(Player->GetCapsuleComponent());
}

void AknightRaidIntroTrigger::Arm()
{
	bArmed = true;
	// Also handles a possessed pawn already overlapping when a level finishes streaming.
	TArray<UPrimitiveComponent*> Overlaps;
	Detection->GetOverlappingComponents(Overlaps);
	for (UPrimitiveComponent* Component : Overlaps) TryPlayer(Component->GetOwner(), Component);
}

void AknightRaidIntroTrigger::Disarm()
{
	bArmed = false;
	Detection->SetGenerateOverlapEvents(false);
	Detection->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AknightRaidIntroTrigger::OnApproach(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	int32, bool, const FHitResult&)
{
	TryPlayer(OtherActor, OtherComponent);
}

void AknightRaidIntroTrigger::TryPlayer(AActor* Actor, UPrimitiveComponent* Component)
{
	AknightCharacter* Player = Cast<AknightCharacter>(Actor);
	APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!bArmed || !PC || PC->GetPawn() != Player || Component != Player->GetCapsuleComponent()) return;
	if (AknightRaidGameMode* Mode = GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
		Mode->TryStartBossEntrance(this, Player);
}
