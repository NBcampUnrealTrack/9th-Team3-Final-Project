#include "Dev/knightDevWeaponStand.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Item/knightItemDefinitions.h"
#include "Item/knightPartsComponent.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	/** 몸 메시 기본 자세에서 소켓(없으면 같은 이름의 뼈)의 컴포넌트 공간 변환. */
	FTransform GetRefSocketTransform(const USkeletalMesh* Body, const FName Name)
	{
		FName Bone = Name;
		FTransform SocketLocal = FTransform::Identity;
		if (const USkeletalMeshSocket* const Socket = Body->FindSocket(Name))
		{
			Bone = Socket->BoneName;
			SocketLocal = Socket->GetSocketLocalTransform();
		}
		return SocketLocal * FTransform(Body->GetComposedRefPoseMatrix(Bone));
	}
}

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
	if (!Part)
	{
		return;
	}

	// 스켈레탈 메시가 있으면 그것(장착할 때와 같은 우선순위), 없으면 스태틱 메시.
	FBoxSphereBounds Bounds(ForceInit);
	USceneComponent* Shown = nullptr;
	bool bStaticShown = false;
	if (USkeletalMesh* const Skeletal = Part->Mesh.LoadSynchronous())
	{
		DisplaySkeletalMesh->SetSkeletalMesh(Skeletal);
		Bounds = Skeletal->GetBounds();
		Shown = DisplaySkeletalMesh;
	}
	else if (UStaticMesh* const Static = Part->StaticMesh.LoadSynchronous())
	{
		DisplayStaticMesh->SetStaticMesh(Static);
		Bounds = Static->GetBounds();
		Shown = DisplayStaticMesh;
		bStaticShown = true;
	}
	if (!Shown)
	{
		return;
	}

	// 메시 공간 → 받침대 축(DisplayPivot) 공간.
	// 무기: 칼날(가장 긴 축)을 위로 세운다.
	// 스켈레탈 방어구: 메시 공간이 나이트 기본 자세의 몸 공간이라 그대로 둔다.
	// 스태틱 방어구: 몸에 붙인 모습(BodyMesh 기본 자세의 소켓 + Attachment). 원본 메시는 입었을 때보다 몇 배 크다.
	FTransform MeshToPivot = FTransform::Identity;
	if (Part->IsA<UknightWeaponItemDefinition>())
	{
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
		MeshToPivot = FTransform(Upright);
	}
	else if (bStaticShown)
	{
		MeshToPivot = Part->Attachment.GetRelativeTransform();
		if (const USkeletalMesh* const Body = BodyMesh.LoadSynchronous())
		{
			MeshToPivot = MeshToPivot * GetRefSocketTransform(Body, Part->Attachment.AttachSocket);
		}
	}
	MeshToPivot = MeshToPivot * FTransform(DisplayRotation);

	// 메시 가운데가 받침대 축에 오게 옮긴다. 이름은 메시 위 끝(도는 동안 가장 높은 곳)보다 30cm 위.
	const FBox Box = Bounds.GetBox().TransformBy(MeshToPivot);
	MeshToPivot.AddToTranslation(-Box.GetCenter());
	Shown->SetRelativeTransform(MeshToPivot);
	Label->SetRelativeLocation(FVector(0.f, 0.f, DisplayHeight + Box.GetExtent().Z + 30.f));
}

FString AknightDevWeaponStand::GetLabelText() const
{
	if (!LabelOverride.IsEmpty())
	{
		return LabelOverride;
	}
	if (!Part)
	{
		return TEXT("(no part)");
	}
	FString Name = Part->GetName();
	Name.RemoveFromStart(TEXT("DA_Equipment_"));
	Name.RemoveFromStart(TEXT("DA_Weapon_"));
	Name.RemoveFromStart(TEXT("DA_Part_"));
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
	// 보여 줄 메시가 없는 파츠. 레벨에 저장된 표시 메시로 판단한다(게임에서는 OnConstruction이 다시 돌지 않는다).
	if (Part && !DisplayStaticMesh->GetStaticMesh() && !DisplaySkeletalMesh->GetSkeletalMeshAsset())
	{
		Text += TEXT(" (no mesh)");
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
	return Parts && Part && Parts->GetEquippedPart(Part->SlotTag) == Part.Get();
}

bool AknightDevWeaponStand::CanInteract_Implementation(AActor* Interactor) const
{
	return Part && Interactor && Interactor->FindComponentByClass<UknightPartsComponent>() && !IsEquippedOn(Interactor);
}

FText AknightDevWeaponStand::GetInteractionPrompt_Implementation() const
{
	return FText::Format(NSLOCTEXT("knightDev", "EquipWeaponPrompt", "{0} 장착"),
		Part && !Part->DisplayName.IsEmpty() ? Part->DisplayName : FText::FromString(GetLabelText()));
}

void AknightDevWeaponStand::Interact_Implementation(AActor* Interactor)
{
	UknightPartsComponent* const Parts = Interactor ? Interactor->FindComponentByClass<UknightPartsComponent>() : nullptr;
	if (!Parts || !Part)
	{
		return;
	}
	const bool bEquipped = Parts->EquipPart(Part.Get(), UpgradeLevel);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 2.5f, bEquipped ? FColor::Green : FColor::Red, bEquipped
			? FString::Printf(TEXT("Equipped %s"), *GetLabelText())
			: FString::Printf(TEXT("Cannot equip %s (load capacity)"), *GetLabelText()));
	}
	RefreshLabel();
}
