#include "Monster/knightMonsterDownContactComponent.h"

#include "Animation/AnimInstance.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "knight.h"

UknightMonsterDownContactComponent::UknightMonsterDownContactComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// 애니메이션이 이번 프레임 커브와 뼈를 만든 뒤에 읽는다.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UknightMonsterDownContactComponent::Initialize()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition || Definition->DownContact.Effects.IsEmpty() || Definition->DownRagdoll.CurveName.IsNone() || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Settings = Definition->DownContact;
	CurveName = Definition->DownRagdoll.CurveName;
	SetComponentTickEnabled(true);
}

void UknightMonsterDownContactComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	const UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const float Alpha = Anim ? Anim->GetCurveValue(CurveName) : 0.f;
	FVector Location;
	FRotator Rotation;
	// 죽으면 처치 연출이 따로 바닥을 다루므로 끈다.
	if (UknightCombatLibrary::GetEffectsQualityLevel() < Settings.MinEffectsQuality
		|| !Anim || Alpha < Settings.Threshold || Monster->IsDead() || !FindContactTransform(*Mesh, Location, Rotation))
	{
		StopEffects();
		return;
	}
	if (ActiveEffects.IsEmpty())
	{
		for (UNiagaraSystem* const Effect : Settings.Effects)
		{
			if (UNiagaraComponent* const Component = Effect ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Effect, Location, Rotation,
				FVector(Settings.EffectScale), false, true, ENCPoolMethod::None) : nullptr)
			{
				ActiveEffects.Add(Component);
			}
		}
		UE_LOG(LogknightAI, Verbose, TEXT("%s: down contact effects on (%d) at %s, yaw %.0f (actor %s)."), *GetNameSafe(GetOwner()), ActiveEffects.Num(),
			*Location.ToCompactString(), Rotation.Yaw, *GetOwner()->GetActorLocation().ToCompactString());
		return;
	}
	for (UNiagaraComponent* const Component : ActiveEffects)
	{
		if (Component)
		{
			Component->SetWorldLocationAndRotation(Location, Rotation);
		}
	}
}

bool UknightMonsterDownContactComponent::FindContactTransform(const USkeletalMeshComponent& Mesh, FVector& OutLocation, FRotator& OutRotation) const
{
	if (Mesh.GetBoneIndex(Settings.StartBone) == INDEX_NONE || Mesh.GetBoneIndex(Settings.EndBone) == INDEX_NONE)
	{
		return false;
	}
	const FVector Start = Mesh.GetSocketLocation(Settings.StartBone);
	const FVector End = Mesh.GetSocketLocation(Settings.EndBone);
	const FVector Middle = (Start + End) * 0.5f;
	const FVector Along = (Start - End).GetSafeNormal2D();
	OutRotation = FRotator(0.f, Along.IsNearlyZero() ? GetOwner()->GetActorRotation().Yaw : Along.Rotation().Yaw, 0.f);

	// 누운 몸 아래 바닥. 몸통은 바닥에 눌려 있으므로 몸 조금 위에서부터 아래로 찾는다.
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterDownContact), false, GetOwner());
	const FVector From = Middle + FVector(0.f, 0.f, 300.f);
	const FVector To = Middle - FVector(0.f, 0.f, 1500.f);
	const UWorld* const World = GetWorld();
	OutLocation = World && World->LineTraceSingleByObjectType(Hit, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params)
		? Hit.ImpactPoint : FVector(Middle.X, Middle.Y, GetOwner()->GetActorLocation().Z);
	OutLocation.Z += Settings.HeightOffset;
	return true;
}

void UknightMonsterDownContactComponent::StopEffects()
{
	for (UNiagaraComponent* const Component : ActiveEffects)
	{
		if (Component)
		{
			// 남은 입자는 제 수명대로 사라지고, 다 사라지면 컴포넌트도 지워진다.
			Component->SetAutoDestroy(true);
			Component->Deactivate();
		}
	}
	ActiveEffects.Reset();
}

void UknightMonsterDownContactComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopEffects();
	Super::EndPlay(EndPlayReason);
}
