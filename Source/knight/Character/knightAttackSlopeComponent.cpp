#include "Character/knightAttackSlopeComponent.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "System/knightGameplayTags.h"

namespace knightAttackSlope
{
	// 공격 중 경사·턱에 맞춰 몸을 앞뒤로 기울인다. 0 = 끔(비교용).
	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("knight.AttackSlope"), 1,
		TEXT("1 = tilt the knight forward/back to the ground slope while a ground-hitting attack brings the blade tip down (Knight Attack Slope component), 0 = off for A/B comparison."),
		ECVF_Cheat);
}

UknightAttackSlopeComponent::UknightAttackSlopeComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 칼끝 위치는 애니메이션이 뼈를 움직인 뒤에 읽어야 이번 프레임 자세와 맞는다.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UknightAttackSlopeComponent::BeginPlay()
{
	Super::BeginPlay();
	ACharacter* const Character = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh)
	{
		SetComponentTickEnabled(false);
		return;
	}
	RestLocation = Mesh->GetRelativeLocation();
	RestRotation = Mesh->GetRelativeRotation().Quaternion();
	bHasRest = true;
	Character->MovementModeChangedDelegate.AddDynamic(this, &UknightAttackSlopeComponent::HandleMovementModeChanged);
}

void UknightAttackSlopeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ACharacter* const Character = Cast<ACharacter>(GetOwner()))
	{
		Character->MovementModeChangedDelegate.RemoveDynamic(this, &UknightAttackSlopeComponent::HandleMovementModeChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UknightAttackSlopeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ACharacter* const Character = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!bHasRest || !Mesh)
	{
		return;
	}
	// 다른 기능(체공 기울기 등)이 메시를 움직였다: 그쪽에 맡기고 손을 뗀다.
	if (bActive && !IsMeshAt(*Mesh, LastWrittenRotation, RestLocation))
	{
		bActive = false;
		CurrentPitch = 0.f;
		return;
	}

	float TargetPitch = 0.f;
	const UCharacterMovementComponent* const Movement = Character->GetCharacterMovement();
	const bool bCanTilt = bEnabled && knightAttackSlope::CVarEnabled.GetValueOnGameThread() > 0
		&& Movement && Movement->IsMovingOnGround() && IsAttacking();
	if (!bCanTilt)
	{
		bHasLastTip = false;
	}
	else if (!ComputeTargetPitch(*Character, *Mesh, DeltaTime, TargetPitch))
	{
		TargetPitch = 0.f;
	}

	if (!bActive)
	{
		// 똑바로 선 자세에서만 시작한다(다른 기능이 메시를 돌리고 있으면 기다린다).
		if (FMath::IsNearlyZero(TargetPitch, 0.1f) || !IsMeshAt(*Mesh, RestRotation, RestLocation))
		{
			return;
		}
		bActive = true;
		CurrentPitch = 0.f;
	}

	const bool bTiltingIn = FMath::Abs(TargetPitch) > FMath::Abs(CurrentPitch) || TargetPitch * CurrentPitch < 0.f;
	CurrentPitch = FMath::FInterpTo(CurrentPitch, TargetPitch, DeltaTime, bTiltingIn ? TiltInSpeed : TiltOutSpeed);
	if (FMath::IsNearlyZero(TargetPitch, 0.1f) && FMath::IsNearlyZero(CurrentPitch, 0.05f))
	{
		RestoreMesh(*Mesh);
		return;
	}
	ApplyPitch(*Mesh, CurrentPitch);
}

void UknightAttackSlopeComponent::HandleMovementModeChanged(ACharacter* Character, EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	const UCharacterMovementComponent* const Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!bActive || !Mesh || !Movement || Movement->IsMovingOnGround())
	{
		return;
	}
	if (IsMeshAt(*Mesh, LastWrittenRotation, RestLocation))
	{
		RestoreMesh(*Mesh);
	}
	else
	{
		bActive = false;
		CurrentPitch = 0.f;
	}
	bHasLastTip = false;
}

bool UknightAttackSlopeComponent::IsAttacking() const
{
	const IAbilitySystemInterface* const ASI = Cast<IAbilitySystemInterface>(GetOwner());
	const UAbilitySystemComponent* const ASC = ASI ? ASI->GetAbilitySystemComponent() : nullptr;
	if (!ASC)
	{
		return false;
	}
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.IsActive() && Spec.Ability && Spec.Ability->GetAssetTags().HasTag(knightGameplayTags::Ability_Attack))
		{
			return true;
		}
	}
	return false;
}

