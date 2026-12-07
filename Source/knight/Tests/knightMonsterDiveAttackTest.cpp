// 잔향 급강하 돌진 중 적중·패링·중단 시 바람막 VFX 잔존 및 즉시 정지 회귀 테스트 (#1184)
//
// 실행 방법:
//   Automation RunTests Knight.Monster.DiveAttack

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterDiveAttack.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "BrainComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "System/knightGameplayTags.h"
#include "UObject/UObjectIterator.h"
#include "knightCharacter.h"

namespace
{
	struct FDiveAttackTestFixture
	{
		UWorld* World = nullptr;
		APlayerController* PC = nullptr;
		AknightCharacter* Knight = nullptr;
		UknightAbilitySystemComponent* KnightASC = nullptr;
		AknightMonsterCharacterBase* Janhyang = nullptr;
		UAbilitySystemComponent* MonsterASC = nullptr;
		UClass* DiveAbilityClass = nullptr;
		FGameplayAbilitySpecHandle DiveSpecHandle;
		UNiagaraSystem* BowAsset = nullptr;
		UNiagaraSystem* BoomAsset = nullptr;
		UAnimMontage* DiveMontage = nullptr;
		UAnimMontage* StuckMontage = nullptr;
		UAnimMontage* FallMontage = nullptr;

		IConsoleVariable* EffectsQualityVar = nullptr;
		int32 SavedEffectsQuality = 3;
		double SavedDeltaTime = 1.0 / 60.0;
		bool bCleanedUp = false;

		static constexpr float StepDt = 1.f / 60.f;

		bool Setup(FAutomationTestBase& Test)
		{
			SavedDeltaTime = FApp::GetDeltaTime();
			FApp::SetDeltaTime(StepDt);

			EffectsQualityVar = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.EffectsQuality"));
			if (EffectsQualityVar)
			{
				SavedEffectsQuality = EffectsQualityVar->GetInt();
				EffectsQualityVar->Set(3, ECVF_SetByCode);
			}

			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!Test.TestNotNull(TEXT("Transient world created"), World))
			{
				return false;
			}
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();

			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			AActor* const Floor = World->SpawnActor<AActor>(FVector(0.f, 0.f, -50.f), FRotator::ZeroRotator, Spawn);
			UBoxComponent* const FloorBox = Floor ? NewObject<UBoxComponent>(Floor) : nullptr;
			if (!Test.TestNotNull(TEXT("Floor spawned"), Floor) || !Test.TestNotNull(TEXT("FloorBox created"), FloorBox))
			{
				return false;
			}
			Floor->SetRootComponent(FloorBox);
			FloorBox->SetBoxExtent(FVector(10000.f, 10000.f, 50.f));
			FloorBox->SetCollisionProfileName(TEXT("BlockAll"));
			FloorBox->SetHiddenInGame(false);
			FloorBox->RegisterComponent();
			Floor->SetActorLocation(FVector(0.f, 0.f, -50.f));

			UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
			UClass* const JanhyangClass = LoadClass<AknightMonsterCharacterBase>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/BP_Janhyang.BP_Janhyang_C"));
			DiveAbilityClass = LoadClass<UGameplayAbility>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/Abilities/GA_Janhyang_Dive.GA_Janhyang_Dive_C"));
			BowAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_DiveBow.NS_Janhyang_DiveBow"));
			BoomAsset = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_DiveBoom.NS_Janhyang_DiveBoom"));
			DiveMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_Dive.AM_Janhyang_Dive"));
			StuckMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_DiveStuck.AM_Janhyang_DiveStuck"));
			FallMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_DiveFall.AM_Janhyang_DiveFall"));
			if (!Test.TestNotNull(TEXT("BP_Knight loaded"), KnightClass)
				|| !Test.TestNotNull(TEXT("BP_Janhyang loaded"), JanhyangClass)
				|| !Test.TestNotNull(TEXT("GA_Janhyang_Dive loaded"), DiveAbilityClass)
				|| !Test.TestNotNull(TEXT("NS_Janhyang_DiveBow loaded"), BowAsset)
				|| !Test.TestNotNull(TEXT("NS_Janhyang_DiveBoom loaded"), BoomAsset)
				|| !Test.TestNotNull(TEXT("AM_Janhyang_Dive loaded"), DiveMontage)
				|| !Test.TestNotNull(TEXT("AM_Janhyang_DiveStuck loaded"), StuckMontage)
				|| !Test.TestNotNull(TEXT("AM_Janhyang_DiveFall loaded"), FallMontage))
			{
				return false;
			}

