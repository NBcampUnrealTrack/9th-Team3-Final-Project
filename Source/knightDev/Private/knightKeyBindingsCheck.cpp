#if WITH_EDITOR
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MeleeAttack.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "EnhancedInputSubsystems.h"
#include "Input/KnightActionBindings.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "Input/knightInputConfig.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Screens/knightPauseMenu.h"
#include "Settings/KnightSettingsWidget.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Settings/knightSharedSettings.h"
#include "System/knightGameplayTags.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "UnrealClient.h"
#include "Widgets/knightSettingRow.h"
#include "knightCharacter.h"
#include "knightPlayerController.h"

namespace
{
using namespace knightGameplayTags;
const FKey TestAlternate = EKeys::ThumbMouseButton2;
const FGameplayTag& JumpInput()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump"));
	return Tag;
}

struct FObservedActivations
{
	TMap<FGameplayTag, int32> Counts;
	TSet<FName> LightSteps;
};

struct FKeyBindingsCheck
{
	TWeakObjectPtr<UGameInstance> Game;
	TSharedRef<FObservedActivations> Observed = MakeShared<FObservedActivations>();
	FString Mode, Output, Report;
	double Next = 0., Deadline = 0.;
	double NextGameTime = 0.;
	double ComboDeadline = 0.;
	FVector2D Pointer = FVector2D::ZeroVector;
	int32 Step = 0, Failures = 0, Assertions = 0;
	int32 PreviousLights = 0;

	bool Check(bool bPass, const TCHAR* What)
	{
		++Assertions;
		Failures += !bPass;
		Report += FString::Printf(TEXT("%s %s\n"), bPass ? TEXT("PASS") : TEXT("FAIL"), What);
		UE_LOG(LogTemp, Display, TEXT("KnightKeyBindings %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), What);
		return bPass;
	}

	bool Finish()
	{
		Report += FString::Printf(TEXT("assertions=%d failures=%d\n"), Assertions, Failures);
		FFileHelper::SaveStringToFile(Report, *Output);
		return false;
	}

	bool Advance(double Delay = .12)
	{
		++Step;
		Wait(Delay);
		return true;
	}

	void Wait(double Delay)
	{
		const auto* World = Game->GetWorld();
		if (World && Step != 16 && Step != 24 && !World->IsPaused() && World->GetAuthGameMode<AknightRaidGameMode>())
		{
			NextGameTime = World->GetTimeSeconds() + Delay;
			Next = 0.;
		}
		else
		{
			Next = FPlatformTime::Seconds() + Delay;
			NextGameTime = 0.;
		}
	}

	static void Input(AknightPlayerController& PC, FKey Key, EInputEvent Event)
	{
		PC.InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.f : 1.f));
	}

	static void Tap(AknightPlayerController& PC, FKey Key)
	{
		Input(PC, Key, IE_Pressed);
		Input(PC, Key, IE_Released);
	}

	static void PressUI(FKey Key)
	{
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
	}

