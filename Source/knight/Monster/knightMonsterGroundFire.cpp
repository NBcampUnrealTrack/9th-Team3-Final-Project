#include "Monster/knightMonsterGroundFire.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDebug.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"

namespace
{
UDecalComponent* SpawnScorchTrail(UWorld* World, AActor* Source, const FVector& Location, const FRotator& Rotation, const FknightGroundFireZone& Zone)
{
	if (!Zone.ScorchTrailMaterial || Zone.ScorchTrailSocket.IsNone())
	{
		return nullptr;
	}
	const USkeletalMeshComponent* Mesh = Source->FindComponentByClass<USkeletalMeshComponent>();
	if (!Mesh || !Mesh->DoesSocketExist(Zone.ScorchTrailSocket))
	{
		return nullptr;
	}
	const FVector Start = Mesh->GetSocketLocation(Zone.ScorchTrailSocket);
	const FVector End = Location + Rotation.RotateVector(FVector(Zone.ScorchTrailJoinOffset, 0.f));
	const FVector Span = End - Start;
	if (Span.SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		return nullptr;
	}
	const FVector Size(Zone.Extent.Z + FMath::Abs(Span.Z) * .5f, Zone.Extent.Y, Span.Size2D() * .5f);
	const FRotator Projection(-90.f, Span.Rotation().Yaw, 0.f);
	return UGameplayStatics::SpawnDecalAtLocation(World, Zone.ScorchTrailMaterial, Size, (Start + End) * .5f, Projection);
}
}

AknightMonsterGroundFire::AknightMonsterGroundFire()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetActorEnableCollision(false);
}

AknightMonsterGroundFire* AknightMonsterGroundFire::SpawnZone(UWorld* World, AActor* Source, const FVector& Location, const FRotator& Rotation,
	const FknightGroundFireZone& Zone, bool bEnraged, const FknightGroundFireInnerBoundary& InnerBoundary)
{
	if (!World || !Source || !Zone.bEnabled || (!Zone.Effect && !Zone.AdditionalEffect))
	{
		return nullptr;
	}
	AknightMonsterGroundFire* const Fire = World->SpawnActorDeferred<AknightMonsterGroundFire>(StaticClass(), FTransform(Rotation, Location), Source,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Fire)
	{
		return nullptr;
	}
	Fire->SourceActor = Source;
	Fire->Settings = Zone;
	Fire->DamageInnerBoundary = InnerBoundary;
	Fire->SetLifeSpan(bEnraged && Zone.EnragedDuration > 0.f ? Zone.EnragedDuration : Zone.Duration);
	Fire->FinishSpawning(FTransform(Rotation, Location));
	if (Zone.ScorchMaterial && World->GetNetMode() != NM_DedicatedServer)
	{
		const FRotator Projection(-90.f, Rotation.Yaw, 0.f);
		const FVector Size(Zone.Extent.Z, Zone.Extent.Y, Zone.Extent.X);
		if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(World, Zone.ScorchMaterial, Size, Location, Projection))
		{
			Decal->SetDecalColor(bEnraged ? Zone.EnragedFissureColor : Zone.FissureColor);
			Fire->Scorch = Decal;
			Fire->ScorchTrail = SpawnScorchTrail(World, Source, Location, Rotation, Zone);
		}
	}
	return Fire;
}

