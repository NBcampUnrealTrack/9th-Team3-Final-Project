#include "Monster/knightMonsterCharacterBase.h"
#include "Environment/knightFootContact.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

#include "AIController.h"
#include "BrainComponent.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBackHop.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightMonsterAttributeSet.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Combat/knightHitReactionComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightMeleeTraceComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightGameplayEffect_ParriedPoiseDamage.h"
#include "Monster/knightGameplayEffect_RageGain.h"
#include "Monster/knightMonsterBodyBlockerComponent.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "knightCharacter.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterPartComponent.h"
#include "Monster/knightMonsterPartShellComponent.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterGuardPushComponent.h"
#include "Monster/knightMonsterHitStopComponent.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "Monster/knightMonsterEnrageMaterialComponent.h"
#include "Monster/knightMonsterDownContactComponent.h"
#include "Monster/knightMonsterDownRagdollComponent.h"
#include "Monster/knightMonsterFootDustComponent.h"
#include "Monster/knightMonsterPushOutComponent.h"
#include "Monster/knightMonsterSkeletalMeshComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "MotionWarpingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Perception/AIPerceptionComponent.h"
#include "System/knightGameplayTags.h"
#include "System/knightTeams.h"
#include "TimerManager.h"
#include "GameFramework/RootMotionSource.h"
#include "knight.h"
#include "knightPerfCounters.h"

namespace knightMonsterTags
{
	UE_DEFINE_GAMEPLAY_TAG(Event_FinalUltimate, "Event.Monster.FinalUltimate");
}

AknightMonsterCharacterBase::AknightMonsterCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer
		.SetDefaultSubobjectClass<UknightMonsterMovementComponent>(ACharacter::CharacterMovementComponentName)
		.SetDefaultSubobjectClass<UknightMonsterSkeletalMeshComponent>(ACharacter::MeshComponentName))
{
	// 이동 전용 캡슐. Blueprint에서 몸 전체가 아니라 몬스터가 발 딛는 면적에 맞춰 크기를 정한다.
	GetCapsuleComponent()->InitCapsuleSize(120.f, 200.f);

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// 무기 트레이스는 캡슐이 아니라 피직스 에셋 바디에 맞는다.
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	GetMesh()->SetCollisionObjectType(ECC_PhysicsBody);
	GetMesh()->SetGenerateOverlapEvents(false);

	AbilitySystemComponent = CreateDefaultSubobject<UknightAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	CoreAttributeSet = CreateDefaultSubobject<UknightCoreAttributeSet>(TEXT("CoreAttributeSet"));
	MonsterAttributeSet = CreateDefaultSubobject<UknightMonsterAttributeSet>(TEXT("MonsterAttributeSet"));

	PartComponent = CreateDefaultSubobject<UknightMonsterPartComponent>(TEXT("PartComponent"));
	PartShell = CreateDefaultSubobject<UknightMonsterPartShellComponent>(TEXT("PartShell"));
	TargetingComponent = CreateDefaultSubobject<UknightMonsterTargetingComponent>(TEXT("TargetingComponent"));
	MeleeTrace = CreateDefaultSubobject<UknightMeleeTraceComponent>(TEXT("MeleeTrace"));
	HitStop = CreateDefaultSubobject<UknightMonsterHitStopComponent>(TEXT("HitStop"));
	HitReaction = CreateDefaultSubobject<UknightHitReactionComponent>(TEXT("HitReaction"));
	MotionWarping = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarping"));
	PushOut = CreateDefaultSubobject<UknightMonsterPushOutComponent>(TEXT("PushOut"));
	EnrageMaterial = CreateDefaultSubobject<UknightMonsterEnrageMaterialComponent>(TEXT("EnrageMaterial"));
	FootDust = CreateDefaultSubobject<UknightMonsterFootDustComponent>(TEXT("FootDust"));
	DownRagdoll = CreateDefaultSubobject<UknightMonsterDownRagdollComponent>(TEXT("DownRagdoll"));
	DownContact = CreateDefaultSubobject<UknightMonsterDownContactComponent>(TEXT("DownContact"));
	GuardPush = CreateDefaultSubobject<UknightMonsterGuardPushComponent>(TEXT("GuardPush"));
	Hover = CreateDefaultSubobject<UknightMonsterHoverComponent>(TEXT("Hover"));
	AirTurn = CreateDefaultSubobject<UknightMonsterAirTurnComponent>(TEXT("AirTurn"));
}

UAbilitySystemComponent* AknightMonsterCharacterBase::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

UknightMonsterMovementComponent* AknightMonsterCharacterBase::GetMonsterMovementComponent() const
{
	return Cast<UknightMonsterMovementComponent>(GetCharacterMovement());
}

void AknightMonsterCharacterBase::BeginPlay()
{
	Super::BeginPlay();
	HomeLocation = GetActorLocation();
	AddKnightFootContacts(*this);
	// 바위 둘레 몬스터 전용 벽(MonsterWall)에 막힌다. 프로필(Pawn)을 Blueprint가 덮어쓰므로 생성자가 아니라 여기서 바꾼다.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_knightMonsterWall, ECR_Block);

	// 바닥 데칼(잔열 자국 등)이 위에 선 몸과 무기에 덧씌워지지 않게 한다.
	TInlineComponentArray<UPrimitiveComponent*> Primitives(this);
	for (UPrimitiveComponent* const Primitive : Primitives)
	{
		Primitive->SetReceivesDecals(false);
	}

	CoreAttributeSet->OnOutOfHealth.AddUObject(this, &ThisClass::HandleOutOfHealth);
	CoreAttributeSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
	CoreAttributeSet->OnPoiseBroken.AddUObject(this, &ThisClass::HandlePoiseBroken);
	MonsterAttributeSet->OnRageMaxed.AddUObject(this, &ThisClass::HandleRageMaxed);
	MonsterAttributeSet->OnStaminaDepleted.AddUObject(this, &ThisClass::HandleStaminaDepleted);
	TargetingComponent->OnTargetChanged.AddUniqueDynamic(this, &ThisClass::HandleTargetChanged);
	AbilitySystemComponent->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Parried).AddUObject(this, &ThisClass::HandleParried);
	AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &ThisClass::HandleEnragedChanged);
	if (HasAuthority() && MonsterDefinition && MonsterDefinition->EnrageThresholdAttack)
	{
		ThresholdAbilityEndedHandle = AbilitySystemComponent->OnAbilityEnded.AddUObject(this, &ThisClass::HandleThresholdAbilityEnded);
	}
	AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Exhausted, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &ThisClass::HandleExhaustedChanged);
	if (MonsterDefinition && !FMath::IsNearlyEqual(MonsterDefinition->EnragedTimeScale, 1.f))
	{
		AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Reacting, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleReactingChangedForTimeScale);
	}
	EnrageMaterial->Initialize();
	FootDust->Initialize();
	DownRagdoll->Initialize();
	DownContact->Initialize();
	if (MonsterDefinition)
	{
		for (const FGameplayTag& BlockedTag : MonsterDefinition->ParriedPoiseBlockedTags)
		{
			AbilitySystemComponent->RegisterGameplayTagEvent(BlockedTag, EGameplayTagEventType::NewOrRemoved)
				.AddUObject(this, &ThisClass::HandleParriedPoiseBlockedChanged);
		}
	}

	// 배치된 몬스터는 빙의 전에 BeginPlay가 불릴 수 있다. 부위와 위협도는 어느 쪽이든 동작한다.
	InitializeAbilitySystem();
	SetCountedAlive(true);
	PrewarmEffects();
	StartLoopSounds(false);
}

void AknightMonsterCharacterBase::PrewarmEffects()
{
	UWorld* const World = GetWorld();
	if (!MonsterDefinition || !World || !World->IsGameWorld())
	{
		return;
	}
	// 레이드 로딩 화면 동안은 월드를 그리지 않아 실제로 그려서 데우는 방법은 통하지 않는다. 대신 숨긴 채 켜면 Niagara가
	// 초기화하면서 PSO 준비를 비동기로 걸어 두고, 실제 공격 때는 준비된 PSO를 쓴다.
	TArray<TWeakObjectPtr<UNiagaraComponent>> Spawned;
	for (UNiagaraSystem* const System : MonsterDefinition->PrewarmEffects)
	{
		UNiagaraComponent* const Effect = System ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, GetActorLocation(),
			FRotator::ZeroRotator, FVector::OneVector, false, false) : nullptr;
		if (Effect)
		{
			Effect->SetHiddenInGame(true);
			Effect->Activate(true);
			Spawned.Add(Effect);
		}
	}
	if (Spawned.IsEmpty())
	{
		return;
	}
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Spawned]()
	{
		for (const TWeakObjectPtr<UNiagaraComponent>& Effect : Spawned)
		{
			if (Effect.IsValid())
			{
				Effect->DestroyComponent();
			}
		}
	}), 2.f, false);
}

namespace
{
	/** 줄여 둔 루프 소리의 볼륨. 0으로 틀면 엔진이 소리를 바로 끝내 버려 다시 키울 수 없으므로 들리지 않을 만큼만 남긴다. */
	constexpr float MutedLoopVolume = 0.001f;
}

void AknightMonsterCharacterBase::StartLoopSounds(bool bEngaged)
{
	UWorld* const World = GetWorld();
	if (!MonsterDefinition || !World || !World->IsGameWorld())
	{
		return;
	}
	const TArray<FknightMonsterLoopSound>& Loops = MonsterDefinition->LoopSounds;
	LoopAudios.SetNum(Loops.Num());
	LoopResting.SetNum(Loops.Num());
	LoopBurstTimers.SetNum(Loops.Num());
	for (int32 Index = 0; Index < Loops.Num(); ++Index)
	{
		const FknightMonsterLoopSound& Loop = Loops[Index];
		if (!Loop.Sound || Loop.bWaitForEngage != bEngaged || LoopAudios[Index])
		{
			continue;
		}
		UAudioComponent* const Audio = UGameplayStatics::SpawnSoundAttached(Loop.Sound, GetMesh(), Loop.AttachName, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, 1.f, 1.f, 0.f, nullptr, nullptr, false);
		if (!Audio)
		{
			continue;
		}
		LoopAudios[Index] = Audio;
		// 가끔 들리는 소리는 쉬는 상태로 시작해 첫 RestTime 뒤에 처음 들린다.
		LoopResting[Index] = Loop.BurstTime > 0.f;
		if (LoopResting[Index])
		{
			World->GetTimerManager().SetTimer(LoopBurstTimers[Index], FTimerDelegate::CreateUObject(this, &ThisClass::ToggleLoopBurst, Index),
				FMath::RandRange(Loop.RestTime.Min, Loop.RestTime.Max), false);
		}
		Audio->FadeIn(Loop.FadeTime, GetLoopVolume(Index));
		FGameplayTagContainer WatchedTags = Loop.MuteTags;
		WatchedTags.AppendTags(Loop.RequiredTags);
		for (const FGameplayTag& Tag : WatchedTags)
		{
			AbilitySystemComponent->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved)
				.AddUObject(this, &ThisClass::HandleLoopSoundMuteChanged);
		}
	}
}

void AknightMonsterCharacterBase::StopLoopSounds()
{
	for (int32 Index = 0; Index < LoopAudios.Num(); ++Index)
	{
		if (UAudioComponent* const Audio = LoopAudios[Index])
		{
			const float FadeTime = MonsterDefinition && MonsterDefinition->LoopSounds.IsValidIndex(Index) ? MonsterDefinition->LoopSounds[Index].FadeTime : 0.5f;
			Audio->bAutoDestroy = true;
			Audio->FadeOut(FadeTime, 0.f);
		}
	}
	LoopAudios.Reset();
	if (UWorld* const World = GetWorld())
	{
		for (FTimerHandle& Timer : LoopBurstTimers)
		{
			World->GetTimerManager().ClearTimer(Timer);
		}
	}
	LoopBurstTimers.Reset();
	LoopResting.Reset();
}

void AknightMonsterCharacterBase::HandleLoopSoundMuteChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (!MonsterDefinition || IsDead())
	{
		return;
	}
	for (int32 Index = 0; Index < LoopAudios.Num(); ++Index)
	{
		const FknightMonsterLoopSound& Loop = MonsterDefinition->LoopSounds[Index];
		if (UAudioComponent* const Audio = LoopAudios[Index]; Audio && (Loop.MuteTags.HasTagExact(Tag) || Loop.RequiredTags.HasTagExact(Tag)))
		{
			// 같은 소리에 걸린 다른 태그가 남아 있으면 계속 줄여 둔다.
			Audio->AdjustVolume(Loop.FadeTime, GetLoopVolume(Index));
		}
	}
}

float AknightMonsterCharacterBase::GetLoopVolume(int32 Index) const
{
	const FknightMonsterLoopSound& Loop = MonsterDefinition->LoopSounds[Index];
	const bool bResting = LoopResting.IsValidIndex(Index) && LoopResting[Index];
	const bool bMissingRequired = !Loop.RequiredTags.IsEmpty() && !AbilitySystemComponent->HasAnyMatchingGameplayTags(Loop.RequiredTags);
	return bResting || bMissingRequired || AbilitySystemComponent->HasAnyMatchingGameplayTags(Loop.MuteTags) ? MutedLoopVolume : 1.f;
}

void AknightMonsterCharacterBase::ToggleLoopBurst(int32 Index)
{
	UWorld* const World = GetWorld();
	if (!MonsterDefinition || !World || !LoopAudios.IsValidIndex(Index) || !LoopAudios[Index] || IsDead())
	{
		return;
	}
	const FknightMonsterLoopSound& Loop = MonsterDefinition->LoopSounds[Index];
	LoopResting[Index] = !LoopResting[Index];
	LoopAudios[Index]->AdjustVolume(Loop.FadeTime, GetLoopVolume(Index));
	UE_LOG(LogknightAI, Verbose, TEXT("%s: loop sound %s %s."), *GetName(), *GetNameSafe(Loop.Sound), LoopResting[Index] ? TEXT("rests") : TEXT("plays"));
	const float Delay = LoopResting[Index] ? FMath::RandRange(Loop.RestTime.Min, Loop.RestTime.Max) : Loop.BurstTime;
	World->GetTimerManager().SetTimer(LoopBurstTimers[Index], FTimerDelegate::CreateUObject(this, &ThisClass::ToggleLoopBurst, Index), Delay, false);
}

void AknightMonsterCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ThresholdAbilityEndedHandle.IsValid())
	{
		AbilitySystemComponent->OnAbilityEnded.Remove(ThresholdAbilityEndedHandle);
		EndEnrageThreshold(false);
	}
	GetWorldTimerManager().ClearTimer(EnragedAuraTimer);
	ClearAuraContamination();
	StopLoopSounds();
	SetCountedAlive(false);
	Super::EndPlay(EndPlayReason);
}

