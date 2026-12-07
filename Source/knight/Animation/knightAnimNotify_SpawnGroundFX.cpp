#include "Animation/knightAnimNotify_SpawnGroundFX.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

void UknightAnimNotify_SpawnGroundFX::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!DamageZone.bEnabled && UknightCombatLibrary::GetEffectsQualityLevel() < MinEffectsQuality)
	{
		return;
	}
	if (DamageZone.bEnabled)
	{
		const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
		const UknightGameplayAbility_MonsterAreaAttack* const Attack = ASC
			? Cast<UknightGameplayAbility_MonsterAreaAttack>(ASC->GetAnimatingAbility()) : nullptr;
		if (Attack && Attack->SkipsGroundFireNotifies())
		{
			return;
		}
	}
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	UNiagaraSystem* const System = EnragedTemplate && UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(Owner) ? EnragedTemplate.Get() : Template.Get();
	const bool bHasGroundScorch = DamageZone.bEnabled && DamageZone.ScorchMaterial && !bWaterAware;
	if (!World || (!System && !bHasGroundScorch))
	{
		return;
	}
	FVector Source;
	FRotator Facing;
	GetAimSource(MeshComp, Source, Facing);

	// 앞쪽 지형이 높거나 낮을 수 있어 위아래로 넉넉히 찾는다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightSpawnGroundFX), false, Owner);
	const FVector TraceStart = Source + FVector(0.f, 0.f, MaxGroundDistance);
	const FVector TraceEnd = Source - FVector(0.f, 0.f, MaxGroundDistance);

	// 물 인식: 수면을 건너뛰고 물속 땅을 찾는다. 물 위면 수면에 물보라를 내고, 원하면 Template을 건너뛴다.
	if (bWaterAware)
	{
		FVector Ground;
		bool bUnderWater = false;
		float WaterSurfaceZ = 0.f;
		if (!UknightCombatLibrary::TraceGroundBelowWater(World, TraceStart, TraceEnd, Params, Ground, bUnderWater, WaterSurfaceZ))
		{
			return;
		}
		if (bUnderWater)
		{
			if (WaterImpactStrength > 0.f)
			{
				UknightCombatLibrary::SpawnWaterImpact(World, FVector(Ground.X, Ground.Y, WaterSurfaceZ), WaterImpactStrength);
			}
			if (bSkipTemplateOnWater)
			{
				return;
			}
		}
		UknightCombatLibrary::MuteShowcaseEffectAudio(Owner, UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Ground, Facing, FVector(Scale), true, true, ENCPoolMethod::AutoRelease));
		return;
	}

	FVector Ground;
	if (!FindGroundPoint(MeshComp, Ground, Facing))
	{
		return;
	}
	SpawnAtGroundHit(MeshComp, Ground, Facing);
}

void UknightAnimNotify_SpawnGroundFX::GetAimSource(USkeletalMeshComponent* MeshComp, FVector& OutSource, FRotator& OutFacing) const
{
	const AActor* const Owner = MeshComp->GetOwner();
	// 공격이 고개를 돌려 쓸고 있으면(브레스) 몸이 아니라 고개 방향 앞에 남긴다.
	float AimYaw = 0.f;
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Owner))
	{
		Monster->GetHeadAimYaw(AimYaw);
	}
	OutFacing = FRotator(0.f, Owner->GetActorRotation().Yaw + AimYaw, 0.f);
	FVector Origin = Owner->GetActorLocation();
	if (!DirectionSocket.IsNone() && MeshComp->DoesSocketExist(DirectionSocket))
	{
		const FTransform Socket = MeshComp->GetSocketTransform(DirectionSocket);
		const FVector Axis = Socket.GetUnitAxis(DirectionAxis).GetSafeNormal2D();
		if (!Axis.IsNearlyZero())
		{
			OutFacing = FRotator(0.f, Axis.Rotation().Yaw, 0.f);
			Origin = FVector(Socket.GetLocation().X, Socket.GetLocation().Y, Origin.Z);
		}
	}
	OutSource = Origin + OutFacing.RotateVector(FVector(Offset.X, Offset.Y, 0.0));
}

bool UknightAnimNotify_SpawnGroundFX::FindGroundPoint(USkeletalMeshComponent* MeshComp, FVector& OutPoint, FRotator& OutFacing) const
{
	const AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	const UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}
	FVector Source;
	GetAimSource(MeshComp, Source, OutFacing);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightSpawnGroundFX), false, Owner);
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, Source + FVector(0.f, 0.f, MaxGroundDistance), Source - FVector(0.f, 0.f, MaxGroundDistance),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return false;
	}
	OutPoint = Hit.ImpactPoint;
	return true;
}

void UknightAnimNotify_SpawnGroundFX::SpawnAtGroundHit(USkeletalMeshComponent* Mesh, const FVector& Point, const FRotator& Facing,
	TConstArrayView<FName> DisabledEmitters, const FknightGroundFireInnerBoundary& InnerBoundary) const
{
	AActor* const Owner = Mesh->GetOwner();
	UWorld* const World = Mesh->GetWorld();
	const bool bEnraged = UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(Owner);
	UNiagaraSystem* const System = EnragedTemplate && bEnraged ? EnragedTemplate.Get() : Template.Get();
	if (!Owner || !World)
	{
		return;
	}
	if (!DamageZone.bEnabled && UknightCombatLibrary::GetEffectsQualityLevel() < MinEffectsQuality)
	{
		return;
	}
	if (DamageZone.bEnabled && Owner->HasAuthority())
	{
		AknightMonsterGroundFire::SpawnZone(World, Owner, Point, Facing, DamageZone, bEnraged, InnerBoundary);
	}
	if (!System)
	{
		return;
	}
	UknightGameplayAbility_MonsterAreaAttack* SweepCleanupAttack = nullptr;
	if (!DamageZone.bEnabled)
	{
		if (const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner))
		{
			if (UknightGameplayAbility_MonsterAreaAttack* const Attack = Cast<UknightGameplayAbility_MonsterAreaAttack>(ASC->GetAnimatingAbility()))
			{
				if (Attack->HasAimSweepFlameCleanup())
				{
					SweepCleanupAttack = Attack;
				}
			}
		}
	}
	const ENCPoolMethod PoolMethod = SweepCleanupAttack ? ENCPoolMethod::None : ENCPoolMethod::AutoRelease;
	if (UNiagaraComponent* FX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Point, Facing, FVector(Scale), true, false, PoolMethod))
	{
		for (const FName Emitter : DisabledEmitters)
		{
			FX->SetEmitterEnable(Emitter, false);
		}
		FX->Activate();
		if (SweepCleanupAttack)
		{
			SweepCleanupAttack->RegisterAimGroundEffect(FX);
		}
		UknightCombatLibrary::MuteShowcaseEffectAudio(Owner, FX);
	}
}

FString UknightAnimNotify_SpawnGroundFX::GetNotifyName_Implementation() const
{
	return Template ? FString::Printf(TEXT("Ground FX (%s)"), *Template->GetName()) : TEXT("Ground FX");
}
