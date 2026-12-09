#include "Tutorial/knightTutorialMonsterComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "knight.h"
#include "TimerManager.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Attributes/knightMonsterAttributeSet.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/KnightTutorialGameMode.h"

namespace knightTutorialMonsterTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_LastStand, "State.Monster.LastStand", "Defer tutorial death until the finishing strike.");
}

namespace
{
	const FName TutorialAmountName(TEXT("Knight.Tutorial.Amount"));
	const FName TutorialFreezeReason(TEXT("knightTutorialMonster"));

	/** Attribute에 SetByCaller 양만큼 더하는 즉발 효과. 몬스터마다 따로 만들 필요가 없어 한 번 만들어 루트에 둔다. */
	const UGameplayEffect* GetAttributeDeltaEffect(const FGameplayAttribute& Attribute)
	{
		static TMap<FString, UGameplayEffect*> Effects;
		const FString Key = Attribute.GetName();
		if (UGameplayEffect* const* const Existing = Effects.Find(Key))
		{
			return *Existing;
		}
		UGameplayEffect* const Effect = NewObject<UGameplayEffect>(GetTransientPackage(), *FString::Printf(TEXT("GE_KnightTutorial_%s"), *Key));
		Effect->AddToRoot();
		Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
		FSetByCallerFloat SetByCaller;
		SetByCaller.DataName = TutorialAmountName;
		FGameplayModifierInfo Modifier;
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		Effect->Modifiers.Add(Modifier);
		Effects.Add(Key, Effect);
		return Effect;
	}

	void ApplyAttributeDelta(UAbilitySystemComponent* ASC, const FGameplayAttribute& Attribute, float Amount, AActor* Instigator)
	{
		if (!ASC || Amount == 0.f)
		{
			return;
		}
		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		if (Instigator)
		{
			Context.AddInstigator(Instigator, Instigator);
		}
		FGameplayEffectSpec Spec(GetAttributeDeltaEffect(Attribute), Context, 1.f);
		Spec.SetSetByCallerMagnitude(TutorialAmountName, Amount);
		ASC->ApplyGameplayEffectSpecToSelf(Spec);
	}
}

UknightTutorialMonsterComponent::UknightTutorialMonsterComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// 히트스톱이 몬스터의 시간 배율을 되돌려도 멈춤을 다시 건다. 몬스터 자신이 멈춰도 이 틱은 돌아야 한다.
	PrimaryComponentTick.bTickEvenWhenPaused = false;
	PrimaryComponentTick.TickInterval = 0.f;
}

AknightMonsterCharacterBase* UknightTutorialMonsterComponent::GetMonster() const
{
	return Cast<AknightMonsterCharacterBase>(GetOwner());
}

UAbilitySystemComponent* UknightTutorialMonsterComponent::GetASC() const
{
	const AknightMonsterCharacterBase* const Monster = GetMonster();
	return Monster ? Monster->GetAbilitySystemComponent() : nullptr;
}

void UknightTutorialMonsterComponent::BeginPlay()
{
	Super::BeginPlay();
	if (AknightMonsterCharacterBase* const Monster = GetMonster())
	{
		Monster->OnMonsterDefeated.AddDynamic(this, &ThisClass::HandleDefeated);
	}
	// ASC 바인딩은 첫 틱에서 한다(몬스터가 BeginPlay 뒤에 능력치·어빌리티를 받는 경우가 있다).
}

void UknightTutorialMonsterComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAttackRest();
	if (UAbilitySystemComponent* const ASC = GetASC())
	{
		ASC->AbilityActivatedCallbacks.Remove(ActivatedHandle);
		ASC->OnAbilityEnded.Remove(EndedHandle);
		if (FGameplayEventMulticastDelegate* const Parried = ASC->GenericGameplayEventCallbacks.Find(knightGameplayTags::Event_Parried))
		{
			Parried->Remove(ParriedHandle);
		}
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown, EGameplayTagEventType::NewOrRemoved).Remove(KnockdownHandle);
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved).Remove(EnragedHandle);
	}
	if (const UknightCoreAttributeSet* const PlayerSet = BoundPlayerSet.Get())
	{
		PlayerSet->OnDamaged.Remove(PlayerDamagedHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UknightTutorialMonsterComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UAbilitySystemComponent* const ASC = GetASC();
	if (ASC && !ActivatedHandle.IsValid() && ASC->GetSet<UknightCoreAttributeSet>())
	{
		ActivatedHandle = ASC->AbilityActivatedCallbacks.AddUObject(this, &ThisClass::HandleAbilityActivated);
		EndedHandle = ASC->OnAbilityEnded.AddUObject(this, &ThisClass::HandleAbilityEnded);
		ParriedHandle = ASC->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Parried).AddUObject(this, &ThisClass::HandleParried);
		KnockdownHandle = ASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleKnockdownChanged);
		EnragedHandle = ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleEnragedChanged);
		ApplyAllowTags(bGuidedPractice ? FGameplayTagContainer() : AttackAllowTags);
		SetBriefingInvulnerable(bBriefingInvulnerable);
		SetAIEnabled(bAIEnabled);
		// The map can configure the encounter before the ASC has finished initialization.
		SetLastStandEnabled(bLastStandConfigured ? bLastStand : bLastStandOnStart);
	}
	BindPlayer();

	if (bFrozen)
	{
		if (AActor* const Owner = GetOwner(); Owner && Owner->CustomTimeDilation != 0.f)
		{
			Owner->CustomTimeDilation = 0.f;
		}
	}
}

void UknightTutorialMonsterComponent::BindPlayer()
{
	const APawn* const Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const UAbilitySystemComponent* const PlayerASC = Player ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player) : nullptr;
	const UknightCoreAttributeSet* const PlayerSet = PlayerASC ? PlayerASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	if (PlayerSet == BoundPlayerSet.Get())
	{
		return;
	}
	if (const UknightCoreAttributeSet* const Old = BoundPlayerSet.Get())
	{
		Old->OnDamaged.Remove(PlayerDamagedHandle);
	}
	BoundPlayerSet = PlayerSet;
	PlayerDamagedHandle = PlayerSet ? PlayerSet->OnDamaged.AddUObject(this, &ThisClass::HandlePlayerDamaged) : FDelegateHandle();
}

// ---- 명령 ----

void UknightTutorialMonsterComponent::SetAIEnabled(bool bEnabled)
{
	bAIEnabled = bEnabled;
	if (!bEnabled)
	{
		ClearAttackRest();
	}
	if (bFrozen)
	{
		return; // Resume이 bAIEnabled를 보고 다시 맞춘다.
	}
	AAIController* const Controller = GetMonster() ? Cast<AAIController>(GetMonster()->GetController()) : nullptr;
	UBrainComponent* const Brain = Controller ? Controller->GetBrainComponent() : nullptr;
	if (!Brain)
	{
		return;
	}
	if (bEnabled)
	{
		Brain->ResumeLogic(TutorialFreezeReason.ToString());
	}
	else
	{
		Controller->StopMovement();
		Brain->PauseLogic(TutorialFreezeReason.ToString());
	}
}

void UknightTutorialMonsterComponent::ApplyAllowTags(const FGameplayTagContainer& Tags)
{
	UAbilitySystemComponent* const ASC = GetASC();
	if (!ASC)
	{
		return;
	}
	ASC->RemoveLooseGameplayTags(GrantedAllowTags);
	GrantedAllowTags = Tags;
	ASC->AddLooseGameplayTags(GrantedAllowTags);
}

void UknightTutorialMonsterComponent::SetAllowedAttacks(FGameplayTagContainer AllowTags)
{
	ApplyAllowTags(AllowTags);
}

void UknightTutorialMonsterComponent::AllowAllAttacks()
{
	ApplyAllowTags(AttackAllowTags);
}

bool UknightTutorialMonsterComponent::ForceAttack(TSubclassOf<UGameplayAbility> Attack)
{
	UAbilitySystemComponent* const ASC = GetASC();
	const AknightMonsterCharacterBase* const Monster = GetMonster();
	if (!ASC || !Attack || !Monster || Monster->IsDead())
	{
		return false;
	}
	// 자유 AI가 고른 공격이 진행 중이면 끊고 지정한 공격을 쓴다(실패 시 같은 공격 반복).
	const FGameplayTagContainer AttackTags(knightGameplayTags::Ability_Attack);
	ASC->CancelAbilities(&AttackTags);
	const bool bActivated = ASC->TryActivateAbilityByClass(Attack);
	UE_LOG(LogknightAI, Log, TEXT("%s: tutorial force attack %s -> %d"), *Monster->GetName(), *GetNameSafe(Attack), bActivated ? 1 : 0);
	return bActivated;
}