	void Click(FVector2D Position, FKey Button = EKeys::LeftMouseButton)
	{
		auto& Slate = FSlateApplication::Get();
		Slate.ProcessMouseMoveEvent(FPointerEvent(0, Position, Pointer, {}, FKey(), 0, FModifierKeysState()));
		Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, Position, Position, {Button}, Button, 0, FModifierKeysState()));
		Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, Position, Position, {}, Button, 0, FModifierKeysState()));
		Pointer = Position;
	}

	static UknightSettingRow* FindRow(UWorld& World, FName Id)
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, Widgets, UknightSettingRow::StaticClass(), false);
		for (auto* Widget : Widgets)
		{
			auto* Row = CastChecked<UknightSettingRow>(Widget);
			if (Row->GetItem().Id == Id && Row->GetCachedGeometry().GetLocalSize().X > 0) return Row;
		}
		return nullptr;
	}

	static FKnightSettingItem FindItem(const UKnightSettingsWidget& Screen, FName Id)
	{
		TArray<FKnightSettingSection> Sections;
		Screen.GetTabSections(1, Sections);
		for (const auto& Section : Sections)
			for (const auto& Item : Section.Items)
				if (Item.Id == Id) return Item;
		return {};
	}

	static bool IsBound(AknightCharacter& Knight, FGameplayTag Tag, FKey Key)
	{
		auto* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Knight.GetController<APlayerController>()->GetLocalPlayer());
		const auto* Action = Knight.GetKnightInputConfig()->FindAbilityInputActionForTag(Tag, false);
		return InputSubsystem && Action && InputSubsystem->QueryKeysMappedToAction(Action).Contains(Key);
	}

	static const UknightGameplayAbility_HeavyAttack* ActiveCharge(const UknightAbilitySystemComponent& ASC)
	{
		for (const auto& Spec : ASC.GetActivatableAbilities())
			if (const auto* Heavy = Cast<UknightGameplayAbility_HeavyAttack>(Spec.GetPrimaryInstance()); Heavy && Heavy->IsActive()) return Heavy;
		return nullptr;
	}

	bool CheckLegacyBindings()
	{
		const auto* PC = Game->GetFirstLocalPlayerController();
		const auto* Player = PC ? PC->GetLocalPlayer() : nullptr;
		if (!Player) return true;
		auto* Shared = Player->GetSubsystem<UknightSettingsSubsystem>()->GetSharedSettings();
		auto* Keys = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()->GetUserSettings();
		if (!Shared || !Keys) return true;
		const TPair<FName, FKey> Previous[] = {{TEXT("Boost"), EKeys::LeftControl}, {TEXT("Jump"), EKeys::SpaceBar},
			{TEXT("Skill1"), EKeys::Q}, {TEXT("AttackSecondary"), EKeys::ThumbMouseButton}, {TEXT("UseItem"), EKeys::F9}};
		if (Mode == TEXT("LegacySeed"))
		{
			for (const auto& Old : Previous)
			{
				FMapPlayerKeyArgs Args;
				Args.MappingName = Old.Key;
				Args.NewKey = Old.Value;
				Args.Slot = EPlayerMappableKeySlot::First;
				FGameplayTagContainer Failure;
				Keys->MapPlayerKey(Args, Failure);
				Check(Failure.IsEmpty(), *FString::Printf(TEXT("fixture saved old row %s"), *Old.Key.ToString()));
			}
			Keys->SaveSettings();
			auto* Legacy = NewObject<UknightSharedSettings>();
			const auto* Version = FindFProperty<FIntProperty>(Legacy->GetClass(), TEXT("SavedDataVersion"));
			if (Version) Version->SetPropertyValue_InContainer(Legacy, 1);
			Check(Version && UGameplayStatics::SaveGameToSlot(Legacy, UknightSettingsSubsystem::SlotName, Shared->GetPlatformUserIndex()),
				TEXT("wrote isolated version-1 settings fixture"));
		}
		else
		{
			const TPair<FName, FKey> Current[] = {{TEXT("Boost"), EKeys::SpaceBar}, {TEXT("Jump"), EKeys::LeftControl},
				{TEXT("Skill1"), EKeys::Tab}, {TEXT("AttackSecondary"), EKeys::LeftMouseButton}, {TEXT("UseItem"), EKeys::F9}};
			for (const auto& Entry : Current)
			{
				const auto* Mapping = Keys->FindCurrentMappingForSlot(Entry.Key, EPlayerMappableKeySlot::First);
				Check(Mapping && Mapping->GetCurrentKey() == Entry.Value,
					*FString::Printf(TEXT("legacy effective row %s = %s"), *Entry.Key.ToString(), *Entry.Value.GetFName().ToString()));
			}
			const auto* Saved = Cast<UknightSharedSettings>(UGameplayStatics::LoadGameFromSlot(UknightSettingsSubsystem::SlotName, Shared->GetPlatformUserIndex()));
			Check(Saved && Saved->GetSavedDataVersion() == UknightSharedSettings::KeyboardDefaultsVersion,
				TEXT("migrated version persisted to the isolated file"));
		}
		return Finish();
	}

	bool Tick(float)
	{
		if (!Game.IsValid() || FPlatformTime::Seconds() > Deadline)
		{
			Check(false, *FString::Printf(TEXT("timeout at step %d"), Step));
			return Finish();
		}
		if (FPlatformTime::Seconds() < Next) return true;
		auto* World = Game->GetWorld();
		auto* Flow = Game->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Saves = Game->GetSubsystem<UknightSaveSubsystem>();
		if (!World || !World->HasBegunPlay() || Flow->IsTravelPending() || Saves->IsSaveInFlight()) return true;
		if (World->GetTimeSeconds() < NextGameTime) return true;
		if (const auto* Loading = Game->GetSubsystem<ULoadingScreenManager>(); Loading && Loading->GetLoadingScreenDisplayStatus()) return true;
		if (Mode.StartsWith(TEXT("Legacy"))) return CheckLegacyBindings();
		const bool bSeed = Mode == TEXT("Seed");
		if (Step == 0)
		{
			const FString SlotId = TEXT("KeyBindings");
			if (!Check(Saves->DoesSlotExist(SlotId) != bSeed && Saves->SelectSlot(SlotId), TEXT("expected isolated slot state"))) return Finish();
			if (bSeed)
			{
				auto* Save = Saves->GetSaveGame();
				Save->bHasTutorialProgressData = true;
				Save->TutorialProgress = EKnightTutorialProgress::Completed;
				Saves->RequestSave();
			}
			Check(Flow->RequestOpenMainMenu(), TEXT("lobby travel request"));
			return Advance();
		}
		if (Step == 1)
		{
			if (Flow->GetCurrentFlowState() != EKnightFlowState::MainMenu) return true;
			FText Reason;
			Check(Flow->RequestStartQuest(TEXT("Quest_0001"), Reason), TEXT("actual normal raid travel request"));
			return Advance();
		}
		auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>();
		auto* PC = Cast<AknightPlayerController>(Game->GetFirstLocalPlayerController());
		auto* Knight = PC ? Cast<AknightCharacter>(PC->GetPawn()) : nullptr;
		auto* ASC = Knight ? Cast<UknightAbilitySystemComponent>(Knight->GetAbilitySystemComponent()) : nullptr;
		if (!Raid || Raid->IsBossEntranceBlocking() || !ASC || !Knight->GetKnightInputConfig() || !World->GetGameState<AknightRaidGameState>()
			|| World->GetGameState<AknightRaidGameState>()->GetRaidPhase() < EknightRaidPhase::Explore) return true;
		auto Count = [this](FGameplayTag Tag) { return Observed->Counts.FindRef(Tag); };
		switch (Step)
		{
		case 2:
		{
			const auto* InputSystem = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
			const auto* BoostAction = Knight->GetKnightInputConfig()->FindAbilityInputActionForTag(InputTag_Boost, false);
			const auto Live = FKnightActionBindings::Resolve(InputSystem, BoostAction);
			const auto SettingsRow = FKnightActionBindings::ForSettingsRow(InputSystem, BoostAction, TEXT("Boost"));
			Check(Live.PrimaryKey() == EKeys::SpaceBar && Live.AlternateKey() == (bSeed ? FKey() : TestAlternate)
				&& Live.GamepadKey() == EKeys::Gamepad_FaceButton_Right, TEXT("live prompt resolves ordered primary, alternate and pad"));
			Check(Live.PrimaryKey() == SettingsRow.PrimaryKey() && Live.AlternateKey() == SettingsRow.AlternateKey()
				&& Live.GamepadKey() == SettingsRow.GamepadKey(), TEXT("settings and gameplay prompts agree"));
		}
			for (const auto& Target : Raid->GetTargetMonsters())
			{
				if (!Target.IsValid()) continue;
				if (auto* AI = Target->GetController<AAIController>())
				{
					AI->StopMovement();
					if (auto* Brain = AI->FindComponentByClass<UBrainComponent>()) Brain->StopLogic(TEXT("Isolated input verification"));
				}
				Target->GetAbilitySystemComponent()->CancelAllAbilities();
			}
			Check(IsBound(*Knight, InputTag_Boost, EKeys::SpaceBar) && IsBound(*Knight, InputTag_StanceSwitch, EKeys::Tab)
				&& IsBound(*Knight, JumpInput(), bSeed ? EKeys::LeftControl : EKeys::K), TEXT("new defaults or saved custom primary are active"));
			Check(IsBound(*Knight, InputTag_Boost, TestAlternate) == !bSeed, TEXT("empty alternate by default and saved alternate active after restart"));
			Check(IsBound(*Knight, InputTag_Attack_Primary, EKeys::LeftMouseButton) && IsBound(*Knight, InputTag_Attack_Secondary, EKeys::LeftMouseButton),
				TEXT("both attack actions resolve the authored mouse key"));
			Check(IsBound(*Knight, InputTag_Attack_Primary, EKeys::Gamepad_RightShoulder) && IsBound(*Knight, InputTag_Attack_Secondary, EKeys::Gamepad_RightTrigger)
				&& IsBound(*Knight, InputTag_Boost, EKeys::Gamepad_FaceButton_Right) && IsBound(*Knight, JumpInput(), EKeys::Gamepad_FaceButton_Bottom),
				TEXT("gamepad gameplay mappings unchanged"));
			ASC->AbilityActivatedCallbacks.AddLambda([Data = Observed](UGameplayAbility* Ability)
			{
				const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
				if (!Spec) return;
				for (const FGameplayTag& Tag : Spec->GetDynamicSpecSourceTags()) ++Data->Counts.FindOrAdd(Tag);
				if (Spec->GetDynamicSpecSourceTags().HasTagExact(InputTag_Attack_Primary)) Data->LightSteps.Add(Ability->GetClass()->GetFName());
			});
			Input(*PC, EKeys::W, IE_Pressed);
			Step = 20;
			Wait(.20);
			return true;
		case 20:
			Input(*PC, bSeed ? EKeys::SpaceBar : TestAlternate, IE_Pressed);
			Step = 3;
			Wait(.18);
			return true;
		case 3:
			Input(*PC, bSeed ? EKeys::SpaceBar : TestAlternate, IE_Released);
			Input(*PC, EKeys::W, IE_Released);
			Check(Count(InputTag_Boost) == 1 && ASC->HasMatchingGameplayTag(State_Rolling), TEXT("move plus key activates one actual roll"));
			return Advance(1.2);
		case 4:
			Input(*PC, bSeed ? EKeys::LeftControl : EKeys::K, IE_Pressed);
			return Advance();
		case 5:
			Input(*PC, bSeed ? EKeys::LeftControl : EKeys::K, IE_Released);
			Check(Count(JumpInput()) == 1 && Knight->GetCharacterMovement()->IsFalling(), TEXT("actual jump and airborne movement"));
			return Advance(1.2);
		case 6:
			if (!UknightGameplayAbility_MeleeAttack::IsWeaponInHandFor(Knight))
			{
				Input(*PC, EKeys::Gamepad_RightShoulder, IE_Pressed);
				Step = 21;
				Wait(.10);
				return true;
			}
			Input(*PC, EKeys::Tab, IE_Pressed);
			Step = 23;
			Wait(.12);
			return true;
		case 21:
			Input(*PC, EKeys::Gamepad_RightShoulder, IE_Released);
			Step = 22;
			Wait(1.35);
			return true;
		case 22:
			Check(UknightGameplayAbility_MeleeAttack::IsWeaponInHandFor(Knight), TEXT("gameplay input draws weapon before stance switch"));
			Observed->Counts.Remove(InputTag_Attack_Primary);
			Observed->LightSteps.Reset();
			Step = 6;
			return true;
		case 23:
			Input(*PC, EKeys::Tab, IE_Released);
			Step = 7;
			Wait(1.2);
			return true;
		case 7:
			Check(Count(InputTag_StanceSwitch) == 1 && ASC->HasMatchingGameplayTag(State_Stance_TwoHanded), TEXT("Tab performs actual stance transition"));
			Input(*PC, EKeys::LeftMouseButton, IE_Pressed);
			return Advance(.10);
		case 8:
			Check(Count(InputTag_Attack_Primary) == 0 && Count(InputTag_Attack_Secondary) == 0, TEXT("short mouse press never attacks before release"));
			Input(*PC, EKeys::LeftMouseButton, IE_Released);
			ComboDeadline = World->GetTimeSeconds() + 2.;
			return Advance(.07);
		case 9:
			if (Count(InputTag_Attack_Primary) != 1 || Count(InputTag_Attack_Secondary) != 0)
			{
				Check(false, TEXT("short release queues only one light attack"));
				return Finish();
			}
			if (!ASC->HasMatchingGameplayTag(Window_Combo))
			{
				if (World->GetTimeSeconds() < ComboDeadline) return true;
				Check(false, TEXT("first light attack opened the actual combo window"));
				return Finish();
			}
			Tap(*PC, EKeys::LeftMouseButton);
			return Advance(.25);
		case 10:
			Check(Count(InputTag_Attack_Primary) >= 2 && Observed->LightSteps.Num() >= 2 && Count(InputTag_Attack_Secondary) == 0,
				TEXT("successive mouse taps activate distinct light combo steps without charge"));
			return Advance(1.6);
		case 11:
			PreviousLights = Count(InputTag_Attack_Primary);
			Input(*PC, EKeys::LeftMouseButton, IE_Pressed);
			return Advance(.70);
		case 12:
		{
			float Alpha = 0.f;
			const auto* Heavy = ActiveCharge(*ASC);
			Check(Heavy && !Heavy->GetHapticReleaseAlpha(Alpha) && Count(InputTag_Attack_Secondary) == 1
				&& Count(InputTag_Attack_Primary) == PreviousLights, TEXT("hold starts charge once, still no light or release"));
			Input(*PC, EKeys::LeftMouseButton, IE_Released);
			return Advance(.18);
		}
		case 13:
		{
			float Alpha = 0.f;
			const auto* Heavy = ActiveCharge(*ASC);
			Check(Heavy && Heavy->GetHapticReleaseAlpha(Alpha) && Alpha > 0.f && Count(InputTag_Attack_Primary) == PreviousLights,
				TEXT("button release produces a charged strike only"));
			ComboDeadline = World->GetTimeSeconds() + 8.;
			return Advance();
		}
		case 14:
			if (ActiveCharge(*ASC) && World->GetTimeSeconds() < ComboDeadline) return true;
			Check(!ActiveCharge(*ASC), TEXT("charged strike ends before testing gamepad"));
			PreviousLights = Count(InputTag_Attack_Primary);
			Input(*PC, EKeys::Gamepad_RightShoulder, IE_Pressed);
			return Advance();
		case 15:
			Check(Count(InputTag_Attack_Primary) > PreviousLights, TEXT("gamepad light attack still activates on press"));
			Input(*PC, EKeys::Gamepad_RightShoulder, IE_Released);
			Input(*PC, EKeys::Gamepad_Special_Right, IE_Pressed);
			Step = 24;
			Wait(.5);
			return true;
		case 24:
		{
			TArray<UUserWidget*> Menus;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Menus, UknightPauseMenu::StaticClass(), false);
			for (auto* Menu : Menus)
			{
				if (!CastChecked<UknightPauseMenu>(Menu)->IsActivated()) continue;
				Input(*PC, EKeys::Gamepad_Special_Right, IE_Released);
				const FGeometry& Button = Menu->GetWidgetFromName(TEXT("Btn_Settings"))->GetCachedGeometry();
				Click(Button.LocalToAbsolute(Button.GetLocalSize() * .5f));
				if (!PC->GetOpenSettingsWidget()) return true;
				Check(World->IsPaused(), TEXT("pad pause opens real settings without resuming the raid"));
				PC->GetOpenSettingsWidget()->SetTab(1);
				Step = 16;
				Wait(.45);
				break;
			}
			return true;
		}
		}
		auto* Screen = PC->GetOpenSettingsWidget();
		if (!Screen)
		{
			Check(false, TEXT("settings remains open"));
			return Finish();
		}
		if (!bSeed)
		{
			if (Step == 26)
			{
				Check(IsBound(*Knight, JumpInput(), EKeys::LeftControl) && !IsBound(*Knight, JumpInput(), EKeys::K)
					&& IsBound(*Knight, InputTag_Boost, EKeys::SpaceBar) && !IsBound(*Knight, InputTag_Boost, TestAlternate),
					TEXT("default restore rebuilds live keys and removes the copied alternate"));
				return Finish();
			}
			Check(FindItem(*Screen, TEXT("Boost")).SecondaryKey == TestAlternate && FindItem(*Screen, TEXT("Jump")).Value == TEXT("K"),
				TEXT("both persisted keys shown in settings after restart"));
			Screen->RestoreDefaults();
			Check(FindItem(*Screen, TEXT("Jump")).Value == TEXT("LeftControl") && FindItem(*Screen, TEXT("Boost")).Value == TEXT("SpaceBar")
				&& !FindItem(*Screen, TEXT("Boost")).SecondaryKey.IsValid() && FindItem(*Screen, TEXT("Skill1")).Value == TEXT("Tab")
				&& FindItem(*Screen, TEXT("AttackSecondary")).Value == TEXT("LeftMouseButton"), TEXT("restore defaults stages all new bindings and clears alternate"));
			Screen->Apply();
			if (Screen->IsDisplayConfirmShown()) Screen->KeepDisplay();
			const auto* Status = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("Txt_Status")));
			Check(!Screen->IsDirty(), *FString::Printf(TEXT("default bindings apply and save: %s"), Status ? *Status->GetText().ToString() : TEXT("")));
			Step = 26;
			Wait(.5);
			return true;
		}
		auto* Boost = FindRow(*World, TEXT("Boost"));
		if (!Boost) return true;
		auto Cell = [](UknightSettingRow& Row, bool bSecondary)
		{
			const FGeometry& Control = Row.GetWidgetFromName(TEXT("SizeBox_Control"))->GetCachedGeometry();
			return Control.LocalToAbsolute(Control.GetLocalSize() * FVector2D(bSecondary ? .75f : .25f, .5f));
		};
		switch (Step)
		{
		case 16:
			Boost->SetFocus();
			return Advance(.35);
		case 17:
			Click(Cell(*Boost, true));
			Check(Boost->IsCapturingKey(), TEXT("mouse click enters alternate cell capture"));
			PressUI(EKeys::Escape);
			Check(!Boost->IsCapturingKey() && !FindItem(*Screen, TEXT("Boost")).SecondaryKey.IsValid(), TEXT("Esc cancels capture without changing the slot"));
			Click(Cell(*Boost, true));
			Click(Cell(*Boost, true), TestAlternate);
			Check(FindItem(*Screen, TEXT("Boost")).SecondaryKey == TestAlternate, TEXT("mouse button assigned to the alternate cell"));
			return Advance();
		case 18:
			PressUI(EKeys::Delete);
			Check(!FindItem(*Screen, TEXT("Boost")).SecondaryKey.IsValid(), TEXT("Delete clears the selected alternate"));
			Click(Cell(*Boost, true));
			PressUI(EKeys::W);
			Check(!FindItem(*Screen, TEXT("Boost")).SecondaryKey.IsValid(), TEXT("assignment conflicting with movement is rejected"));
			Click(Cell(*Boost, true));
			Click(Cell(*Boost, true), TestAlternate);
			Screen->EditKeyBinding(TEXT("Jump"), EKeys::K, false);
			Check(Screen->IsDirty() && FindItem(*Screen, TEXT("Boost")).SecondaryKey == TestAlternate, TEXT("primary and alternate stored together as draft"));
			FScreenshotRequest::RequestScreenshot(FPaths::GetPath(Output) / TEXT("Controls.png"), true, false);
			return Advance(.4);
		case 19:
			Screen->Apply();
			Check(!Screen->IsDirty(), TEXT("primary and alternate saved by Apply"));
			Screen->FocusSettings();
			Step = 25;
			Wait(.25);
			return true;
		case 25:
			PressUI(EKeys::Gamepad_RightShoulder);
			Check(Screen->GetCurrentTab() == 2, TEXT("gamepad shoulder still navigates settings tabs"));
			return Finish();
		}
		return Finish();
	}
};

FAutoConsoleCommandWithWorldAndArgs KeyBindingsCheck(TEXT("knight.KeyBindingsCheck"), TEXT("Runs isolated combat and settings binding checks in PIE."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Namespace, Dir, Output;
		if (!World || World->WorldType != EWorldType::PIE || Args.Num() != 1
			|| (Args[0] != TEXT("Seed") && Args[0] != TEXT("Restore") && Args[0] != TEXT("LegacySeed") && Args[0] != TEXT("LegacyCheck"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace) || !Namespace.StartsWith(TEXT("KeyBindingsTest"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), Dir) || !Dir.Contains(TEXT("KeyBindingsTest"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightKeyBindingsOut="), Output)) return;
		auto Run = MakeShared<FKeyBindingsCheck>();
		Run->Game = World->GetGameInstance();
		Run->Mode = Args[0];
		Run->Output = Output;
		Run->Deadline = FPlatformTime::Seconds() + 230;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }), .05f);
	}), ECVF_Cheat);
}
#endif
