#include "Monster/knightMonsterCrystal.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "System/knightGameplayTags.h"
#include "System/knightTeams.h"
#include "TimerManager.h"
#include "knight.h"

AknightMonsterCrystal::AknightMonsterCrystal()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	// 플레이어 근접 판정(Pawn·PhysicsBody·Destructible 오브젝트)에 맞고, 플레이어 캡슐·투사체(WorldStatic 트레이스)를 막는다.
	// 카메라와 시야(Visibility)는 통과한다. 시야를 막으면 결정 뒤에 숨은 플레이어를 몬스터 AI가 놓친다.
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionObjectType(ECC_Destructible);
	Mesh->SetCollisionResponseToAllChannels(ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Mesh->SetGenerateOverlapEvents(false);
	// 몬스터는 정적 내비메시로 쫓아온다. 결정 때문에 길이 끊기면 안 된다(몬스터 캡슐은 결정을 통과한다).
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetMobility(EComponentMobility::Movable);

	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));

	DetonateAbilityTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Ability.Attack.Heavy"), false));
	ExplosionHitParams.BaseDamage = 300.f;
	ExplosionHitParams.MotionValue = 0.f;
	ExplosionHitParams.PoiseDamage = 60.f;
	ExplosionHitParams.bCanBeParried = false;
}

UAbilitySystemComponent* AknightMonsterCrystal::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

FGenericTeamId AknightMonsterCrystal::GetGenericTeamId() const
{
	return knightTeams::ToTeamId(EknightTeam::Monster);
}

bool AknightMonsterCrystal::CanReceiveHit(const AActor* Attacker) const
{
	return State != EknightCrystalState::Broken;
}

void AknightMonsterCrystal::BeginPlay()
{
	Super::BeginPlay();
	AbilitySystem->InitAbilityActorInfo(this, this);
	EffectAppliedHandle = AbilitySystem->OnGameplayEffectAppliedDelegateToSelf.AddUObject(this, &ThisClass::HandleEffectApplied);
	Material = Mesh->CreateDynamicMaterialInstance(0);
	UpdateMaterial();
	UpdateHumLoop();

	UWorld* const World = GetWorld();
	if (UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>())
	{
		Crystals->Register(this);
	}
	for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
	{
		IgnoreMonsterCapsule(*It);
	}
	ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::IgnoreMonsterCapsule));
}

void AknightMonsterCrystal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		World->GetTimerManager().ClearTimer(StateTimer);
		World->GetTimerManager().ClearTimer(SeedLifeTimer);
		if (UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>())
		{
			Crystals->Unregister(this);
		}
	}
	AbilitySystem->OnGameplayEffectAppliedDelegateToSelf.Remove(EffectAppliedHandle);
	if (AknightMonsterCharacterBase* const Monster = Source.Get())
	{
		if (UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent())
		{
			ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved).Remove(SourceEnragedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AknightMonsterCrystal::IgnoreMonsterCapsule(AActor* Actor)
{
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Actor))
	{
		Monster->GetCapsuleComponent()->IgnoreActorWhenMoving(this, true);
	}
}

void AknightMonsterCrystal::Contaminate(AknightMonsterCharacterBase* InSource)
{
	// 이미 오염된 결정은 오염 시간만 처음부터 다시 센다(결정 거두기가 남은 결정을 모두 오염시킬 때).
	if (State != EknightCrystalState::Normal && State != EknightCrystalState::Contaminated)
	{
		return;
	}
	const bool bNewlyContaminated = State == EknightCrystalState::Normal;
	if (InSource && Source.Get() != InSource)
	{
		if (AknightMonsterCharacterBase* const Old = Source.Get())
		{
			Old->GetAbilitySystemComponent()->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
				.Remove(SourceEnragedHandle);
		}
		Source = InSource;
		SourceEnragedHandle = InSource->GetAbilitySystemComponent()
			->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleSourceEnragedChanged);
	}
	SetState(EknightCrystalState::Contaminated);
	if (bNewlyContaminated && ContaminateSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ContaminateSound, GetActorLocation());
	}
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (State == EknightCrystalState::Contaminated)
		{
			SetState(EknightCrystalState::Normal);
		}
	}), ContaminatedTime, false);
	if (bNewlyContaminated)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: contaminated by %s."), *GetName(), *GetNameSafe(InSource));
	}
}

void AknightMonsterCrystal::StartPrime()
{
	if (State != EknightCrystalState::Contaminated)
	{
		return;
	}
	SetState(EknightCrystalState::Priming);
	Prime = 0.f;
	if (PrimeSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, PrimeSound, GetActorLocation());
	}
	if (PrimeTime <= 0.f)
	{
		Explode();
		return;
	}
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { Explode(); }), PrimeTime, false);
}