void UknightTutorialMonsterComponent::EnterRage()
{
	UAbilitySystemComponent* const ASC = GetASC();
	if (!ASC || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		return;
	}
	bool bFound = false;
	const float MaxRage = ASC->GetGameplayAttributeValue(UknightMonsterAttributeSet::GetMaxRageAttribute(), bFound);
	const float Rage = ASC->GetGameplayAttributeValue(UknightMonsterAttributeSet::GetRageAttribute(), bFound);
	// Rage가 가득 차면 몬스터가 반응(다운 등)이 끝나기를 기다렸다가 분노 효과를 건다(AknightMonsterCharacterBase::HandleRageMaxed).
	ApplyAttributeDelta(ASC, UknightMonsterAttributeSet::GetRageAttribute(), FMath::Max(MaxRage - Rage, 1.f), GetOwner());
}

void UknightTutorialMonsterComponent::Freeze()
{
	AActor* const Owner = GetOwner();
	if (bFrozen || !Owner)
	{
		return;
	}
	bFrozen = true;
	// 히트스톱 중(1보다 훨씬 작음)에 멈췄으면 풀 때 1로 돌아간다.
	FrozenRestoreDilation = Owner->CustomTimeDilation > 0.5f ? Owner->CustomTimeDilation : 1.f;
	Owner->CustomTimeDilation = 0.f;
	if (AAIController* const Controller = GetMonster() ? Cast<AAIController>(GetMonster()->GetController()) : nullptr)
	{
		Controller->StopMovement();
		if (UBrainComponent* const Brain = Controller->GetBrainComponent())
		{
			Brain->PauseLogic(TutorialFreezeReason.ToString());
		}
	}
}

void UknightTutorialMonsterComponent::Resume()
{
	AActor* const Owner = GetOwner();
	if (!bFrozen || !Owner)
	{
		return;
	}
	bFrozen = false;
	Owner->CustomTimeDilation = FrozenRestoreDilation;
	SetAIEnabled(bAIEnabled);
}

void UknightTutorialMonsterComponent::SetLastStandEnabled(bool bEnabled)
{
	bLastStandConfigured = true;
	bLastStand = bEnabled;
	if (UAbilitySystemComponent* const ASC = GetASC())
	{
		ASC->SetLooseGameplayTagCount(knightTutorialMonsterTags::State_Monster_LastStand, bEnabled ? 1 : 0);
	}
}

// ---- 이벤트 ----

void UknightTutorialMonsterComponent::NotifyPausePoint(FName Point)
{
	OnPausePoint.Broadcast(CurrentAttackClass, Point);
}

void UknightTutorialMonsterComponent::HandleAbilityActivated(UGameplayAbility* Ability)
{
	// 이동 행동(Ability.Move: 둘레 걷기 등)도 Ability.Attack을 가지지만 공격이 아니다. 휴식·수업 판정에 넣지 않는다.
	if (!Ability || !Ability->GetAssetTags().HasTag(knightGameplayTags::Ability_Attack) || Ability->GetAssetTags().HasTag(knightGameplayTags::Ability_Move))
	{
		return;
	}
	CurrentAttack = Ability;
	CurrentAttackClass = Ability->GetClass();
	bCurrentAttackParried = false;
	OnAttackStarted.Broadcast(CurrentAttackClass);
}

void UknightTutorialMonsterComponent::HandleAbilityEnded(const FAbilityEndedData& Data)
{
	if (!Data.AbilityThatEnded || Data.AbilityThatEnded != CurrentAttack.Get())
	{
		return;
	}
	const TSubclassOf<UGameplayAbility> Ended = CurrentAttackClass;
	const bool bParried = bCurrentAttackParried;
	CurrentAttack.Reset();
	CurrentAttackClass = nullptr;
	bCurrentAttackParried = false;
	if (!Data.bWasCancelled && !bParried)
	{
		StartAttackRest();
	}
	OnAttackEnded.Broadcast(Ended, bParried);
}