UMeshComponent* UknightAttackSlopeComponent::FindWeaponMesh()
{
	if (UMeshComponent* const Cached = WeaponMesh.Get())
	{
		if (Cached->ComponentHasTag(WeaponMeshTag) && Cached->GetOwner() == GetOwner())
		{
			return Cached;
		}
	}
	WeaponMesh.Reset();
	if (const AActor* const Owner = GetOwner())
	{
		TArray<UMeshComponent*> Meshes;
		Owner->GetComponents<UMeshComponent>(Meshes);
		for (UMeshComponent* const Mesh : Meshes)
		{
			if (Mesh && Mesh->ComponentHasTag(WeaponMeshTag) && Mesh->DoesSocketExist(TipSocket))
			{
				WeaponMesh = Mesh;
				return Mesh;
			}
		}
	}
	return nullptr;
}

bool UknightAttackSlopeComponent::ComputeTargetPitch(const ACharacter& Character, const USkeletalMeshComponent& Mesh, float DeltaTime, float& OutPitch)
{
	const UMeshComponent* const Weapon = FindWeaponMesh();
	const USceneComponent* const Parent = Mesh.GetAttachParent();
	if (!Weapon || !Parent)
	{
		bHasLastTip = false;
		return false;
	}

	// 지금 메시는 이미 기울어 있을 수 있다: 칼끝을 메시 기준 좌표로 바꾼 뒤 안 기울인 메시에 다시 얹는다.
	const FVector TipInMesh = Mesh.GetComponentTransform().InverseTransformPosition(Weapon->GetSocketLocation(TipSocket));
	const FTransform RestWorld = FTransform(RestRotation, RestLocation, Mesh.GetRelativeScale3D()) * Parent->GetComponentTransform();
	const FVector Root = RestWorld.GetLocation();
	const FVector Tip = RestWorld.TransformPosition(TipInMesh);
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	const float Reach = FVector::DotProduct(Tip - Root, Forward);
	const float Height = Tip.Z - Root.Z;

	// 칼이 빠르게 내려오는 중이면 조금 뒤 높이로 미리 켠다.
	float PredictedHeight = Height;
	if (bHasLastTip && DeltaTime > KINDA_SMALL_NUMBER)
	{
		const float VerticalSpeed = (Height - LastTipHeight) / DeltaTime;
		PredictedHeight = FMath::Min(Height, Height + VerticalSpeed * TipLookAheadTime);
	}
	LastTipHeight = Height;
	bHasLastTip = true;

	if (Reach < MinTipReach)
	{
		return false;
	}
	const float Weight = 1.f - FMath::SmoothStep(FullTipHeight, FMath::Max(FadeTipHeight, FullTipHeight + 1.f), PredictedHeight);
	if (Weight <= 0.f)
	{
		return false;
	}

	float TipFloorZ = 0.f;
	float RootFloorZ = 0.f;
	if (!TraceFloor(Tip, Root.Z, TipFloorZ) || !TraceFloor(Root, Root.Z, RootFloorZ))
	{
		return false;
	}
	const float Angle = FMath::RadiansToDegrees(FMath::Atan2(TipFloorZ - RootFloorZ, Reach));
	OutPitch = FMath::Clamp(Angle, -MaxDownAngle, MaxUpAngle) * Weight;
	return true;
}

bool UknightAttackSlopeComponent::TraceFloor(const FVector& Point, float BaseZ, float& OutZ) const
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return false;
	}
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightAttackSlope), false, GetOwner());
	const FVector Start(Point.X, Point.Y, BaseZ + FloorProbeHeight);
	const FVector End(Point.X, Point.Y, BaseZ - FloorProbeHeight);
	// 칼 밑에 있는 몬스터·사람의 몸은 바닥이 아니다: 건너뛰고 다시 찾는다.
	for (int32 Try = 0; Try < 3; ++Try)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params))
		{
			return false;
		}
		if (!Cast<APawn>(Hit.GetActor()))
		{
			OutZ = Hit.ImpactPoint.Z;
			return true;
		}
		Params.AddIgnoredActor(Hit.GetActor());
	}
	return false;
}

void UknightAttackSlopeComponent::ApplyPitch(USkeletalMeshComponent& Mesh, float Pitch)
{
	// 캡슐 기준 좌우 축으로 돌린다(+면 앞이 올라감). 메시 원점(발밑)이 축이라 위치는 그대로 둔다.
	const FQuat Tilt = FRotator(Pitch, 0.f, 0.f).Quaternion();
	Mesh.SetRelativeLocationAndRotation(RestLocation, Tilt * RestRotation);
	LastWrittenRotation = Mesh.GetRelativeRotation().Quaternion();
}

void UknightAttackSlopeComponent::RestoreMesh(USkeletalMeshComponent& Mesh)
{
	Mesh.SetRelativeLocationAndRotation(RestLocation, RestRotation);
	bActive = false;
	CurrentPitch = 0.f;
}

bool UknightAttackSlopeComponent::IsMeshAt(const USkeletalMeshComponent& Mesh, const FQuat& Rotation, const FVector& Location)
{
	return Mesh.GetRelativeRotation().Quaternion().AngularDistance(Rotation) < 1.e-3f
		&& Mesh.GetRelativeLocation().Equals(Location, 0.1f);
}