void AknightMonsterCrystal::InitSeed(float GrowTime, float Lifetime)
{
	bSeed = true;
	SeedGrowTime = FMath::Max(GrowTime, 0.05f);
	SeedGrowth = 0.f;
	FullScale = GetActorScale3D();
	SetActorScale3D(FullScale * 0.05f);
	SetActorTickEnabled(true);
	GetWorldTimerManager().SetTimer(SeedLifeTimer, this, &ThisClass::ExpireSeed, FMath::Max(Lifetime, 0.1f), false);
}

void AknightMonsterCrystal::ExpireSeed()
{
	// 폭발 예고 중이면 그대로 터지고 사라진다(Explode).
	if (State != EknightCrystalState::Priming)
	{
		Destroy();
	}
}

bool AknightMonsterCrystal::Absorb()
{
	if (State != EknightCrystalState::Normal && State != EknightCrystalState::Contaminated)
	{
		return false;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	SetState(EknightCrystalState::Broken);
	Prime = 0.f;
	Contamination = 0.f;
	UpdateMaterial();
	Mesh->SetVisibility(false, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	UE_LOG(LogknightAI, Log, TEXT("%s: absorbed."), *GetName());
	if (bSeed)
	{
		SetLifeSpan(0.1f);
		return true;
	}
	TryScheduleRestore();
	return true;
}

void AknightMonsterCrystal::Restore()
{
	if (bSeed)
	{
		Destroy();
		return;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	Mesh->SetVisibility(true, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Prime = 0.f;
	SetState(EknightCrystalState::Normal);
}

void AknightMonsterCrystal::SetState(EknightCrystalState NewState)
{
	State = NewState;
	// 오염 색이 차오르고 빠지는 동안, 예고가 차는 동안만 틱한다.
	SetActorTickEnabled(true);
	UpdateHumLoop();
	OnCrystalStateChanged(NewState);
}

void AknightMonsterCrystal::UpdateHumLoop()
{
	if (State == EknightCrystalState::Broken)
	{
		if (HumAudio)
		{
			HumAudio->bAutoDestroy = true;
			HumAudio->FadeOut(0.3f, 0.f);
			HumAudio = nullptr;
		}
	}
	else if (!HumAudio && HumLoopSound)
	{
		HumAudio = UGameplayStatics::SpawnSoundAttached(HumLoopSound, Mesh, NAME_None, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, HumLoopVolume, 1.f, FMath::FRand() * 4.f);
	}
}

void AknightMonsterCrystal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float TargetContamination = State == EknightCrystalState::Contaminated || State == EknightCrystalState::Priming ? 1.f : 0.f;
	Contamination = FMath::FInterpConstantTo(Contamination, TargetContamination, DeltaSeconds, 1.f / ContaminationFadeTime);
	if (State == EknightCrystalState::Priming)
	{
		Prime = PrimeTime > 0.f ? FMath::Min(1.f, Prime + DeltaSeconds / PrimeTime) : 1.f;
	}
	if (SeedGrowth < 1.f)
	{
		SeedGrowth = FMath::Min(1.f, SeedGrowth + DeltaSeconds / SeedGrowTime);
		SetActorScale3D(FullScale * FMath::Lerp(0.05f, 1.f, FMath::InterpEaseOut(0.f, 1.f, SeedGrowth, 2.f)));
	}
	UpdateMaterial();
	if (Contamination == TargetContamination && State != EknightCrystalState::Priming && SeedGrowth >= 1.f)
	{
		SetActorTickEnabled(false);
	}
}

void AknightMonsterCrystal::UpdateMaterial()
{
	if (Material)
	{
		Material->SetScalarParameterValue(ContaminationParameter, Contamination);
		Material->SetScalarParameterValue(PrimeParameter, Prime);
	}
}

bool AknightMonsterCrystal::IsDetonatingHit(const FGameplayEffectSpec& Spec) const
{
	const UGameplayAbility* const Ability = Spec.GetContext().GetAbility();
	if (!Ability)
	{
		return false;
	}
	return Ability->IsA<UknightGameplayAbility_HeavyAttack>()
		|| (!DetonateAbilityTags.IsEmpty() && Ability->GetAssetTags().HasAny(DetonateAbilityTags));
}

void AknightMonsterCrystal::HandleEffectApplied(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	// 플레이어 근접 타격만 본다(피해 이펙트 컨텍스트에 타격 결과가 있다).
	const FHitResult* const Hit = Spec.GetContext().GetHitResult();
	if (!Hit || State == EknightCrystalState::Priming || State == EknightCrystalState::Broken)
	{
		return;
	}
	const bool bDetonate = State == EknightCrystalState::Contaminated && IsDetonatingHit(Spec);
	if (bDetonate)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: heavy hit by %s, priming."), *GetName(), *GetNameSafe(Spec.GetContext().GetAbility()));
		StartPrime();
		return;
	}
	// 튕겨 냄: 가드 불꽃을 맞은 자리에서.
	FGameplayCueParameters CueParams;
	CueParams.Location = Hit->ImpactPoint;
	CueParams.Normal = Hit->ImpactNormal;
	CueParams.Instigator = Spec.GetContext().GetInstigator();
	AbilitySystem->ExecuteGameplayCue(knightGameplayTags::GameplayCue_Guard, CueParams);
	if (DeflectSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DeflectSound, Hit->ImpactPoint);
	}
	if (State == EknightCrystalState::Contaminated)
	{
		if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>())
		{
			Crystals->ShowHintOnce(DeflectHint);
		}
	}
}