void AknightMonsterCharacterBase::SetCountedAlive(bool bAlive)
{
	static int32 AliveMonsters = 0;
	if (bCountedAlive == bAlive)
	{
		return;
	}
	bCountedAlive = bAlive;
	AliveMonsters += bAlive ? 1 : -1;
	KNIGHT_PERF_GAUGE("Monster.Alive", AliveMonsters);
}

void AknightMonsterCharacterBase::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitializeAbilitySystem();
}

void AknightMonsterCharacterBase::InitializeAbilitySystem()
{
	AbilitySystemComponent->InitAbilityActorInfo(this, this);
	if (bAbilitySystemInitialized)
	{
		return;
	}
	bAbilitySystemInitialized = true;

	PartComponent->InitializeParts(MonsterDefinition ? MonsterDefinition->PartData.Get() : nullptr, AbilitySystemComponent);
	TargetingComponent->InitializeTargeting(AbilitySystemComponent);

	if (!MonsterDefinition)
	{
		UE_LOG(LogknightAI, Warning, TEXT("%s has no MonsterDefinition."), *GetNameSafe(this));
		return;
	}
	if (MonsterDefinition->bPartBreakEndsEnrage)
	{
		PartComponent->OnPartBrokenNative.AddUObject(this, &ThisClass::HandlePartBrokenForEnrage);
	}
	AbilitySystemComponent->SetTagRelationshipMapping(MonsterDefinition->TagRelationshipMapping);
	for (const UknightAbilitySet* const AbilitySet : MonsterDefinition->AbilitySets)
	{
		if (AbilitySet)
		{
			AbilitySet->GiveToAbilitySystem(AbilitySystemComponent, &GrantedHandles, this);
		}
	}
	// Initial attributes have been granted. This guarded initialization runs once per actor,
	// so possession/retries cannot multiply an already-scaled value or modify the normal asset.
	const auto* Raid = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	FKnightQuestRunContext Context;
	const auto* Catalog = Raid && Raid->GetActiveQuestRunContext(Context) ? UKnightQuestSettings::LoadCatalog() : nullptr;
	const auto* Quest = Catalog ? Catalog->FindQuest(Context.QuestId) : nullptr;
	if (HasAuthority() && Quest && Quest->BossDefinition == MonsterDefinition
		&& Quest->Difficulty == Context.Difficulty && Quest->StageId == Context.StageId)
	{
		const float Scale = Quest->GetBossStatMultiplier();
		QuestDifficultyMultiplier = Scale;
		if (!FMath::IsNearlyEqual(Scale, 1.f))
		{
			const float Health = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute());
			const float MaxHealth = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetMaxHealthAttribute());
			const float Attack = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetAttackPowerAttribute());
			// 보스별 어려움 체력이 정해져 있으면 체력만 그 값에 맞춘다(공격력은 공통 배율 유지).
			const bool bHardHealthOverride = Context.Difficulty == EKnightQuestDifficulty::Hard
				&& MonsterDefinition->HardMaxHealth > 0.f && MaxHealth > 0.f;
			const float HealthScale = bHardHealthOverride ? MonsterDefinition->HardMaxHealth / MaxHealth : Scale;
			AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetMaxHealthAttribute(), MaxHealth * HealthScale);
			AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), Health * HealthScale);
			AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetAttackPowerAttribute(), Attack * Scale);
			UE_LOG(LogknightAI, Log, TEXT("Hard boss %s quest=%s HP %.1f -> %.1f Attack %.1f -> %.1f"),
				*GetName(), *Context.QuestId.ToString(), MaxHealth, MaxHealth * HealthScale, Attack, Attack * Scale);
		}
		// 어려움은 최대 그로기도 늘려 다운까지 더 때리게 한다. 비율로 깎는 그로기(패링당함 등)는 최대치에 비례하므로 몫이 그대로다.
		const float PoiseScale = Quest->GetBossPoiseMultiplier();
		if (!FMath::IsNearlyEqual(PoiseScale, 1.f))
		{
			const float Poise = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute());
			const float MaxPoise = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute());
			AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute(), MaxPoise * PoiseScale);
			AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute(), Poise * PoiseScale);
			UE_LOG(LogknightAI, Log, TEXT("Hard boss %s poise %.1f -> %.1f"), *GetName(), MaxPoise, MaxPoise * PoiseScale);
		}
	}
}

bool AknightMonsterCharacterBase::CanReceiveHit(const AActor* Attacker) const
{
	// 최후 궁극기 중에는 맞지 않는다. 단 패턴이 타격 창을 열어 두면(잔열 노심 노출) 닿기는 한다(무적이라 피해는 없음).
	const bool bUltimateBlocksHits = IsInFinalUltimate()
		&& !(bUltimateHitWindowOpen && (FinalUltimatePhase == EknightFinalUltimatePhase::Active
			|| FinalUltimatePhase == EknightFinalUltimatePhase::ExecutionReady));
	return !bUltimateBlocksHits && IsTargetable() && Attacker != this;
}

FGameplayTag AknightMonsterCharacterBase::ResolveHitPart(const FHitResult& Hit) const
{
	return PartComponent->ResolvePart(Hit);
}

float AknightMonsterCharacterBase::GetPartDamageMultiplier(const FGameplayTag& PartTag) const
{
	return PartComponent->GetDamageMultiplier(PartTag);
}

bool AknightMonsterCharacterBase::IsDead() const
{
	return bIsDying || AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Dead);
}

bool AknightMonsterCharacterBase::IsTargetable() const
{
	const auto* Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	return !IsDead() && (!Raid || !Raid->IsEntrancePendingFor(this));
}

void AknightMonsterCharacterBase::GetTargetPoints(TArray<FknightTargetPoint>& OutPoints) const
{
	// 최후 궁극기 패턴이 락온 지점을 하나로 좁혔으면(잔열 노심) 그것만.
	if (UltimateLockComponent.IsValid())
	{
		FknightTargetPoint& Point = OutPoints.AddDefaulted_GetRef();
		Point.Component = UltimateLockComponent.Get();
		Point.SocketName = NAME_None;
		Point.PartTag = UltimateLockPart;
		return;
	}
	if (!UltimateLockSocket.IsNone())
	{
		FknightTargetPoint& Point = OutPoints.AddDefaulted_GetRef();
		Point.Component = GetMesh();
		Point.SocketName = UltimateLockSocket;
		Point.PartTag = UltimateLockPart;
		return;
	}
	const int32 Before = OutPoints.Num();
	PartComponent->GetTargetPoints(OutPoints);
	if (OutPoints.Num() == Before)
	{
		FknightTargetPoint& Point = OutPoints.AddDefaulted_GetRef();
		Point.Component = GetMesh();
		Point.SocketName = MonsterDefinition ? MonsterDefinition->FallbackLockOnSocket : NAME_None;
	}
}

float AknightMonsterCharacterBase::GetTargetRadius() const
{
	return MonsterDefinition ? MonsterDefinition->TargetRadius : GetCapsuleComponent()->GetScaledCapsuleRadius();
}

FGenericTeamId AknightMonsterCharacterBase::GetGenericTeamId() const
{
	return knightTeams::ToTeamId(EknightTeam::Monster);
}

void AknightMonsterCharacterBase::HandleOutOfHealth(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	if (IsDead())
	{
		return;
	}
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>(); Raid && Raid->TryHandleBossLethalDamage(this))
	{
		return;
	}
#if !UE_BUILD_SHIPPING
	if (IsInFinalUltimate() || (FinalUltimatePhase == EknightFinalUltimatePhase::Armed && PrepareFinalUltimate())) return;
#endif
	Die(DamageInstigator, Magnitude, EffectSpec ? EffectSpec->GetEffectContext() : FGameplayEffectContextHandle());
}

bool AknightMonsterCharacterBase::CanAdvanceFinalUltimate(EknightFinalUltimatePhase Expected) const
{
	if (!HasAuthority() || FinalUltimatePhase != Expected || IsDead() || IsActorBeingDestroyed())
	{
		return false;
	}
	const auto* Raid = GetWorld()->GetGameState<AknightRaidGameState>();
	const EknightRaidPhase Phase = Raid ? Raid->GetRaidPhase() : EknightRaidPhase::None;
	return Phase != EknightRaidPhase::Failed && Phase != EknightRaidPhase::Success && Phase != EknightRaidPhase::Returning;
}

#if !UE_BUILD_SHIPPING
bool AknightMonsterCharacterBase::ArmFinalUltimateForPreview()
{
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Disabled)) return false;
	FinalUltimatePhase = EknightFinalUltimatePhase::Armed;
	return true;
}

bool AknightMonsterCharacterBase::StartFinalUltimatePreview()
{
	// 그로기에서 일어서는 중이면 실제 흐름처럼 일어선 뒤에 시작한다(FinishPrepareFinalUltimate가 다시 부른다).
	if (FinalUltimateStandUpHandle.IsValid() && FinalUltimatePhase == EknightFinalUltimatePhase::Preparing)
	{
		bStartPreviewAfterStandUp = true;
		return true;
	}
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>(); Raid && Raid->NotifyUltimateIntroFinished(this)) return true;
	return StartFinalUltimate();
}

void AknightMonsterCharacterBase::CheatDefeat(AActor* Killer)
{
	const auto Health = UknightCoreAttributeSet::GetHealthAttribute();
	const float Damage = AbilitySystemComponent->GetNumericAttribute(Health);
	{
		// Ignore reentrant damage while health and any pending ultimate are being cleared.
		const TGuardValue<bool> Dying(bIsDying, true);
		if (IsInFinalUltimate())
		{
			AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
		if (FinalUltimatePhase != EknightFinalUltimatePhase::Disabled)
		{
			FinalUltimatePhase = EknightFinalUltimatePhase::Disabled;
			FinalUltimateRound = 0;
			OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, FinalUltimateRound);
		}
		AbilitySystemComponent->SetNumericAttributeBase(Health, 0.f);
	}
	FGameplayEffectContextHandle Context = AbilitySystemComponent->MakeEffectContext();
	Context.AddInstigator(Killer, Killer);
	Die(Killer, Damage, Context);
}
#endif

bool AknightMonsterCharacterBase::PrepareFinalUltimate()
{
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Disabled) && !CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Armed))
	{
		return false;
	}
	// Set the phase before cancelling abilities or notifying listeners to consume reentrant lethal signals.
	FinalUltimatePhase = EknightFinalUltimatePhase::Preparing;
	bFinalExecutionStanding = false;
	AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	GetWorldTimerManager().ClearTimer(EnrageStartTimer);
	EnrageStart = EEnrageStart::None;
	if (AAIController* const AI = Cast<AAIController>(GetController()))
	{
		if (UBrainComponent* const Brain = AI->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("Final ultimate"));
		}
		AI->StopMovement();
	}
	EndEnrage();
	FGameplayTagContainer CombatAbilities(knightGameplayTags::Ability_Attack);
	CombatAbilities.AddTag(knightGameplayTags::Ability_Move);
	AbilitySystemComponent->CancelAbilities(&CombatAbilities);
	GetCharacterMovement()->StopMovementImmediately();

	// 그로기(다운) 중이면 반응을 끊지 않고 바로 일어서게 한 뒤, 다운이 끝나면 패턴 소개를 시작한다.
	// 끊으면 누운 자세에서 서 있는 자세로 튀며 패턴이 시작된다.
	bool bStandingUp = false;
	if (FinalUltimateStandUpMaxWait > 0.f && AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown))
	{
		FScopedAbilityListLock ActiveScopeLock(*AbilitySystemComponent);
		for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
		{
			if (!Spec.IsActive()) continue;
			for (UGameplayAbility* const Instance : Spec.GetAbilityInstances())
			{
				auto* const Reaction = Cast<UknightGameplayAbility_MonsterReaction>(Instance);
				if (Reaction && Reaction->IsActive() && Reaction->RecoverNow())
				{
					bStandingUp = true;
				}
			}
		}
	}
	if (bStandingUp)
	{
		UE_LOG(LogknightAI, Log, TEXT("Final ultimate intro for %s waits for the stand-up."), *GetName());
		FinalUltimateStandUpHandle = AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown,
			EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ThisClass::HandleFinalUltimateStandUpTag);
		GetWorldTimerManager().SetTimer(FinalUltimateStandUpTimer, this, &ThisClass::FinishPrepareFinalUltimate, FinalUltimateStandUpMaxWait, false);
		return true;
	}
	FinishPrepareFinalUltimate();
	return true;
}

void AknightMonsterCharacterBase::HandleFinalUltimateStandUpTag(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0)
	{
		FinishPrepareFinalUltimate();
	}
}

void AknightMonsterCharacterBase::FinishPrepareFinalUltimate()
{
	GetWorldTimerManager().ClearTimer(FinalUltimateStandUpTimer);
	if (FinalUltimateStandUpHandle.IsValid())
	{
		AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown, EGameplayTagEventType::NewOrRemoved)
			.Remove(FinalUltimateStandUpHandle);
		FinalUltimateStandUpHandle.Reset();
	}
	// 기다리는 사이 레이드가 끝났거나 사망했으면 알리지 않는다.
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Preparing))
	{
		return;
	}
	const FGameplayTagContainer Reactions(knightGameplayTags::Ability_HitReact);
	AbilitySystemComponent->CancelAbilities(&Reactions);
	GetCharacterMovement()->StopMovementImmediately();
	UE_LOG(LogknightAI, Log, TEXT("Final ultimate intro requested for %s"), *GetName());
	OnFinalUltimateChanged.Broadcast(this, EknightFinalUltimatePhase::Preparing, 0);
#if !UE_BUILD_SHIPPING
	if (bStartPreviewAfterStandUp)
	{
		bStartPreviewAfterStandUp = false;
		StartFinalUltimatePreview();
	}
#endif
}

bool AknightMonsterCharacterBase::StartFinalUltimate()
{
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Preparing)) return false;

	FinalUltimatePhase = EknightFinalUltimatePhase::Active;
	OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, 0);
	if (CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		FGameplayEventData Payload;
		Payload.EventTag = knightMonsterTags::Event_FinalUltimate;
		Payload.Target = this;
		AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);
	}
	return true;
}

bool AknightMonsterCharacterBase::StartFinalUltimateRound(int32 Round)
{
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active) || Round <= 0 || Round - 1 != FinalUltimateRound)
	{
		return false;
	}
	FinalUltimateRound = Round;
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>()) Raid->NotifyUltimateRoundChanged(this, Round);
	if (CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, Round);
	}
	return true;
}

