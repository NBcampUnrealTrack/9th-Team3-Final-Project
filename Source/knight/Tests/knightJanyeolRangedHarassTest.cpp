// 잔열 원거리 견제 공용 쿨타임·BackSpike 최소 거리 연동·옆구르기 선딜 자동화 테스트
//
// 실행 방법:
//   Automation RunTests Knight.Monster.Janyeol.RangedHarassCooldown
//   Automation RunTests Knight.Monster.Janyeol.SideRollWindup

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "BrainComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"

namespace
{
	const TCHAR* const JanyeolAbilityRoot = TEXT("/Game/Knight/Creatures/Janyeol/Abilities/");

	UClass* LoadJanyeolAbility(const TCHAR* Name)
	{
		return LoadClass<UknightGameplayAbility_MonsterAttack>(nullptr, *FString::Printf(TEXT("%s%s.%s_C"), JanyeolAbilityRoot, Name, Name));
	}

	const FGameplayAbilitySpec* FindSpec(const UAbilitySystemComponent& ASC, const UClass* AbilityClass)
	{
		for (const FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
		{
			if (Spec.Ability && Spec.Ability->GetClass() == AbilityClass)
			{
				return &Spec;
			}
		}
		return nullptr;
	}

	const UknightGameplayAbility_MonsterAttack* GetAttack(const FGameplayAbilitySpec* Spec)
	{
		return Spec ? Cast<UknightGameplayAbility_MonsterAttack>(Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get()) : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightJanyeolRangedHarassCooldownTest, "Knight.Monster.Janyeol.RangedHarassCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightJanyeolRangedHarassCooldownTest::RunTest(const FString& Parameters)
{
	// 1. 대상 판정: 정면 원거리 공격은 공용 쿨타임에 들어가고, 옆·뒤 전용 꼬리 공격은 빠진다.
	for (const TCHAR* const Name : { TEXT("GA_Janyeol_Breath"), TEXT("GA_Janyeol_Breath_P2"), TEXT("GA_Janyeol_BodyDrop"),
		TEXT("GA_Janyeol_BackSpike"), TEXT("GA_Janyeol_Charge"), TEXT("GA_Janyeol_JumpRush") })
	{
		UClass* const Class = LoadJanyeolAbility(Name);
		if (TestNotNull(FString::Printf(TEXT("%s 로드"), Name), Class))
		{
			TestTrue(FString::Printf(TEXT("%s는 공용 쿨타임 대상"), Name), GetDefault<UknightGameplayAbility_MonsterAttack>(Class)->UsesRangedHarassCooldown());
		}
	}
	for (const TCHAR* const Name : { TEXT("GA_Janyeol_TurnSwipe"), TEXT("GA_Janyeol_TurnSwipe_P2") })
	{
		UClass* const Class = LoadJanyeolAbility(Name);
		if (TestNotNull(FString::Printf(TEXT("%s 로드"), Name), Class))
		{
			TestFalse(FString::Printf(TEXT("%s는 공용 쿨타임 대상 아님"), Name), GetDefault<UknightGameplayAbility_MonsterAttack>(Class)->UsesRangedHarassCooldown());
		}
	}

	UClass* const BreathClass = LoadJanyeolAbility(TEXT("GA_Janyeol_Breath"));
	UClass* const BreathP2Class = LoadJanyeolAbility(TEXT("GA_Janyeol_Breath_P2"));
	UClass* const TurnSwipeClass = LoadJanyeolAbility(TEXT("GA_Janyeol_TurnSwipe"));
	UClass* const BackStepClass = LoadJanyeolAbility(TEXT("GA_Janyeol_BackStep"));
	UClass* const JanyeolClass = LoadClass<AknightMonsterCharacterBase>(nullptr, TEXT("/Game/Knight/Creatures/Janyeol/BP_Janyeol.BP_Janyeol_C"));
	UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	if (!TestNotNull(TEXT("GA_Janyeol_Breath 로드"), BreathClass) || !TestNotNull(TEXT("GA_Janyeol_Breath_P2 로드"), BreathP2Class)
		|| !TestNotNull(TEXT("GA_Janyeol_TurnSwipe 로드"), TurnSwipeClass) || !TestNotNull(TEXT("GA_Janyeol_BackStep 로드"), BackStepClass)
		|| !TestNotNull(TEXT("BP_Janyeol 로드"), JanyeolClass) || !TestNotNull(TEXT("BP_Knight 로드"), KnightClass))
	{
		return false;
	}

	// 2. 데이터 값
	TestEqual(TEXT("GA_Janyeol_Breath MinRange == 533"), GetDefault<UknightGameplayAbility_MonsterAttack>(BreathClass)->GetSelection().MinRange, 533.f, 0.01f);
	TestEqual(TEXT("GA_Janyeol_Breath_P2 MinRange == 533"), GetDefault<UknightGameplayAbility_MonsterAttack>(BreathP2Class)->GetSelection().MinRange, 533.f, 0.01f);
	for (const TCHAR* const Name : { TEXT("GA_Janyeol_Breath"), TEXT("GA_Janyeol_Breath_P2"), TEXT("GA_Janyeol_BackSpike") })
	{
		if (UClass* const Class = LoadJanyeolAbility(Name))
		{
			TestEqual(FString::Printf(TEXT("%s Cooldown == 30"), Name), GetDefault<UknightGameplayAbility_MonsterAttack>(Class)->GetSelection().Cooldown, 30.f, 0.01f);
		}
	}

	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("테스트 월드 생성"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AknightMonsterCharacterBase* const Janyeol = World->SpawnActor<AknightMonsterCharacterBase>(JanyeolClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	AknightCharacter* const Target = World->SpawnActor<AknightCharacter>(KnightClass, FVector(1200.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f), Spawn);
	if (!TestNotNull(TEXT("잔열 스폰"), Janyeol) || !TestNotNull(TEXT("타깃 나이트 스폰"), Target))
	{
		return false;
	}
	if (!Janyeol->HasActorBegunPlay())
	{
		Janyeol->DispatchBeginPlay();
	}
	if (AAIController* const AI = Cast<AAIController>(Janyeol->GetController()))
	{
		if (UBrainComponent* const Brain = AI->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("RangedHarassCooldownTest"));
		}
	}

	const UknightMonsterDefinition* const Def = Janyeol->GetMonsterDefinition();
	if (!TestNotNull(TEXT("DA_Janyeol 연결"), Def))
	{
		return false;
	}
	TestEqual(TEXT("DA_Janyeol RangedHarassCooldown == 12"), Def->RangedHarassCooldown, 12.f, 0.01f);
	TestEqual(TEXT("DA_Janyeol RangedMinDistance == 533"), Def->RangedMinDistance, 533.f, 0.01f);
	const float Cooldown = Def->RangedHarassCooldown;

	UAbilitySystemComponent* const ASC = Janyeol->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("잔열 ASC 존재"), ASC))
	{
		return false;
	}
	ASC->CancelAbilities();
	Janyeol->MarkEntrancePresented();

	const FGameplayAbilitySpec* const BreathSpec = FindSpec(*ASC, BreathClass);
	const UknightGameplayAbility_MonsterAttack* const Breath = GetAttack(BreathSpec);
	// TurnSwipe는 시작할 때 부여되지 않을 수 있다(페이즈별 부여). 판정은 Context만 보므로 CDO로 본다.
	const UknightGameplayAbility_MonsterAttack* const TurnSwipe = GetDefault<UknightGameplayAbility_MonsterAttack>(TurnSwipeClass);
	const UknightGameplayAbility_MonsterAttack* const BackStep = GetAttack(FindSpec(*ASC, BackStepClass));
	if (!TestNotNull(TEXT("Breath 부여"), Breath) || !TestNotNull(TEXT("TurnSwipe 부여"), TurnSwipe) || !TestNotNull(TEXT("BackStep 부여"), BackStep))
	{
		return false;
	}

	// 연계 결과가 공용 쿨타임 대상 공격인가. 무효 핸들이거나 다른 행동이면 false.
	auto FollowUpIsHarass = [ASC](const FGameplayAbilitySpecHandle Handle)
	{
		const FGameplayAbilitySpec* const Spec = Handle.IsValid() ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
		const UknightGameplayAbility_MonsterAttack* const Attack = GetAttack(Spec);
		return Attack && Attack->UsesRangedHarassCooldown();
	};

	// 3. 쿨타임 전: 1200cm 정면에서 브레스를 고를 수 있고, 물러나기 연계로도 나온다.
	const double Start = 100.0;
	World->TimeSeconds = Start;
	{
		const FknightMonsterAttackContext Context = FknightMonsterAttackContext::Make(Janyeol, Target);
		TestFalse(TEXT("쿨타임 전 bRangedHarassOnCooldown == false"), Context.bRangedHarassOnCooldown);
		TestTrue(TEXT("쿨타임 전 1200cm Breath 가중치 > 0"), Breath->GetSelectionWeight(Context) > 0.f);
		TestTrue(TEXT("쿨타임 전 BackStep 연계로 원거리 견제가 나옴"), FollowUpIsHarass(BackStep->PickFollowUp(*ASC, Context)));
	}

	// 4. 원거리 견제를 쓴 직후: 직접 선택과 연계 모두 막히고, 옆·뒤 꼬리 공격은 그대로다.
	Janyeol->SetLastRangedHarassTime(Start);
	World->TimeSeconds = Start + 0.5;
	{
		const FknightMonsterAttackContext Context = FknightMonsterAttackContext::Make(Janyeol, Target);
		TestTrue(TEXT("쿨타임 중 bRangedHarassOnCooldown == true"), Context.bRangedHarassOnCooldown);
		TestEqual(TEXT("쿨타임 중 Breath 가중치 0"), Breath->GetSelectionWeight(Context), 0.f, 0.001f);
		for (int32 Try = 0; Try < 8; ++Try)
		{
			TestFalse(FString::Printf(TEXT("쿨타임 중 BackStep 연계로 원거리 견제가 나오지 않음 (%d)"), Try), FollowUpIsHarass(BackStep->PickFollowUp(*ASC, Context)));
		}

		FknightMonsterAttackContext Behind = Context;
		Behind.Distance = 500.f;
		Behind.AngleToTarget = 180.f;
		Behind.TargetBehindTime = 10.f;
		TestTrue(TEXT("쿨타임 중에도 뒤쪽 TurnSwipe 가중치 > 0"), TurnSwipe->GetSelectionWeight(Behind) > 0.f);
	}

	// 5. 쿨타임 끝: 다시 고를 수 있다.
	World->TimeSeconds = Start + Cooldown + 0.1;
	{
		const FknightMonsterAttackContext Context = FknightMonsterAttackContext::Make(Janyeol, Target);
		TestFalse(TEXT("쿨타임 끝 bRangedHarassOnCooldown == false"), Context.bRangedHarassOnCooldown);
		TestTrue(TEXT("쿨타임 끝 Breath 가중치 > 0"), Breath->GetSelectionWeight(Context) > 0.f);
	}

	// 6. 최소 거리: 브레스는 근접(800cm)에서도 나오고, MinRange(533) 안쪽에서는 나오지 않는다.
	{
		FknightMonsterAttackContext Close = FknightMonsterAttackContext::Make(Janyeol, Target);
		Close.Distance = 800.f;
		TestTrue(TEXT("800cm Breath 가중치 > 0"), Breath->GetSelectionWeight(Close) > 0.f);
		Close.Distance = 400.f;
		TestEqual(TEXT("400cm Breath 가중치 0"), Breath->GetSelectionWeight(Close), 0.f, 0.001f);
	}

	// 7. BackSpike 최소 거리 = 바닥 장판기(GroundFire) 최대 사거리. 장판이 닿는 곳에서는 BackSpike를 고르지 않는다.
	UClass* const BackSpikeClass = LoadJanyeolAbility(TEXT("GA_Janyeol_BackSpike"));
	UClass* const GroundFireClass = LoadJanyeolAbility(TEXT("GA_Janyeol_GroundFire"));
	if (TestNotNull(TEXT("GA_Janyeol_BackSpike 로드"), BackSpikeClass) && TestNotNull(TEXT("GA_Janyeol_GroundFire 로드"), GroundFireClass))
	{
		const UknightGameplayAbility_MonsterAttack* const BackSpike = GetDefault<UknightGameplayAbility_MonsterAttack>(BackSpikeClass);
		const float FireReach = GetDefault<UknightGameplayAbility_MonsterAttack>(GroundFireClass)->GetSelection().MaxRange;
		TestEqual(TEXT("BackSpike 최소 거리 == GroundFire 최대 사거리"), BackSpike->GetMinRange(), FireReach, 0.01f);

		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_Phase2);
		World->TimeSeconds = Start + 1000.0;
		FknightMonsterAttackContext Edge = FknightMonsterAttackContext::Make(Janyeol, Target);
		Edge.AngleToTarget = 0.f;
		Edge.Distance = FireReach - 50.f;
		TestEqual(TEXT("장판 사거리 안쪽(-50cm) BackSpike 가중치 0"), BackSpike->GetSelectionWeight(Edge), 0.f, 0.001f);
		Edge.Distance = FireReach + 50.f;
		TestTrue(TEXT("장판 사거리 바깥(+50cm) BackSpike 가중치 > 0"), BackSpike->GetSelectionWeight(Edge) > 0.f);
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Phase2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightJanyeolSideRollWindupTest, "Knight.Monster.Janyeol.SideRollWindup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightJanyeolSideRollWindupTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* const Side : { TEXT("L"), TEXT("R") })
	{
		const FString Path = FString::Printf(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_SideRoll%s.AM_Janyeol_SideRoll%s"), Side, Side);
		const UAnimMontage* const Montage = LoadObject<UAnimMontage>(nullptr, *Path);
		if (!TestNotNull(FString::Printf(TEXT("AM_Janyeol_SideRoll%s 로드"), Side), Montage))
		{
			continue;
		}
		float FirstHit = TNumericLimits<float>::Max();
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			if (Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass))
			{
				FirstHit = FMath::Min(FirstHit, Event.GetTriggerTime());
			}
		}
		if (!TestTrue(FString::Printf(TEXT("AM_Janyeol_SideRoll%s 판정 노티파이 존재"), Side), FirstHit < TNumericLimits<float>::Max()))
		{
			continue;
		}
		const float Windup = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, FirstHit);
		AddInfo(FString::Printf(TEXT("AM_Janyeol_SideRoll%s 첫 판정까지 %.3f초 (몽타주 위치 %.3f)"), Side, Windup, FirstHit));
		TestTrue(FString::Printf(TEXT("AM_Janyeol_SideRoll%s 첫 판정까지 0.5초 이상 (%.3f)"), Side, Windup), Windup >= 0.5f);
	}
	return true;
}

#endif