void AknightMonsterCrystal::Explode()
{
	if (State != EknightCrystalState::Priming)
	{
		return;
	}
	const FVector Center = GetActorLocation();
	SetState(EknightCrystalState::Broken);
	Prime = 0.f;
	Contamination = 0.f;
	UpdateMaterial();
	Mesh->SetVisibility(false, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (ExplosionEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ExplosionEffect, Center, GetActorRotation(), FVector(ExplosionEffectScale));
	}
	if (ExplosionSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ExplosionSound, Center);
	}
	if (ExplosionHitParams.DamageEffect)
	{
		TSet<TWeakObjectPtr<AActor>> HitActors;
		UknightCombatLibrary::ApplyAreaMeleeHits(this, Center, FCollisionShape::MakeSphere(ExplosionRadius), ExplosionHitParams, HitActors);
	}
	HitMonsters();
	UE_LOG(LogknightAI, Log, TEXT("%s: exploded (radius %.0f)."), *GetName(), ExplosionRadius);
	if (bSeed)
	{
		// 씨앗은 복구하지 않는다. 이펙트·피해 처리가 끝난 다음 프레임에 지운다.
		SetLifeSpan(0.1f);
		return;
	}
	TryScheduleRestore();
}

void AknightMonsterCrystal::HitMonsters()
{
	const FVector Center = GetActorLocation();
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		AknightMonsterCharacterBase* const Monster = *It;
		if (Monster->IsDead())
		{
			continue;
		}
		// 몸이 큰 몬스터는 캡슐이 발 딛는 면적뿐이라 몸(피직스 바디) 표면까지 거리도 본다.
		FVector Closest;
		float Distance = Monster->GetCapsuleComponent()->GetClosestPointOnCollision(Center, Closest);
		const float MeshDistance = Monster->GetMesh()->GetClosestPointOnCollision(Center, Closest);
		if (MeshDistance >= 0.f && (Distance < 0.f || MeshDistance < Distance))
		{
			Distance = MeshDistance;
		}
		if (Distance < 0.f || Distance > ExplosionRadius)
		{
			continue;
		}
		const bool bBroke = Monster->BreakEnrage();
		Monster->ApplyNearestPartDamage(Center, MonsterPartDamage, this);
		UE_LOG(LogknightAI, Log, TEXT("%s: %s caught in crystal explosion (%.0f cm, rage broken %d)."), *GetName(), *Monster->GetName(), Distance, bBroke);
	}
}

void AknightMonsterCrystal::HandleSourceEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0)
	{
		TryScheduleRestore();
	}
}

void AknightMonsterCrystal::TryScheduleRestore()
{
	if (State != EknightCrystalState::Broken)
	{
		return;
	}
	const AknightMonsterCharacterBase* const Monster = Source.Get();
	if (Monster && Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		return;
	}
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		// 기다리는 사이 다시 분노했으면 그 분노가 끝날 때까지 미룬다.
		const AknightMonsterCharacterBase* const Current = Source.Get();
		if (State == EknightCrystalState::Broken
			&& !(Current && Current->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged)))
		{
			Restore();
		}
	}), FMath::Max(RestoreDelay, KINDA_SMALL_NUMBER), false);
}

#if !UE_BUILD_SHIPPING
namespace knightCrystalCheats
{
	AknightMonsterCharacterBase* FindMonster(UWorld* World)
	{
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			if (!It->IsDead())
			{
				return *It;
			}
		}
		return nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs Contaminate(TEXT("knight.Crystal.Contaminate"),
		TEXT("Contaminates every normal crystal as if it blocked the first living monster's attack."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			AknightMonsterCharacterBase* const Monster = FindMonster(World);
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				It->Contaminate(Monster);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs Detonate(TEXT("knight.Crystal.Detonate"),
		TEXT("Primes the contaminated crystal nearest to the first living monster (as if hit by a heavy attack)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const AknightMonsterCharacterBase* const Monster = FindMonster(World);
			AknightMonsterCrystal* Best = nullptr;
			double BestDistance = TNumericLimits<double>::Max();
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				const double Distance = Monster ? FVector::DistSquared(It->GetActorLocation(), Monster->GetActorLocation()) : 0.0;
				if (It->GetState() == EknightCrystalState::Contaminated && Distance < BestDistance)
				{
					Best = *It;
					BestDistance = Distance;
				}
			}
			if (Best)
			{
				Best->StartPrime();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs Restore(TEXT("knight.Crystal.Restore"), TEXT("Restores every crystal to normal."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				It->Restore();
			}
		}));
}
#endif