bool AknightMonsterCharacterBase::FinishFinalUltimate(bool bStanding)
{
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		return false;
	}
	bFinalExecutionStanding = bStanding;
	if (bStanding)
	{
		// 넉다운 없이 서 있는 채로 처형을 기다린다(자세·소리는 패턴 능력이 맡는다).
		FinalUltimatePhase = EknightFinalUltimatePhase::ExecutionReady;
		OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, FinalUltimateRound);
		return true;
	}
	FGameplayEventData Payload;
	Payload.EventTag = knightGameplayTags::Event_PoiseBroken;
	Payload.Target = this;
	AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);
	if (!AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown))
	{
		UE_LOG(LogknightAI, Warning, TEXT("%s: final knockdown did not start."), *GetName());
		return false;
	}
	FinalUltimatePhase = EknightFinalUltimatePhase::ExecutionReady;
	OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, FinalUltimateRound);
	return true;
}

bool AknightMonsterCharacterBase::BeginFinalExecution(bool bSkipKnockdown)
{
	const EknightFinalUltimatePhase Expected = bSkipKnockdown ? EknightFinalUltimatePhase::Active : EknightFinalUltimatePhase::ExecutionReady;
	if (!CanAdvanceFinalUltimate(Expected))
	{
		return false;
	}
	FinalUltimatePhase = EknightFinalUltimatePhase::Executing;
	OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, FinalUltimateRound);
	return true;
}

bool AknightMonsterCharacterBase::CompleteFinalExecution(AActor* Executor)
{
	if (!CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Executing))
	{
		return false;
	}
	FinalUltimatePhase = EknightFinalUltimatePhase::Finished;
	FGameplayEffectContextHandle Context = AbilitySystemComponent->MakeEffectContext();
	Context.AddInstigator(Executor, Executor);
	AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	Die(Executor, 0.f, Context);
	OnFinalUltimateChanged.Broadcast(this, FinalUltimatePhase, FinalUltimateRound);
	return true;
}

void AknightMonsterCharacterBase::Die(AActor* DamageInstigator, float Magnitude, const FGameplayEffectContextHandle& Context)
{
	bIsDying = true;
	SetCountedAlive(false);
	StopLoopSounds();

	AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Dead);
	if (ThresholdAbilityEndedHandle.IsValid())
	{
		EndEnrage();
	}

	FGameplayEventData Payload;
	Payload.EventTag = knightGameplayTags::Event_Death;
	Payload.Instigator = DamageInstigator;
	Payload.Target = this;
	Payload.EventMagnitude = Magnitude;
	Payload.ContextHandle = Context;
	AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);

	const FGameplayTagContainer KeepAbilities(knightGameplayTags::Ability_Death);
	AbilitySystemComponent->CancelAbilities(nullptr, &KeepAbilities);
	// 사망이 먼저다. 기다리던 분노 시작·분노 개막 확인, 2페이즈 대기, 반격 그로기 대상을 지금 끊는다.
	// 피날레 확인은 다음 확인에서 IsDead를 보고 스스로 분노 태그까지 정리하므로 그대로 둔다.
	GetWorldTimerManager().ClearTimer(EnrageStartTimer);
	EnrageStart = EEnrageStart::None;
	EndEnrageOpener();
	if (ReactingChangedHandle.IsValid())
	{
		AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Reacting, EGameplayTagEventType::NewOrRemoved)
			.Remove(ReactingChangedHandle);
		ReactingChangedHandle.Reset();
	}
	bPhase2Pending = false;
	CounterPoiseDefender.Reset();
	UpdateEnragedAura();
	RemoveLingeringEffectsOnOthers();
	// 날던 몬스터는 나는 자세에서 바닥 사망 자세로 섞이며 순식간에 내려온다. 중력으로 떨어지듯 받친다(바닥이면 그대로).
	if (Hover)
	{
		Hover->FallToGround(-GetCharacterMovement()->GetGravityZ());
	}

	if (AAIController* const AIController = Cast<AAIController>(GetController()))
	{
		if (UBrainComponent* const Brain = AIController->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("Monster defeated"));
		}
		AIController->StopMovement();
		// 시체는 더 이상 시야와 청각 쿼리가 필요 없다.
		if (UAIPerceptionComponent* const Perception = AIController->GetAIPerceptionComponent())
		{
			Perception->Deactivate();
		}
	}
	TargetingComponent->StopTargeting();
	// 공중에서 죽으면(도약 중 등) 그 자리에서 이동을 끄면 시체가 떠 있다. 떨어뜨리고 땅에 닿으면(Landed) 끈다.
	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	if (Movement->IsMovingOnGround() || Movement->MovementMode == MOVE_None)
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	else
	{
		bFallingToDeath = true;
		Movement->Velocity = FVector(0.f, 0.f, FMath::Min(Movement->Velocity.Z, 0.f));
		Movement->SetMovementMode(MOVE_Falling);
	}

	// 플레이어가 갈무리 지점에 닿도록 시체를 밟거나 통과할 수 있게 한다. 부위 바디는 연출용으로 남긴다.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	// 큰 몬스터의 몸 아래 차단 상자도 이동 차단은 끄되 PushOut 겹침 검사(QueryOnly)는 유지한다.
	TArray<UknightMonsterBodyBlockerComponent*> BodyBlockers;
	GetComponents<UknightMonsterBodyBlockerComponent>(BodyBlockers);
	for (UknightMonsterBodyBlockerComponent* const BodyBlocker : BodyBlockers)
	{
		BodyBlocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}

	UE_LOG(LogknightAI, Log, TEXT("%s defeated by %s."), *GetNameSafe(this), *GetNameSafe(DamageInstigator));
	OnMonsterDefeated.Broadcast(this, DamageInstigator);
}

void AknightMonsterCharacterBase::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	if (bFallingToDeath)
	{
		bFallingToDeath = false;
		GetCharacterMovement()->StopMovementImmediately();
		GetCharacterMovement()->DisableMovement();
	}
}

void AknightMonsterCharacterBase::RemoveLingeringEffectsOnOthers()
{
	// 이 몬스터가 건 화상·방깎(지속 효과)은 처치 뒤에도 남아 틱마다 피해를 주거나 디버프를 남긴다. 처치 연출 중에 플레이어가 다치지 않게 지운다.
	FGameplayEffectQuery Query;
	const UAbilitySystemComponent* const Source = AbilitySystemComponent;
	Query.CustomMatchDelegate.BindLambda([Source](const FActiveGameplayEffect& Effect)
	{
		return Effect.Spec.Def
			&& (Effect.Spec.Def->IsA<UknightGameplayEffect_Burn>() || Effect.Spec.Def->IsA<UknightGameplayEffect_DefenseDown>())
			&& Effect.Spec.GetEffectContext().GetInstigatorAbilitySystemComponent() == Source;
	});
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		UAbilitySystemComponent* const ASC = *It != this ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(*It) : nullptr;
		if (ASC && ASC->GetActiveEffects(Query).Num() > 0)
		{
			ASC->RemoveActiveEffects(Query);
			UE_LOG(LogknightAI, Log, TEXT("%s: removed its lingering effects from %s."), *GetName(), *It->GetName());
		}
	}
}

void AknightMonsterCharacterBase::HandleRageMaxed(AActor* EffectInstigator, AActor* EffectCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	if (IsDead() || IsInFinalUltimate() || !MonsterDefinition || !MonsterDefinition->EnrageEffect || EnrageStart != EEnrageStart::None)
	{
		return;
	}
	EnrageStart = EEnrageStart::Waiting;
	UpdateEnrageStart();
	if (EnrageStart != EEnrageStart::None)
	{
		GetWorldTimerManager().SetTimer(EnrageStartTimer, this, &ThisClass::UpdateEnrageStart, 0.1f, true);
	}
}

void AknightMonsterCharacterBase::UpdateEnrageStart()
{
	if (IsDead() || !MonsterDefinition || !MonsterDefinition->EnrageEffect)
	{
		GetWorldTimerManager().ClearTimer(EnrageStartTimer);
		EnrageStart = EEnrageStart::None;
		return;
	}
	// 다운·탈진·다른 반응(이륙 포함)이 끝날 때까지 기다린다. Rage는 가득 찬 채로 남는다.
	// 반응 중에 분노 포효가 끼어들면 다운·탈진이 끊겨 플레이어가 공격할 시간을 잃는다.
	FGameplayTagContainer WaitTags;
	WaitTags.AddTag(knightGameplayTags::State_Monster_Reacting);
	WaitTags.AddTag(knightGameplayTags::State_Monster_Exhausted);
	WaitTags.AddTag(knightGameplayTags::State_Monster_Collapsed);
	if (AbilitySystemComponent->HasAnyMatchingGameplayTags(WaitTags))
	{
		return;
	}
	if (EnrageStart == EEnrageStart::Waiting && MonsterDefinition->bEnrageTakeOffFirst && AirTurn && !AirTurn->IsAirborne())
	{
		// 이륙 반응(Event.Monster.TakeOff)이 Reacting을 붙이므로 다음 확인에서 이륙이 끝나기를 기다린다.
		EnrageStart = EEnrageStart::TakingOff;
		AirTurn->TakeOff();
		UE_LOG(LogknightAI, Log, TEXT("%s: take off before enrage."), *GetName());
		return;
	}
	GetWorldTimerManager().ClearTimer(EnrageStartTimer);
	EnrageStart = EEnrageStart::None;
	AbilitySystemComponent->ApplyGameplayEffectToSelf(MonsterDefinition->EnrageEffect->GetDefaultObject<UGameplayEffect>(), 1.f,
		AbilitySystemComponent->MakeEffectContext());
}

void AknightMonsterCharacterBase::HandleDamaged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	// 이 타격으로 죽으면 분노·2페이즈를 쌓지 않는다. 사망 처리(IsDead)는 이 알림 뒤라서, 큰 한 방이 분노를 채우면
	// 쓰러지는 몸으로 분노 포효(잔향 공명해방)가 시작됐다.
	const bool bLethal = NewValue <= 0.f;
	if (!bLethal)
	{
		RecordEnrageThresholdCrossing(OldValue, NewValue);
		AddRageFromDamage(Magnitude, DamageInstigator);
		TriggerHitFlinch(DamageInstigator, EffectSpec, Magnitude);
	}
	if (!bLethal && CounterPoiseDefender.IsValid())
	{
		TryApplyCounterPoise(DamageInstigator);
	}

	const float Ratio = MonsterDefinition ? MonsterDefinition->Phase2HealthRatio : 0.f;
	if (bLethal || bInPhase2 || bPhase2Pending || IsDead() || Ratio <= 0.f
		|| CoreAttributeSet->GetHealth() >= CoreAttributeSet->GetMaxHealth() * Ratio)
	{
		return;
	}

	// 다운 중에 넘기면 기상 후에 포효한다. 전환 포효가 다운 중 반격 기회를 끊지 않게.
	if (AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting))
	{
		bPhase2Pending = true;
		ReactingChangedHandle = AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Reacting,
			EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ThisClass::HandleReactingChanged);
		return;
	}
	EnterPhase2();
}

EknightHitSide AknightMonsterCharacterBase::GetHitSide(const AActor& Victim, const FVector& From)
{
	const FVector ToFrom = (From - Victim.GetActorLocation()).GetSafeNormal2D();
	const float Forward = FVector::DotProduct(ToFrom, Victim.GetActorForwardVector());
	const float Right = FVector::DotProduct(ToFrom, Victim.GetActorRightVector());
	if (FMath::Abs(Forward) >= FMath::Abs(Right))
	{
		return Forward >= 0.f ? EknightHitSide::Front : EknightHitSide::Back;
	}
	return Right >= 0.f ? EknightHitSide::Right : EknightHitSide::Left;
}

void AknightMonsterCharacterBase::TriggerHitFlinch(AActor* DamageInstigator, const FGameplayEffectSpec* EffectSpec, float Damage)
{
	if (!MonsterDefinition || IsDead() || Damage <= 0.f)
	{
		return;
	}
	// 맞은 자리(무기 판정의 충돌 지점)가 있으면 그쪽, 없으면 공격한 쪽.
	const FHitResult* const Hit = EffectSpec ? EffectSpec->GetContext().GetHitResult() : nullptr;
	const AActor* const Source = DamageInstigator ? DamageInstigator : (EffectSpec ? EffectSpec->GetContext().GetInstigator() : nullptr);
	if (!Hit && !Source)
	{
		return;
	}
	const FVector From = Hit ? FVector(Hit->ImpactPoint) : Source->GetActorLocation();
	const UGameplayAbility* const SourceAbility = EffectSpec ? EffectSpec->GetContext().GetAbility() : nullptr;
	const FGameplayTagContainer& HeavyAttackTags = MonsterDefinition->HitFlinch.HeavyAttackTags;
	const bool bHeavy = SourceAbility && SourceAbility->GetAssetTags().HasAny(HeavyAttackTags);
	if (MonsterDefinition->HitFlinch.bBonePunch)
	{
		PlayBonePunch(Hit, From, Source, Damage, bHeavy);
		return;
	}
	PlayHitFlinch(From, Damage, bHeavy);
}

void AknightMonsterCharacterBase::PlayBonePunch(const FHitResult* Hit, const FVector& From, const AActor* Source, float Damage, bool bHeavy)
{
	const FknightMonsterHitFlinch& Settings = MonsterDefinition->HitFlinch;
	USkeletalMeshComponent* const MeshComp = GetMesh();
	if (!MeshComp)
	{
		return;
	}
	// 무기 판정은 메시 물리 바디에 닿으므로 보통 맞은 뼈 이름이 있다. 없으면 맞은 자리에서 가장 가까운 바디의 뼈.
	FName Bone = Hit && MeshComp->GetBoneIndex(Hit->BoneName) != INDEX_NONE ? Hit->BoneName : NAME_None;
	if (Bone.IsNone())
	{
		FVector Unused;
		Bone = MeshComp->FindClosestBone(From, &Unused, 0.f, true);
	}
	if (Bone.IsNone())
	{
		return;
	}
	// 때린 쪽에서 맞은 자리로 미는 힘이 뼈에 거는 회전(토크 축 = 뼈에서 맞은 자리 x 미는 방향).
	const FVector BoneLocation = MeshComp->GetBoneLocation(Bone);
	FVector Push = (From - (Source ? Source->GetActorLocation() : GetActorLocation())).GetSafeNormal2D();
	if (Push.IsNearlyZero())
	{
		Push = (From - GetActorLocation()).GetSafeNormal2D() * -1.f;
	}
	FVector Axis = FVector::CrossProduct(From - BoneLocation, Push);
	if (Axis.SizeSquared() < FMath::Square(5.f))
	{
		Axis = FVector::CrossProduct(FVector::UpVector, Push);
	}
	Axis = MeshComp->GetComponentTransform().InverseTransformVectorNoScale(Axis.GetSafeNormal());
	if (Axis.IsNearlyZero())
	{
		return;
	}
	float Angle = FMath::Lerp(Settings.BonePunchMinAngle, Settings.BonePunchMaxAngle, FMath::Clamp(Damage / Settings.FullDamage, 0.f, 1.f));
	if (bHeavy)
	{
		Angle *= Settings.HeavyStrengthScale;
	}
	if (!Settings.WeakTags.IsEmpty() && AbilitySystemComponent->HasAnyMatchingGameplayTags(Settings.WeakTags))
	{
		Angle *= Settings.WeakStrengthScale;
	}
	HitFlinchState.PunchBone = Bone;
	HitFlinchState.PunchAxis = Axis;
	HitFlinchState.PunchAngle = Angle;
	HitFlinchState.PunchDuration = Settings.BonePunchTime * (bHeavy ? 1.f / Settings.HeavyPlayRateScale : 1.f);
	HitFlinchState.PunchParentShare = Settings.BonePunchParentShare;
	++HitFlinchState.PunchCount;
	UE_LOG(LogknightAI, Verbose, TEXT("%s: bone punch %s %.1f deg (%s, damage %.0f)."), *GetName(), *Bone.ToString(), Angle,
		bHeavy ? TEXT("heavy") : TEXT("light"), Damage);
}