			PC = World->SpawnActor<APlayerController>(Spawn);
			APlayerState* const PS = World->SpawnActor<APlayerState>(Spawn);
			Knight = World->SpawnActor<AknightCharacter>(KnightClass, FVector(2000.f, 0.f, 100.f), FRotator(0.f, 180.f, 0.f), Spawn);
			if (!Test.TestNotNull(TEXT("PlayerController spawned"), PC)
				|| !Test.TestNotNull(TEXT("PlayerState spawned"), PS)
				|| !Test.TestNotNull(TEXT("Knight spawned"), Knight))
			{
				return false;
			}
			PC->Player = NewObject<ULocalPlayer>(GEngine);
			PC->PlayerState = PS;
			PC->SetPawn(Knight);
			Knight->SetPlayerState(PS);
			static_cast<APawn*>(Knight)->PossessedBy(PC);
			KnightASC = Cast<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent());
			if (!Test.TestNotNull(TEXT("Knight ASC present"), KnightASC))
			{
				return false;
			}
			KnightASC->bSuppressGameplayCues = true;

			Janhyang = World->SpawnActor<AknightMonsterCharacterBase>(JanhyangClass, FVector(0.f, 0.f, 210.f), FRotator::ZeroRotator, Spawn);
			if (!Test.TestNotNull(TEXT("Janhyang spawned"), Janhyang))
			{
				return false;
			}
			if (!Janhyang->HasActorBegunPlay())
			{
				Janhyang->DispatchBeginPlay();
			}
			if (AAIController* const AI = Cast<AAIController>(Janhyang->GetController()))
			{
				if (UBrainComponent* const Brain = AI->GetBrainComponent())
				{
					Brain->StopLogic(TEXT("DiveAttackTest"));
				}
			}

			MonsterASC = Janhyang->GetAbilitySystemComponent();
			UknightMonsterAirTurnComponent* const AirTurn = Janhyang->FindComponentByClass<UknightMonsterAirTurnComponent>();
			UknightMonsterHoverComponent* const Hover = Janhyang->FindComponentByClass<UknightMonsterHoverComponent>();
			UknightMonsterTargetingComponent* const Targeting = Janhyang->GetTargetingComponent();
			if (!Test.TestNotNull(TEXT("Monster ASC present"), MonsterASC)
				|| !Test.TestNotNull(TEXT("AirTurn present"), AirTurn)
				|| !Test.TestNotNull(TEXT("Hover present"), Hover)
				|| !Test.TestNotNull(TEXT("Targeting present"), Targeting))
			{
				return false;
			}

			// 입장 포효와 공중 이륙 반응이 어빌리티 발동을 막지 않게 정리한 뒤 공중 턴 상태를 맞춘다.
			Janhyang->MarkEntrancePresented();
			AirTurn->TakeOff();
			AirTurn->SetComponentTickEnabled(false);
			Targeting->NotifyPerceived(Knight, true);
			Targeting->EvaluateTarget();
			if (!Test.TestEqual(TEXT("Janhyang targets Knight"), Targeting->GetCurrentTarget(), static_cast<AActor*>(Knight)))
			{
				return false;
			}
			MonsterASC->CancelAbilities();
			Hover->SetAirborne(true, 0.f);
			if (USkeletalMeshComponent* const Mesh = Janhyang->GetMesh())
			{
				if (UAnimInstance* const Anim = Mesh->GetAnimInstance())
				{
					Anim->Montage_Stop(0.f);
				}
			}

			for (const FGameplayAbilitySpec& Spec : MonsterASC->GetActivatableAbilities())
			{
				if (Spec.Ability && Spec.Ability->GetClass() == DiveAbilityClass)
				{
					DiveSpecHandle = Spec.Handle;
					break;
				}
			}
			if (!DiveSpecHandle.IsValid())
			{
				DiveSpecHandle = MonsterASC->GiveAbility(FGameplayAbilitySpec(DiveAbilityClass, 1));
			}
			if (!Test.TestTrue(TEXT("Dive ability spec valid"), DiveSpecHandle.IsValid()))
			{
				return false;
			}

