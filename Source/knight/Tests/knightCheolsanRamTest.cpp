// 철산 돌진(구르기 수업)이 출발 순간 타깃이 가까워도 취소되지 않는지 확인하는 자동화 테스트 (#1206)
//
// 실행 방법:
//   Automation RunTests Knight.Monster.Cheolsan.RamNoCancelWhenClose

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterChargeRam.h"
#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Engine/Engine.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "knightCharacter.h"
#include "Misc/ScopeExit.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightCheolsanRamNoCancelWhenCloseTest, "Knight.Monster.Cheolsan.RamNoCancelWhenClose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightCheolsanRamNoCancelWhenCloseTest::RunTest(const FString& Parameters)
{
	UClass* const MinotaurClass = LoadClass<AknightMonsterCharacterBase>(nullptr, TEXT("/Game/Knight/Creatures/Minotaur/BP_Minotaur.BP_Minotaur_C"));
	UClass* const RamClass = LoadClass<UknightGameplayAbility_MonsterChargeRam>(nullptr, TEXT("/Game/Knight/Creatures/Minotaur/Abilities/GA_Minotaur_Ram.GA_Minotaur_Ram_C"));
	if (!TestNotNull(TEXT("BP_Minotaur 로드"), MinotaurClass) || !TestNotNull(TEXT("GA_Minotaur_Ram 로드"), RamClass))
	{
		return false;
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
	AknightMonsterCharacterBase* const Monster = World->SpawnActor<AknightMonsterCharacterBase>(MinotaurClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	// 수업 최소 거리(400)보다 가까운 300cm 앞에 타깃(적대 팀인 나이트)을 둔다.
	UClass* const KnightClass = LoadClass<AknightCharacter>(nullptr, TEXT("/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"));
	if (!TestNotNull(TEXT("BP_Knight 로드"), KnightClass))
	{
		return false;
	}
	AknightCharacter* const Target = World->SpawnActor<AknightCharacter>(KnightClass, FVector(300.f, 0.f, 0.f), FRotator(0.f, 180.f, 0.f), Spawn);
	if (!TestNotNull(TEXT("철산 스폰"), Monster) || !TestNotNull(TEXT("타깃 스폰"), Target))
	{
		return false;
	}
	if (!Monster->HasActorBegunPlay())
	{
		Monster->DispatchBeginPlay();
	}
	// 화면에 그리지 않아도 몽타주(발 구르기 전 몸 돌리기 등)가 진행되게 한다.
	Monster->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (AAIController* const AI = Cast<AAIController>(Monster->GetController()))
	{
		if (UBrainComponent* const Brain = AI->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("RamNoCancelWhenCloseTest"));
		}
	}

	UknightTutorialMonsterComponent* const Trainer = Monster->FindComponentByClass<UknightTutorialMonsterComponent>();
	UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("튜토리얼 컴포넌트"), Trainer) || !TestNotNull(TEXT("타깃 컴포넌트"), Targeting) || !TestNotNull(TEXT("ASC"), ASC))
	{
		return false;
	}
	static_cast<UActorComponent*>(Trainer)->TickComponent(0.016f, LEVELTICK_All, nullptr);
	// 조우·분노 포효 같은 반응은 공격을 끊는다. 돌진만 보도록 반응을 막는다.
	ASC->BlockAbilitiesWithTags(FGameplayTagContainer(knightGameplayTags::Ability_HitReact));
	Targeting->NotifyPerceived(Target, true);
	Targeting->EvaluateTarget();
	if (!TestEqual(TEXT("타깃 지정"), Targeting->GetCurrentTarget(), static_cast<AActor*>(Target)))
	{
		return false;
	}

	const UknightGameplayAbility_MonsterChargeRam* const RamCDO = GetDefault<UknightGameplayAbility_MonsterChargeRam>(RamClass);
	TestTrue(TEXT("GA_Minotaur_Ram은 구르기 수업 돌진"), RamCDO->GetRollLessonDuration() >= 0.f);
	Trainer->SetChargeLessonMinRange(RamCDO->GetSelection().MinRange);
	ASC->AddLooseGameplayTags(RamCDO->GetSelection().RequiredOwnerTags);
	ASC->CancelAbilities();
	TestFalse(TEXT("반응 없음"), ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting));

	const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromClass(RamClass);
	if (!TestNotNull(TEXT("Ram 부여"), Spec) || !TestTrue(TEXT("Ram 발동"), ASC->TryActivateAbility(Spec->Handle)))
	{
		return false;
	}
	const FGameplayAbilitySpecHandle Handle = Spec->Handle;
	auto GetRam = [ASC, Handle]()
	{
		const FGameplayAbilitySpec* const Live = ASC->FindAbilitySpecFromHandle(Handle);
		return Live && Live->IsActive() ? Cast<UknightGameplayAbility_MonsterChargeRam>(Live->GetPrimaryInstance()) : nullptr;
	};

	// 발 구르기(PawSeconds)가 끝나고 출발하는 순간을 지나도록 돌린다. 타깃은 그대로 300cm 앞에 둔다.
	bool bDashed = false;
	for (int32 Frame = 0; Frame < 90 && !bDashed; ++Frame)
	{
		Target->SetActorLocation(Monster->GetActorLocation() + Monster->GetActorForwardVector() * 300.f);
		// 타이머 매니저는 엔진 프레임마다 한 번만 돈다. 테스트 안에서는 프레임 번호를 직접 넘긴다.
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 1.f / 30.f);
		const UknightGameplayAbility_MonsterChargeRam* const Ram = GetRam();
		if (!Ram)
		{
			break;
		}
		bDashed = Ram->IsDashing();
	}
	TestTrue(TEXT("가까워도 취소되지 않고 돌진을 시작함"), bDashed);
	return true;
}

#endif
