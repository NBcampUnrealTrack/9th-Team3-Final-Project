// 흑관 브레스 방어력 감소(방깎) 디버프(#865) 및 잔불 지대/에셋 연동 자동화 테스트
//
// 실행 방법:
//   Automation RunTests Knight.Combat.DefenseDown

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotify_SpawnGroundFX.h"
#include "Character/knightStatusFeedbackComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "GameplayEffect.h"
#include "Monster/knightMonsterGroundFire.h"
#include "Monster/knightMonsterSonicProjectile.h"
#include "System/knightGameplayTags.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FDefenseDownFixture
	{
		UWorld* World = nullptr;
		AActor* SourceActor = nullptr;
		UknightAbilitySystemComponent* SourceASC = nullptr;

		struct FTargetUnit
		{
			APawn* Pawn = nullptr;
			UknightAbilitySystemComponent* ASC = nullptr;
			UknightCoreAttributeSet* CoreSet = nullptr;
		};

		bool Setup(FAutomationTestBase& Test)
		{
			LoadClass<AActor>(nullptr, TEXT("/Game/Knight/Abilities/Cues/GCN_DefenseDown_Loop.GCN_DefenseDown_Loop_C"));
			LoadClass<AActor>(nullptr, TEXT("/Game/Knight/Abilities/Cues/GCN_Burn_Loop.GCN_Burn_Loop_C"));

			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!Test.TestNotNull(TEXT("Transient test world created"), World))
			{
				return false;
			}
			World->SetShouldTick(false);
			World->AddToRoot();
			if (GEngine)
			{
				FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
				WorldContext.SetCurrentWorld(World);
			}
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			if (AWorldSettings* const WS = World->GetWorldSettings())
			{
				WS->NotifyBeginPlay();
				WS->NotifyMatchStarted();
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SourceActor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			if (!Test.TestNotNull(TEXT("Source actor spawned"), SourceActor))
			{
				return false;
			}
			SourceASC = NewObject<UknightAbilitySystemComponent>(SourceActor, TEXT("SourceASC"));
			SourceASC->RegisterComponent();
			SourceASC->InitAbilityActorInfo(SourceActor, SourceActor);
			return true;
		}

		FTargetUnit SpawnTarget(FAutomationTestBase& Test, const FVector& Location, const float BaseDefense = 100.f) const
		{
			FTargetUnit Unit;
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Unit.Pawn = World->SpawnActor<APawn>(Location, FRotator::ZeroRotator, Params);
			if (!Test.TestNotNull(TEXT("Target pawn spawned"), Unit.Pawn))
			{
				return Unit;
			}

			USphereComponent* const Collision = NewObject<USphereComponent>(Unit.Pawn, TEXT("PawnSphere"));
			Collision->InitSphereRadius(50.f);
			Collision->SetCollisionObjectType(ECC_Pawn);
			Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Collision->SetCollisionResponseToAllChannels(ECR_Overlap);
			Unit.Pawn->SetRootComponent(Collision);
			Collision->RegisterComponent();
			Collision->SetWorldLocation(Location);
			Unit.Pawn->SetActorLocation(Location);

			Unit.ASC = NewObject<UknightAbilitySystemComponent>(Unit.Pawn, TEXT("TargetASC"));
			Unit.CoreSet = NewObject<UknightCoreAttributeSet>(Unit.Pawn, TEXT("TargetCoreSet"));
			Unit.ASC->RegisterComponent();
			Unit.ASC->InitAbilityActorInfo(Unit.Pawn, Unit.Pawn);
			Unit.ASC->AddAttributeSetSubobject(Unit.CoreSet);
			Unit.CoreSet->InitMaxHealth(1000.f);
			Unit.CoreSet->InitHealth(1000.f);
			Unit.CoreSet->InitDefense(BaseDefense);
			return Unit;
		}

		void ApplyDefenseDown(const FTargetUnit& Unit) const
		{
			FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
			Context.AddInstigator(SourceActor, SourceActor);
			const FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(UknightGameplayEffect_DefenseDown::StaticClass(), 1.f, Context);
			if (Spec.IsValid())
			{
				SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Unit.ASC);
			}
		}

		static float GetDefenseDownTimeRemaining(const UAbilitySystemComponent* ASC)
		{
			FGameplayEffectQuery Query;
			Query.CustomMatchDelegate.BindLambda([](const FActiveGameplayEffect& Effect)
			{
				return !Effect.IsPendingRemove && Effect.Spec.Def && Effect.Spec.Def->IsA<UknightGameplayEffect_DefenseDown>();
			});
			const TArray<float> Remaining = ASC ? ASC->GetActiveEffectsTimeRemaining(Query) : TArray<float>();
			return Remaining.IsEmpty() ? 0.f : Remaining[0];
		}

		void AdvanceTime(const float Seconds, const float Step = 0.05f) const
		{
			const int32 Steps = FMath::Max(1, FMath::CeilToInt(Seconds / Step));
			const float PerStep = Seconds / static_cast<float>(Steps);
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				++GFrameCounter;
				World->Tick(LEVELTICK_All, PerStep);
			}
		}

		~FDefenseDownFixture()
		{
			if (World)
			{
				if (World->HasBegunPlay())
				{
					World->BeginTearingDown();
					World->EndPlay(EEndPlayReason::Quit);
				}
				World->RemoveFromRoot();
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World);
				}
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightDefenseDownStackingAndExpirationTest, "Knight.Combat.DefenseDown.StackingAndExpiration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightDefenseDownStackingAndExpirationTest::RunTest(const FString& Parameters)
{
	FDefenseDownFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	const FDefenseDownFixture::FTargetUnit Target = F.SpawnTarget(*this, FVector::ZeroVector, 100.f);
	if (!Target.Pawn || !Target.ASC || !Target.CoreSet)
	{
		return false;
	}

	// 1. 1 -> 2 -> 3 스택 및 상한(3) 검증 (UE5 GAS 곱연산 버그 없이 75 -> 50 -> 25).
	F.ApplyDefenseDown(Target);
	TestEqual(TEXT("1st hit sets stack to 1"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 1);
	TestEqual(TEXT("1st hit reduces Defense 100 -> 75"), Target.CoreSet->GetDefense(), 75.f, 0.01f);
	TestTrue(TEXT("GameplayCue.DefenseDown tag present at 1 stack"), Target.ASC->HasMatchingGameplayTag(knightGameplayTags::GameplayCue_DefenseDown));

	F.ApplyDefenseDown(Target);
	TestEqual(TEXT("2nd hit sets stack to 2"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 2);
	TestEqual(TEXT("2nd hit reduces Defense 100 -> 50 (no UE GAS 150 bug)"), Target.CoreSet->GetDefense(), 50.f, 0.01f);

	F.ApplyDefenseDown(Target);
	TestEqual(TEXT("3rd hit sets stack to 3"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 3);
	TestEqual(TEXT("3rd hit reduces Defense 100 -> 25"), Target.CoreSet->GetDefense(), 25.f, 0.01f);

	F.ApplyDefenseDown(Target);
	TestEqual(TEXT("4th hit remains capped at 3 stacks"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 3);
	TestEqual(TEXT("4th hit keeps Defense at 25"), Target.CoreSet->GetDefense(), 25.f, 0.01f);

	// 2. 만료 시 1중첩씩 단계적 감소 (3 -> 2 -> 1 -> 해제) 검증.
	F.AdvanceTime(10.1f);
	TestEqual(TEXT("After 10.1s stack decays 3 -> 2"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 2);
	TestEqual(TEXT("At 2 stacks Defense recovers to 50"), Target.CoreSet->GetDefense(), 50.f, 0.01f);
	TestTrue(TEXT("Remaining duration refreshed after stack decay"), FDefenseDownFixture::GetDefenseDownTimeRemaining(Target.ASC) > 9.0f);

	F.AdvanceTime(10.1f);
	TestEqual(TEXT("After second 10.1s stack decays 2 -> 1"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 1);
	TestEqual(TEXT("At 1 stack Defense recovers to 75"), Target.CoreSet->GetDefense(), 75.f, 0.01f);

	F.AdvanceTime(10.1f);
	TestEqual(TEXT("After final 10.1s debuff expires completely"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 0);
	TestEqual(TEXT("After expiration Defense restores to 100"), Target.CoreSet->GetDefense(), 100.f, 0.01f);
	TestFalse(TEXT("GameplayCue.DefenseDown tag removed after expiration"), Target.ASC->HasMatchingGameplayTag(knightGameplayTags::GameplayCue_DefenseDown));

	// 3. RefreshActiveDurationOnly가 스택은 유지하고 남은 시간만 10초로 복원하는지 확인.
	F.ApplyDefenseDown(Target);
	F.AdvanceTime(5.0f);
	TestEqual(TEXT("After 5s still at 1 stack"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 1);
	TestTrue(TEXT("RefreshActiveDurationOnly succeeds"), UknightGameplayEffect_DefenseDown::RefreshActiveDurationOnly(Target.ASC));
	TestEqual(TEXT("RefreshActiveDurationOnly preserves stack count 1"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 1);
	TestTrue(TEXT("RefreshActiveDurationOnly restores full duration (> 9.5s)"), FDefenseDownFixture::GetDefenseDownTimeRemaining(Target.ASC) > 9.5f);
	F.AdvanceTime(6.0f);
	TestEqual(TEXT("Effect survives past original 10s after refresh"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 1);

	// 4. 사망(State.Dead) 시 즉시 해제 확인.
	Target.ASC->AddLooseGameplayTag(knightGameplayTags::State_Dead);
	TestEqual(TEXT("State.Dead immediately removes DefenseDown"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(Target.ASC), 0);
	TestEqual(TEXT("Defense restored to 100 after State.Dead cleanup"), Target.CoreSet->GetDefense(), 100.f, 0.01f);
	TestFalse(TEXT("GameplayCue.DefenseDown tag removed on death"), Target.ASC->HasMatchingGameplayTag(knightGameplayTags::GameplayCue_DefenseDown));

	// 5. 기본 Defense = 0 상태에서 음수로 떨어지지 않고 0 유지 확인.
	const FDefenseDownFixture::FTargetUnit ZeroDefTarget = F.SpawnTarget(*this, FVector(500.f, 0.f, 0.f), 0.f);
	F.ApplyDefenseDown(ZeroDefTarget);
	F.ApplyDefenseDown(ZeroDefTarget);
	F.ApplyDefenseDown(ZeroDefTarget);
	TestEqual(TEXT("Zero base defense stays 0 at 3 stacks"), ZeroDefTarget.CoreSet->GetDefense(), 0.f, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightDefenseDownGroundFireAndAssetsTest, "Knight.Combat.DefenseDown.GroundFireAndAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightDefenseDownGroundFireAndAssetsTest::RunTest(const FString& Parameters)
{
	FDefenseDownFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	// 1. 바닥 잔불 지대: 첫 진입 +1스택, 이후 0.5s 주기 체류 중에는 스택 증가 없이 지속시간(10초)만 갱신.
	const FDefenseDownFixture::FTargetUnit WalkTarget = F.SpawnTarget(*this, FVector(0.f, 0.f, 50.f), 100.f);
	FknightGroundFireZone Zone;
	Zone.bEnabled = true;
	Zone.Extent = FVector(300.f, 300.f, 200.f);
	Zone.Duration = 10.f;
	Zone.Interval = 0.5f;
	Zone.Effect = UknightGameplayEffect_Burn::StaticClass();
	Zone.AdditionalEffect = UknightGameplayEffect_DefenseDown::StaticClass();

	AknightMonsterGroundFire* const Fire1 = AknightMonsterGroundFire::SpawnZone(
		F.World, F.SourceActor, FVector::ZeroVector, FRotator::ZeroRotator, Zone, false);
	if (!TestNotNull(TEXT("GroundFire zone spawned"), Fire1))
	{
		return false;
	}

	// 첫 틱 (최소 0.3s 후) -> +1스택
	F.AdvanceTime(0.45f);
	TestEqual(TEXT("GroundFire first entry tick grants 1 stack"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(WalkTarget.ASC), 1);
	TestEqual(TEXT("GroundFire first entry lowers Defense to 75"), WalkTarget.CoreSet->GetDefense(), 75.f, 0.01f);

	// 같은 지대 안에서 2.5초 체류 (0.5s 주기 5회 추가 틱) -> 여전히 1스택이고 지속시간은 갱신(> 9.4s).
	F.AdvanceTime(2.5f);
	TestEqual(TEXT("Staying in same GroundFire keeps 1 stack"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(WalkTarget.ASC), 1);
	TestTrue(TEXT("Staying in same GroundFire refreshes duration (> 9.4s)"),
		FDefenseDownFixture::GetDefenseDownTimeRemaining(WalkTarget.ASC) > 9.4f);

	// 2. 구르기 무적(State.Invulnerable) 중에는 잔불 지대 방깎 미적용 확인.
	const FDefenseDownFixture::FTargetUnit EvadeTarget = F.SpawnTarget(*this, FVector(1200.f, 0.f, 50.f), 100.f);
	EvadeTarget.ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	AknightMonsterGroundFire* const FireEvade = AknightMonsterGroundFire::SpawnZone(
		F.World, F.SourceActor, FVector(1200.f, 0.f, 0.f), FRotator::ZeroRotator, Zone, false);
	TestNotNull(TEXT("GroundFire evade test zone spawned"), FireEvade);
	F.AdvanceTime(0.45f);
	TestEqual(TEXT("State.Invulnerable skips GroundFire DefenseDown"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(EvadeTarget.ASC), 0);

	// 3. 직격 브레스 직후(0.75초 이내) 발밑 잔불 첫 틱으로 인한 이중 스택 방지 확인.
	const FDefenseDownFixture::FTargetUnit DirectTarget = F.SpawnTarget(*this, FVector(2500.f, 0.f, 50.f), 100.f);
	F.ApplyDefenseDown(DirectTarget);
	TestEqual(TEXT("Direct breath hit applies 1 stack"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(DirectTarget.ASC), 1);
	F.AdvanceTime(0.2f);
	AknightMonsterGroundFire* const FireUnderFeet = AknightMonsterGroundFire::SpawnZone(
		F.World, F.SourceActor, FVector(2500.f, 0.f, 0.f), FRotator::ZeroRotator, Zone, false);
	TestNotNull(TEXT("GroundFire under feet spawned"), FireUnderFeet);
	F.AdvanceTime(0.45f);
	TestEqual(TEXT("GroundFire within grace window does not double stack"), UknightGameplayEffect_DefenseDown::GetActiveStackCount(DirectTarget.ASC), 1);
	TestTrue(TEXT("GroundFire within grace window still refreshes duration (> 9.75s)"),
		FDefenseDownFixture::GetDefenseDownTimeRemaining(DirectTarget.ASC) > 9.75f);

	// 4. 흑관 브레스 어빌리티 5종 및 상태이상 피드백·큐·몽타주 에셋 연동 검증.
	const TCHAR* BreathAbilityPaths[] = {
		TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_AirBreath.GA_Heukgwan_AirBreath_C"),
		TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_BreathShot.GA_Heukgwan_BreathShot_C"),
		TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_BreathSweep.GA_Heukgwan_BreathSweep_C"),
		TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_BreathTriple.GA_Heukgwan_BreathTriple_C"),
		TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_WindLeap.GA_Heukgwan_WindLeap_C"),
	};
	for (const TCHAR* Path : BreathAbilityPaths)
	{
		UClass* const GAClass = LoadClass<UknightGameplayAbility_MonsterAttack>(nullptr, Path);
		if (!TestNotNull(FString::Printf(TEXT("Breath GA loaded: %s"), Path), GAClass))
		{
			continue;
		}
		const UObject* const CDO = GAClass->GetDefaultObject();
		const FClassProperty* const HitEffectProp = CastField<FClassProperty>(GAClass->FindPropertyByName(TEXT("HitTargetEffect")));
		if (TestNotNull(FString::Printf(TEXT("HitTargetEffect property exists on %s"), Path), HitEffectProp))
		{
			UClass* const EffectClass = Cast<UClass>(HitEffectProp->GetObjectPropertyValue_InContainer(CDO));
			TestTrue(FString::Printf(TEXT("%s sets HitTargetEffect to DefenseDown"), Path),
				EffectClass && EffectClass->IsChildOf(UknightGameplayEffect_DefenseDown::StaticClass()));
		}
	}

	const UknightStatusFeedbackSet* const FeedbackSet = LoadObject<UknightStatusFeedbackSet>(
		nullptr, TEXT("/Game/Knight/Data/Status/DA_StatusFeedback.DA_StatusFeedback"));
	if (TestNotNull(TEXT("DA_StatusFeedback loaded"), FeedbackSet))
	{
		const FknightStatusFeedback* const Found = FeedbackSet->Statuses.FindByPredicate([](const FknightStatusFeedback& Entry)
		{
			return Entry.StatusTag == knightGameplayTags::GameplayCue_DefenseDown;
		});
		TestNotNull(TEXT("DA_StatusFeedback has GameplayCue.DefenseDown entry"), Found);
	}

	TestNotNull(TEXT("GCN_DefenseDown_Loop Blueprint loads"),
		LoadClass<AActor>(nullptr, TEXT("/Game/Knight/Abilities/Cues/GCN_DefenseDown_Loop.GCN_DefenseDown_Loop_C")));

	const TCHAR* GroundFireMontagePaths[] = {
		TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_BreathShot.AM_Heukgwan_BreathShot"),
		TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_BreathSweep.AM_Heukgwan_BreathSweep"),
		TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_WindLeap.AM_Heukgwan_WindLeap"),
	};
	for (const TCHAR* MontagePath : GroundFireMontagePaths)
	{
		const UAnimMontage* const Montage = LoadObject<UAnimMontage>(nullptr, MontagePath);
		if (!TestNotNull(FString::Printf(TEXT("Montage loaded: %s"), MontagePath), Montage))
		{
			continue;
		}
		int32 EnabledZones = 0;
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			if (const UknightAnimNotify_SpawnGroundFX* const GroundFX = Cast<UknightAnimNotify_SpawnGroundFX>(Event.Notify))
			{
				const FknightGroundFireZone& NotifyZone = GroundFX->GetDamageZone();
				if (NotifyZone.bEnabled)
				{
					++EnabledZones;
					const bool bHasDefenseDown =
						(NotifyZone.Effect && NotifyZone.Effect->IsChildOf(UknightGameplayEffect_DefenseDown::StaticClass()))
						|| (NotifyZone.AdditionalEffect && NotifyZone.AdditionalEffect->IsChildOf(UknightGameplayEffect_DefenseDown::StaticClass()));
					TestTrue(FString::Printf(TEXT("%s DamageZone attaches DefenseDown"), MontagePath), bHasDefenseDown);
				}
			}
		}
		TestTrue(FString::Printf(TEXT("%s has at least one enabled DamageZone notify"), MontagePath), EnabledZones > 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
