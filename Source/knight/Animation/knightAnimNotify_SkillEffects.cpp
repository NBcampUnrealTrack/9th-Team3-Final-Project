#include "Animation/knightAnimNotify_SkillEffects.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "MotionWarpingComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace knightSkillEffects
{
	/** 애니메이션 에디터 미리보기에서는 액터·피해를 만들지 않는다. */
	AActor* GetGameOwner(const USkeletalMeshComponent* MeshComp)
	{
		AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
		const UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
		return World && World->IsGameWorld() ? Owner : nullptr;
	}

	/**
	 * 스킬이 잡은 공격 대상(모션 워핑 AttackTarget) 쪽 수평 방향. 없으면 정면.
	 * 워핑 위치는 돌진 거리(MaxWarpDistance)에 맞춰 줄어들 수 있어(원거리 스킬은 0) 위치 대신 워핑 회전(대상을 보는 쪽)을 쓴다.
	 */
	FVector GetAimDirection(const AActor& Owner, const FVector& From)
	{
		if (const UMotionWarpingComponent* const Warping = Owner.FindComponentByClass<UMotionWarpingComponent>())
		{
			if (const FMotionWarpingTarget* const Target = Warping->FindWarpTarget(TEXT("AttackTarget")))
			{
				const FVector Facing = Target->GetRotation().Vector().GetSafeNormal2D();
				if (!Facing.IsNearlyZero())
				{
					return Facing;
				}
			}
		}
		return Owner.GetActorForwardVector().GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	}

	/** Count개를 SpreadAngle 부채꼴로 나눈 방향. 가운데가 Aim. */
	FVector GetSpreadDirection(const FVector& Aim, int32 Index, int32 Count, float SpreadAngle)
	{
		if (Count <= 1)
		{
			return Aim;
		}
		const float Yaw = -SpreadAngle * 0.5f + SpreadAngle * Index / (Count - 1);
		return Aim.RotateAngleAxis(Yaw, FVector::UpVector);
	}

	/** Location 아래의 바닥. 못 찾으면 Fallback 높이. */
	FVector FindGround(const UWorld& World, const FVector& Location, const AActor* Ignore, float FallbackZ)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(knightSkillGround), false, Ignore);
		if (World.LineTraceSingleByChannel(Hit, Location + FVector(0.f, 0.f, 300.f), Location - FVector(0.f, 0.f, 1500.f), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint;
		}
		return FVector(Location.X, Location.Y, FallbackZ);
	}

	/** 캡슐 바닥 높이. */
	float GetFeetZ(const AActor& Owner)
	{
		const APawn* const Pawn = Cast<APawn>(&Owner);
		return Owner.GetActorLocation().Z - (Pawn ? Owner.GetSimpleCollisionHalfHeight() : 0.f);
	}
}

// ---------------------------------------------------------------------------------------------------------------------

void UknightAnimNotify_SkillProjectile::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	AActor* const Owner = knightSkillEffects::GetGameOwner(MeshComp);
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const FVector Base = Socket.IsNone() || !MeshComp->DoesSocketExist(Socket) ? Owner->GetActorLocation() : MeshComp->GetSocketLocation(Socket);
	const FVector Muzzle = Base + Owner->GetActorRotation().RotateVector(Offset);
	const FVector Aim = knightSkillEffects::GetAimDirection(*Owner, Muzzle);

	if (MuzzleEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, MuzzleEffect, Muzzle, Aim.Rotation(), FVector(MuzzleEffectScale), true, true, ENCPoolMethod::AutoRelease);
	}
	if (FireSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, FireSound, Muzzle);
	}

	FknightSonicImpactEffects Impacts = ImpactEffects;
	Impacts.NearMissDistance = 0.f;
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Owner;
	SpawnParams.Instigator = Cast<APawn>(Owner);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Direction = knightSkillEffects::GetSpreadDirection(Aim, Index, Count, SpreadAngle);
		if (AknightMonsterSonicProjectile* const Projectile = World->SpawnActor<AknightMonsterSonicProjectile>(Muzzle, Direction.Rotation(), SpawnParams))
		{
			Projectile->SetImpactEffects(Impacts);
			Projectile->Launch(Owner, HitParams, Direction, Speed, Radius, MaxDistance, Effect);
		}
	}
}

FString UknightAnimNotify_SkillProjectile::GetNotifyName_Implementation() const
{
	return Count > 1 ? FString::Printf(TEXT("Skill Projectile x%d"), Count) : TEXT("Skill Projectile");
}

// ---------------------------------------------------------------------------------------------------------------------

