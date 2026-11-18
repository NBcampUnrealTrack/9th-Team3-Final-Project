#include "Dev/knightDevWeaponStand.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Item/knightItemDefinitions.h"
#include "Item/knightPartsComponent.h"
#include "Kismet/GameplayStatics.h"

AknightDevWeaponStand::AknightDevWeaponStand()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	InteractSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractSphere"));
	InteractSphere->SetupAttachment(Root);
	InteractSphere->SetSphereRadius(150.f);
	InteractSphere->SetRelativeLocation(FVector(0.f, 0.f, 100.f));
	// 상호작용은 오브젝트 타입 오버랩으로 찾으므로 질의만 켜고, 다른 판정(공격·카메라)에는 걸리지 않게 반응은 다 끈다.
	InteractSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractSphere->SetCollisionObjectType(ECC_WorldDynamic);
	InteractSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractSphere->SetGenerateOverlapEvents(false);

	DisplayPivot = CreateDefaultSubobject<USceneComponent>(TEXT("DisplayPivot"));
	DisplayPivot->SetupAttachment(Root);

	DisplayStaticMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DisplayStaticMesh"));
	DisplayStaticMesh->SetupAttachment(DisplayPivot);
	DisplayStaticMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	DisplaySkeletalMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("DisplaySkeletalMesh"));
	DisplaySkeletalMesh->SetupAttachment(DisplayPivot);
	DisplaySkeletalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Root);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(40.f);
	Label->SetTextRenderColor(FColor(255, 230, 160));
}

void AknightDevWeaponStand::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshDisplay();
	RefreshLabel();
}

void AknightDevWeaponStand::RefreshDisplay()
{
	DisplayStaticMesh->SetStaticMesh(nullptr);
	DisplaySkeletalMesh->SetSkeletalMesh(nullptr);
	DisplayPivot->SetRelativeLocation(FVector(0.f, 0.f, DisplayHeight));
	if (!Weapon)
	{
		return;
	}

	// 스켈레탈 메시가 있으면 그것(장착할 때와 같은 우선순위), 없으면 스태틱 메시.
	FBoxSphereBounds Bounds;
	USceneComponent* Shown = nullptr;
	if (USkeletalMesh* const Skeletal = Weapon->Mesh.LoadSynchronous())
	{
		DisplaySkeletalMesh->SetSkeletalMesh(Skeletal);
		Bounds = Skeletal->GetBounds();
		Shown = DisplaySkeletalMesh;
	}
	else if (UStaticMesh* const Static = Weapon->StaticMesh.LoadSynchronous())
	{
		DisplayStaticMesh->SetStaticMesh(Static);
		Bounds = Static->GetBounds();
		Shown = DisplayStaticMesh;
	}
	if (!Shown)
	{
		return;
	}

	// 칼날(가장 긴 축)을 위로 세우고, 메시 가운데가 받침대 축(DisplayPivot)에 오게 한다.
	const FVector Extent = Bounds.BoxExtent;
	FRotator Upright = FRotator::ZeroRotator;
	if (Extent.X >= Extent.Y && Extent.X >= Extent.Z)
	{
		Upright = FRotator(90.f, 0.f, 0.f);
	}
	else if (Extent.Y >= Extent.X && Extent.Y >= Extent.Z)
	{
		Upright = FRotator(0.f, 0.f, 90.f);
	}
	Shown->SetRelativeRotation(Upright);
	Shown->SetRelativeLocation(-Upright.RotateVector(Bounds.Origin));

	const float HalfLength = FMath::Max3(Extent.X, Extent.Y, Extent.Z);
	Label->SetRelativeLocation(FVector(0.f, 0.f, DisplayHeight + HalfLength + 30.f));
}

FString AknightDevWeaponStand::GetLabelText() const
{
	if (!LabelOverride.IsEmpty())
	{
		return LabelOverride;
	}
	if (!Weapon)
	{
		return TEXT("(no weapon)");
	}
	FString Name = Weapon->GetName();
	Name.RemoveFromStart(TEXT("DA_Equipment_"));
	Name.RemoveFromStart(TEXT("DA_Weapon_"));
	Name.RemoveFromEnd(TEXT("_Weapon"));
	return Name;
}

void AknightDevWeaponStand::RefreshLabel()
{
	const APlayerController* const PC = GetWorld() ? UGameplayStatics::GetPlayerController(this, 0) : nullptr;
	const bool bEquipped = PC && IsEquippedOn(PC->GetPawn());
	FString Text = GetLabelText();
	if (UpgradeLevel > 0)
	{
		Text += FString::Printf(TEXT(" +%d"), UpgradeLevel);
	}
	Label->SetText(FText::FromString(bEquipped ? TEXT("> ") + Text + TEXT(" <") : Text));
	Label->SetTextRenderColor(bEquipped ? FColor(120, 255, 160) : FColor(255, 230, 160));
}

void AknightDevWeaponStand::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	DisplayPivot->AddLocalRotation(FRotator(0.f, SpinSpeed * DeltaSeconds, 0.f));

	// 이름은 카메라 쪽을 보게 돌리고, 장착 표시는 가끔만 갱신한다.
	if (const APlayerCameraManager* const Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		const FVector ToCamera = Camera->GetCameraLocation() - Label->GetComponentLocation();
		Label->SetWorldRotation(FRotator(0.f, ToCamera.Rotation().Yaw, 0.f));
	}
	LabelRefreshTimer -= DeltaSeconds;
	if (LabelRefreshTimer <= 0.f)
	{
		LabelRefreshTimer = 0.25f;
		RefreshLabel();
	}
}

bool AknightDevWeaponStand::IsEquippedOn(const AActor* Actor) const
{
	const UknightPartsComponent* const Parts = Actor ? Actor->FindComponentByClass<UknightPartsComponent>() : nullptr;
	return Parts && Weapon && Parts->GetEquippedPart(Weapon->SlotTag) == Weapon.Get();
}

bool AknightDevWeaponStand::CanInteract_Implementation(AActor* Interactor) const
{
	return Weapon && Interactor && Interactor->FindComponentByClass<UknightPartsComponent>() && !IsEquippedOn(Interactor);
}

FText AknightDevWeaponStand::GetInteractionPrompt_Implementation() const
{
	return FText::Format(NSLOCTEXT("knightDev", "EquipWeaponPrompt", "{0} 장착"),
		Weapon && !Weapon->DisplayName.IsEmpty() ? Weapon->DisplayName : FText::FromString(GetLabelText()));
}

void AknightDevWeaponStand::Interact_Implementation(AActor* Interactor)
{
	UknightPartsComponent* const Parts = Interactor ? Interactor->FindComponentByClass<UknightPartsComponent>() : nullptr;
	if (!Parts || !Weapon)
	{
		return;
	}
	const bool bEquipped = Parts->EquipPart(Weapon.Get(), UpgradeLevel);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 2.5f, bEquipped ? FColor::Green : FColor::Red, bEquipped
			? FString::Printf(TEXT("Equipped %s"), *GetLabelText())
			: FString::Printf(TEXT("Cannot equip %s (load capacity)"), *GetLabelText()));
	}
	RefreshLabel();
}
