#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "Raid/knightRaidGameMode.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

#include "GameplayEffect.h"
#include "GameplayEffectExtension.h"
#include "Engine/World.h"
#if !UE_BUILD_SHIPPING
#include "Cheats/KnightCheatSubsystem.h"
#endif
#include "GameFramework/Pawn.h"
#include "Raid/knightRaidGameState.h"

UknightCoreAttributeSet::UknightCoreAttributeSet()
{
	InitHealth(100.f);
	InitMaxHealth(100.f);
	InitPoise(100.f);
	InitMaxPoise(100.f);
	InitPoiseRecoveryRate(0.f);
	InitAttackPower(0.f);
	InitStaggerPower(1.f);
	InitDefense(0.f);
	InitGuardEfficiency(1.f);
	InitDamageTakenMultiplier(1.f);
	InitPoiseDamageTakenMultiplier(1.f);
	InitCriticalChance(0.f);
	InitCriticalDamageMultiplier(1.25f);
	InitDamage(0.f);
	InitPoiseDamage(0.f);
	InitHealing(0.f);
}

void UknightCoreAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	ClampAttribute(Attribute, NewValue);
}

void UknightCoreAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	ClampAttribute(Attribute, NewValue);
}

void UknightCoreAttributeSet::ClampAttribute(const FGameplayAttribute& Attribute, float& NewValue) const
{
	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxHealth());
	}
	else if (Attribute == GetPoiseAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxPoise());
	}
	else if (Attribute == GetMaxHealthAttribute() || Attribute == GetMaxPoiseAttribute())
	{
		NewValue = FMath::Max(NewValue, 1.f);
	}
	else if (Attribute == GetAttackPowerAttribute() || Attribute == GetDefenseAttribute())
	{
		NewValue = FMath::Max(NewValue, 0.f);
	}
	// 그로기 회복 속도·경직치·가드 효율·받는 피해/그로기 배율은 음수만 막는다.
	else if (Attribute == GetPoiseRecoveryRateAttribute() || Attribute == GetStaggerPowerAttribute()
		|| Attribute == GetGuardEfficiencyAttribute() || Attribute == GetDamageTakenMultiplierAttribute()
		|| Attribute == GetPoiseDamageTakenMultiplierAttribute())
	{
		NewValue = FMath::Max(NewValue, 0.f);
	}
	else if (Attribute == GetCriticalChanceAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, 1.f);
	}
	else if (Attribute == GetCriticalDamageMultiplierAttribute())
	{
		NewValue = FMath::Max(NewValue, 1.f);
	}
}

void UknightCoreAttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetMaxHealthAttribute())
	{
		AdjustForMaxChange(GetOwningAbilitySystemComponent(), GetHealthAttribute(), OldValue, NewValue, false);
	}
	else if (Attribute == GetMaxPoiseAttribute())
	{
		AdjustForMaxChange(GetOwningAbilitySystemComponent(), GetPoiseAttribute(), OldValue, NewValue, false);
	}
	// 값이 다시 0보다 커지면 해당 임계 이벤트를 다시 발생할 수 있게 한다 (부활, Poise 회복).
	else if (Attribute == GetHealthAttribute() && NewValue > 0.f)
	{
		bOutOfHealth = false;
	}
	else if (Attribute == GetPoiseAttribute() && NewValue > 0.f)
	{
		bPoiseBroken = false;
	}
}

namespace
{
	/** 토벌이 확정된 뒤(처치 연출, 결과 화면, 귀환)에는 플레이어 기체가 피해를 받지 않는다. 남은 장판이나 결정 폭발이 끝난 승리를 실패로 뒤집지 않게 한다. */
	bool IsRaidWonFor(const AActor* Owner)
	{
		const AknightRaidGameMode* IntroRaid = Owner && Owner->GetWorld() ? Owner->GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
		if (IntroRaid && (IntroRaid->IsBossEntranceBlocking() || IntroRaid->IsEntrancePendingFor(Owner))) return true;
		const APawn* const Pawn = Cast<APawn>(Owner);
		const UWorld* const World = Pawn && Pawn->IsPlayerControlled() ? Pawn->GetWorld() : nullptr;
		const AknightRaidGameState* const Raid = World ? World->GetGameState<AknightRaidGameState>() : nullptr;
		const EknightRaidPhase Phase = Raid ? Raid->GetRaidPhase() : EknightRaidPhase::None;
		// A tutorial victory is presented while its reward snapshot is being saved.
		return Phase == EknightRaidPhase::Success || Phase == EknightRaidPhase::Returning
			|| (Raid && Raid->GetFinishStage() != EknightRaidFinishStage::None);
	}
}

void UknightCoreAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	const FGameplayEffectContextHandle& Context = Data.EffectSpec.GetEffectContext();
	AActor* const Instigator = Context.GetOriginalInstigator();
	AActor* const Causer = Context.GetEffectCauser();

	if (Data.EvaluatedData.Attribute == GetDamageAttribute())
	{
		float LocalDamage = GetDamage();
		SetDamage(0.f);
		// 남은 체력이 적을수록 약해지는 화상(잔열 화염지대 등): 피해 x Lerp(MinHealthScale, 1, 남은 체력 비율).
		if (const UknightGameplayEffect_Burn* const ScaledBurn = Cast<UknightGameplayEffect_Burn>(Data.EffectSpec.Def);
			ScaledBurn && ScaledBurn->bScaleByRemainingHealth && GetMaxHealth() > 0.f)
		{
			LocalDamage *= FMath::Lerp(ScaledBurn->MinHealthScale, 1.f, FMath::Clamp(GetHealth() / GetMaxHealth(), 0.f, 1.f));
		}
		if (LocalDamage > 0.f && !IsRaidWonFor(GetOwningActor()))
		{
			RecordHit();
#if !UE_BUILD_SHIPPING
			const UWorld* const World = GetWorld();
			const UKnightCheatSubsystem* const Cheats = World && World->GetGameInstance()
				? World->GetGameInstance()->GetSubsystem<UKnightCheatSubsystem>() : nullptr;
			if (Cheats && Cheats->IsPlayerInvulnerable(GetOwningActor())) return;
#endif
			const float OldHealth = GetHealth();
			// 튜토리얼 몬스터: 탈진한 뒤 정해진 마무리로만 쓰러진다(UknightTutorialMonsterComponent).
			const UAbilitySystemComponent* const OwnerASC = GetOwningAbilitySystemComponent();
			auto* Tutorial = OwnerASC && OwnerASC->HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand)
				? GetOwningActor()->FindComponentByClass<UknightTutorialMonsterComponent>() : nullptr;
			// 죽이지 않는 화상(잔열 화염지대 등): 체력 1에서 멈춘다.
			const UknightGameplayEffect_Burn* const Burn = Cast<UknightGameplayEffect_Burn>(Data.EffectSpec.Def);
			const bool bNonLethal = (Tutorial && Tutorial->IsGuidedPractice()) || (Burn && Burn->bNonLethal);
			const float MinHealth = bNonLethal ? FMath::Min(1.f, OldHealth) : 0.f;
			SetHealth(FMath::Clamp(OldHealth - LocalDamage, MinHealth, GetMaxHealth()));
			const float NewHealth = GetHealth();
			if (NewHealth < OldHealth)
			{
				LastHitDamage = LocalDamage;
				OnDamaged.Broadcast(Instigator, Causer, &Data.EffectSpec, OldHealth - NewHealth, OldHealth, NewHealth);
			}
			if (Tutorial)
			{
				Tutorial->NotifyResolvedDamage(Data.EffectSpec, LocalDamage);
			}
			else if (NewHealth <= 0.f && !bOutOfHealth)
			{
				bOutOfHealth = true;
				OnOutOfHealth.Broadcast(Instigator, Causer, &Data.EffectSpec, LocalDamage, OldHealth, NewHealth);
			}
		}
	}
	else if (Data.EvaluatedData.Attribute == GetPoiseDamageAttribute())
	{
		const float LocalPoiseDamage = GetPoiseDamage();
		SetPoiseDamage(0.f);
		// 같은 타격의 피해로 이미 죽었으면 자세 붕괴(경직·그로기)를 만들지 않는다. 사망이 먼저다.
		if (LocalPoiseDamage > 0.f && !bOutOfHealth && GetHealth() > 0.f && !IsRaidWonFor(GetOwningActor()))
		{
			RecordHit();
			const float OldPoise = GetPoise();
			SetPoise(FMath::Clamp(OldPoise - LocalPoiseDamage, 0.f, GetMaxPoise()));
			if (GetPoise() <= 0.f && !bPoiseBroken)
			{
				bPoiseBroken = true;
				OnPoiseBroken.Broadcast(Instigator, Causer, &Data.EffectSpec, LocalPoiseDamage, OldPoise, GetPoise());
			}
		}
	}
	else if (Data.EvaluatedData.Attribute == GetHealingAttribute())
	{
		const float LocalHealing = GetHealing();
		SetHealing(0.f);
		if (LocalHealing > 0.f && !bOutOfHealth && !(GetHealth() <= 0.f &&
			GetOwningAbilitySystemComponent()->HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand)))
		{
			SetHealth(FMath::Clamp(GetHealth() + LocalHealing, 0.f, GetMaxHealth()));
		}
	}
}

void UknightCoreAttributeSet::RecordHit()
{
	if (const UWorld* const World = GetWorld())
	{
		LastHitTime = World->GetTimeSeconds();
	}
}