void AknightMonsterCharacterBase::PlayReflectedSonicFlinch(const FVector& ImpactPoint, FName MuzzleSocket)
{
	if (!MonsterDefinition || IsDead() || CoreAttributeSet->GetPoise() <= 0.f
		|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Groggy)
		|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown))
	{
		return;
	}
	PlayHitFlinch(ImpactPoint, 0.f, false, 0.2f, GetMesh()->GetSocketBoneName(MuzzleSocket));
}

void AknightMonsterCharacterBase::PlayHitFlinch(const FVector& From, float Damage, bool bHeavy, float VisualDuration, FName PreservedBone)
{
	const FknightMonsterHitFlinch& Settings = MonsterDefinition->HitFlinch;
	const EknightHitSide Side = GetHitSide(*this, From);
	const UAnimSequence* const Sequence = Side == EknightHitSide::Front ? Settings.Front.Get()
		: Side == EknightHitSide::Back ? Settings.Back.Get()
		: Side == EknightHitSide::Left ? Settings.Left.Get() : Settings.Right.Get();
	if (!Sequence)
	{
		return;
	}
	float Strength = FMath::Lerp(Settings.MinStrength, Settings.MaxStrength, FMath::Clamp(Damage / Settings.FullDamage, 0.f, 1.f));
	float PlayRate = VisualDuration > 0.f ? Sequence->GetPlayLength() / VisualDuration : Settings.PlayRate;
	if (bHeavy)
	{
		Strength = FMath::Min(Strength * Settings.HeavyStrengthScale, 1.f);
		PlayRate *= Settings.HeavyPlayRateScale;
	}
	const bool bWeak = !Settings.WeakTags.IsEmpty() && AbilitySystemComponent->HasAnyMatchingGameplayTags(Settings.WeakTags);
	if (bWeak)
	{
		Strength *= Settings.WeakStrengthScale;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// 강공격은 항상 새로 움찔한다. 강공격 움찔은 길게 이어져야 하므로, 끝나기 전에 들어온 약한 타격이
	// 처음부터 다시 틀어 짧게 끊지 못하게 한다.
	const double KeepUntil = FMath::Max(LastHitFlinchTime + Settings.MinInterval, HeavyFlinchEndTime);
	if (!bHeavy && Now < KeepUntil && Strength <= HitFlinchState.Strength)
	{
		return;
	}
	LastHitFlinchTime = Now;
	HeavyFlinchEndTime = bHeavy ? Now + Sequence->GetPlayLength() / PlayRate : -1.e9;
	HitFlinchState.Sequence = Sequence;
	HitFlinchState.PreservedBone = PreservedBone;
	HitFlinchState.Strength = Strength;
	HitFlinchState.PlayRate = PlayRate;
	HitFlinchState.BlendIn = VisualDuration > 0.f ? 0.05f * PlayRate : Settings.BlendIn;
	HitFlinchState.BlendOut = VisualDuration > 0.f ? 0.10f * PlayRate : Settings.BlendOut;
	++HitFlinchState.Count;
	UE_LOG(LogknightAI, Verbose, TEXT("%s: hit flinch %s (%s, %s%s, damage %.0f, strength %.2f, %.2fs)."), *GetName(), *GetNameSafe(Sequence),
		*StaticEnum<EknightHitSide>()->GetNameStringByValue(static_cast<int64>(Side)), bHeavy ? TEXT("heavy") : TEXT("light"),
		bWeak ? TEXT(" weak") : TEXT(""), Damage, Strength, Sequence->GetPlayLength() / PlayRate);
}

void AknightMonsterCharacterBase::PlayScriptedHitFlinch(const FVector& From, float Strength, float VisualDuration)
{
	if (!MonsterDefinition || IsDead() || Strength <= 0.f)
	{
		return;
	}
	const FknightMonsterHitFlinch& Settings = MonsterDefinition->HitFlinch;
	const EknightHitSide Side = GetHitSide(*this, From);
	const UAnimSequence* const Sequence = Side == EknightHitSide::Front ? Settings.Front.Get()
		: Side == EknightHitSide::Back ? Settings.Back.Get()
		: Side == EknightHitSide::Left ? Settings.Left.Get() : Settings.Right.Get();
	if (!Sequence)
	{
		return;
	}
	const float PlayRate = VisualDuration > 0.f ? Sequence->GetPlayLength() / VisualDuration : Settings.PlayRate;
	const double Now = GetWorld()->GetTimeSeconds();
	// 처형 움찔이 끝나기 전에 들어온 약한 평소 피격이 짧게 끊지 못하게 강공격 움찔처럼 끝 시각을 둔다.
	LastHitFlinchTime = Now;
	HeavyFlinchEndTime = Now + Sequence->GetPlayLength() / PlayRate;
	HitFlinchState.Sequence = Sequence;
	HitFlinchState.PreservedBone = NAME_None;
	HitFlinchState.Strength = FMath::Clamp(Strength, 0.f, 1.f);
	HitFlinchState.PlayRate = PlayRate;
	HitFlinchState.BlendIn = Settings.BlendIn;
	HitFlinchState.BlendOut = Settings.BlendOut;
	++HitFlinchState.Count;
	UE_LOG(LogknightAI, Verbose, TEXT("%s: scripted hit flinch %s (%s, strength %.2f, %.2fs)."), *GetName(), *GetNameSafe(Sequence),
		*StaticEnum<EknightHitSide>()->GetNameStringByValue(static_cast<int64>(Side)), HitFlinchState.Strength, Sequence->GetPlayLength() / PlayRate);
}

void AknightMonsterCharacterBase::HandleReactingChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		return;
	}
	AbilitySystemComponent->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Reacting, EGameplayTagEventType::NewOrRemoved)
		.Remove(ReactingChangedHandle);
	ReactingChangedHandle.Reset();
	bPhase2Pending = false;
	if (!IsDead() && !IsInFinalUltimate())
	{
		EnterPhase2();
	}
}

void AknightMonsterCharacterBase::EnterPhase2()
{
	bInPhase2 = true;
	AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Monster_Phase2);
	UE_LOG(LogknightAI, Log, TEXT("%s: phase 2 at health %.0f / %.0f."), *GetNameSafe(this),
		CoreAttributeSet->GetHealth(), CoreAttributeSet->GetMaxHealth());
}

void AknightMonsterCharacterBase::AddRageFromDamage(float Damage, AActor* DamageInstigator)
{
	const auto* Tutorial = FindComponentByClass<UknightTutorialMonsterComponent>();
	const float Ratio = MonsterDefinition ? MonsterDefinition->RageFullDamageRatio : 0.f;
	const float FullDamage = CoreAttributeSet->GetMaxHealth() * Ratio;
	// 분노 중에 쌓으면 분노가 끝나 Rage가 0이 된 직후 남은 값으로 다시 분노할 수 있다.
	// 다운·탈진 중에 쌓으면 그로기로 분노를 끊어 낸 보상으로 몰아친 피해가 일어나자마자 다시 분노를 부른다(광폭 → 그로기 → 광폭).
	// 튜토리얼 가이드 중에는 EnterRage() 호출 시점에만 분노해야 하므로 피해 누적 분노를 막는다.
	FGameplayTagContainer NoRageTags;
	NoRageTags.AddTag(knightGameplayTags::State_Monster_Enraged);
	NoRageTags.AddTag(knightGameplayTags::State_HitReact_Knockdown);
	NoRageTags.AddTag(knightGameplayTags::State_Monster_Exhausted);
	NoRageTags.AddTag(knightGameplayTags::State_Monster_Collapsed);
	if (IsDead() || Damage <= 0.f || FullDamage <= 0.f
		|| (Tutorial && Tutorial->IsGuidedPractice())
		|| AbilitySystemComponent->HasAnyMatchingGameplayTags(NoRageTags))
	{
		return;
	}
	FGameplayEffectContextHandle Context = AbilitySystemComponent->MakeEffectContext();
	if (DamageInstigator)
	{
		Context.AddInstigator(DamageInstigator, DamageInstigator);
	}
	FGameplayEffectSpec Spec(GetDefault<UknightGameplayEffect_RageGain>(), Context, 1.f);
	Spec.SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Rage, MonsterAttributeSet->GetMaxRage() * Damage / FullDamage);
	AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(Spec);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: rage %.1f / %.1f after %.0f damage."), *GetNameSafe(this),
		MonsterAttributeSet->GetRage(), MonsterAttributeSet->GetMaxRage(), Damage);
}

void AknightMonsterCharacterBase::HandleTargetChanged(AActor* OldTarget, AActor* NewTarget)
{
	// 타깃을 잃었다 다시 찾는 것은 첫 조우가 아니다. 포효는 한 생에 한 번만.
	const auto* Tutorial = FindComponentByClass<UknightTutorialMonsterComponent>();
	if (bHasEngaged || !NewTarget || IsDead() || IsInFinalUltimate() || (Tutorial && Tutorial->IsGuidedPractice()))
	{
		return;
	}
	bHasEngaged = true;
	EngageTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	StartLoopSounds(true);

	FGameplayEventData Payload;
	Payload.EventTag = knightGameplayTags::Event_Monster_Engaged;
	Payload.Instigator = NewTarget;
	Payload.Target = this;
	AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);
}

void AknightMonsterCharacterBase::MarkEntrancePresented()
{
	// Retreat and reposition abilities use the battle arena after a staged arrival.
	HomeLocation = GetActorLocation();
	bHasEngaged = true;
	EngageTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	StartLoopSounds(true);
}

float AknightMonsterCharacterBase::GetTimeSinceEngage(double WorldTime) const
{
	return bHasEngaged && EngageTime >= 0.0 ? FMath::Max(0.f, static_cast<float>(WorldTime - EngageTime)) : 0.f;
}

namespace knightMonsterChainParry
{
	/** 앞 타 판정부터 마지막 타 판정까지 허용하는 시간(초). 잔열 ComboLRSlam 타 간격 1.68초, 흑관 ClawCombo → Bite(공격 전 회전 포함)를 덮는다. */
	constexpr double ChainParryWindow = 5.0;
}

void AknightMonsterCharacterBase::NoteChainLeadIn(bool bParried)
{
	const UWorld* const World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const bool bFresh = ChainParryTime >= 0.0 && Now - ChainParryTime <= knightMonsterChainParry::ChainParryWindow;
	if (!bParried)
	{
		ChainParryStreak = -1;
	}
	else if (!bFresh || ChainParryStreak >= 0)
	{
		ChainParryStreak = bFresh ? ChainParryStreak + 1 : 1;
	}
	ChainParryTime = Now;
}

bool AknightMonsterCharacterBase::IsChainParryFinishReady() const
{
	const UWorld* const World = GetWorld();
	return World && ChainParryStreak > 0 && ChainParryTime >= 0.0
		&& World->GetTimeSeconds() - ChainParryTime <= knightMonsterChainParry::ChainParryWindow;
}

void AknightMonsterCharacterBase::BeginChainParryAdvance(const AActor& Target, float MaxDistance, float Delay, float Duration)
{
	UWorld* const World = GetWorld();
	if (!World || MaxDistance <= 0.f || Duration <= 0.f)
	{
		return;
	}
	// 플레이어의 패링 밀림은 이 다음부터 움직이므로, 지금 거리가 밀리기 전 거리다.
	ChainParryAdvanceTarget = &Target;
	ChainParryAdvanceFromDistance = static_cast<float>((Target.GetActorLocation() - GetActorLocation()).Size2D());
	ChainParryAdvanceMaxDistance = MaxDistance;
	ChainParryAdvanceDuration = Duration;
	World->GetTimerManager().SetTimer(ChainParryAdvanceTimer, this, &ThisClass::StartChainParryAdvance, FMath::Max(Delay, 0.01f), false);
}

void AknightMonsterCharacterBase::StartChainParryAdvance()
{
	const AActor* const Target = ChainParryAdvanceTarget.Get();
	ChainParryAdvanceTarget.Reset();
	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponent();
	// 그 사이 경직·사망했으면 들어오지 않는다.
	if (!Target || !Movement || IsDead() || (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)))
	{
		return;
	}
	const FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	const float Distance = FMath::Clamp(static_cast<float>(ToTarget.Size2D()) - ChainParryAdvanceFromDistance, 0.f, ChainParryAdvanceMaxDistance);
	if (Distance < 1.f)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: chain parry advance skipped (no gap to close)."), *GetName());
		return;
	}
	ApplyAdditiveAdvance(ToTarget, Distance, ChainParryAdvanceDuration, TEXT("ChainParryAdvance"));
	UE_LOG(LogknightAI, Log, TEXT("%s: advances %.0f cm over %.2f s after a chain lead-in parry (gap %.0f cm)."),
		*GetName(), Distance, ChainParryAdvanceDuration, static_cast<float>(ToTarget.Size2D()) - ChainParryAdvanceFromDistance);
}

uint16 AknightMonsterCharacterBase::ApplyAdditiveAdvance(const FVector& Direction, float Distance, float Duration, FName InstanceName)
{
	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	const FVector Flat = Direction.GetSafeNormal2D();
	if (!Movement || Distance <= 0.f || Duration <= 0.f || Flat.IsNearlyZero())
	{
		return 0;
	}
	const TSharedPtr<FRootMotionSource_ConstantForce> Force = MakeShared<FRootMotionSource_ConstantForce>();
	Force->InstanceName = InstanceName;
	// 가산: 공격 애니메이션의 루트 모션을 끄지 않고 그 위에 더한다.
	Force->AccumulateMode = ERootMotionAccumulateMode::Additive;
	Force->Priority = 5;
	Force->Force = Flat * (Distance / Duration);
	Force->Duration = Duration;
	return Movement->ApplyRootMotionSource(Force);
}