			// 캡슐 반높이에 맞춰 바닥(Z=0) 위에 세우고 몇 프레임 안정화시킨다.
			const float JanhyangHalfHeight = Janhyang->GetCapsuleComponent() ? Janhyang->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 200.f;
			Janhyang->SetActorLocation(FVector(0.f, 0.f, JanhyangHalfHeight + 2.f));
			const float KnightHalfHeight = Knight->GetCapsuleComponent() ? Knight->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
			Knight->SetActorLocation(FVector(2000.f, 0.f, KnightHalfHeight + 2.f));
			Step(10);
			return true;
		}

		void Step(int32 Frames = 1)
		{
			for (int32 Index = 0; Index < Frames; ++Index)
			{
				++GFrameCounter;
				FApp::SetDeltaTime(StepDt);
				World->Tick(LEVELTICK_All, StepDt);
			}
		}

		bool StepUntilDiveStarted(FAutomationTestBase& Test, int32 MaxFrames = 180)
		{
			const USkeletalMeshComponent* const Mesh = Janhyang ? Janhyang->GetMesh() : nullptr;
			const UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
			for (int32 Frame = 0; Frame < MaxFrames; ++Frame)
			{
				Step(1);
				if (Anim && Anim->Montage_IsPlaying(DiveMontage)
					&& Anim->Montage_GetCurrentSection(DiveMontage) == FName(TEXT("Loop")))
				{
					if (FApp::CanEverRender())
					{
						if (!Test.TestTrue(TEXT("NS_Janhyang_DiveBow active on StartDive"), CountNiagaraComponents(BowAsset, true) > 0)
							|| !Test.TestTrue(TEXT("NS_Janhyang_DiveBoom active on StartDive"), CountNiagaraComponents(BoomAsset, true) > 0))
						{
							return false;
						}
					}
					return true;
				}
			}
			Test.AddError(TEXT("Dive phase (Loop section) did not start within expected frames."));
			return false;
		}

		int32 CountNiagaraComponents(const UNiagaraSystem* Asset, bool bActiveOnly) const
		{
			int32 Count = 0;
			for (TObjectIterator<UNiagaraComponent> It; It; ++It)
			{
				const UNiagaraComponent* const Comp = *It;
				if (!IsValid(Comp) || Comp->IsBeingDestroyed() || Comp->GetWorld() != World || Comp->GetAsset() != Asset)
				{
					continue;
				}
				if (!Comp->IsRegistered())
				{
					continue;
				}
				if (!bActiveOnly || Comp->IsActive())
				{
					++Count;
				}
			}
			return Count;
		}

		bool IsPlayingMontage(const UAnimMontage* Montage) const
		{
			const USkeletalMeshComponent* const Mesh = Janhyang ? Janhyang->GetMesh() : nullptr;
			const UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
			return Anim && Anim->Montage_IsPlaying(Montage);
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
			if (World)
			{
				for (FActorIterator It(World); It; ++It)
				{
					It->RouteEndPlay(EEndPlayReason::Quit);
				}
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
			if (EffectsQualityVar)
			{
				EffectsQualityVar->Set(SavedEffectsQuality, ECVF_SetByCode);
			}
			FApp::SetDeltaTime(SavedDeltaTime);
		}

		~FDiveAttackTestFixture()
		{
			Cleanup();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterDiveNormalMissClearsBowTest, "Knight.Monster.DiveAttack.NormalMissClearsBow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterDiveNormalMissClearsBowTest::RunTest(const FString& Parameters)
{
	FDiveAttackTestFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	F.Knight->SetActorLocation(FVector(1800.f, 0.f, F.Knight->GetActorLocation().Z));
	if (!TestTrue(TEXT("Activate Dive ability"), F.MonsterASC->TryActivateAbility(F.DiveSpecHandle)))
	{
		return false;
	}
	if (!F.StepUntilDiveStarted(*this))
	{
		return false;
	}

	// 돌진 방향이 고정된 뒤 플레이어를 옆으로 비켜 빗나가게 한다.
	F.Knight->SetActorLocation(FVector(1800.f, 1200.f, F.Knight->GetActorLocation().Z));

	bool bReachedOutcome = false;
	for (int32 Frame = 0; Frame < 180; ++Frame)
	{
		F.Step(1);
		if (F.IsPlayingMontage(F.FallMontage))
		{
			bReachedOutcome = true;
			break;
		}
	}
	if (FApp::CanEverRender())
	{
		AddInfo(TEXT("CanEverRender=true"));
	}
	const USkeletalMeshComponent* const Mesh = F.Janhyang->GetMesh();
	const FVector HeadLoc = Mesh ? Mesh->GetSocketLocation(TEXT("head")) : FVector::ZeroVector;
	AddInfo(FString::Printf(TEXT("NormalMiss end: Janhyang=%s Head=%s MoveMode=%d"),
		*F.Janhyang->GetActorLocation().ToCompactString(), *HeadLoc.ToCompactString(),
		static_cast<int32>(F.Janhyang->GetCharacterMovement()->MovementMode.GetValue())));
	TestTrue(TEXT("Normal miss transitioned to FallMontage"), bReachedOutcome);
	TestTrue(TEXT("Normal miss traveled full locked distance (X > 1500)"), F.Janhyang->GetActorLocation().X > 1500.f);
	TestEqual(TEXT("No active DiveBow Niagara remains after Outcome"), F.CountNiagaraComponents(F.BowAsset, true), 0);
	TestEqual(TEXT("No registered DiveBow Niagara remains after Outcome"), F.CountNiagaraComponents(F.BowAsset, false), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterDiveMidDiveParryTest, "Knight.Monster.DiveAttack.MidDiveParryStopsAndClearsVFX",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterDiveMidDiveParryTest::RunTest(const FString& Parameters)
{
	FDiveAttackTestFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	F.Knight->SetActorLocation(FVector(3000.f, 0.f, F.Knight->GetActorLocation().Z));
	if (!TestTrue(TEXT("Activate Dive ability"), F.MonsterASC->TryActivateAbility(F.DiveSpecHandle)))
	{
		return false;
	}
	if (!F.StepUntilDiveStarted(*this))
	{
		return false;
	}

	// 하강 궤적 후반부(고정 도착 거리 ~2867cm보다 앞)에 퍼펙트 가드 상태의 플레이어를 배치한다.
	F.Knight->SetActorLocationAndRotation(FVector(2600.f, 0.f, F.Knight->GetActorLocation().Z), FRotator(0.f, 180.f, 0.f));
	F.KnightASC->AddLooseGameplayTag(knightGameplayTags::State_Guarding);
	F.KnightASC->AddLooseGameplayTag(knightGameplayTags::State_Parrying);

	bool bParryOutcome = false;
	double MinCenterDist = TNumericLimits<double>::Max();
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		F.Step(1);
		if (const USkeletalMeshComponent* const Mesh = F.Janhyang->GetMesh())
		{
			const FVector Center = Mesh->GetSocketLocation(TEXT("head")) + F.Janhyang->GetActorQuat().RotateVector(FVector(133.3333f, 0.f, 0.f));
			MinCenterDist = FMath::Min(MinCenterDist, FVector::Distance(Center, F.Knight->GetActorLocation()));
		}
		if (F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_DiveParried)
			|| F.IsPlayingMontage(F.FallMontage))
		{
			bParryOutcome = true;
			break;
		}
	}
	const USkeletalMeshComponent* const Mesh = F.Janhyang->GetMesh();
	const FVector HeadLoc = Mesh ? Mesh->GetSocketLocation(TEXT("head")) : FVector::ZeroVector;
	AddInfo(FString::Printf(TEXT("MidDiveParry: Janhyang=%s Head=%s Knight=%s MinDist=%.1f DiveParried=%d"),
		*F.Janhyang->GetActorLocation().ToCompactString(), *HeadLoc.ToCompactString(),
		*F.Knight->GetActorLocation().ToCompactString(), MinCenterDist,
		F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_DiveParried) ? 1 : 0));
	TestTrue(TEXT("Mid-dive parry applied State.Monster.DiveParried"),
		F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_DiveParried));
	TestTrue(TEXT("Mid-dive parry entered DiveParried / FallMontage outcome"), bParryOutcome);
	// 히트스톱 이후에도 남은 거리(~2867cm)까지 미끄러지지 않는지 수 프레임 더 진행해 확인한다.
	F.Step(15);
	TestTrue(TEXT("Mid-dive parry stopped short of locked distance (X < 2700)"), F.Janhyang->GetActorLocation().X < 2700.f);
	TestEqual(TEXT("No active DiveBow Niagara remains after mid-dive parry"), F.CountNiagaraComponents(F.BowAsset, true), 0);
	TestEqual(TEXT("No registered DiveBow Niagara remains after mid-dive parry"), F.CountNiagaraComponents(F.BowAsset, false), 0);
	TestEqual(TEXT("No active DiveBoom Niagara remains after mid-dive parry"), F.CountNiagaraComponents(F.BoomAsset, true), 0);
	TestEqual(TEXT("No registered DiveBoom Niagara remains after mid-dive parry"), F.CountNiagaraComponents(F.BoomAsset, false), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterDiveMidDiveHitTest, "Knight.Monster.DiveAttack.MidDiveHitStopsAndClearsBow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterDiveMidDiveHitTest::RunTest(const FString& Parameters)
{
	FDiveAttackTestFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	F.Knight->SetActorLocation(FVector(3000.f, 0.f, F.Knight->GetActorLocation().Z));
	if (!TestTrue(TEXT("Activate Dive ability"), F.MonsterASC->TryActivateAbility(F.DiveSpecHandle)))
	{
		return false;
	}
	if (!F.StepUntilDiveStarted(*this))
	{
		return false;
	}

	// 하강 궤적 후반부(고정 도착 거리 ~2867cm보다 앞)에 가드·패링 없이 서 있는 플레이어를 배치해 직접 적중시킨다.
	F.Knight->SetActorLocationAndRotation(FVector(2600.f, 0.f, F.Knight->GetActorLocation().Z), FRotator(0.f, 180.f, 0.f));

	bool bHitOutcome = false;
	double MinCenterDist = TNumericLimits<double>::Max();
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		F.Step(1);
		if (const USkeletalMeshComponent* const Mesh = F.Janhyang->GetMesh())
		{
			const FVector Center = Mesh->GetSocketLocation(TEXT("head")) + F.Janhyang->GetActorQuat().RotateVector(FVector(133.3333f, 0.f, 0.f));
			MinCenterDist = FMath::Min(MinCenterDist, FVector::Distance(Center, F.Knight->GetActorLocation()));
		}
		if (F.IsPlayingMontage(F.StuckMontage))
		{
			bHitOutcome = true;
			break;
		}
	}
	const USkeletalMeshComponent* const Mesh = F.Janhyang->GetMesh();
	const FVector HeadLoc = Mesh ? Mesh->GetSocketLocation(TEXT("head")) : FVector::ZeroVector;
	AddInfo(FString::Printf(TEXT("MidDiveHit: Janhyang=%s Head=%s Knight=%s MinDist=%.1f"),
		*F.Janhyang->GetActorLocation().ToCompactString(), *HeadLoc.ToCompactString(),
		*F.Knight->GetActorLocation().ToCompactString(), MinCenterDist));
	TestTrue(TEXT("Mid-dive hit transitioned immediately to StuckMontage"), bHitOutcome);
	TestFalse(TEXT("Mid-dive hit did not apply DiveParried tag"),
		F.MonsterASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_DiveParried));

	// 히트스톱이 풀린 뒤에도 제자리에 멈춰 있는지 확인한다.
	F.Step(20);
	TestTrue(TEXT("Mid-dive hit stopped short of locked distance (X < 2700)"), F.Janhyang->GetActorLocation().X < 2700.f);
	TestEqual(TEXT("No active DiveBow Niagara remains after mid-dive hit"), F.CountNiagaraComponents(F.BowAsset, true), 0);
	TestEqual(TEXT("No registered DiveBow Niagara remains after mid-dive hit"), F.CountNiagaraComponents(F.BowAsset, false), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterDiveMidDiveCancelTest, "Knight.Monster.DiveAttack.MidDiveCancelStopsAndClearsVFX",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterDiveMidDiveCancelTest::RunTest(const FString& Parameters)
{
	FDiveAttackTestFixture F;
	if (!F.Setup(*this))
	{
		return false;
	}

	F.Knight->SetActorLocation(FVector(2200.f, 0.f, F.Knight->GetActorLocation().Z));
	if (!TestTrue(TEXT("Activate Dive ability"), F.MonsterASC->TryActivateAbility(F.DiveSpecHandle)))
	{
		return false;
	}
	if (!F.StepUntilDiveStarted(*this))
	{
		return false;
	}

	// 돌진이 조금 진행된 시점에 어빌리티를 강제 중단(격추·사망 상황)한다.
	F.Step(6);
	const double CancelX = F.Janhyang->GetActorLocation().X;
	F.MonsterASC->CancelAbilityHandle(F.DiveSpecHandle);
	F.Step(10);

	TestTrue(TEXT("Cancelled dive stopped moving near cancel point (delta X < 50)"),
		F.Janhyang->GetActorLocation().X - CancelX < 50.0);
	TestTrue(TEXT("Cancelled dive horizontal speed stopped"), F.Janhyang->GetVelocity().Size2D() < 10.f);
	TestEqual(TEXT("No active DiveBow Niagara remains after cancel"), F.CountNiagaraComponents(F.BowAsset, true), 0);
	TestEqual(TEXT("No registered DiveBow Niagara remains after cancel"), F.CountNiagaraComponents(F.BowAsset, false), 0);
	TestEqual(TEXT("No active DiveBoom Niagara remains after cancel"), F.CountNiagaraComponents(F.BoomAsset, true), 0);
	TestEqual(TEXT("No registered DiveBoom Niagara remains after cancel"), F.CountNiagaraComponents(F.BoomAsset, false), 0);
	return true;
}

#endif
