// Overheat 상태 강공격 차단·비용 소모 및 잔열 BodyDrop 조우 후 30초 봉인 자동화 테스트
//
// 실행 방법:
//   Automation RunTests Knight.Combat.HeavyAttack.OverheatAndCost
//   Automation RunTests Knight.Monster.Janyeol.BodyDropEngageDelay

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"
#include "knightCharacter.h"

namespace
{
	struct FHeavyAttackTestWorld
	{
		UWorld* World = nullptr;
		AknightCharacter* Knight = nullptr;
		APlayerController* PC = nullptr;
		UknightAbilitySystemComponent* ASC = nullptr;
		UknightGameplayAbility_HeavyAttack* Heavy = nullptr;
		FGameplayAbilitySpecHandle HeavyHandle;
		bool bCleanedUp = false;

		bool Setup(FAutomationTestBase& Test)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!Test.TestNotNull(TEXT("테스트 월드 생성"), World))
			{
				return false;
			}
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());

			UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
			UClass* const HeavyClass = LoadClass<UknightGameplayAbility_HeavyAttack>(nullptr, TEXT("/Game/Knight/Abilities/GA_Knight_HeavyAttack.GA_Knight_HeavyAttack_C"));
			if (!Test.TestNotNull(TEXT("BP_Knight 로드"), KnightClass)
				|| !Test.TestNotNull(TEXT("GA_Knight_HeavyAttack 로드"), HeavyClass))
			{
				return false;
			}

			Knight = World->SpawnActor<AknightCharacter>(KnightClass);
			PC = World->SpawnActor<APlayerController>();
			if (!Test.TestNotNull(TEXT("플레이어 캐릭터 스폰"), Knight)
				|| !Test.TestNotNull(TEXT("플레이어 컨트롤러 스폰"), PC))
			{
				return false;
			}
			PC->Player = NewObject<ULocalPlayer>(GEngine);
			PC->SetPawn(Knight);
			Knight->APawn::PossessedBy(PC);
			ASC = Cast<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
			if (!Test.TestNotNull(TEXT("플레이어 ASC 존재"), ASC))
			{
				return false;
			}
			ASC->InitAbilityActorInfo(Knight, Knight);
			ASC->bSuppressGameplayCues = true;

			FGameplayAbilitySpec Spec(HeavyClass, 1);
			Spec.GetDynamicSpecSourceTags().AddTag(knightGameplayTags::InputTag_Attack_Secondary);
			HeavyHandle = ASC->GiveAbility(Spec);
			const FGameplayAbilitySpec* const Granted = ASC->FindAbilitySpecFromHandle(HeavyHandle);
			Heavy = Granted ? Cast<UknightGameplayAbility_HeavyAttack>(Granted->GetPrimaryInstance()) : nullptr;
			if (!Test.TestNotNull(TEXT("GA_Knight_HeavyAttack 인스턴스 부여"), Heavy))
			{
				return false;
			}

			// 테스트 중 VFX/사운드 리소스 의존성을 끄고 입력·비용 동작만 검증한다.
			if (const FBoolProperty* const VisualEffects = FindFProperty<FBoolProperty>(HeavyClass, TEXT("bPlayChargeEffects")))
			{
				VisualEffects->SetPropertyValue_InContainer(Heavy, false);
			}
			return true;
		}

		void Press()
		{
			ASC->AbilityInputTagPressed(knightGameplayTags::InputTag_Attack_Secondary);
			ASC->ProcessAbilityInput(0.f, false);
		}

		void Release()
		{
			ASC->AbilityInputTagReleased(knightGameplayTags::InputTag_Attack_Secondary);
			ASC->ProcessAbilityInput(0.f, false);
		}

		void Advance(int32 Steps, float Dt = 0.025f)
		{
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				++GFrameCounter;
				World->TimeSeconds += Dt;
				World->GetTimerManager().Tick(Dt);
				ASC->ProcessAbilityInput(Dt, false);
			}
		}

		void Cleanup()
		{
			if (bCleanedUp)
			{
				return;
			}
			bCleanedUp = true;
			if (PC)
			{
				PC->Player = nullptr;
			}
			if (ASC)
			{
				ASC->ClearAbilityInput();
				if (HeavyHandle.IsValid())
				{
					ASC->CancelAbilityHandle(HeavyHandle);
					ASC->ClearAbility(HeavyHandle);
				}
			}
			if (World)
			{
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
		}

		~FHeavyAttackTestWorld()
		{
			Cleanup();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightOverheatHeavyAttackTest, "Knight.Combat.HeavyAttack.OverheatAndCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightOverheatHeavyAttackTest::RunTest(const FString& Parameters)
{
	FHeavyAttackTestWorld Fixture;
	if (!Fixture.Setup(*this))
	{
		return false;
	}

	const FGameplayAttribute Gauge = UknightAttributeSet::GetBoostGaugeAttribute();
	UknightAbilitySystemComponent* const ASC = Fixture.ASC;
	UknightGameplayAbility_HeavyAttack* const Heavy = Fixture.Heavy;

	// 1. 스태미나 가불(음수) 중 강공격 발동 및 홀드 재시도 차단 검증
	ASC->SetNumericAttributeBase(Gauge, -20.f);
	Fixture.Press();
	TestFalse(TEXT("가불(-20) 상태에서 강공격 발동 차단"), Heavy->IsActive());

	// 버튼을 누른 채 게이지가 양수로 회복돼도 과열 중 누른 입력이 자동 발동되지 않아야 한다.
	ASC->SetNumericAttributeBase(Gauge, 60.f);
	Fixture.Advance(6);
	TestFalse(TEXT("과열 중 누르고 있던 입력으로 게이지 회복 시 자동 발동 차단"), Heavy->IsActive());
	Fixture.Release();

	// 2. 게이지 0 경계값에서도 강공격 차단
	ASC->SetNumericAttributeBase(Gauge, 0.f);
	Fixture.Press();
	TestFalse(TEXT("게이지 0 상태에서 강공격 발동 차단"), Heavy->IsActive());
	Fixture.Release();

	// 3. State.Overheated 태그 보유 중 발동 및 홀드 재시도 차단
	ASC->SetNumericAttributeBase(Gauge, 100.f);
	ASC->AddLooseGameplayTag(knightGameplayTags::State_Overheated);
	Fixture.Press();
	TestFalse(TEXT("State.Overheated 태그 상태에서 강공격 발동 차단"), Heavy->IsActive());
	ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Overheated);
	Fixture.Advance(4);
	TestFalse(TEXT("과열 태그 해제 후에도 이전 홀드 입력으로 자동 발동 차단"), Heavy->IsActive());
	Fixture.Release();

	// 4. 정상 상태(게이지 100)에서 0.5초 차지 후 해방 시 차지 + 해방 비용 정상 소모
	ASC->SetNumericAttributeBase(Gauge, 100.f);
	Fixture.Press();
	TestTrue(TEXT("게이지 100 상태에서 강공격 차지 시작"), Heavy->IsActive());
	Fixture.Advance(20); // 0.5초
	Fixture.Release();
	const float GaugeAfterNormal = ASC->GetNumericAttribute(Gauge);
	TestTrue(FString::Printf(TEXT("정상 차지+해방 후 부스트 게이지 소모 확인 (남은 값: %.2f < 82.0)"), GaugeAfterNormal), GaugeAfterNormal < 82.f);
	ASC->CancelAbilityHandle(Fixture.HeavyHandle);

	// 5. 소량 게이지(5)에서 차지·해방 시 가불(음수)로 전환되고, 이후 재발동이 차단되는지 검증
	ASC->SetNumericAttributeBase(Gauge, 5.f);
	Fixture.Press();
	TestTrue(TEXT("게이지 5 상태에서 강공격 시작 허용"), Heavy->IsActive());
	Fixture.Advance(20); // 0.5초
	Fixture.Release();
	const float GaugeAfterDebt = ASC->GetNumericAttribute(Gauge);
	TestTrue(FString::Printf(TEXT("저게이지 강공격 해방 후 가불 전환 확인 (남은 값: %.2f < -10.0)"), GaugeAfterDebt), GaugeAfterDebt < -10.f);

	// 해방 캔슬 창에서 과열 상태라면 재차지가 차단되어야 한다.
	ASC->AddLooseGameplayTag(knightGameplayTags::Window_Cancel);
	const FGameplayAbilitySpec* const HeavySpec = ASC->FindAbilitySpecFromHandle(Fixture.HeavyHandle);
	const bool bCanRetriggerInDebt = HeavySpec && Heavy->CanActivateAbility(Fixture.HeavyHandle, ASC->AbilityActorInfo.Get());
	TestFalse(TEXT("가불 상태에서 해방 중 재차지(Retrigger) 차단"), bCanRetriggerInDebt);
	ASC->RemoveLooseGameplayTag(knightGameplayTags::Window_Cancel);
	ASC->CancelAbilityHandle(Fixture.HeavyHandle);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightJanyeolBodyDropEngageDelayTest, "Knight.Monster.Janyeol.BodyDropEngageDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightJanyeolBodyDropEngageDelayTest::RunTest(const FString& Parameters)
{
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

	UClass* const JanyeolClass = LoadClass<AknightMonsterCharacterBase>(nullptr, TEXT("/Game/Knight/Creatures/Janyeol/BP_Janyeol.BP_Janyeol_C"));
	UClass* const BodyDropClass = LoadClass<UknightGameplayAbility_MonsterAttack>(nullptr, TEXT("/Game/Knight/Creatures/Janyeol/Abilities/GA_Janyeol_BodyDrop.GA_Janyeol_BodyDrop_C"));
	UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	if (!TestNotNull(TEXT("BP_Janyeol 로드"), JanyeolClass)
		|| !TestNotNull(TEXT("GA_Janyeol_BodyDrop 로드"), BodyDropClass)
		|| !TestNotNull(TEXT("BP_Knight 로드"), KnightClass))
	{
		return false;
	}

	const UknightGameplayAbility_MonsterAttack* const BodyDropCDO = GetDefault<UknightGameplayAbility_MonsterAttack>(BodyDropClass);
	TestEqual(TEXT("GA_Janyeol_BodyDrop Selection.MinTimeSinceEngage == 30초"), BodyDropCDO->GetSelection().MinTimeSinceEngage, 30.f, 0.001f);

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AknightMonsterCharacterBase* const Janyeol = World->SpawnActor<AknightMonsterCharacterBase>(JanyeolClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	AknightCharacter* const Target = World->SpawnActor<AknightCharacter>(KnightClass, FVector(1800.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f), Spawn);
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
			Brain->StopLogic(TEXT("BodyDropEngageDelayTest"));
		}
	}

	UAbilitySystemComponent* const MonsterASC = Janyeol->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("잔열 ASC 존재"), MonsterASC))
	{
		return false;
	}

	const FGameplayAbilitySpec* BodyDropSpec = nullptr;
	for (const FGameplayAbilitySpec& Spec : MonsterASC->GetActivatableAbilities())
	{
		if (Spec.Ability && Spec.Ability->GetClass() == BodyDropClass)
		{
			BodyDropSpec = &Spec;
			break;
		}
	}
	if (!TestNotNull(TEXT("잔열 BodyDrop 어빌리티 스펙 부여 확인"), BodyDropSpec))
	{
		return false;
	}
	const UknightGameplayAbility_MonsterAttack* const BodyDropAbility = Cast<UknightGameplayAbility_MonsterAttack>(
		BodyDropSpec->GetPrimaryInstance() ? BodyDropSpec->GetPrimaryInstance() : BodyDropSpec->Ability.Get());
	if (!TestNotNull(TEXT("BodyDrop 어빌리티 인스턴스 존재"), BodyDropAbility))
	{
		return false;
	}

	// 모든 진행 포효/리액션 상태를 비워 순수하게 조우 시간 조건만 테스트한다.
	MonsterASC->CancelAbilities();

	// 1. 조우 전 상태: 선택 가중치 0 및 발동 불가
	World->TimeSeconds = 10.0;
	{
		const FknightMonsterAttackContext ContextBeforeEngage = FknightMonsterAttackContext::Make(Janyeol, Target);
		TestEqual(TEXT("조우 전 BodyDrop 선택 가중치 0"), BodyDropAbility->GetSelectionWeight(ContextBeforeEngage), 0.f, 0.001f);
		TestFalse(TEXT("조우 전 BodyDrop 직접 발동 불가"), BodyDropAbility->CanActivateAbility(BodyDropSpec->Handle, MonsterASC->AbilityActorInfo.Get()));
	}

	// 2. 조우 직후(0초, 15초, 29.9초): BodyDrop 봉인 유지 확인 (연계 무시각도 bIgnoreAngle 포함)
	Janyeol->MarkEntrancePresented();
	for (const double Elapsed : { 0.0, 15.0, 29.9 })
	{
		World->TimeSeconds = 10.0 + Elapsed;
		FknightMonsterAttackContext Context = FknightMonsterAttackContext::Make(Janyeol, Target);
		TestEqual(FString::Printf(TEXT("조우 후 %.1f초 BodyDrop 선택 가중치 0"), Elapsed),
			BodyDropAbility->GetSelectionWeight(Context), 0.f, 0.001f);

		Context.bIgnoreAngle = true;
		TestEqual(FString::Printf(TEXT("조우 후 %.1f초 연계 각도 무시 조건에서도 가중치 0"), Elapsed),
			BodyDropAbility->GetSelectionWeight(Context), 0.f, 0.001f);

		TestFalse(FString::Printf(TEXT("조우 후 %.1f초 BodyDrop 발동 불가"), Elapsed),
			BodyDropAbility->CanActivateAbility(BodyDropSpec->Handle, MonsterASC->AbilityActorInfo.Get()));
	}

	// 3. 조우 후 30.0초 도달: 선택 가중치 복구 및 발동 가능 확인
	World->TimeSeconds = 40.0;
	{
		const FknightMonsterAttackContext ContextUnlocked = FknightMonsterAttackContext::Make(Janyeol, Target);
		TestTrue(TEXT("조우 후 30.0초 경과 시 BodyDrop 선택 가중치 > 0"), BodyDropAbility->GetSelectionWeight(ContextUnlocked) > 0.f);
		TestTrue(TEXT("조우 후 30.0초 경과 시 BodyDrop 발동 가능"),
			BodyDropAbility->CanActivateAbility(BodyDropSpec->Handle, MonsterASC->AbilityActorInfo.Get()));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