void AknightMonsterCharacterBase::HandleParried(const FGameplayEventData* Payload)
{
	float Ratio = MonsterDefinition ? MonsterDefinition->ParriedPoiseDamageRatio : 0.f;
	if (MonsterDefinition && MonsterDefinition->EnragedParriedPoiseDamageRatio > 0.f
		&& AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		Ratio = MonsterDefinition->EnragedParriedPoiseDamageRatio;
	}
	if (IsDead() || Ratio <= 0.f)
	{
		return;
	}
	if (AbilitySystemComponent->HasAnyMatchingGameplayTags(MonsterDefinition->ParriedPoiseBlockedTags))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: parried, poise blocked by state."), *GetNameSafe(this));
		return;
	}
	// 경직 반응이 같은 이벤트로 먼저 발동해 공격을 취소하므로, 공격 쪽 설정은 이벤트에 실려 온 태그로 본다.
	if (Payload && Payload->InstigatorTags.HasTagExact(knightGameplayTags::Event_Parried_NoPoise))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: parried, the attack does not build poise."), *GetNameSafe(this));
		return;
	}
	// 팀 규칙(2026-10-27): 패링은 그로기를 깎지 않는다. 분노 그로기(EnragedParriedPoiseDamageRatio)만 예외.
	const bool bEnragedRule = MonsterDefinition->EnragedParriedPoiseDamageRatio > 0.f
		&& AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	if (!bEnragedRule && !UknightCombatLibrary::DoesParryBuildPoise())
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: parried, parries do not build poise (knight.Combat.ParryBuildsPoise 0)."), *GetNameSafe(this));
		return;
	}
	AActor* const Defender = Payload ? const_cast<AActor*>(Payload->Instigator.Get()) : nullptr;
	ApplyParriedPoiseDamage(Defender, CoreAttributeSet->GetMaxPoise() * Ratio);
	if (bEnragedRule && MonsterDefinition->EnragedCounterPoiseDamageRatio > 0.f && Defender)
	{
		CounterPoiseDefender = Defender;
		CounterPoiseExpireTime = FPlatformTime::Seconds() + MonsterDefinition->EnragedCounterWindow;
	}
}

void AknightMonsterCharacterBase::TryApplyCounterPoise(AActor* DamageInstigator)
{
	if (!DamageInstigator || CounterPoiseDefender.Get() != DamageInstigator || !MonsterDefinition
		|| !MonsterDefinition->EnragedCounterTag.IsValid())
	{
		return;
	}
	if (FPlatformTime::Seconds() > CounterPoiseExpireTime
		|| !AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		CounterPoiseDefender.Reset();
		return;
	}
	const UAbilitySystemComponent* const InstigatorASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(DamageInstigator);
	if (!InstigatorASC || !InstigatorASC->HasMatchingGameplayTag(MonsterDefinition->EnragedCounterTag))
	{
		return;
	}
	// 패링 한 번에 반격 보너스 한 번(반격의 여러 타격이 모두 깎지 않게).
	CounterPoiseDefender.Reset();
	const float PoiseDamage = CoreAttributeSet->GetMaxPoise() * MonsterDefinition->EnragedCounterPoiseDamageRatio;
	const TWeakObjectPtr<AActor> WeakDefender = DamageInstigator;
	// 피해 속성 처리 중에 다른 효과를 걸지 않고 다음 틱에 건다(경직도가 깨지면 반응 어빌리티가 바로 시작된다).
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, WeakDefender, PoiseDamage]()
	{
		if (!IsDead() && AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: parry counter landed in rage."), *GetName());
			ApplyParriedPoiseDamage(WeakDefender.Get(), PoiseDamage);
		}
	}));
}

void AknightMonsterCharacterBase::ApplyParriedPoiseDamage(AActor* Defender, const float PoiseDamage)
{
	ApplyDirectPoiseDamage(Defender, PoiseDamage);
	UE_LOG(LogknightAI, Log, TEXT("%s: parried by %s, poise -%.0f -> %.0f / %.0f."), *GetNameSafe(this), *GetNameSafe(Defender),
		PoiseDamage, CoreAttributeSet->GetPoise(), CoreAttributeSet->GetMaxPoise());
}

void AknightMonsterCharacterBase::ApplyDirectPoiseDamage(AActor* Source, const float PoiseDamage)
{
	FGameplayEffectContextHandle Context = AbilitySystemComponent->MakeEffectContext();
	if (Source)
	{
		Context.AddInstigator(Source, Source);
	}
	FGameplayEffectSpec Spec(GetDefault<UknightGameplayEffect_ParriedPoiseDamage>(), Context, 1.f);
	Spec.SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, PoiseDamage);
	AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(Spec);
}

void AknightMonsterCharacterBase::HandleParriedPoiseBlockedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0 || IsDead())
	{
		return;
	}
	const float MaxPoise = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute());
	AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute(), MaxPoise);
	UE_LOG(LogknightAI, Log, TEXT("%s: %s added, poise reset to %.0f."), *GetNameSafe(this), *Tag.ToString(), MaxPoise);
}

void AknightMonsterCharacterBase::UpdateEnragedTimeScale()
{
	const float Target = MonsterDefinition && !IsDead()
		&& AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged)
		&& !AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)
		? MonsterDefinition->EnragedTimeScale * AttackPreparationScale : AttackPreparationScale;
	if (FMath::IsNearlyEqual(Target, AppliedEnragedTimeScale))
	{
		return;
	}
	if (HitStop && HitStop->IsInHitStop())
	{
		// 히트스톱이 끝나며 돌아갈 값만 바꾼다.
		HitStop->ReplaceRestoreTimeDilation(AppliedEnragedTimeScale, Target);
	}
	else if (FMath::IsNearlyEqual(CustomTimeDilation, AppliedEnragedTimeScale))
	{
		CustomTimeDilation = Target;
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: enraged time scale %.2f -> %.2f."), *GetName(), AppliedEnragedTimeScale, Target);
	AppliedEnragedTimeScale = Target;
}

void AknightMonsterCharacterBase::HandleReactingChangedForTimeScale(const FGameplayTag Tag, int32 NewCount)
{
	UpdateEnragedTimeScale();
}

void AknightMonsterCharacterBase::UpdateEnragedAura()
{
	const bool bEnraged = MonsterDefinition && !IsDead()
		&& AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	if (MonsterDefinition && MonsterDefinition->bEnragedUnguardable)
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(knightGameplayTags::State_Unguardable, bEnraged ? 1 : 0);
	}

	FTimerManager& TimerManager = GetWorldTimerManager();
	const bool bAura = bEnraged && MonsterDefinition->EnragedAuraEffect && MonsterDefinition->EnragedAuraRadius > 0.f;
	if (bAura == bEnragedAuraOn)
	{
		return;
	}
	bEnragedAuraOn = bAura;
	if (IsDead())
	{
		// 죽으면 게이지를 줄이며 보여 줄 필요가 없다.
		TimerManager.ClearTimer(EnragedAuraTimer);
		ClearAuraContamination();
	}
	else if (!TimerManager.IsTimerActive(EnragedAuraTimer))
	{
		// 분노 시간 배율(CustomTimeDilation)과 상관없이 실제 시간 간격으로 확인한다. 타이머는 월드 시간이라 배율을 타지 않는다.
		// 꺼질 때는 타이머를 두고, 남은 오염 게이지를 다 줄인 뒤 ApplyEnragedAura가 멈춘다.
		TimerManager.SetTimer(EnragedAuraTimer, this, &ThisClass::ApplyEnragedAura, MonsterDefinition->EnragedAuraInterval, true);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: enraged aura %s."), *GetName(), bAura ? TEXT("on") : TEXT("off"));
}

FVector AknightMonsterCharacterBase::GetEnragedAuraCenter() const
{
	return MonsterDefinition ? GetActorLocation() + GetActorQuat().RotateVector(MonsterDefinition->EnragedAuraOffset) : GetActorLocation();
}

void AknightMonsterCharacterBase::SetNextAttackMinimumPreparation(float Seconds)
{
	NextAttackMinimumPreparation = FMath::Max(Seconds, 0.f);
}

bool AknightMonsterCharacterBase::BeginAttackPreparation()
{
	FinishAttackPreparation();
	const bool bFollowup = NextAttackMinimumPreparation > 0.f;
	bFollowupAuraProtected = bFollowup && AuraSuspendedUntil > GetWorld()->GetTimeSeconds();
	bFollowupAuraEndKnown = false;
	AttackPreparationDeadline = NextAttackMinimumPreparation > 0.f
		? GetWorld()->GetTimeSeconds() + NextAttackMinimumPreparation : 0.0;
	NextAttackMinimumPreparation = 0.f;
	return bFollowup;
}

void AknightMonsterCharacterBase::UpdateFollowupAuraWindow(float SecondsUntilDamageEnd)
{
	if (!bFollowupAuraProtected)
	{
		return;
	}
	bFollowupAuraEndKnown = true;
	AuraSuspendedUntil = FMath::Max(AuraResumeNotBefore, GetWorld()->GetTimeSeconds() + FMath::Max(SecondsUntilDamageEnd, 0.f) + 0.8);
	AuraWarningStartsAt = AuraSuspendedUntil - 1.0;
}

void AknightMonsterCharacterBase::FinishFollowupAuraWindow()
{
	if (!bFollowupAuraProtected)
	{
		return;
	}
	// 판정 종료를 보고하지 않는 공격은 어빌리티 종료까지 보수적으로 보호하고 예고 1초를 확보한다.
	const double ExitTime = bFollowupAuraEndKnown ? 0.8 : 1.0;
	AuraSuspendedUntil = FMath::Max(AuraResumeNotBefore, GetWorld()->GetTimeSeconds() + ExitTime);
	AuraWarningStartsAt = AuraSuspendedUntil - 1.0;
	bFollowupAuraProtected = false;
	bFollowupAuraEndKnown = false;
	UE_LOG(LogknightAI, Log, TEXT("%s: follow-up damage finished, aura resumes at world %.3f."), *GetName(), AuraSuspendedUntil);
}

void AknightMonsterCharacterBase::ExtendAttackPreparation(float MonsterSecondsToHit)
{
	if (AttackPreparationDeadline <= 0.0)
	{
		return;
	}
	// RepeatAction의 첫 즉시 실행에서 판정 시계가 한 틱 진행하는 만큼 여유를 둔다.
	const float Remaining = AttackPreparationDeadline - GetWorld()->GetTimeSeconds() + 1.f / 30.f;
	if (Remaining <= 0.f || MonsterSecondsToHit <= 0.f || MonsterSecondsToHit >= Remaining * AppliedEnragedTimeScale)
	{
		return;
	}
	// 몽타주와 기존 몬스터 시간 기반 판정을 함께 늦춘다. 히트스톱 복원값도 같은 경로로 갱신한다.
	AttackPreparationScale *= MonsterSecondsToHit / (Remaining * AppliedEnragedTimeScale);
	UpdateEnragedTimeScale();
	UE_LOG(LogknightAI, Log, TEXT("%s: first follow-up preparation %.3f s remaining, monster scale %.3f."),
		*GetName(), Remaining, AppliedEnragedTimeScale);
	GetWorldTimerManager().SetTimer(AttackPreparationTimer, this, &ThisClass::FinishAttackPreparation, Remaining, false);
}

void AknightMonsterCharacterBase::FinishAttackPreparation()
{
	GetWorldTimerManager().ClearTimer(AttackPreparationTimer);
	AttackPreparationDeadline = 0.0;
	AttackPreparationScale = 1.f;
	UpdateEnragedTimeScale();
}

void AknightMonsterCharacterBase::SuspendEnragedAura(float Duration, float WarningLeadTime)
{
	AuraSuspendedUntil = GetWorld()->GetTimeSeconds() + FMath::Max(Duration, 0.f);
	AuraResumeNotBefore = AuraSuspendedUntil;
	AuraWarningStartsAt = AuraSuspendedUntil - FMath::Clamp(WarningLeadTime, 0.f, FMath::Max(Duration, 0.f));
	if (!MonsterDefinition || !MonsterDefinition->EnragedAuraEffect)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		RemoveEnragedAuraEffect(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(It->Get()->GetPawn()));
	}
}

void AknightMonsterCharacterBase::RemoveEnragedAuraEffect(UAbilitySystemComponent* TargetASC) const
{
	if (!TargetASC || !MonsterDefinition || !MonsterDefinition->EnragedAuraEffect)
	{
		return;
	}
	for (const FActiveGameplayEffectHandle Handle : TargetASC->GetActiveEffects(FGameplayEffectQuery()))
	{
		const FActiveGameplayEffect* const Effect = TargetASC->GetActiveGameplayEffect(Handle);
		if (Effect && Effect->Spec.Def && Effect->Spec.Def->GetClass() == MonsterDefinition->EnragedAuraEffect
			&& Effect->Spec.GetContext().GetOriginalInstigator() == this)
		{
			TargetASC->RemoveActiveGameplayEffect(Handle);
		}
	}
}

void AknightMonsterCharacterBase::ClearAuraContamination()
{
	for (const TPair<TWeakObjectPtr<APawn>, FAuraExposure>& Entry : AuraExposure)
	{
		if (AknightCharacter* const Knight = Cast<AknightCharacter>(Entry.Key.Get()))
		{
			Knight->SetAuraContamination(0.f, false, false);
		}
	}
	AuraExposure.Reset();
}

void AknightMonsterCharacterBase::ResumeEnragedAura()
{
	AuraSuspendedUntil = 0.0;
	AuraResumeNotBefore = 0.0;
	AuraWarningStartsAt = 0.0;
	bFollowupAuraProtected = false;
	bFollowupAuraEndKnown = false;
}

