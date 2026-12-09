#include "Monster/knightMonsterDiveEffects.h"

#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/Character.h"
#include "Monster/knightAttackTrailComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

namespace
{
	/** 머리 아래 바닥을 찾는 거리. */
	constexpr float SurfaceTraceLength = 5000.f;

	FVector GetSocketOrActor(const ACharacter& Character, FName Socket)
	{
		const USkeletalMeshComponent* const Mesh = Character.GetMesh();
		return Mesh && Mesh->DoesSocketExist(Socket) ? Mesh->GetSocketLocation(Socket) : Character.GetActorLocation();
	}

	void Deactivate(TWeakObjectPtr<UNiagaraComponent>& Component)
	{
		if (UNiagaraComponent* const Niagara = Component.Get())
		{
			Niagara->Deactivate();
		}
		Component.Reset();
	}

	void DestroyImmediate(TWeakObjectPtr<UNiagaraComponent>& Component)
	{
		if (UNiagaraComponent* const Niagara = Component.Get())
		{
			Niagara->DeactivateImmediate();
			Niagara->DestroyComponent();
		}
		Component.Reset();
	}
}

void FknightMonsterDiveEffects::StartFold(ACharacter& Character)
{
	Deactivate(Fold);
	USkeletalMeshComponent* const Mesh = Character.GetMesh();
	if (!FoldEffect || !Mesh)
	{
		return;
	}
	UNiagaraComponent* const Component = UNiagaraFunctionLibrary::SpawnSystemAttached(FoldEffect, Mesh, FoldSocket, FVector::ZeroVector, FRotator::ZeroRotator,
		EAttachLocation::SnapToTarget, true, true, ENCPoolMethod::None);
	if (Component)
	{
		// 몸 스케일을 받지 않고 cm 그대로 쓴다.
		Component->SetUsingAbsoluteScale(true);
		Component->SetWorldScale3D(FVector::OneVector);
	}
	Fold = Component;
}

void FknightMonsterDiveEffects::StartDive(ACharacter& Character, const FVector& Direction)
{
	Deactivate(Fold);
	StopDiveEffects();
	DiveDirection = Direction.GetSafeNormal(UE_SMALL_NUMBER, Character.GetActorForwardVector());
	RippleTimer = 0.f;
	UWorld* const World = Character.GetWorld();
	USceneComponent* const Root = Character.GetRootComponent();
	if (!World || !Root)
	{
		return;
	}
	const FRotator Rotation = DiveDirection.Rotation();
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (LaunchEffect && EffectsQuality >= 1)
	{
		// 패링으로 끊기면 지워야 하므로 풀을 쓰지 않는다(풀로 돌아간 컴포넌트를 다른 이펙트가 다시 쓰면 잘못 끄게 된다).
		Boom = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, LaunchEffect, GetSocketOrActor(Character, LaunchSocket), Rotation, FVector::OneVector, true, true,
			ENCPoolMethod::None);
	}
	if (BowEffect && EffectsQuality >= 1)
	{
		Bow = UNiagaraFunctionLibrary::SpawnSystemAttached(BowEffect, Root, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, true, true, ENCPoolMethod::None);
	}
	if (StreakEffect && EffectsQuality >= 2)
	{
		Streak = UNiagaraFunctionLibrary::SpawnSystemAttached(StreakEffect, Root, NAME_None, StreakOffset, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, true, true, ENCPoolMethod::None);
	}
	if (SkimEffect && EffectsQuality >= 2)
	{
		// 수면에 닿을 때만 켠다. 위치는 매 프레임 머리 아래 수면으로 옮긴다.
		Skim = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SkimEffect, Character.GetActorLocation(), Rotation, FVector::OneVector, false, false,
			ENCPoolMethod::None);
	}
	if (EffectsQuality >= 2)
	{
		const float TrailLifetimeScale = EffectsQuality == 2 ? 0.75f : 1.f;
		for (const FknightDiveTrail& Trail : Trails)
		{
			UknightAttackTrailComponent::FSettings Settings;
			Settings.BaseSocket = Trail.BaseSocket;
			Settings.TipSocket = Trail.TipSocket;
			Settings.BaseRatio = Trail.BaseRatio;
			Settings.TipExtension = Trail.TipExtension;
			Settings.Lifetime = Trail.Lifetime * TrailLifetimeScale;
			Settings.FadeTime = Trail.FadeIn;
			ActiveTrails.Add(UknightAttackTrailComponent::SpawnOn(Character.GetMesh(), Trail.Material, Settings));
		}
	}
	Tick(Character, 0.f);
}

