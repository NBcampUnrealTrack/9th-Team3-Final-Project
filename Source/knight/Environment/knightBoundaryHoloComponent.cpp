#include "Environment/knightBoundaryHoloComponent.h"

#include "Components/CapsuleComponent.h"
#include "Environment/knightBoundaryWarningWidget.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "GameFramework/PlayerController.h"
#include "Input/knightInputPromptDevice.h"
#include "KnightCombatHaptics.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/BlockingVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

UknightBoundaryHoloComponent::UknightBoundaryHoloComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// 이동이 끝난 뒤 판을 옮겨야 이번 프레임 위치와 맞는다.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Game/Knight/Environment/Boundary/M_Knight_BoundaryHolo.M_Knight_BoundaryHolo"));
	if (Material.Succeeded())
	{
		HoloMaterial = Material.Object;
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Mesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (Mesh.Succeeded())
	{
		PlaneMesh = Mesh.Object;
	}
}

void UknightBoundaryHoloComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!bEnabled || !HoloMaterial || !PlaneMesh)
	{
		return;
	}
	if (const ACharacter* const Character = Cast<ACharacter>(GetOwner()))
	{
		Character->GetCapsuleComponent()->OnComponentHit.AddDynamic(this, &ThisClass::HandleCapsuleHit);
	}
}

void UknightBoundaryHoloComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const ACharacter* const Character = Cast<ACharacter>(GetOwner()))
	{
		Character->GetCapsuleComponent()->OnComponentHit.RemoveDynamic(this, &ThisClass::HandleCapsuleHit);
	}
	if (Plane)
	{
		Plane->DestroyComponent();
		Plane = nullptr;
	}
	if (Warning)
	{
		Warning->RemoveFromParent();
		Warning = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

bool UknightBoundaryHoloComponent::IsBoundary(const AActor* Actor) const
{
	if (!Actor || Actor->ActorHasTag(NoHoloTag))
	{
		return false;
	}
	return Actor->IsA<ABlockingVolume>() || Actor->ActorHasTag(HoloTag);
}

void UknightBoundaryHoloComponent::HandleCapsuleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	FVector NormalImpulse, const FHitResult& Hit)
{
	const APawn* const Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled() || !IsBoundary(OtherActor))
	{
		return;
	}
	// 볼륨 면의 법선(벽 밖, 나이트 쪽). 거의 수평인 면은 바닥·천장이라 무시한다.
	FVector Normal = Hit.ImpactNormal;
	if (FMath::Abs(Normal.Z) > MaxNormalZ)
	{
		return;
	}
	Normal.Z = 0.;
	if (!Normal.Normalize())
	{
		return;
	}

	EnsurePlane();
	if (!Plane)
	{
		return;
	}
	TargetContact = Hit.ImpactPoint;
	// 처음 닿았거나, 다른 벽(모서리를 돌았을 때)이거나, 멀리 떨어진 곳이면 그 자리에서 새로 퍼진다.
	const bool bNewSpread = !bActive || FVector::DotProduct(Normal, WallNormal) < 0.9 || FVector::Dist(TargetContact, Contact) > Radius;
	if (bNewSpread)
	{
		Contact = TargetContact;
		Age = 0.f;
	}
	WallNormal = Normal;
	WarnScreen(bNewSpread);
	if (bNewSpread) OnBoundaryTouched.Broadcast(WallNormal);
	LastHitTime = GetWorld()->GetTimeSeconds();
	bActive = true;
	Plane->SetVisibility(true);
	SetComponentTickEnabled(true);
	UpdatePlane();
}

void UknightBoundaryHoloComponent::EnsurePlane()
{
	if (Plane)
	{
		return;
	}
	// 나이트에 붙이지 않고 월드에 따로 둔다(벽에 고정된 채 나이트만 움직이도록).
	Plane = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("BoundaryHoloPlane"));
	Plane->SetStaticMesh(PlaneMesh);
	Plane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Plane->SetCastShadow(false);
	Plane->SetUsingAbsoluteLocation(true);
	Plane->SetUsingAbsoluteRotation(true);
	Plane->SetUsingAbsoluteScale(true);
	Plane->SetVisibility(false);
	Plane->RegisterComponent();
	PlaneMaterial = UMaterialInstanceDynamic::Create(HoloMaterial, this);
	Plane->SetMaterial(0, PlaneMaterial);
}

void UknightBoundaryHoloComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bActive || !Plane)
	{
		Hide();
		return;
	}
	Age += DeltaTime;
	Contact = FMath::VInterpTo(Contact, TargetContact, DeltaTime, FollowSpeed);
	UpdatePlane();
}

void UknightBoundaryHoloComponent::UpdatePlane()
{
	const float Since = static_cast<float>(GetWorld()->GetTimeSeconds() - LastHitTime);
	const float Fade = Since <= HoldTime ? 1.f : 1.f - (Since - HoldTime) / FadeTime;
	if (Fade <= 0.f)
	{
		Hide();
		return;
	}
	const float T = FMath::Clamp(Age / RevealTime, 0.f, 1.f);
	const float Reveal = 1.f - FMath::Pow(1.f - T, 3.f);

	// 볼륨에 딱 붙으면 깊이가 겹쳐 깜빡일 수 있어 조금 띄운다.
	Plane->SetWorldLocationAndRotation(Contact + WallNormal * 3., FRotationMatrix::MakeFromZ(WallNormal).Rotator());
	Plane->SetWorldScale3D(FVector(Radius * 2.f / 100.f, Radius * 2.f / 100.f, 1.f));

	const FVector Right(-WallNormal.Y, WallNormal.X, 0.);
	PlaneMaterial->SetVectorParameterValue(TEXT("Contact"), FLinearColor(Contact));
	PlaneMaterial->SetVectorParameterValue(TEXT("WallRight"), FLinearColor(Right));
	PlaneMaterial->SetScalarParameterValue(TEXT("Radius"), Radius);
	PlaneMaterial->SetScalarParameterValue(TEXT("Reveal"), Reveal);
	PlaneMaterial->SetScalarParameterValue(TEXT("Fade"), Fade);
	// 닿는 순간 한 번 번쩍인다(FlashTime 동안 FlashScale배에서 1배로).
	const float Flash = FlashTime > 0.f ? 1.f + (FlashScale - 1.f) * FMath::Clamp(1.f - Age / FlashTime, 0.f, 1.f) : 1.f;
	PlaneMaterial->SetScalarParameterValue(TEXT("Intensity"), Intensity * Flash);
}

void UknightBoundaryHoloComponent::WarnScreen(bool bNewContact)
{
	const APawn* const Pawn = Cast<APawn>(GetOwner());
	APlayerController* const PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !PC->IsLocalPlayerController()) return;
	const double Time = GetWorld()->GetTimeSeconds();
	bool bCaption = false;
	if (bNewContact)
	{
		bCaption = FVector::DotProduct(WallNormal, CaptionNormal) < 0.9 || Time - CaptionTime >= CaptionCooldown;
		if (bCaption)
		{
			CaptionNormal = WallNormal;
			CaptionTime = Time;
		}
	}
	if (bScreenWarning)
	{
		if (!Warning)
		{
			Warning = CreateWidget<UknightBoundaryWarningWidget>(PC, UknightBoundaryWarningWidget::StaticClass());
			// Under the HUD panels and every menu.
			if (Warning) Warning->AddToPlayerScreen(5);
		}
		if (Warning) Warning->Touch(-WallNormal, TargetContact, bNewContact, bCaption);
	}

	// 게임패드로 조작 중일 때만, 진동 설정(끄면 bForceFeedbackEnabled false)을 따른다.
	const ULocalPlayer* const Player = PC->GetLocalPlayer();
	const auto* const Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	if (bNewContact && RumbleStrength > 0.f && RumbleTime > 0.f && PC->bForceFeedbackEnabled && Device && Device->IsGamepad())
	{
		FKnightHapticSettings Rumble;
		Rumble.Pattern = EKnightHapticPattern::Pulse;
		Rumble.Strength = RumbleStrength;
		Rumble.Duration = RumbleTime;
		if (UForceFeedbackEffect* const Effect = FKnightCombatHaptics::MakeEffect(PC, Rumble, EKnightHapticEvent::KnightRoll))
		{
			FForceFeedbackParameters Params;
			Params.bIgnoreTimeDilation = true;
			PC->ClientPlayForceFeedback(Effect, Params);
		}
	}
}

void UknightBoundaryHoloComponent::Hide()
{
	bActive = false;
	if (Plane)
	{
		Plane->SetVisibility(false);
	}
	SetComponentTickEnabled(false);
}