void AknightMonsterCharacterBase::ApplyEnragedAura()
{
	const TSubclassOf<UGameplayEffect> Effect = MonsterDefinition ? MonsterDefinition->EnragedAuraEffect : nullptr;
	if (!Effect || IsDead())
	{
		GetWorldTimerManager().ClearTimer(EnragedAuraTimer);
		ClearAuraContamination();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// 후속 공격 보호 중이거나 회복 경고 전이면 가루도 보여 주지 않는다. 분노가 끝났으면 게이지만 줄인다.
	const bool bShown = bEnragedAuraOn && !(bFollowupAuraProtected && !bFollowupAuraEndKnown) && Now >= AuraWarningStartsAt;
	const float Radius = MonsterDefinition->EnragedAuraRadius;
	const FVector Center = GetEnragedAuraCenter();
	if (bShown && MonsterDefinition->EnragedAuraVisual && GetNetMode() != NM_DedicatedServer)
	{
		// 가루는 그 자리 바닥에 남긴다. 몬스터에 붙이면 걷거나 돌 때 가루 전체가 한 덩어리로 끌려다닌다.
		const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(EnragedAuraGround), false, this);
		if (GetWorld()->LineTraceSingleByChannel(Ground, Center, Center - FVector(0.f, 0.f, HalfHeight + 1500.f), ECC_WorldStatic, Params))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, MonsterDefinition->EnragedAuraVisual, Ground.ImpactPoint,
				FRotator(0.f, GetActorRotation().Yaw, 0.f), FVector(Radius / MonsterDefinition->EnragedAuraVisualRadius), true, true,
				ENCPoolMethod::AutoRelease);
		}
	}
	// 회복이 끝나기 전에는 가루만 보여 주고 오염·피해·시야 방해는 재개하지 않는다.
	const bool bHarmful = bShown && Now >= AuraSuspendedUntil;
	const UknightMonsterCrystalSubsystem* const Crystals = bHarmful && HasAuthority() && MonsterDefinition->bEnragedAuraContaminatesCrystals
		? GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	if (Crystals)
	{
		for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals->GetCrystals())
		{
			AknightMonsterCrystal* const Crystal = Entry.Get();
			if (!Crystal || Crystal->GetState() != EknightCrystalState::Normal)
			{
				continue;
			}
			const FVector Location = Crystal->GetActorLocation();
			if (FVector::DistSquared2D(Center, Location) <= FMath::Square(Radius + Crystal->GetCoverRadius())
				&& FMath::Abs(Location.Z - Center.Z) <= Radius)
			{
				Crystal->Contaminate(this);
			}
		}
	}

	const float Step = MonsterDefinition->EnragedAuraInterval;
	const float FillTime = MonsterDefinition->EnragedAuraFillTime;
	// 몬스터끼리는 다치지 않게 플레이어 폰만 본다.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* const PlayerController = It->Get();
		APawn* const Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
		UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		if (!TargetASC)
		{
			continue;
		}
		const FVector Location = Pawn->GetActorLocation();
		const bool bInside = bHarmful && !TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
			&& FVector::DistSquared2D(Center, Location) <= FMath::Square(Radius) && FMath::Abs(Location.Z - Center.Z) <= Radius;

		// 오염 게이지: 들어온 판정에서 세기 시작해 한 판정마다 Step씩 차고, 밖이면 같은 속도로 준다.
		// 들어온 첫 판정을 0으로 두어 피해가 FillTime보다 먼저 시작되지 않는다(FillTime ~ FillTime + Step 뒤 시작).
		const FAuraExposure* const Found = AuraExposure.Find(Pawn);
		FAuraExposure Exposure = Found ? *Found : FAuraExposure();
		if (!Found && !bInside)
		{
			continue;
		}
		const float Before = Exposure.Seconds;
		if (bInside)
		{
			Exposure.Seconds = Exposure.bInside ? FMath::Min(Exposure.Seconds + Step, FillTime) : Exposure.Seconds;
		}
		else
		{
			Exposure.Seconds = FMath::Max(Exposure.Seconds - Step, 0.f);
		}
		Exposure.bInside = bInside;
		const bool bDamaging = bInside && Exposure.Seconds >= FillTime - KINDA_SMALL_NUMBER;
		const float Ratio = FillTime > 0.f ? Exposure.Seconds / FillTime : (bInside ? 1.f : 0.f);
		if (Exposure.Seconds > 0.f || bInside)
		{
			AuraExposure.Add(Pawn, Exposure);
		}
		else
		{
			AuraExposure.Remove(Pawn);
		}

		AknightCharacter* const Knight = Cast<AknightCharacter>(Pawn);
		const bool bWasDamaging = Knight && Knight->IsAuraContaminationDamaging();
		if (Knight)
		{
			Knight->SetAuraContamination(Ratio, bInside, bDamaging);
		}
		if (bInside && !Found && PlayerController->IsLocalController() && FillTime > 0.f)
		{
			if (UknightMonsterCrystalSubsystem* const Hints = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>())
			{
				Hints->ShowHintOnce(EknightCrystalHint::AuraContamination, MonsterDefinition->EnragedAuraContaminationHint, TSoftObjectPtr<USoundBase>());
			}
		}
		if (Exposure.Seconds != Before || bDamaging != bWasDamaging)
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: aura contamination %s %.1f / %.1f s (%s%s)."), *GetName(), *Pawn->GetName(), Exposure.Seconds, FillTime,
				bInside ? TEXT("inside") : TEXT("outside"), bDamaging ? TEXT(", damaging") : TEXT(""));
		}

		if (bDamaging)
		{
			FGameplayEffectContextHandle Context = AbilitySystemComponent->MakeEffectContext();
			Context.AddInstigator(this, this);
			const FGameplayEffectSpecHandle Spec = AbilitySystemComponent->MakeOutgoingSpec(Effect, 1.f, Context);
			if (Spec.IsValid())
			{
				AbilitySystemComponent->ApplyGameplayEffectSpecToTarget(*Spec.Data, TargetASC);
			}
		}
		else if (bWasDamaging || !Knight)
		{
			// 범위를 벗어나는 순간 피해를 멈춘다. 효과 지속 시간이 판정 주기보다 길어 그냥 두면 한두 번 더 들어간다.
			RemoveEnragedAuraEffect(TargetASC);
		}
		if (bInside && MonsterDefinition->EnragedAuraVeilStrength > 0.f && PlayerController->IsLocalController())
		{
			if (AknightPlayerCameraManager* const Camera = Cast<AknightPlayerCameraManager>(PlayerController->PlayerCameraManager))
			{
				// 게이지가 찰수록 진해진다. 들어오자마자 옅게라도 보이도록 바닥을 둔다.
				Camera->HoldVeil(MonsterDefinition->EnragedAuraVeilTint, MonsterDefinition->EnragedAuraVeilStrength * FMath::Lerp(0.35f, 1.f, Ratio));
			}
		}
	}

	// 사라진 폰(리스폰 등)의 기록을 지운다.
	for (auto It = AuraExposure.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			It.RemoveCurrent();
		}
	}
	if (!bEnragedAuraOn && AuraExposure.IsEmpty())
	{
		GetWorldTimerManager().ClearTimer(EnragedAuraTimer);
	}
}

void AknightMonsterCharacterBase::HandleExhaustedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (!MonsterDefinition)
	{
		return;
	}
	const FknightMonsterExhaustFeedback& Feedback = MonsterDefinition->ExhaustFeedback;
	USkeletalMeshComponent* const Body = GetMesh();
	if (NewCount <= 0 || IsDead())
	{
		if (ExhaustLoopComponent)
		{
			ExhaustLoopComponent->Deactivate();
			ExhaustLoopComponent = nullptr;
		}
		return;
	}
	if (ExhaustLoopComponent)
	{
		// 탈진이 이어서 다시 걸린 경우(시간 갱신): 진입 연출을 반복하지 않는다.
		return;
	}
	const bool bEnterSocket = Body && !Feedback.EnterSocket.IsNone() && Body->DoesSocketExist(Feedback.EnterSocket);
	for (UNiagaraSystem* const Effect : Feedback.EnterEffects)
	{
		if (!Effect)
		{
			continue;
		}
		if (bEnterSocket)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Body, Feedback.EnterSocket, FVector::ZeroVector, FRotator::ZeroRotator,
				FVector(Feedback.EnterEffectScale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::AutoRelease);
		}
		else
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Effect, GetActorLocation(), GetActorRotation(), FVector(Feedback.EnterEffectScale),
				true, true, ENCPoolMethod::AutoRelease);
		}
	}
	if (Feedback.EnterSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Feedback.EnterSound, GetActorLocation());
	}
	if (Feedback.ScreenShockwave > 0.f)
	{
		UknightCameraModifier_RoarShockwave::AddBurstForLocalPlayers(GetWorld(), GetActorLocation(), Feedback.ScreenShockwave);
	}
	if (Feedback.CameraShake)
	{
		UGameplayStatics::PlayWorldCameraShake(this, Feedback.CameraShake, GetActorLocation(), Feedback.CameraShakeInnerRadius, Feedback.CameraShakeOuterRadius);
	}
	if (Feedback.LoopEffect && Body)
	{
		const FName Socket = !Feedback.LoopSocket.IsNone() && Body->DoesSocketExist(Feedback.LoopSocket) ? Feedback.LoopSocket : NAME_None;
		ExhaustLoopComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Feedback.LoopEffect, Body, Socket, Feedback.LoopOffset, Feedback.LoopRotation,
			FVector(Feedback.LoopEffectScale), EAttachLocation::SnapToTarget, false, ENCPoolMethod::None);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: exhausted, feedback played."), *GetName());
}

void AknightMonsterCharacterBase::HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0)
	{
		HighestThresholdCrossedInRage = INDEX_NONE;
		bThresholdDeferredForCurrentRage = false;
		if (EnrageThreshold != EEnrageThreshold::Idle)
		{
			EndEnrageThreshold(true);
		}
	}
	else
	{
		RefreshEnrageThresholdReservation();
	}
	UpdateEnragedTimeScale();
	UpdateEnragedAura();
	// 죽으면서 효과가 지워져 떨어질 때는 시체의 외형을 바꾸지 않는다.
	if (NewCount <= 0 && IsDead())
	{
		return;
	}
	if (NewCount > 0 && EnrageFinale == EEnrageFinale::None && MonsterDefinition
		&& !MonsterDefinition->bOnlyTriggerFinaleFromThreshold && MonsterDefinition->EnrageFinaleAttack)
	{
		EnrageFinale = EEnrageFinale::Waiting;
		GetWorldTimerManager().SetTimer(EnrageFinaleTimer, this, &ThisClass::UpdateEnrageFinale, 0.25f, true);
	}
	else if (NewCount <= 0 && EnrageFinale == EEnrageFinale::Waiting)
	{
		EndEnrageFinale();
	}

	if (NewCount > 0 && MonsterDefinition && MonsterDefinition->bPoiseBreakEndsEnrage)
	{
		// 분노 그로기 게이지를 처음부터 쌓는다. 분노 전에 깎아 둔 경직도로 바로 그로기가 나지 않게 한다.
		const float MaxPoise = AbilitySystemComponent->GetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute());
		AbilitySystemComponent->SetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute(), MaxPoise);
	}
	if (NewCount > 0 && MonsterDefinition && MonsterDefinition->EnrageOpenerAttack
		&& !GetWorldTimerManager().IsTimerActive(EnrageOpenerTimer))
	{
		EnrageOpenerGiveUpTime = GetWorld()->GetTimeSeconds() + MonsterDefinition->EnrageOpenerGiveUpTime;
		AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Monster_EnrageOpener);
		GetWorldTimerManager().SetTimer(EnrageOpenerTimer, this, &ThisClass::UpdateEnrageOpener, 0.1f, true);
	}
	else if (NewCount <= 0)
	{
		EndEnrageOpener();
	}
	OnEnragedChanged(NewCount > 0);
}

void AknightMonsterCharacterBase::UpdateEnrageOpener()
{
	const TSubclassOf<UknightGameplayAbility_MonsterAttack> OpenerClass = MonsterDefinition ? MonsterDefinition->EnrageOpenerAttack : nullptr;
	const FGameplayAbilitySpec* const Spec = OpenerClass ? AbilitySystemComponent->FindAbilitySpecFromClass(OpenerClass) : nullptr;
	if (IsDead() || !Spec)
	{
		EndEnrageOpener();
		return;
	}
	// 진입 포효·다운 같은 반응 중에는 시간을 재지 않는다. 포기 시간은 반응이 끝난 뒤부터 센다.
	const double Now = GetWorld()->GetTimeSeconds();
	if (AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting))
	{
		EnrageOpenerGiveUpTime = FMath::Max(EnrageOpenerGiveUpTime, Now + MonsterDefinition->EnrageOpenerGiveUpTime);
		return;
	}
	if (Now > EnrageOpenerGiveUpTime)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: gave up the enrage opener %s."), *GetName(), *GetNameSafe(OpenerClass));
		EndEnrageOpener();
		return;
	}
	if (TryActivateWhenFree(*Spec, OpenerClass))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: enrage opener %s started."), *GetName(), *GetNameSafe(OpenerClass));
		EndEnrageOpener();
	}
}

void AknightMonsterCharacterBase::EndEnrageOpener()
{
	if (!GetWorldTimerManager().IsTimerActive(EnrageOpenerTimer))
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(EnrageOpenerTimer);
	AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_EnrageOpener);
}

namespace
{
	bool HasActiveMonsterAttack(const UAbilitySystemComponent& ASC)
	{
		for (const FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
		{
			if (Spec.IsActive() && Cast<UknightGameplayAbility_MonsterAttack>(Spec.GetPrimaryInstance()))
			{
				return true;
			}
		}
		return false;
	}

	const FGameplayAbilitySpec* FindBackHopSpec(const UAbilitySystemComponent& ASC)
	{
		for (const FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
		{
			if (Spec.Ability && Spec.Ability->IsA<UknightGameplayAbility_MonsterBackHop>())
			{
				return &Spec;
			}
		}
		return nullptr;
	}
}

bool AknightMonsterCharacterBase::IsBackHopActive() const
{
	if (!AbilitySystemComponent)
	{
		return false;
	}
	const FGameplayAbilitySpec* const Spec = FindBackHopSpec(*AbilitySystemComponent);
	return Spec && Spec->IsActive();
}

void AknightMonsterCharacterBase::UpdateSideGlare(const float DeltaTime, const AActor* const Target)
{
	if (!MonsterDefinition || !MonsterDefinition->bTurnInPlaceWithMontageOnly || !MonsterDefinition->bBackHopOnSideGlare
		|| !Target || IsDead() || !AbilitySystemComponent)
	{
		SideGlareSeconds = 0.f;
		return;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)
		|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_HoldPosition)
		|| HasActiveMonsterAttack(*AbilitySystemComponent)
		|| IsBackHopActive()
		|| GetVelocity().SizeSquared2D() > FMath::Square(35.f))
	{
		SideGlareSeconds = 0.f;
		return;
	}
	if (const UknightTutorialMonsterComponent* const Trainer = FindComponentByClass<UknightTutorialMonsterComponent>();
		Trainer && Trainer->IsRestrictedToAttackSubset())
	{
		SideGlareSeconds = 0.f;
		return;
	}

	const FVector ToTarget = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		SideGlareSeconds = 0.f;
		return;
	}
	const float AbsAngle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - GetActorRotation().Yaw));
	if (AbsAngle > MonsterDefinition->SideGlareAngle)
	{
		SideGlareSeconds += DeltaTime;
	}
	else
	{
		SideGlareSeconds = 0.f;
	}
}

bool AknightMonsterCharacterBase::CanBackHopNow(const AActor& Target, const float MaxDistance) const
{
	const UWorld* const World = GetWorld();
	if (!World || !MonsterDefinition || IsDead() || !AbilitySystemComponent)
	{
		return false;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)
		|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_HoldPosition)
		|| HasActiveMonsterAttack(*AbilitySystemComponent)
		|| IsBackHopActive())
	{
		return false;
	}
	if (const UknightTutorialMonsterComponent* const Trainer = FindComponentByClass<UknightTutorialMonsterComponent>();
		Trainer && Trainer->IsRestrictedToAttackSubset())
	{
		return false;
	}
	if (FVector::Dist2D(Target.GetActorLocation(), GetActorLocation()) > MaxDistance)
	{
		return false;
	}
	if (World->GetTimeSeconds() - LastSideGlareBackHopTime < MonsterDefinition->SideGlareBackHopCooldown)
	{
		return false;
	}

	const FGameplayAbilitySpec* const Spec = FindBackHopSpec(*AbilitySystemComponent);
	const UGameplayAbility* const Instance = Spec ? (Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get()) : nullptr;
	const UknightGameplayAbility_MonsterBackHop* const BackHop = Cast<UknightGameplayAbility_MonsterBackHop>(Instance);
	if (!BackHop || !BackHop->CanHopWithClearance(*this, MonsterDefinition->SideGlareMinHopClearance))
	{
		return false;
	}
	return Spec->Ability->CanActivateAbility(Spec->Handle, AbilitySystemComponent->AbilityActorInfo.Get());
}

