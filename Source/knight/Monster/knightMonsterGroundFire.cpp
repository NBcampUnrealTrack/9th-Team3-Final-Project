#include "Monster/knightMonsterGroundFire.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDebug.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"

AknightMonsterGroundFire::AknightMonsterGroundFire()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetActorEnableCollision(false);
}

AknightMonsterGroundFire* AknightMonsterGroundFire::SpawnZone(UWorld* World, AActor* Source, const FVector& Location, const FRotator& Rotation,
	const FknightGroundFireZone& Zone, bool bEnraged)
{
	if (!World || !Source || !Zone.bEnabled || !Zone.Effect)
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
	Fire->SetLifeSpan(bEnraged && Zone.EnragedDuration > 0.f ? Zone.EnragedDuration : Zone.Duration);
	Fire->FinishSpawning(FTransform(Rotation, Location));
	return Fire;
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
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* const Target = Overlap.GetActor();
		if (!Target || Done.Contains(Target) || Target->IsA<AknightMonsterCharacterBase>())
		{
			continue;
		}
		Done.Add(Target);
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
		FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
		Context.AddSourceObject(this);
		const FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(Settings.Effect, 1.f, Context);
		if (Spec.IsValid())
		{
			SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
		}
	}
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