void FknightMonsterDiveEffects::Tick(ACharacter& Character, float DeltaTime)
{
	// 내려오는 동안 기울어진 실제 진행 방향을 따른다.
	const FVector Velocity = Character.GetVelocity();
	const FVector Direction = Velocity.SizeSquared() > 1.f ? Velocity.GetSafeNormal() : DiveDirection;
	const FVector Head = GetSocketOrActor(Character, BowSocket);
	if (UNiagaraComponent* const Component = Bow.Get())
	{
		Component->SetWorldLocationAndRotation(Head + Direction * BowForward, Direction.Rotation());
	}
	if (UNiagaraComponent* const Component = Streak.Get())
	{
		// 캡슐은 지상 높이에 있고 몸(메시)만 공중 높이만큼 들려 있다가 다이브하며 내려온다.
		// 캡슐 기준 위치 그대로 두면 다이브 시작 때 바람 줄기가 몸 아래에 붙어 있다가 내려오면서야 맞아 들어갔다. 메시가 들린 만큼 함께 올린다.
		const USkeletalMeshComponent* const Mesh = Character.GetMesh();
		const float Lift = Mesh ? Mesh->GetRelativeLocation().Z - Character.GetBaseTranslationOffset().Z : 0.f;
		Component->SetRelativeLocation(StreakOffset + FVector(0.f, 0.f, Lift));
	}

	UNiagaraComponent* const SkimComponent = Skim.Get();
	if (!SkimComponent)
	{
		return;
	}
	FVector Surface;
	bool bWater = false;
	if (FindSurfaceBelow(Character, Head, Surface, bWater) && bWater && Head.Z - Surface.Z <= SkimHeight)
	{
		SkimComponent->SetWorldLocationAndRotation(Surface, FRotator(0.f, Direction.Rotation().Yaw, 0.f));
		if (!SkimComponent->IsActive())
		{
			SkimComponent->Activate(true);
		}
		RippleTimer -= DeltaTime;
		UknightWaterRippleSubsystem* const Ripples = Character.GetWorld()->GetSubsystem<UknightWaterRippleSubsystem>();
		if (Ripples && SkimRippleRadius > 0.f && RippleTimer <= 0.f)
		{
			RippleTimer = SkimRippleInterval;
			Ripples->AddImpulse(Surface, SkimRippleRadius, SkimRippleDepth);
		}
	}
	else if (SkimComponent->IsActive())
	{
		SkimComponent->Deactivate();
	}
}

void FknightMonsterDiveEffects::FinishDive(ACharacter& Character, bool bImpact)
{
	if (!bImpact)
	{
		// 공중에서 튕겨 나면 몸은 멈췄는데 파면·소닉 붐만 허공에 남아 커진다. 남은 입자까지 바로 지운다.
		DestroyImmediate(Boom);
		StopDiveEffects(true);
		return;
	}
	Boom.Reset();
	StopDiveEffects(false);
	UWorld* const World = Character.GetWorld();
	if (!ImpactEffect || !World)
	{
		return;
	}
	const FVector Head = GetSocketOrActor(Character, BowSocket);
	FVector Surface;
	bool bWater = false;
	if (FindSurfaceBelow(Character, Head, Surface, bWater) && Head.Z - Surface.Z <= ImpactMaxHeight)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ImpactEffect, Surface, FRotator(-90.f, DiveDirection.Rotation().Yaw, 0.f), FVector::OneVector,
			true, true, ENCPoolMethod::AutoRelease);
		UknightCameraModifier_RoarShockwave::AddBurstForLocalPlayers(World, Surface, ImpactScreenShockwave);
	}
}

void FknightMonsterDiveEffects::Stop(bool bImmediate)
{
	if (bImmediate)
	{
		DestroyImmediate(Fold);
		DestroyImmediate(Boom);
	}
	else
	{
		Deactivate(Fold);
		Boom.Reset();
	}
	StopDiveEffects(bImmediate);
}

void FknightMonsterDiveEffects::StopDiveEffects(bool bImmediate)
{
	// 머리 앞 압축 파면(Bow)은 단발 메쉬 입자의 수명이 돌진 시간보다 길어 일반 비활성화만 하면 허공에 남는다. 돌진이 끝나는 즉시 지운다.
	DestroyImmediate(Bow);
	if (bImmediate)
	{
		DestroyImmediate(Streak);
	}
	else
	{
		Deactivate(Streak);
	}
	if (UNiagaraComponent* const Component = Skim.Get())
	{
		if (bImmediate || !Component->IsActive())
		{
			Component->DeactivateImmediate();
			Component->DestroyComponent();
		}
		else
		{
			// 남은 물보라는 수명까지 떨어지고 사라진다.
			Component->SetAutoDestroy(true);
			Component->Deactivate();
		}
	}
	Skim.Reset();
	for (const TWeakObjectPtr<UknightAttackTrailComponent>& Trail : ActiveTrails)
	{
		if (Trail.IsValid())
		{
			Trail->Stop();
		}
	}
	ActiveTrails.Reset();
}

bool FknightMonsterDiveEffects::FindSurfaceBelow(const ACharacter& Character, const FVector& From, FVector& OutSurface, bool& bOutWater) const
{
	const UWorld* const World = Character.GetWorld();
	if (!World)
	{
		return false;
	}
	bool bFound = false;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightDiveSurface), false, &Character);
	if (World->LineTraceSingleByChannel(Hit, From, From - FVector(0.f, 0.f, SurfaceTraceLength), ECC_Visibility, Params))
	{
		OutSurface = Hit.ImpactPoint;
		bFound = true;
	}
	bOutWater = false;
	float WaterZ = 0.f;
	if (UknightWaterRippleSubsystem::FindWaterSurface(World, From, WaterZ) && WaterZ <= From.Z && (!bFound || WaterZ >= OutSurface.Z))
	{
		OutSurface = FVector(From.X, From.Y, WaterZ);
		bOutWater = true;
		bFound = true;
	}
	return bFound;
}