void AknightMonsterGroundFire::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UDecalComponent* Decal : {Scorch.Get(), ScorchTrail.Get()})
	{
		if (!Decal)
		{
			continue;
		}
		if (EndPlayReason == EEndPlayReason::Destroyed)
		{
			Decal->SetDecalColor(FLinearColor::Black);
			Decal->SetFadeOut(2.f, 1.f, false);
			if (Decal->GetFadeDuration() == 0.f)
			{
				Decal->SetLifeSpan(2.f);
			}
		}
		else
		{
			Decal->DestroyComponent();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AknightMonsterGroundFire::BeginPlay()
{
	Super::BeginPlay();
	// 불길이 바닥에 번지는 것과 맞춰 첫 판정은 조금 뒤에 한다.
	GetWorldTimerManager().SetTimer(TickTimer, this, &ThisClass::ApplyEffect, Settings.Interval, true, FMath::Min(0.3f, Settings.Interval));
}

void AknightMonsterGroundFire::ApplyEffect()
{
	AActor* const Source = SourceActor.Get();
	UAbilitySystemComponent* const SourceASC = Source ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Source) : nullptr;
	UWorld* const World = GetWorld();
	if (!SourceASC || !World)
	{
		Destroy();
		return;
	}
	// 지대는 바닥에서 위로 Extent.Z*2 높이의 상자다.
	const FVector Center = GetActorLocation() + FVector(0.f, 0.f, Settings.Extent.Z);
	const FQuat Rotation = GetActorQuat();
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterGroundFire), false, Source);
	World->OverlapMultiByObjectType(Overlaps, Center, Rotation, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(Settings.Extent), Params);

	const UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>();
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Source);
	const FVector ZoneStart = GetActorLocation() - GetActorForwardVector() * Settings.Extent.X;
	TArray<AknightMonsterCrystal*> Covering;

	TSet<AActor*> Done;
	TSet<TWeakObjectPtr<AActor>> CurrentOverlapTargets;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* const Target = Overlap.GetActor();
		if (!Target || Done.Contains(Target) || Target->IsA<AknightMonsterCharacterBase>())
		{
			continue;
		}
		Done.Add(Target);
		if (DamageInnerBoundary.Contains(Target->GetActorLocation()))
		{
			continue;
		}
		UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
		if (!TargetASC || TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
			|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable))
		{
			continue;
		}
		if (Crystals && Crystals->FindCoveringCrystals(ZoneStart, Target->GetActorLocation(), Covering))
		{
			for (AknightMonsterCrystal* const Crystal : Covering)
			{
				Crystal->Contaminate(Monster);
			}
			continue;
		}
		const bool bAlreadyEntered = EnteredTargets.Contains(Target);
		CurrentOverlapTargets.Add(Target);
		ApplyZoneEffectToTarget(SourceASC, Target, TargetASC, Settings.Effect, bAlreadyEntered);
		ApplyZoneEffectToTarget(SourceASC, Target, TargetASC, Settings.AdditionalEffect, bAlreadyEntered);
	}
	EnteredTargets = MoveTemp(CurrentOverlapTargets);
	if (Crystals)
	{
		for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals->GetCrystals())
		{
			AknightMonsterCrystal* const Crystal = Entry.Get();
			if (!Crystal || !Crystal->IsCover())
			{
				continue;
			}
			const FVector Local = Rotation.UnrotateVector(Crystal->GetActorLocation() - Center);
			if (FMath::Abs(Local.X) <= Settings.Extent.X + Crystal->GetCoverRadius()
				&& FMath::Abs(Local.Y) <= Settings.Extent.Y + Crystal->GetCoverRadius()
				&& FMath::Abs(Local.Z) <= Settings.Extent.Z + 250.f)
			{
				Crystal->Contaminate(Monster);
			}
		}
	}
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugBox(World, Center, Settings.Extent, Rotation, Done.IsEmpty() ? FColor::Orange : FColor::Magenta, false, Settings.Interval, 0, 3.f);
	}
#endif
}

void AknightMonsterGroundFire::ApplyZoneEffectToTarget(UAbilitySystemComponent* SourceASC, AActor* Target, UAbilitySystemComponent* TargetASC,
	const TSubclassOf<UGameplayEffect> EffectClass, const bool bAlreadyEntered) const
{
	if (!SourceASC || !Target || !TargetASC || !EffectClass)
	{
		return;
	}
	// 방어력 감소: 같은 지대 체류 중이거나 직격 직후 보호 시간 내에는 스택 추가 없이 지속시간(10초)만 갱신한다.
	if (EffectClass->IsChildOf(UknightGameplayEffect_DefenseDown::StaticClass())
		&& (bAlreadyEntered || UknightGameplayEffect_DefenseDown::IsWithinRecentApplicationGrace(TargetASC)))
	{
		if (UknightGameplayEffect_DefenseDown::RefreshActiveDurationOnly(TargetASC))
		{
			return;
		}
	}
	FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
	Context.AddSourceObject(this);
	const FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(EffectClass, 1.f, Context);
	if (Spec.IsValid())
	{
		SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	}
}
