#include "Monster/knightMonsterFootDustComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraFunctionLibrary.h"
#include "knight.h"

UknightMonsterFootDustComponent::UknightMonsterFootDustComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// 애니메이션이 이번 프레임 커브를 만든 뒤에 읽는다.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UknightMonsterFootDustComponent::Initialize()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition || !Definition->FootDust.Effect || Definition->FootDust.Feet.IsEmpty() || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Settings = Definition->FootDust;
	Feet.Reset();
	for (const FName Bone : Settings.Feet)
	{
		FFoot& Foot = Feet.AddDefaulted_GetRef();
		Foot.Bone = Bone;
		Foot.Curve = FName(*(TEXT("FootLock_") + Bone.ToString()));
	}
	SetComponentTickEnabled(true);
}

bool UknightMonsterFootDustComponent::CanSpawnNow() const
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	if (!Monster || Monster->IsDead() || Monster->GetVelocity().Z < -50.f)
	{
		return false;
	}
	const UAnimInstance* const Anim = Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim)
	{
		return false;
	}
	if (const UAnimMontage* const Montage = Anim->GetCurrentActiveMontage())
	{
		return Settings.AllowedMontages.Contains(Montage);
	}
	return Monster->GetVelocity().Size2D() >= Settings.MinSpeed;
}

void UknightMonsterFootDustComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	const UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Anim)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	bool bChecked = false;
	bool bCanSpawn = false;
	for (FFoot& Foot : Feet)
	{
		const float Value = Anim->GetCurveValue(Foot.Curve);
		const bool bPlanted = Foot.LastValue >= 0.f && Foot.LastValue < Settings.Threshold && Value >= Settings.Threshold;
		if (bPlanted)
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: foot %s planted (curve %.2f -> %.2f)."), *GetNameSafe(Monster), *Foot.Bone.ToString(), Foot.LastValue, Value);
		}
		Foot.LastValue = Value;
		if (!bPlanted || Now - Foot.LastDustTime < Settings.MinInterval)
		{
			continue;
		}
		if (!bChecked)
		{
			bCanSpawn = CanSpawnNow();
			bChecked = true;
		}
		if (!bCanSpawn)
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: foot %s planted but dust is off now."), *GetNameSafe(Monster), *Foot.Bone.ToString());
		}
		else
		{
			Foot.LastDustTime = Now;
			SpawnDust(Foot);
		}
	}
}

void UknightMonsterFootDustComponent::SpawnDust(const FFoot& Foot) const
{
	const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (Quality < Settings.MinEffectsQuality)
	{
		return;
	}
	const float QualityScale = Quality == 1 ? Settings.MediumScaleMultiplier : 1.f;
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	if (!Mesh || !Mesh->DoesSocketExist(Foot.Bone))
	{
		return;
	}
	UWorld* const World = GetWorld();
	const FVector FootLocation = Mesh->GetSocketLocation(Foot.Bone);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterFootDust), false, Monster);
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, FootLocation + FVector(0.f, 0.f, 100.f), FootLocation - FVector(0.f, 0.f, Settings.MaxGroundDistance),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: foot %s has no ground below, no dust."), *GetNameSafe(Monster), *Foot.Bone.ToString());
		return;
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: foot %s dust at %s (foot %.0f cm above ground)."), *GetNameSafe(Monster), *Foot.Bone.ToString(),
		*Hit.ImpactPoint.ToCompactString(), FootLocation.Z - Hit.ImpactPoint.Z);
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Settings.Effect, Hit.ImpactPoint, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f),
		FVector(Settings.Scale * QualityScale), true, true, ENCPoolMethod::AutoRelease);
}
