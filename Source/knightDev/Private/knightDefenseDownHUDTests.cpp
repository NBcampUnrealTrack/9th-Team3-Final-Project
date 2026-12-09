// #915 방어력 감소(방깎) HUD 연동 (ViewModel·시스템 통신 로그 중복/겹침 차단) 자동화 테스트
//
// 실행 방법:
//   Automation RunTests Knight.UI.DefenseDownHUD

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HUD/knightHUDMessageLog.h"
#include "System/knightGameplayTags.h"
#include "ViewModels/knightVM_PlayerStatus.h"

#if WITH_DEV_AUTOMATION_TESTS

struct FKnightDefenseDownHUDTestAccess
{
	static void SetupMessageLog(UknightHUDMessageLog& LogWidget, UknightVM_PlayerStatus& VM, APlayerController& PC)
	{
		LogWidget.SetOwningPlayer(&PC);
		LogWidget.Initialize();
		if (!LogWidget.WidgetTree)
		{
			LogWidget.WidgetTree = NewObject<UWidgetTree>(&LogWidget);
		}
		if (!LogWidget.Box_Lines)
		{
			LogWidget.Box_Lines = LogWidget.WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Box_Lines"));
			LogWidget.WidgetTree->RootWidget = LogWidget.Box_Lines;
		}
		if (!LogWidget.Messages)
		{
			LogWidget.Messages = NewObject<UknightHUDMessageData>(&LogWidget);
		}
		LogWidget.BindPlayerStatusViewModel(&VM);
	}

	static int32 GetActiveLineCount(const UknightHUDMessageLog& LogWidget)
	{
		return LogWidget.Lines.Num();
	}

	static FString GetLineText(const UknightHUDMessageLog& LogWidget, const int32 Index)
	{
		if (!LogWidget.Lines.IsValidIndex(Index))
		{
			return FString();
		}
		const UCommonTextBlock* const Label = LogWidget.Lines[Index].Text.Get();
		return Label ? Label->GetText().ToString() : FString();
	}

	static void ExpireDefenseDown(UAbilitySystemComponent& ASC, const int32 TargetStacks)
	{
		FGameplayEffectQuery Query;
		Query.CustomMatchDelegate.BindLambda([](const FActiveGameplayEffect& Effect)
		{
			return !Effect.IsPendingRemove && Effect.Spec.Def && Effect.Spec.Def->IsA<UknightGameplayEffect_DefenseDown>();
		});
		for (const FActiveGameplayEffectHandle Handle : ASC.GetActiveEffects(Query))
		{
			const FActiveGameplayEffect* const Active = ASC.GetActiveGameplayEffect(Handle);
			const int32 Current = Active ? Active->Spec.GetStackCount() : 0;
			if (Current > TargetStacks)
			{
				ASC.RemoveActiveGameplayEffect(Handle, Current - TargetStacks);
			}
			break;
		}
	}
};

namespace
{
	struct FDefenseDownHUDFixture
	{
		UWorld* World = nullptr;
		APlayerController* PC = nullptr;
		APawn* Pawn = nullptr;
		UknightAbilitySystemComponent* ASC = nullptr;
		UknightCoreAttributeSet* CoreSet = nullptr;
		UknightVM_PlayerStatus* VM = nullptr;

		bool Setup(FAutomationTestBase& Test)
		{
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
			PC = World->SpawnActor<APlayerController>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			Pawn = World->SpawnActor<APawn>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			if (!Test.TestNotNull(TEXT("PC spawned"), PC) || !Test.TestNotNull(TEXT("Pawn spawned"), Pawn))
			{
				return false;
			}
			PC->SetPawn(Pawn);

			ASC = NewObject<UknightAbilitySystemComponent>(Pawn, TEXT("TestASC"));
			ASC->RegisterComponent();
			CoreSet = NewObject<UknightCoreAttributeSet>(Pawn, TEXT("TestCoreSet"));
			ASC->AddAttributeSetSubobject(CoreSet);
			ASC->InitAbilityActorInfo(Pawn, Pawn);
			CoreSet->InitMaxHealth(100.f);
			CoreSet->InitHealth(100.f);
			CoreSet->InitDefense(100.f);

			VM = NewObject<UknightVM_PlayerStatus>(World);
			VM->Bind(ASC, nullptr);
			return true;
		}

		void ApplyDefenseDown(const int32 Stacks = 1) const
		{
			const UknightGameplayEffect_DefenseDown* const CDO = GetDefault<UknightGameplayEffect_DefenseDown>();
			FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
			FGameplayEffectSpec Spec(CDO, Ctx, 1.f);
			Spec.SetStackCount(Stacks);
			ASC->ApplyGameplayEffectSpecToSelf(Spec);
		}

