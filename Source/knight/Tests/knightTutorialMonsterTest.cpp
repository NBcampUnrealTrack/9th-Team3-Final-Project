// 튜토리얼 몬스터 가이드 구간 피격·무사망 보호 및 자유전투 탈진/마무리 자동화 테스트 (#852)
//
// 실행 방법:
//   Automation RunTests Knight.Tutorial.Monster

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Attributes/knightMonsterAttributeSet.h"
#include "AbilitySystem/Executions/knightDamageExecution.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FTutorialMonsterFixture
	{
		UWorld* World = nullptr;
		APlayerController* PC = nullptr;
		APawn* PlayerPawn = nullptr;
		AknightMonsterCharacterBase* Monster = nullptr;
		UknightTutorialMonsterComponent* Tutorial = nullptr;
		UAbilitySystemComponent* MonsterASC = nullptr;
		const UknightCoreAttributeSet* CoreSet = nullptr;
		const UknightMonsterAttributeSet* MonsterSet = nullptr;
		UGameplayEffect* DamageEffect = nullptr;

		bool Setup(FAutomationTestBase& Test)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!Test.TestNotNull(TEXT("Transient world created"), World))
			{
				return false;
			}
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			PC = World->SpawnActor<APlayerController>(SpawnParams);
			APlayerState* const PS = World->SpawnActor<APlayerState>(SpawnParams);
			PlayerPawn = World->SpawnActor<APawn>(SpawnParams);
			if (!Test.TestNotNull(TEXT("Test PlayerController spawned"), PC)
				|| !Test.TestNotNull(TEXT("Test PlayerState spawned"), PS)
				|| !Test.TestNotNull(TEXT("Test PlayerPawn spawned"), PlayerPawn))
			{
				return false;
			}
			PC->PlayerState = PS;
			PC->SetPawn(PlayerPawn);
			PlayerPawn->SetPlayerState(PS);
			PlayerPawn->PossessedBy(PC);
			if (!Test.TestTrue(TEXT("Test PlayerPawn is player-controlled"), PlayerPawn->IsPlayerControlled()))
			{
				return false;
			}

			UClass* const MinotaurClass = LoadClass<AknightMonsterCharacterBase>(
				nullptr, TEXT("/Game/Knight/Creatures/Minotaur/BP_Minotaur.BP_Minotaur_C"));
			if (!Test.TestNotNull(TEXT("BP_Minotaur class loaded"), MinotaurClass))
			{
				return false;
			}
			Monster = World->SpawnActor<AknightMonsterCharacterBase>(MinotaurClass, FVector(0.f, 0.f, 500.f), FRotator::ZeroRotator, SpawnParams);
			if (!Test.TestNotNull(TEXT("BP_Minotaur spawned"), Monster))
			{
				return false;
			}
			if (!Monster->HasActorBegunPlay())
			{
				Monster->DispatchBeginPlay();
			}
			Tutorial = Monster->FindComponentByClass<UknightTutorialMonsterComponent>();
			MonsterASC = Monster->GetAbilitySystemComponent();
			CoreSet = MonsterASC ? MonsterASC->GetSet<UknightCoreAttributeSet>() : nullptr;
			MonsterSet = MonsterASC ? MonsterASC->GetSet<UknightMonsterAttributeSet>() : nullptr;
			if (!Test.TestNotNull(TEXT("UknightTutorialMonsterComponent present"), Tutorial)
				|| !Test.TestNotNull(TEXT("Monster ASC present"), MonsterASC)
				|| !Test.TestNotNull(TEXT("Monster CoreAttributeSet present"), CoreSet)
				|| !Test.TestNotNull(TEXT("Monster AttributeSet present"), MonsterSet))
			{
				return false;
			}

			// First tick binds UknightTutorialMonsterComponent to the monster ASC.
			static_cast<UActorComponent*>(Tutorial)->TickComponent(0.016f, LEVELTICK_All, nullptr);

			DamageEffect = NewObject<UGameplayEffect>(World, TEXT("GE_TestTutorialDamage"));
			DamageEffect->DurationPolicy = EGameplayEffectDurationType::Instant;
			FGameplayEffectExecutionDefinition& Exec = DamageEffect->Executions.AddDefaulted_GetRef();
			Exec.CalculationClass = UknightDamageExecution::StaticClass();
			return true;
		}

		void ApplyPlayerHit(float RawDamage, const UGameplayAbility* Ability) const
		{
			FGameplayEffectContextHandle Context = MonsterASC->MakeEffectContext();
			Context.AddInstigator(PlayerPawn, PlayerPawn);
			if (Ability)
			{
				Context.SetAbility(Ability);
			}
			FGameplayEffectSpec Spec(DamageEffect, Context, 1.f);
			Spec.SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage, RawDamage);
			Spec.SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_MotionValue, 0.f);
			Spec.SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, 0.f);
			MonsterASC->ApplyGameplayEffectSpecToSelf(Spec);
		}

		~FTutorialMonsterFixture()
		{
			if (World)
			{
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightTutorialGuidedPracticeProtectionTest, "Knight.Tutorial.Monster.GuidedPracticeProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightTutorialGuidedPracticeProtectionTest::RunTest(const FString& Parameters)
{
	FTutorialMonsterFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	int32 ResolvedHits = 0;
	int32 DamagedCallbacks = 0;
	const UGameplayAbility* LastResolvedAbility = nullptr;
	F.Tutorial->OnResolvedPlayerHit.AddLambda([&](const UGameplayAbility* Ability, float Damage)
	{
		if (Damage > 0.f)
		{
			++ResolvedHits;
			LastResolvedAbility = Ability;
		}
	});
	F.CoreSet->OnDamaged.AddLambda([&](AActor*, AActor*, const FGameplayEffectSpec*, float, float, float)
	{
		++DamagedCallbacks;
	});

	const float MaxHealth = F.CoreSet->GetMaxHealth();
	TestTrue(TEXT("Minotaur MaxHealth > 2"), MaxHealth > 2.f);

	// 1. Briefing phase: idempotent tag management, invulnerable, no LastStand, player hits are ignored.
	F.Tutorial->PrepareForBriefing();
	F.Tutorial->PrepareForBriefing();
	TestTrue(TEXT("Briefing sets guided practice"), F.Tutorial->IsGuidedPractice());
	TestTrue(TEXT("Briefing sets invulnerable"), F.Tutorial->IsBriefingInvulnerable());
	TestFalse(TEXT("Briefing disables LastStand"), F.Tutorial->IsLastStandEnabled());
	TestEqual(TEXT("Repeated PrepareForBriefing grants State_Invulnerable once"),
		F.MonsterASC->GetTagCount(knightGameplayTags::State_Invulnerable), 1);
	TestFalse(TEXT("Briefing removes State_Monster_LastStand"), F.MonsterASC->HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand));

	const UGameplayAbility* const HeavyCDO = GetDefault<UknightGameplayAbility_HeavyAttack>();
	F.ApplyPlayerHit(MaxHealth * 0.5f, HeavyCDO);
	TestEqual(TEXT("Briefing blocks damage"), F.CoreSet->GetHealth(), MaxHealth, 0.01f);
	TestEqual(TEXT("Briefing does not broadcast OnResolvedPlayerHit"), ResolvedHits, 0);
	TestEqual(TEXT("Briefing does not broadcast OnDamaged"), DamagedCallbacks, 0);

	// 2. Guided combat phase: invulnerable cleared, LastStand enabled, hits resolve without death/exhaustion/auto-enrage.
	F.Tutorial->BeginGuidedPractice();
	F.Tutorial->PrepareForBriefing();
	F.Tutorial->BeginGuidedPractice();
	TestTrue(TEXT("Guided combat keeps IsGuidedPractice"), F.Tutorial->IsGuidedPractice());
	TestFalse(TEXT("Guided combat clears briefing invulnerability"), F.Tutorial->IsBriefingInvulnerable());
	TestTrue(TEXT("Guided combat enables LastStand"), F.Tutorial->IsLastStandEnabled());
	TestEqual(TEXT("Guided combat removes State_Invulnerable cleanly"),
		F.MonsterASC->GetTagCount(knightGameplayTags::State_Invulnerable), 0);
	TestTrue(TEXT("Guided combat grants State_Monster_LastStand"), F.MonsterASC->HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand));

	// Deal repeated oversized hits (simulating counter + 4-hit light combo + charged heavy) well beyond MaxHealth.
	constexpr int32 HitCount = 6;
	for (int32 Index = 0; Index < HitCount; ++Index)
	{
		F.ApplyPlayerHit(MaxHealth * 2.f, HeavyCDO);
		TestTrue(FString::Printf(TEXT("Guided hit %d keeps HP >= 1"), Index + 1), F.CoreSet->GetHealth() >= 1.f);
		TestFalse(FString::Printf(TEXT("Guided hit %d does not kill monster"), Index + 1), F.Monster->IsDead());
		TestFalse(FString::Printf(TEXT("Guided hit %d does not trigger premature exhaustion"), Index + 1), F.Tutorial->IsExhaustedForFinish());
	}

	TestEqual(TEXT("Every guided hit broadcasts OnResolvedPlayerHit"), ResolvedHits, HitCount);
	TestEqual(TEXT("Last resolved ability matches caller"), LastResolvedAbility, HeavyCDO);
	TestEqual(TEXT("Every guided hit triggers OnDamaged for hit flinch"), DamagedCallbacks, HitCount);
	TestEqual(TEXT("Guided combat blocks damage-driven rage accumulation"), F.MonsterSet->GetRage(), 0.f, 0.001f);
	TestFalse(TEXT("Guided combat does not auto-enrage from damage"), F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged));

	// 3. Explicit EnterRage() must still succeed during guided practice.
	F.Tutorial->EnterRage();
	TestTrue(TEXT("Explicit EnterRage still enrages during guided practice"),
		F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightTutorialFreePracticeLastStandTest, "Knight.Tutorial.Monster.FreePracticeLastStand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightTutorialFreePracticeLastStandTest::RunTest(const FString& Parameters)
{
	// Case A: BeginFreePractice(true) -> LastStand -> Exhausted -> only FinishAbilityClass kills.
	{
		FTutorialMonsterFixture F;
		if (!F.Setup(*this))
		{
			return false;
		}

		F.Tutorial->PrepareForBriefing();
		F.Tutorial->BeginGuidedPractice();
		F.Tutorial->BeginFreePractice(/*bEnableLastStand=*/true);

		TestFalse(TEXT("Free practice clears IsGuidedPractice"), F.Tutorial->IsGuidedPractice());
		TestFalse(TEXT("Free practice clears invulnerability"), F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable));
		TestTrue(TEXT("Free practice(true) enables LastStand"), F.Tutorial->IsLastStandEnabled());
		TestTrue(TEXT("Free practice(true) grants State_Monster_LastStand"), F.MonsterASC->HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand));

		const float MaxHealth = F.CoreSet->GetMaxHealth();
		F.MonsterASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), MaxHealth * 0.5f);

		const UGameplayAbility* const HeavyCDO = GetDefault<UknightGameplayAbility_HeavyAttack>();
		const UGameplayAbility* const WeaponSkillCDO = GetDefault<UknightGameplayAbility_WeaponSkill>();

		// Lethal non-finisher hit drops HP to zero and enters Exhausted.
		F.ApplyPlayerHit(MaxHealth * 5.f, HeavyCDO);
		TestEqual(TEXT("Free practice LastStand shows zero HP"), F.CoreSet->GetHealth(), 0.f, 0.01f);
		TestFalse(TEXT("Monster stays alive upon entering exhaustion"), F.Monster->IsDead());
		TestTrue(TEXT("Zero HP in free practice enters Exhausted"), F.Tutorial->IsExhaustedForFinish());

		F.ApplyPlayerHit(MaxHealth, WeaponSkillCDO);
		TestFalse(TEXT("Skill before the guide closes cannot finish"), F.Tutorial->HasConfirmedFinisher());
		F.Tutorial->AllowFinishingHit();

		// Another non-finisher hit while exhausted does NOT finish the monster.
		F.ApplyPlayerHit(MaxHealth * 5.f, HeavyCDO);
		++GFrameCounter;
		F.World->GetTimerManager().Tick(0.05f);
		TestFalse(TEXT("Non-finisher hit does not confirm finisher"), F.Tutorial->HasConfirmedFinisher());
		TestFalse(TEXT("Monster survives non-finisher hit while exhausted"), F.Monster->IsDead());

		// WeaponSkill hit confirms finisher and defeats the monster on next tick.
		F.ApplyPlayerHit(MaxHealth * 2.f, WeaponSkillCDO);
		TestTrue(TEXT("WeaponSkill hit confirms finisher"), F.Tutorial->HasConfirmedFinisher());
		++GFrameCounter;
		F.World->GetTimerManager().Tick(0.05f);
		TestTrue(TEXT("Monster is defeated after confirmed finisher"), F.Monster->IsDead());
	}

	// Case B: Default BeginFreePractice() preserves legacy non-LastStand kill path.
	{
		FTutorialMonsterFixture F;
		if (!F.Setup(*this))
		{
			return false;
		}

		// External State_Invulnerable tag must not be wiped when briefing invulnerability was not active.
		F.MonsterASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		F.Tutorial->BeginFreePractice();
		TestEqual(TEXT("BeginFreePractice preserves unrelated State_Invulnerable tag"),
			F.MonsterASC->GetTagCount(knightGameplayTags::State_Invulnerable), 1);
		F.MonsterASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);

		F.Tutorial->PrepareForBriefing();
		F.Tutorial->BeginFreePractice();

		TestFalse(TEXT("Default BeginFreePractice leaves LastStand off"), F.Tutorial->IsLastStandEnabled());
		TestFalse(TEXT("Default BeginFreePractice removes State_Monster_LastStand"), F.MonsterASC->HasMatchingGameplayTag(knightTutorialMonsterTags::State_Monster_LastStand));
		TestEqual(TEXT("Default BeginFreePractice clears briefing State_Invulnerable"),
			F.MonsterASC->GetTagCount(knightGameplayTags::State_Invulnerable), 0);

		const float MaxHealth = F.CoreSet->GetMaxHealth();
		const UGameplayAbility* const HeavyCDO = GetDefault<UknightGameplayAbility_HeavyAttack>();
		F.ApplyPlayerHit(MaxHealth * 5.f, HeavyCDO);
		TestEqual(TEXT("Default free practice lethal hit drops HP to 0"), F.CoreSet->GetHealth(), 0.f, 0.01f);
		TestTrue(TEXT("Default free practice lethal hit defeats monster immediately"), F.Monster->IsDead());
		TestFalse(TEXT("Default free practice does not enter Exhausted"), F.Tutorial->IsExhaustedForFinish());
	}

	// Case C: a lesson health floor keeps the trainer up, still reports each hit, and lets go when cleared.
	{
		FTutorialMonsterFixture F;
		if (!F.Setup(*this))
		{
			return false;
		}
		int32 DamagedCallbacks = 0;
		F.CoreSet->OnDamaged.AddLambda([&](AActor*, AActor*, const FGameplayEffectSpec*, float, float, float) { ++DamagedCallbacks; });

		F.Tutorial->PrepareForBriefing();
		F.Tutorial->BeginFreePractice(/*bEnableLastStand=*/true);
		const float MaxHealth = F.CoreSet->GetMaxHealth();
		const float Floor = MaxHealth * 0.1f;
		F.Tutorial->SetHealthFloor(Floor);
		const UGameplayAbility* const HeavyCDO = GetDefault<UknightGameplayAbility_HeavyAttack>();

		for (int32 Index = 0; Index < 3; ++Index)
		{
			F.ApplyPlayerHit(MaxHealth * 2.f, HeavyCDO);
			TestEqual(FString::Printf(TEXT("Floor hit %d restores HP to the floor"), Index + 1), F.CoreSet->GetHealth(), Floor, 0.01f);
			TestFalse(FString::Printf(TEXT("Floor hit %d does not exhaust"), Index + 1), F.Tutorial->IsExhaustedForFinish());
		}
		TestEqual(TEXT("Every floor hit still broadcasts OnDamaged"), DamagedCallbacks, 3);

		F.Tutorial->SetHealthFloor(0.f);
		F.ApplyPlayerHit(MaxHealth * 2.f, HeavyCDO);
		TestTrue(TEXT("Lethal hit after clearing the floor exhausts"), F.Tutorial->IsExhaustedForFinish());
		TestFalse(TEXT("Monster stays alive after the floor is cleared"), F.Monster->IsDead());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