void UknightAnimNotify_SkillTornado::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	AActor* const Owner = knightSkillEffects::GetGameOwner(MeshComp);
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const FVector Aim = knightSkillEffects::GetAimDirection(*Owner, Owner->GetActorLocation());
	const FRotator AimRotation = Aim.Rotation();
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Owner;
	SpawnParams.Instigator = Cast<APawn>(Owner);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Direction = knightSkillEffects::GetSpreadDirection(Aim, Index, Count, SpreadAngle);
		// 오프셋도 같은 부채꼴로 벌려, 여러 개가 겹쳐 생기지 않게 한다.
		const FVector Location = Owner->GetActorLocation() + Direction.Rotation().RotateVector(Offset);
		if (AknightMonsterTornado* const Spawned = World->SpawnActor<AknightMonsterTornado>(Location, AimRotation, SpawnParams))
		{
			// 대상을 쫓지 않고 곧게 나간다(나이트 스킬은 겨눈 방향으로 보낸다).
			Spawned->Launch(Owner, nullptr, HitParams, Tornado, Direction);
		}
	}
}

FString UknightAnimNotify_SkillTornado::GetNotifyName_Implementation() const
{
	return Count > 1 ? FString::Printf(TEXT("Skill Tornado x%d"), Count) : TEXT("Skill Tornado");
}

// ---------------------------------------------------------------------------------------------------------------------

void UknightAnimNotify_SkillArea::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	AActor* const Owner = knightSkillEffects::GetGameOwner(MeshComp);
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const FVector Origin = Owner->GetActorLocation() + Owner->GetActorRotation().RotateVector(Offset);
	const FVector Aim = knightSkillEffects::GetAimDirection(*Owner, Origin);
	const bool bCone = Shape == EknightSkillAreaShape::Cone;
	const float FeetZ = knightSkillEffects::GetFeetZ(*Owner);

	if (bDealDamage)
	{
		const float ConeCos = FMath::Cos(FMath::DegreesToRadians(ConeHalfAngle));
		UAbilitySystemComponent* const SourceASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
		TSet<TWeakObjectPtr<AActor>> HitActors;
		UknightCombatLibrary::ApplyAreaMeleeHits(Owner, Origin, FCollisionShape::MakeSphere(Radius), HitParams, HitActors,
			[bCone, &Origin, &Aim, ConeCos](const AActor& Target)
			{
				if (!bCone)
				{
					return true;
				}
				const FVector ToTarget = (Target.GetActorLocation() - Origin).GetSafeNormal2D();
				return ToTarget.IsNearlyZero() || FVector::DotProduct(ToTarget, Aim) >= ConeCos;
			},
			[this, SourceASC](AActor& Target, EknightHitOutcome Outcome)
			{
				if (Outcome != EknightHitOutcome::Hit || !TargetEffect || !SourceASC)
				{
					return;
				}
				if (UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Target))
				{
					FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
					Context.AddSourceObject(SourceASC->GetAvatarActor());
					const FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(TargetEffect, 1.f, Context);
					if (Spec.IsValid())
					{
						SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
					}
				}
			});
	}

	// 이펙트: 중심과 흩뿌린 자리는 바닥에 붙인다.
	const FVector CenterPoint = bCone ? Origin + Aim * Radius * 0.5f : Origin;
	const FVector CenterGround = knightSkillEffects::FindGround(*World, CenterPoint, Owner, FeetZ);
	for (UNiagaraSystem* const System : CenterEffects)
	{
		if (System)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, CenterGround, Aim.Rotation(), FVector(CenterEffectScale), true, true,
				ENCPoolMethod::AutoRelease);
		}
	}
	if (ScatterEffect && ScatterCount > 0)
	{
		const float MinDistance = FMath::Min(ScatterMinDistance, Radius * 0.9f);
		for (int32 Index = 0; Index < ScatterCount; ++Index)
		{
			// 고르게 퍼지도록 각도를 나눠 놓고 조금씩 흔든다. 거리는 면적에 고르게(제곱근).
			const float Slice = 1.f / ScatterCount;
			const float Alpha = (Index + FMath::FRandRange(0.15f, 0.85f)) * Slice;
			const float Yaw = bCone ? FMath::Lerp(-ConeHalfAngle, ConeHalfAngle, Alpha) : 360.f * Alpha;
			const float Distance = FMath::Sqrt(FMath::FRandRange(FMath::Square(MinDistance / Radius), 1.f)) * Radius;
			const FVector Point = Origin + Aim.RotateAngleAxis(Yaw, FVector::UpVector) * Distance;
			const FVector Ground = knightSkillEffects::FindGround(*World, Point, Owner, FeetZ);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ScatterEffect, Ground, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f),
				FVector(ScatterEffectScale), true, true, ENCPoolMethod::AutoRelease);
		}
	}
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, CenterGround);
	}
}

FString UknightAnimNotify_SkillArea::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Skill Area (%s r%.0f)"), Shape == EknightSkillAreaShape::Cone ? TEXT("cone") : TEXT("sphere"), Radius);
}