		void Cleanup()
		{
			if (VM)
			{
				VM->Unbind();
				VM = nullptr;
			}
			if (World)
			{
				World->DestroyWorld(false);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World);
				}
				World->RemoveFromRoot();
				World = nullptr;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightDefenseDownHUDStackTest, "Knight.UI.DefenseDownHUD.ViewModelStacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightDefenseDownHUDStackTest::RunTest(const FString& Parameters)
{
	FDefenseDownHUDFixture Fix;
	if (!Fix.Setup(*this))
	{
		Fix.Cleanup();
		return false;
	}

	TestEqual(TEXT("Initial stacks 0"), Fix.VM->GetDefenseDownStacks(), 0);
	TestEqual(TEXT("Initial remaining 0"), Fix.VM->GetDefenseDownTimeRemaining(), 0.f);

	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("Stack 1"), Fix.VM->GetDefenseDownStacks(), 1);
	TestTrue(TEXT("Remaining > 0 on stack 1"), Fix.VM->GetDefenseDownTimeRemaining() > 0.f);

	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("Stack 2"), Fix.VM->GetDefenseDownStacks(), 2);

	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("Stack 3 capped"), Fix.VM->GetDefenseDownStacks(), 3);

	FKnightDefenseDownHUDTestAccess::ExpireDefenseDown(*Fix.ASC, 2);
	TestEqual(TEXT("Decayed 3 -> 2"), Fix.VM->GetDefenseDownStacks(), 2);

	FKnightDefenseDownHUDTestAccess::ExpireDefenseDown(*Fix.ASC, 1);
	TestEqual(TEXT("Decayed 2 -> 1"), Fix.VM->GetDefenseDownStacks(), 1);

	Fix.ASC->AddLooseGameplayTag(knightGameplayTags::State_Dead);
	TestEqual(TEXT("Cleared immediately on State.Dead"), Fix.VM->GetDefenseDownStacks(), 0);

	Fix.Cleanup();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightDefenseDownHUDMessageLogTest, "Knight.UI.DefenseDownHUD.MessageLogDedup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightDefenseDownHUDMessageLogTest::RunTest(const FString& Parameters)
{
	FDefenseDownHUDFixture Fix;
	if (!Fix.Setup(*this))
	{
		Fix.Cleanup();
		return false;
	}

	UClass* const MsgLogClass = LoadClass<UknightHUDMessageLog>(nullptr, TEXT("/Game/Knight/UI/HUD/WBP_HUDMessageLog.WBP_HUDMessageLog_C"));
	if (!TestNotNull(TEXT("WBP_HUDMessageLog class loaded"), MsgLogClass))
	{
		Fix.Cleanup();
		return false;
	}
	UknightHUDMessageLog* const LogWidget = NewObject<UknightHUDMessageLog>(Fix.World, MsgLogClass);
	if (!TestNotNull(TEXT("MessageLog widget allocated"), LogWidget))
	{
		Fix.Cleanup();
		return false;
	}
	FKnightDefenseDownHUDTestAccess::SetupMessageLog(*LogWidget, *Fix.VM, *Fix.PC);

	// 0 -> 1: 첫 적용 [SYSTEM] 1줄 생성
	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("0->1 adds 1 line"), FKnightDefenseDownHUDTestAccess::GetActiveLineCount(*LogWidget), 1);
	const FString FirstText = FKnightDefenseDownHUDTestAccess::GetLineText(*LogWidget, 0);
	TestTrue(TEXT("Contains [SYSTEM]"), FirstText.Contains(TEXT("[SYSTEM]")));
	TestTrue(TEXT("Contains applied text"), FirstText.Contains(TEXT("외부 장갑 부식")));

	// 1 -> 2: 무출력 유지
	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("1->2 stays 1 line"), FKnightDefenseDownHUDTestAccess::GetActiveLineCount(*LogWidget), 1);

	// 2 -> 3: 활성 방깎 줄이 남아 있으므로 새 줄을 쌓지 않고 제자리 교체(여전히 1줄)
	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("2->3 replaces in place (no overlap)"), FKnightDefenseDownHUDTestAccess::GetActiveLineCount(*LogWidget), 1);
	const FString CriticalText = FKnightDefenseDownHUDTestAccess::GetLineText(*LogWidget, 0);
	TestTrue(TEXT("Replaced text is critical"), CriticalText.Contains(TEXT("장갑 부식 심화")));

	// 3 -> 2 -> 1 -> 0 감소 시 추가 로그 없음
	FKnightDefenseDownHUDTestAccess::ExpireDefenseDown(*Fix.ASC, 2);
	FKnightDefenseDownHUDTestAccess::ExpireDefenseDown(*Fix.ASC, 1);
	FKnightDefenseDownHUDTestAccess::ExpireDefenseDown(*Fix.ASC, 0);
	TestEqual(TEXT("Decay emits no extra line"), FKnightDefenseDownHUDTestAccess::GetActiveLineCount(*LogWidget), 1);

	// 쿨타임 내 0 -> 1 재진입 시 도배 차단
	Fix.ApplyDefenseDown(1);
	TestEqual(TEXT("Re-apply within cooldown does not duplicate"), FKnightDefenseDownHUDTestAccess::GetActiveLineCount(*LogWidget), 1);
	TestTrue(TEXT("Line remains critical text without re-triggering"), FKnightDefenseDownHUDTestAccess::GetLineText(*LogWidget, 0).Contains(TEXT("장갑 부식 심화")));

	LogWidget->ClearLines();
	Fix.Cleanup();
	return true;
}

#endif