bool AknightMonsterCharacterBase::CanSideGlareBackHop(const AActor& Target, const bool bRequireHoldElapsed) const
{
	if (!MonsterDefinition || !MonsterDefinition->bTurnInPlaceWithMontageOnly || !MonsterDefinition->bBackHopOnSideGlare)
	{
		return false;
	}
	if (bRequireHoldElapsed && SideGlareSeconds < MonsterDefinition->SideGlareHoldTime)
	{
		return false;
	}
	const FVector ToTarget = (Target.GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	if (ToTarget.IsNearlyZero())
	{
		return false;
	}
	const float AbsAngle = FMath::Abs(FRotator::NormalizeAxis(ToTarget.Rotation().Yaw - GetActorRotation().Yaw));
	if (AbsAngle <= MonsterDefinition->SideGlareAngle)
	{
		return false;
	}
	return CanBackHopNow(Target, MonsterDefinition->SideGlareMaxDistance);
}

bool AknightMonsterCharacterBase::TryActivateSideGlareBackHop(const AActor& Target)
{
	if (!CanSideGlareBackHop(Target, /*bRequireHoldElapsed=*/true))
	{
		return false;
	}
	const FGameplayAbilitySpec* const Spec = FindBackHopSpec(*AbilitySystemComponent);
	if (!Spec)
	{
		return false;
	}
	if (AAIController* const AI = GetController<AAIController>())
	{
		AI->StopMovement();
	}
	if (!AbilitySystemComponent->TryActivateAbility(Spec->Handle))
	{
		return false;
	}
	SideGlareSeconds = 0.f;
	LastSideGlareBackHopTime = GetWorld()->GetTimeSeconds();
	UE_LOG(LogknightAI, Log, TEXT("%s: side-glare back hop activated (target dist %.0f cm)."),
		*GetName(), FVector::Dist2D(GetActorLocation(), Target.GetActorLocation()));
	return true;
}

bool AknightMonsterCharacterBase::TryActivateRestBackHop(const AActor& Target)
{
	if (!MonsterDefinition || MonsterDefinition->RestBackHopChance <= 0.f || !CanBackHopNow(Target, MonsterDefinition->RestBackHopMaxDistance))
	{
		return false;
	}
	const FGameplayAbilitySpec* const Spec = FindBackHopSpec(*AbilitySystemComponent);
	if (!Spec)
	{
		return false;
	}
	if (AAIController* const AI = GetController<AAIController>())
	{
		AI->StopMovement();
	}
	if (!AbilitySystemComponent->TryActivateAbility(Spec->Handle))
	{
		return false;
	}
	SideGlareSeconds = 0.f;
	LastSideGlareBackHopTime = GetWorld()->GetTimeSeconds();
	UE_LOG(LogknightAI, Log, TEXT("%s: rest back hop activated (target dist %.0f cm)."),
		*GetName(), FVector::Dist2D(GetActorLocation(), Target.GetActorLocation()));
	return true;
}

bool AknightMonsterCharacterBase::TryActivateWhenFree(const FGameplayAbilitySpec& Spec, TSubclassOf<UknightGameplayAbility_MonsterAttack> AttackClass)
{
	// 지금 공격이나 반응(다운·포효)이 끝난 뒤에 쓴다.
	if (IsInFinalUltimate() || HasActiveMonsterAttack(*AbilitySystemComponent)
		|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting))
	{
		return false;
	}
	// 공중 공격이면 먼저 뜨고, 지상 공격이면 먼저 내린다.
	const FknightMonsterAttackSelection& Selection = GetDefault<UknightGameplayAbility_MonsterAttack>(AttackClass)->GetSelection();
	const bool bAirAttack = Selection.RequiredOwnerTags.HasTagExact(knightGameplayTags::State_Monster_Airborne);
	const bool bGroundAttack = Selection.BlockedOwnerTags.HasTagExact(knightGameplayTags::State_Monster_Airborne);
	if (AirTurn && (bAirAttack || bGroundAttack) && AirTurn->IsAirborne() != bAirAttack)
	{
		bAirAttack ? AirTurn->TakeOff() : AirTurn->Land();
		return false;
	}
	return AbilitySystemComponent->TryActivateAbility(Spec.Handle);
}

void AknightMonsterCharacterBase::HandlePoiseBroken(AActor* EffectInstigator, AActor* EffectCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	if (IsDead() || !MonsterDefinition)
	{
		return;
	}
	if (!HitFlinchState.PreservedBone.IsNone())
	{
		HitFlinchState.Sequence = nullptr;
		HitFlinchState.PreservedBone = NAME_None;
		++HitFlinchState.Count;
	}
	if (AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		if (MonsterDefinition->bPoiseBreakEndsEnrage)
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: poise broken during enrage, enrage ends."), *GetName());
			EndEnrage();
		}
		return;
	}
	const auto* Tutorial = FindComponentByClass<UknightTutorialMonsterComponent>();
	if (MonsterDefinition->bEnrageAfterPoiseBreak && EnrageStart == EEnrageStart::None && !(Tutorial && Tutorial->IsGuidedPractice()))
	{
		// 다운 반응은 이 알림 뒤에 발동하므로 바로 확인하지 않고 다음 확인(0.1초)부터 다운이 끝나기를 기다린다.
		UE_LOG(LogknightAI, Log, TEXT("%s: poise broken, enrage after the down."), *GetName());
		EnrageStart = EEnrageStart::Waiting;
		GetWorldTimerManager().SetTimer(EnrageStartTimer, this, &ThisClass::UpdateEnrageStart, 0.1f, true);
	}
}

void AknightMonsterCharacterBase::EndEnrage()
{
	if (EnrageThreshold != EEnrageThreshold::Idle)
	{
		EndEnrageThreshold(true);
	}
	EndEnrageOpener();
	EndEnrageFinale();
	ReleaseEnrageHold(EnrageHoldAbility);
	if (MonsterDefinition && MonsterDefinition->EnrageEffect)
	{
		AbilitySystemComponent->RemoveActiveGameplayEffectBySourceEffect(MonsterDefinition->EnrageEffect, nullptr);
	}
	// 체력 보험(RageFullDamageRatio)은 분노가 끝난 때부터 다시 잰다.
	AbilitySystemComponent->SetNumericAttributeBase(UknightMonsterAttributeSet::GetRageAttribute(), 0.f);
}

void AknightMonsterCharacterBase::HoldEnrageForAbility(FGameplayAbilitySpecHandle Handle)
{
	if (HasAuthority() && Handle.IsValid() && !EnrageHoldAbility.IsValid()
		&& AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		EnrageHoldAbility = Handle;
		AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Monster_Enraged);
	}
}

void AknightMonsterCharacterBase::ReleaseEnrageHold(FGameplayAbilitySpecHandle Handle)
{
	if (Handle.IsValid() && EnrageHoldAbility == Handle)
	{
		EnrageHoldAbility = FGameplayAbilitySpecHandle();
		AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Enraged);
	}
}

bool AknightMonsterCharacterBase::MustApproach() const
{
	return MonsterDefinition && MonsterDefinition->MaxRangedAttackStreak > 0 && RangedAttackStreak >= MonsterDefinition->MaxRangedAttackStreak;
}

bool AknightMonsterCharacterBase::IsRangedHarassOnCooldown(double WorldTime) const
{
	return MonsterDefinition && MonsterDefinition->RangedHarassCooldown > 0.f
		&& WorldTime - LastRangedHarassTime < MonsterDefinition->RangedHarassCooldown;
}

void AknightMonsterCharacterBase::HandlePartBrokenForEnrage(FGameplayTag PartTag, AActor* BreakInstigator, AActor* PartOwner)
{
	if (HasAuthority() && BreakEnrage())
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: part %s broken during enrage, enrage ends."), *GetName(), *PartTag.ToString());
	}
}

bool AknightMonsterCharacterBase::BreakEnrage()
{
	if (IsDead() || IsInFinalUltimate() || !AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		return false;
	}
	EndEnrage();
	if (MonsterDefinition && MonsterDefinition->ExhaustEffect)
	{
		AbilitySystemComponent->ApplyGameplayEffectToSelf(MonsterDefinition->ExhaustEffect->GetDefaultObject<UGameplayEffect>(), 1.f,
			AbilitySystemComponent->MakeEffectContext());
	}
	return true;
}

void AknightMonsterCharacterBase::ApplyCrystalExplosionPoiseDamage(float Ratio, AActor* Crystal)
{
	const float MaxPoise = CoreAttributeSet->GetMaxPoise();
	const float PoiseDamage = MaxPoise * FMath::Clamp(Ratio, 0.f, 1.f);
	if (IsDead() || IsInFinalUltimate() || PoiseDamage <= 0.f)
	{
		return;
	}
	ApplyDirectPoiseDamage(Crystal, PoiseDamage);
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal explosion poise -%.0f -> %.0f / %.0f."),
		*GetName(), PoiseDamage, CoreAttributeSet->GetPoise(), MaxPoise);
}

void AknightMonsterCharacterBase::PlayCrystalExplosionFeedback(const FVector& Center, bool bBrokeEnrage, const UAnimMontage* PreviousMontage, AActor* Crystal)
{
	if (!MonsterDefinition || IsDead())
	{
		return;
	}
	// 강인도 또는 부위 파괴로 시작한 반응에는 자체 비명 노티파이가 있다. 강인도 피해와 부위 피해는 즉시 효과라
	// 이 함수보다 먼저, 같은 프레임에 다운·경직 반응을 켠다.
	const UAnimMontage* const Montage = GetCurrentMontage();
	if (Montage && Montage != PreviousMontage &&
		(AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown)
			|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Stagger)))
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: crystal blast -> %s already started."), *GetName(), *GetNameSafe(Montage));
		return;
	}
	// 결정 거두기 파훼(bBrokeEnrage)는 탈진 반응이 맡는다.
	// 그로기 게이지가 꽉 찼으면(Poise 0) 다운이 맡거나 이미 다운 중이다. 다운 반응이 막혀 아직 켜지지 않았어도 피격 경직으로 덮지 않는다.
	// 경직 반응은 슈퍼아머·NoFlinch·다른 반응 중이면 스스로 켜지지 않는다(어빌리티의 ActivationBlockedTags). 그때는 아래 움찔로 대신한다.
	if (!bBrokeEnrage && !IsInFinalUltimate() && CoreAttributeSet->GetPoise() > 0.f)
	{
		FGameplayEventData Payload;
		Payload.EventTag = knightGameplayTags::Event_Monster_CrystalBlastStagger;
		Payload.Instigator = Crystal;
		Payload.Target = this;
		if (AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload) > 0)
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: crystal blast stagger (poise %.0f / %.0f)."), *GetName(),
				CoreAttributeSet->GetPoise(), CoreAttributeSet->GetMaxPoise());
			return;
		}
	}
	if (!MonsterDefinition->CrystalExplosionHitSound)
	{
		return;
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal blast flinch only (poise %.0f, broke enrage %d)."), *GetName(), CoreAttributeSet->GetPoise(), bBrokeEnrage);
	UGameplayStatics::PlaySoundAtLocation(this, MonsterDefinition->CrystalExplosionHitSound, GetActorLocation());
	// 결정 거두기 파훼는 탈진 진입 자체가 피격 반응이다.
	if (!bBrokeEnrage)
	{
		PlayHitFlinch(Center, 0.f, true);
	}
}

void AknightMonsterCharacterBase::ApplyNearestPartDamage(const FVector& WorldLocation, float Damage, AActor* DamageInstigator)
{
	if (IsDead() || Damage <= 0.f)
	{
		return;
	}
	FGameplayTag Nearest;
	double NearestDistance = TNumericLimits<double>::Max();
	for (const FknightMonsterPartState& Part : PartComponent->GetPartStates())
	{
		FVector Location;
		if (Part.bBroken || PartComponent->GetPartCondition(Part.PartTag) == EknightPartCondition::Unbreakable
			|| !PartComponent->GetPartLocation(Part.PartTag, Location))
		{
			continue;
		}
		const double Distance = FVector::DistSquared(Location, WorldLocation);
		if (Distance < NearestDistance)
		{
			NearestDistance = Distance;
			Nearest = Part.PartTag;
		}
	}
	if (Nearest.IsValid())
	{
		PartComponent->ApplyPartDamage(Nearest, Damage, DamageInstigator);
		UE_LOG(LogknightAI, Log, TEXT("%s: %.0f part damage to %s from %s."), *GetName(), Damage, *Nearest.ToString(), *GetNameSafe(DamageInstigator));
	}
}

bool AknightMonsterCharacterBase::IsAttackBlockedByEnrageThreshold(const UClass* AttackClass, FGameplayAbilitySpecHandle Candidate) const
{
	if (Candidate.IsValid() && Candidate == ThresholdActivationRequest)
	{
		return false;
	}
	const bool bReservationHasPriority = EnrageThreshold != EEnrageThreshold::Idle && EnrageThreshold != EEnrageThreshold::Waiting;
	return bReservationHasPriority || (AttackClass && MonsterDefinition
		&& (MonsterDefinition->EnrageThresholdAttack == AttackClass || MonsterDefinition->EnrageLastThresholdLeadAttack == AttackClass));
}

void AknightMonsterCharacterBase::RecordEnrageThresholdCrossing(float OldHealth, float NewHealth)
{
	if (!ThresholdAbilityEndedHandle.IsValid() || IsDead() || NewHealth >= OldHealth)
	{
		return;
	}
	const float MaxHealth = CoreAttributeSet->GetMaxHealth();
	if (MaxHealth <= 0.f)
	{
		return;
	}
	const TArray<float>& Ratios = MonsterDefinition->EnrageThresholdHealthRatios;
	const int32 PreviousHighest = HighestEnrageThresholdCrossed;
	for (int32 Index = PreviousHighest + 1; Index < Ratios.Num(); ++Index)
	{
		const float ThresholdHealth = MaxHealth * Ratios[Index];
		if (OldHealth > ThresholdHealth && NewHealth <= ThresholdHealth)
		{
			HighestEnrageThresholdCrossed = Index;
		}
	}
	if (PreviousHighest == HighestEnrageThresholdCrossed)
	{
		return;
	}
	// 분노를 채운 타격도 타격 직전 상태로 분류한다.
	if (AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		HighestThresholdCrossedInRage = HighestEnrageThresholdCrossed;
	}
	RefreshEnrageThresholdReservation();
}