void UknightTutorialMonsterComponent::StartAttackRest()
{
	if (bGuidedPractice || !bAIEnabled || bFinishing)
	{
		return;
	}
	const AknightMonsterCharacterBase* const Monster = GetMonster();
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	UAbilitySystemComponent* const ASC = GetASC();
	UWorld* const World = GetWorld();
	const AKnightTutorialGameMode* const TutorialMode = World ? World->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr;
	if (!TutorialMode || TutorialMode->GetLesson() != EKnightLesson::Battle || !Definition || !ASC || Monster->IsDead())
	{
		return;
	}
	const float RestTime = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Phase2)
		? Definition->Phase2AttackRestTime : Definition->AttackRestTime;
	if (RestTime <= 0.f)
	{
		return;
	}

	// Recover가 Hold 대신 회전이나 이동을 고르더라도 다음 공격은 같은 대기 시간이 지난 뒤에 시작한다.
	// 휴식 시간이 무작위(AttackRestTimeMax)면 최소값만 막는다. Knight Rest가 고른 나머지 시간은 StateTree가 기다린다.
	// 공격만 막고 쉬는 동안의 이동 행동(Ability.Move)은 막지 않는다(UknightGameplayAbility_MonsterAttack::CanActivateAbility).
	if (AttackRestASC.Get() != ASC)
	{
		ClearAttackRest();
		ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Monster_AttackRest, 1);
		AttackRestASC = ASC;
	}
	World->GetTimerManager().SetTimer(AttackRestTimer, this, &ThisClass::ClearAttackRest, RestTime, false);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: tutorial blocks attacks for %.2fs after attack end."), *Monster->GetName(), RestTime);
}

void UknightTutorialMonsterComponent::ClearAttackRest()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AttackRestTimer);
	}
	if (UAbilitySystemComponent* const ASC = AttackRestASC.Get())
	{
		ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Monster_AttackRest, 0);
		UE_LOG(LogknightAI, Verbose, TEXT("%s: tutorial clears the attack rest block."), *GetNameSafe(GetOwner()));
	}
	AttackRestASC.Reset();
}

void UknightTutorialMonsterComponent::HandleParried(const FGameplayEventData* Payload)
{
	bCurrentAttackParried = true;
	OnPerfectGuarded.Broadcast(CurrentAttackClass);
}

void UknightTutorialMonsterComponent::HandlePlayerDamaged(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldValue, float NewValue)
{
	AActor* const Owner = GetOwner();
	if (Owner && (Instigator == Owner || Causer == Owner))
	{
		OnPlayerHit.Broadcast(CurrentAttackClass);
	}
}

void UknightTutorialMonsterComponent::HandleKnockdownChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		OnGroggyStart.Broadcast();
	}
	else
	{
		OnGroggyEnd.Broadcast();
	}
}

void UknightTutorialMonsterComponent::HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		OnRageStart.Broadcast();
	}
}

void UknightTutorialMonsterComponent::SetBriefingInvulnerable(bool bInvulnerable)
{
	bBriefingInvulnerable = bInvulnerable;
	if (UAbilitySystemComponent* const ASC = GetASC())
	{
		if (bBriefingInvulnerable && !bAppliedBriefingInvulnerableTag)
		{
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
			bAppliedBriefingInvulnerableTag = true;
		}
		else if (!bBriefingInvulnerable && bAppliedBriefingInvulnerableTag)
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
			bAppliedBriefingInvulnerableTag = false;
		}
	}
}

void UknightTutorialMonsterComponent::PrepareForBriefing()
{
	bGuidedPractice = true;
	SetAIEnabled(false);
	SetAllowedAttacks({});
	SetLastStandEnabled(false);
	SetBriefingInvulnerable(true);
}

void UknightTutorialMonsterComponent::BeginGuidedPractice()
{
	bGuidedPractice = true;
	SetBriefingInvulnerable(false);
	SetAIEnabled(false);
	SetAllowedAttacks({});
	SetLastStandEnabled(true);
}

void UknightTutorialMonsterComponent::BeginFreePractice(bool bEnableLastStand)
{
	const bool bWasGuided = bGuidedPractice;
	bGuidedPractice = false;
	SetBriefingInvulnerable(false);
	SetLastStandEnabled(bEnableLastStand);
	AllowAllAttacks();
	if (bWasGuided)
	{
		// The tunnel cinematic has already played the first-encounter roar.
		if (auto* Monster = GetMonster()) Monster->MarkEntrancePresented();
	}
}

void UknightTutorialMonsterComponent::EngagePlayer(APawn& Player)
{
	if (auto* Monster = GetMonster(); Monster && !Monster->IsDead())
	{
		Monster->GetTargetingComponent()->NotifyPerceived(&Player, true);
		SetAIEnabled(true);
	}
}