void AknightMonsterCharacterBase::RefreshEnrageThresholdReservation()
{
	if (!ThresholdAbilityEndedHandle.IsValid() || IsDead() || bThresholdDeferredForCurrentRage
		|| HighestEnrageThresholdCrossed < NextEnrageThresholdIndex
		|| (MonsterDefinition->EnrageThresholdMaxCount > 0 && EnrageThresholdCount >= MonsterDefinition->EnrageThresholdMaxCount)
		|| IsAttackBlockedByEnrageThreshold(nullptr)
		|| !AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		return;
	}
	if (EnrageThreshold == EEnrageThreshold::Idle)
	{
		EnrageThreshold = EEnrageThreshold::Waiting;
		GetWorldTimerManager().SetTimer(EnrageThresholdTimer, this, &ThisClass::UpdateEnrageThreshold, 0.1f, true);
	}
	if (HighestThresholdCrossedInRage >= NextEnrageThresholdIndex)
	{
		EnrageThreshold = EEnrageThreshold::UltPending;
		EnrageThresholdGiveUpAt = GetWorld()->GetTimeSeconds() + MonsterDefinition->EnrageThresholdGiveUpTime;
	}
}

void AknightMonsterCharacterBase::UpdateEnrageThreshold()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (IsDead() || !AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged)
		|| AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Exhausted))
	{
		EndEnrageThreshold(true);
		return;
	}

	const bool bReacting = AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting);
	if (EnrageThreshold == EEnrageThreshold::Waiting)
	{
		if (bReacting)
		{
			return;
		}
		if (EnrageThresholdDelayUntil < 0.0)
		{
			EnrageThresholdDelayUntil = Now + MonsterDefinition->EnrageThresholdMinEnrageAge;
		}
		if (Now < EnrageThresholdDelayUntil)
		{
			return;
		}
		EnrageThreshold = EEnrageThreshold::UltPending;
		EnrageThresholdGiveUpAt = Now + MonsterDefinition->EnrageThresholdGiveUpTime;
	}

	if (EnrageThreshold == EEnrageThreshold::LeadRunning || EnrageThreshold == EEnrageThreshold::UltRunning
		|| EnrageThreshold == EEnrageThreshold::FinaleRunning)
	{
		const FGameplayAbilitySpec* const Spec = AbilitySystemComponent->FindAbilitySpecFromHandle(ActiveThresholdAttack);
		if (Spec && Spec->IsActive())
		{
			return;
		}
		const bool bCompleted = bThresholdAttackCancelled.IsSet() && !bThresholdAttackCancelled.GetValue();
		if (EnrageThreshold == EEnrageThreshold::LeadRunning && bCompleted)
		{
			EnrageThreshold = EEnrageThreshold::FollowUpUltPending;
			EnrageThresholdGiveUpAt = Now + MonsterDefinition->EnrageThresholdGiveUpTime;
			ActiveThresholdAttack = {};
			bThresholdAttackCancelled.Reset();
			return;
		}
		if (EnrageThreshold == EEnrageThreshold::UltRunning && bChainThresholdFinale && bCompleted)
		{
			// 궁극기가 잡은 분노 유예를 흡수 종료까지 이어 쓴다.
			EnrageThreshold = EEnrageThreshold::FinalePending;
			EnrageThresholdGiveUpAt = Now + MonsterDefinition->EnrageThresholdGiveUpTime;
			ActiveThresholdAttack = {};
			bThresholdAttackCancelled.Reset();
			AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Monster_EnrageFinale);
			return;
		}
		EndEnrageThreshold(false);
		RefreshEnrageThresholdReservation();
		return;
	}

	const EEnrageThreshold PendingState = EnrageThreshold;
	const int32 StartingThreshold = HighestEnrageThresholdCrossed;
	const bool bLead = PendingState == EEnrageThreshold::UltPending && MonsterDefinition->EnrageLastThresholdLeadAttack
		&& StartingThreshold + 1 == MonsterDefinition->EnrageThresholdHealthRatios.Num();
	const bool bFinale = PendingState == EEnrageThreshold::FinalePending;
	TSubclassOf<UknightGameplayAbility_MonsterAttack> AttackClass = bFinale
		? MonsterDefinition->EnrageFinaleAttack : MonsterDefinition->EnrageThresholdAttack;
	if (bLead)
	{
		AttackClass = MonsterDefinition->EnrageLastThresholdLeadAttack;
	}
	const FGameplayAbilitySpec* Spec = AttackClass ? AbilitySystemComponent->FindAbilitySpecFromClass(AttackClass) : nullptr;
	// 먼저 시작한 공격과 반응이 끝날 때까지는 발동 재시도 시간을 소모하지 않는다.
	if (bReacting || HasActiveMonsterAttack(*AbilitySystemComponent))
	{
		EnrageThresholdGiveUpAt = FMath::Max(EnrageThresholdGiveUpAt, Now + MonsterDefinition->EnrageThresholdGiveUpTime);
		return;
	}
	if (!Spec || Now > EnrageThresholdGiveUpAt)
	{
		if (bLead)
		{
			UE_LOG(LogknightAI, Warning, TEXT("%s: threshold lead %s could not start; proceeding to the ultimate."), *GetName(), *GetNameSafe(AttackClass));
			EnrageThreshold = EEnrageThreshold::FollowUpUltPending;
			EnrageThresholdGiveUpAt = Now + MonsterDefinition->EnrageThresholdGiveUpTime;
			return;
		}
		UE_LOG(LogknightAI, Warning, TEXT("%s: gave up threshold attack %s."), *GetName(), *GetNameSafe(AttackClass));
		bThresholdDeferredForCurrentRage = true;
		EndEnrageThreshold(false);
		return;
	}

	const FGameplayAbilitySpecHandle Handle = Spec->Handle;
	const TGuardValue<FGameplayAbilitySpecHandle> RequestGuard(ThresholdActivationRequest, Handle);
	if (!TryActivateWhenFree(*Spec, AttackClass))
	{
		return;
	}
	Spec = AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	if (!Spec || !Spec->IsActive())
	{
		return;
	}
	if (EnrageThreshold != PendingState)
	{
		AbilitySystemComponent->CancelAbilityHandle(Handle);
		return;
	}
	ActiveThresholdAttack = Handle;
	bThresholdAttackCancelled.Reset();
	if (bFinale)
	{
		EnrageThreshold = EEnrageThreshold::FinaleRunning;
		UE_LOG(LogknightAI, Log, TEXT("%s: threshold finale %s started."), *GetName(), *GetNameSafe(AttackClass));
		return;
	}

	// 선행 공격이 시작된 경우 같은 문턱과 분노 유예를 궁극기·흡수까지 이어 쓴다.
	if (!ThresholdEnrageHold.IsValid())
	{
		NextEnrageThresholdIndex = StartingThreshold + 1;
		++EnrageThresholdCount;
		bChainThresholdFinale = MonsterDefinition->bChainFinaleAtLastThreshold && MonsterDefinition->EnrageFinaleAttack
			&& NextEnrageThresholdIndex == MonsterDefinition->EnrageThresholdHealthRatios.Num();
		ThresholdEnrageHold = Handle;
		HoldEnrageForAbility(ThresholdEnrageHold);
	}
	if (bLead)
	{
		EnrageThreshold = EEnrageThreshold::LeadRunning;
		UE_LOG(LogknightAI, Log, TEXT("%s: threshold lead %s started at %.0f%% (#%d)."),
			*GetName(), *GetNameSafe(AttackClass), MonsterDefinition->EnrageThresholdHealthRatios[StartingThreshold] * 100.f, EnrageThresholdCount);
		return;
	}
	EnrageThreshold = EEnrageThreshold::UltRunning;
	UE_LOG(LogknightAI, Log, TEXT("%s: threshold ultimate %s started at %.0f%% (#%d, finale %d)."),
		*GetName(), *GetNameSafe(AttackClass), MonsterDefinition->EnrageThresholdHealthRatios[StartingThreshold] * 100.f,
		EnrageThresholdCount, bChainThresholdFinale);
}

void AknightMonsterCharacterBase::HandleThresholdAbilityEnded(const FAbilityEndedData& Data)
{
	if (Data.AbilitySpecHandle == ActiveThresholdAttack)
	{
		bThresholdAttackCancelled = Data.bWasCancelled;
	}
}

void AknightMonsterCharacterBase::EndEnrageThreshold(bool bCancelAttack)
{
	GetWorldTimerManager().ClearTimer(EnrageThresholdTimer);
	const bool bFinale = EnrageThreshold == EEnrageThreshold::FinalePending || EnrageThreshold == EEnrageThreshold::FinaleRunning;
	const FGameplayAbilitySpecHandle Attack = ActiveThresholdAttack;
	const FGameplayAbilitySpecHandle Hold = ThresholdEnrageHold;
	EnrageThreshold = EEnrageThreshold::Idle;
	EnrageThresholdDelayUntil = -1.0;
	ActiveThresholdAttack = {};
	ThresholdEnrageHold = {};
	bThresholdAttackCancelled.Reset();
	bChainThresholdFinale = false;
	if (bFinale)
	{
		AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_EnrageFinale);
	}
	if (bCancelAttack && Attack.IsValid())
	{
		AbilitySystemComponent->CancelAbilityHandle(Attack);
	}
	ReleaseEnrageHold(Hold);
}

void AknightMonsterCharacterBase::UpdateEnrageFinale()
{
	const TSubclassOf<UknightGameplayAbility_MonsterAttack> FinaleClass = MonsterDefinition ? MonsterDefinition->EnrageFinaleAttack : nullptr;
	FGameplayAbilitySpec* const Spec = FinaleClass ? AbilitySystemComponent->FindAbilitySpecFromClass(FinaleClass) : nullptr;
	if (IsDead() || !Spec)
	{
		EndEnrageFinale();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	switch (EnrageFinale)
	{
	case EEnrageFinale::Waiting:
	{
		FGameplayEffectQuery Query;
		Query.EffectDefinition = MonsterDefinition->EnrageEffect;
		float Remaining = 0.f;
		for (const float Time : AbilitySystemComponent->GetActiveEffectsTimeRemaining(Query))
		{
			Remaining = FMath::Max(Remaining, Time);
		}
		if (Remaining > MonsterDefinition->EnrageFinaleLeadTime)
		{
			return;
		}
		if (MonsterDefinition->EnrageFinaleMaxHealthRatio < 1.f)
		{
			const UknightCoreAttributeSet* const CoreSet = AbilitySystemComponent->GetSet<UknightCoreAttributeSet>();
			if (CoreSet && CoreSet->GetMaxHealth() > 0.f && CoreSet->GetHealth() > CoreSet->GetMaxHealth() * MonsterDefinition->EnrageFinaleMaxHealthRatio)
			{
				return;
			}
		}
		if (IsEnrageFinaleLimited(Now))
		{
			EndEnrageFinale();
			return;
		}
		// 효과가 끝나도 분노 태그가 떨어지지 않게 직접 붙여 두고, 마무리 공격이 끝나면 뗀다.
		AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Monster_Enraged);
		AbilitySystemComponent->AddLooseGameplayTag(knightGameplayTags::State_Monster_EnrageFinale);
		EnrageFinale = Spec->IsActive() ? EEnrageFinale::Running : EEnrageFinale::Pending;
		if (EnrageFinale == EEnrageFinale::Running)
		{
			MarkEnrageFinaleStarted(Now);
		}
		EnrageFinaleGiveUpTime = Now + 20.0;
		UE_LOG(LogknightAI, Log, TEXT("%s: enrage ends in %.1f s, finale %s next."), *GetName(), Remaining, *GetNameSafe(FinaleClass));
		return;
	}
	case EEnrageFinale::Pending:
	{
		if (Now > EnrageFinaleGiveUpTime)
		{
			UE_LOG(LogknightAI, Warning, TEXT("%s: gave up the enrage finale (still blocked after 20 s)."), *GetName());
			EndEnrageFinale();
			return;
		}
		if (TryActivateWhenFree(*Spec, FinaleClass))
		{
			EnrageFinale = EEnrageFinale::Running;
			MarkEnrageFinaleStarted(Now);
			UE_LOG(LogknightAI, Log, TEXT("%s: enrage finale %s started (#%d)."), *GetName(), *GetNameSafe(FinaleClass), EnrageFinaleCount);
		}
		return;
	}
	case EEnrageFinale::Running:
		// 지쳐 내려앉는 순간(State.Monster.Collapsed) 분노를 푼다. 그 뒤의 딜 타임은 평소 상태다.
		if (!Spec->IsActive() || AbilitySystemComponent->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Collapsed))
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: enrage finale ended."), *GetName());
			EndEnrageFinale();
		}
		return;
	default:
		EndEnrageFinale();
	}
}

bool AknightMonsterCharacterBase::IsEnrageFinaleLimited(const double Now) const
{
	if (!MonsterDefinition)
	{
		return false;
	}
	if (MonsterDefinition->EnrageFinaleMaxCount > 0 && EnrageFinaleCount >= MonsterDefinition->EnrageFinaleMaxCount)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: skips the enrage finale (already used %d times)."), *GetName(), EnrageFinaleCount);
		return true;
	}
	if (MonsterDefinition->EnrageFinaleCooldown > 0.f && LastEnrageFinaleTime >= 0.0)
	{
		const double Wait = LastEnrageFinaleTime + MonsterDefinition->EnrageFinaleCooldown - Now;
		if (Wait > 0.0)
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: skips the enrage finale (cooldown, %.0f s left)."), *GetName(), Wait);
			return true;
		}
	}
	return false;
}

void AknightMonsterCharacterBase::MarkEnrageFinaleStarted(const double Now)
{
	++EnrageFinaleCount;
	LastEnrageFinaleTime = Now;
}

void AknightMonsterCharacterBase::EndEnrageFinale()
{
	GetWorldTimerManager().ClearTimer(EnrageFinaleTimer);
	const bool bTagsAdded = EnrageFinale == EEnrageFinale::Pending || EnrageFinale == EEnrageFinale::Running;
	EnrageFinale = EEnrageFinale::None;
	if (bTagsAdded)
	{
		AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_EnrageFinale);
		AbilitySystemComponent->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Enraged);
	}
}

void AknightMonsterCharacterBase::HandleStaminaDepleted(AActor* EffectInstigator, AActor* EffectCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	if (!IsDead() && MonsterDefinition && MonsterDefinition->ExhaustEffect)
	{
		AbilitySystemComponent->ApplyGameplayEffectToSelf(MonsterDefinition->ExhaustEffect->GetDefaultObject<UGameplayEffect>(), 1.f,
			AbilitySystemComponent->MakeEffectContext());
	}
}