void UknightTutorialMonsterComponent::NotifyResolvedDamage(const FGameplayEffectSpec& Spec, float Damage)
{
	if (!bLastStand || bFinishing || Damage <= 0.f) return;
	const bool bWasExhausted = bExhaustedForFinish;
	if (!bWasExhausted && !bGuidedPractice && HealthFloor > 0.f)
	{
		// 체력 감소와 OnDamaged(피격 움찔)는 이미 끝났다. 클램프로 막으면 체력이 그대로라 움찔이 빠진다.
		UAbilitySystemComponent* const ASC = GetASC();
		const float Floor = FMath::Min(HealthFloor, ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()));
		if (ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) < Floor)
		{
			ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), Floor);
		}
	}
	if (!bWasExhausted && !bGuidedPractice && GetASC()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) <= 0.f)
	{
		EnterExhausted();
	}
	const APawn* Player = Cast<APawn>(Spec.GetEffectContext().GetOriginalInstigator());
	if (!Player || !Player->IsPlayerControlled()) return;
	const UGameplayAbility* Ability = Spec.GetEffectContext().GetAbilityInstance_NotReplicated();
	if (!Ability) Ability = Spec.GetEffectContext().GetAbility();
	OnResolvedPlayerHit.Broadcast(Ability, Damage);
	if (bGuidedPractice)
	{
		// 가이드 중 HP가 1에 고정되면 다음 타격에서 NewHealth == OldHealth가 되어 OnDamaged(피격 움찔)가
		// 건너뛰어질 수 있다. 체력이 1 이하로 내려가면 최소 2(MaxHealth 이하)로 유지해 피격 반응을 보장한다.
		if (UAbilitySystemComponent* const ASC = GetASC())
		{
			const float MaxHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
			const float GuidedFloor = FMath::Min(MaxHealth, 2.f);
			const float Health = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			if (Health < GuidedFloor)
			{
				ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), GuidedFloor);
			}
		}
		return;
	}
	if (bWasExhausted && bAcceptFinisher && Ability && Ability->IsA<UknightGameplayAbility_WeaponSkill>() && (!FinishAbilityClass || Ability->IsA(FinishAbilityClass)))
	{
		bFinishing = true;
		TWeakObjectPtr<AActor> Killer = Spec.GetEffectContext().GetOriginalInstigator();
		GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Killer]() { Finish(Killer.Get()); }));
	}
}

void UknightTutorialMonsterComponent::EnterExhausted()
{
	UAbilitySystemComponent* const ASC = GetASC();
	const AknightMonsterCharacterBase* const Monster = GetMonster();
	if (bExhaustedForFinish || !ASC || !Monster)
	{
		return;
	}
	bExhaustedForFinish = true;
	const UknightMonsterDefinition* const Definition = Monster->GetMonsterDefinition();
	const TSubclassOf<UGameplayEffect> Effect = ExhaustEffectOverride ? ExhaustEffectOverride
		: (Definition ? Definition->ExhaustEffect : TSubclassOf<UGameplayEffect>());
	if (Effect)
	{
		SetAIEnabled(false);
		const FGameplayTagContainer Reactions(knightGameplayTags::Ability_HitReact);
		ASC->RemoveActiveGameplayEffectBySourceEffect(Effect, ASC);
		ASC->CancelAbilities(&Reactions);
		FGameplayEffectSpec Exhaust(Effect->GetDefaultObject<UGameplayEffect>(), ASC->MakeEffectContext(), 1.f);
		Exhaust.SetDuration(UGameplayEffect::INFINITE_DURATION, true);
		ASC->ApplyGameplayEffectSpecToSelf(Exhaust);
		// The exhaustion reaction is active. Later hits must not replace its down loop.
		ASC->BlockAbilitiesWithTags(Reactions);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: tutorial last stand -> exhausted (effect %s)."), *Monster->GetName(), *GetNameSafe(Effect));
	OnExhausted.Broadcast();
}

void UknightTutorialMonsterComponent::Finish(AActor* Killer)
{
	UAbilitySystemComponent* const ASC = GetASC();
	if (!ASC)
	{
		return;
	}
	ASC->UnBlockAbilitiesWithTags(FGameplayTagContainer(knightGameplayTags::Ability_HitReact));
	SetLastStandEnabled(false);
	bool bFound = false;
	const float Health = ASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetHealthAttribute(), bFound);
	ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetDamageAttribute(), Health + 1.f, Killer);
}

void UknightTutorialMonsterComponent::HandleDefeated(AknightMonsterCharacterBase* Monster, AActor* Killer)
{
	if (bFrozen)
	{
		Resume();
	}
	OnDied.Broadcast();
}
