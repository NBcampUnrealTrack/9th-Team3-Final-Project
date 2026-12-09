// Opt-in standalone editor check with an isolated save profile.
#if WITH_EDITOR
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Editor.h"
#include "Camera/knightFinalUltimateCameraComponent.h"
#include "Combat/knightFinalUltimateExecutionComponent.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "HUD/knightHUDUltimatePrompt.h"
#include "Input/knightInputConfig.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "knightItemDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidIntroTrigger.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightRaidResultScreen.h"
#include "Screens/knightConfirmModal.h"
#include "Screens/knightPauseMenu.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"
#include "Settings/KnightSettingsWidget.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Settings/knightSharedSettings.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "knightCharacter.h"
#include "knightFinalUltimateInteractionProbe.h"

namespace
{
struct FFinalUltimateEntryCheck
{
	TWeakObjectPtr<UGameInstance> Game;
	TWeakObjectPtr<AknightMonsterCharacterBase> HardBoss;
	int32 Step = 0;
	int32 Failures = 0;
	double Deadline = 0.;

	float PausedRecord = 0.f;
	float RawAtLethal = 0.f;
	float RemainingAtLethal = 0.f;
	float RawAtStart = 0.f;
	float RawAtExecution = 0.f;
	float RetryStart = -1.f;
	int32 LastStabbedRound = 0;
	int64 NormalWallet = 0;
	int64 HardWallet = 0;
	int32 HardClearCount = 0;
	TMap<FPrimaryAssetId, int32> HardItems;
	FGuid HardRunId;
	FName HardQuestId;
	FName FailureRoute;
	FString SaveNamespace;
	TWeakObjectPtr<UknightRaidDefinition> ShortenedRaid;
	double ExceptionStartedAt = 0.;
	float OriginalTimeLimit = 0.f;
	FDelegateHandle UltimateEventHandle;
	int32 UltimateEvents = 0;
	TStrongObjectPtr<UknightFinalUltimateInteractionProbe> InteractionProbe;
	FName DownQuest;
	bool bStartedApproach = false;
	bool bCameraRestoredAtAttack = false;
	bool bCapturedIntro = false;
	bool bCheckedCut = false;
	bool bCapturedResult = false;
	int32 RoundBeingTested = 0;
	bool bTestingDownedCore = false;
	int32 InputStep = 0;
	int32 RequestsBefore = 0;
	double InputAt = 0.;
	FKey InteractionKey;

	// Optional screenshot regression, run with a fresh raid slot and an isolated settings profile.
	FString GuideShots;
	int32 StatusSample = 0;
	int32 PromptSample = 0;
	double SampleAfter = 0.;
	uint64 StatusStartFrame = 0;

	void AimAtBoss(APlayerController& PC, AknightMonsterCharacterBase& Boss, float Distance)
	{
		APawn* Pawn = PC.GetPawn();
		const FVector Target = Boss.GetActorLocation();
		FVector Position = Target + Boss.GetActorForwardVector().GetSafeNormal2D() * Distance;
		Position.Z = Pawn->GetActorLocation().Z;
		Pawn->SetActorLocation(Position, false, nullptr, ETeleportType::TeleportPhysics);
		PC.SetControlRotation((Target - Position).Rotation());
	}

	bool SampleGuide(APlayerController& PC, int32& Sample, bool bPrompt)
	{
		if (Sample >= 6) return true;
		if (FPlatformTime::Seconds() < SampleAfter || FScreenshotRequest::IsScreenshotRequested()) return false;
		// Allow the readout boot animation and the two message fades to finish, even on a slow GPU.
		if (!bPrompt && Sample == 1 && GFrameCounter - StatusStartFrame < 9) return false;
		const int32 Index = Sample / 2;
		const TCHAR* Keys[] = { TEXT("GuideNormal"), TEXT("GuideLarge"), TEXT("GuideExtraLarge") };
		const float Expected[] = { 1.15f, 1.35f, 1.55f };
		if (Sample % 2 == 0)
		{
			auto* Screen = CreateWidget<UKnightSettingsWidget>(&PC, UKnightSettingsWidget::GetSharedWidgetClass());
			if (!Screen) { Check(false, TEXT("settings widget is available")); Sample = 6; return true; }
			const TSharedRef<SWidget> SlateScreen = Screen->TakeWidget();
			Screen->Open();
			Screen->SetTab(2);
			Screen->OptionEdited(TEXT("CombatGuideTextSize"), Keys[Index]);
			Screen->Apply();
			Check(FMath::IsNearlyEqual(UknightSettingsSubsystem::GetCombatGuideScale(PC.GetLocalPlayer()), Expected[Index]),
				*FString::Printf(TEXT("settings Apply updates %s"), Keys[Index]));
			if (!bPrompt && Sample == 0)
			{
				auto* Pawn = CastChecked<AknightCharacter>(PC.GetPawn());
				auto* Mode = PC.GetWorld()->GetAuthGameMode<AknightRaidGameMode>();
				auto* Boss = Mode->GetTargetMonsters()[0].Get();
				FHitResult Hit(Pawn, Pawn->GetMesh(), Pawn->GetActorLocation(), -Boss->GetActorForwardVector());
				Hit.BoneName = TEXT("lowerarm_l");
				FknightMeleeHitParams Params;
				Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
				Params.BaseDamage = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn)->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()) * .36f;
				Params.MotionValue = Params.HitStopDuration = 0.f;
				UknightCombatLibrary::ApplyMeleeHit(Boss, Hit, Params);
				PC.ConsoleCommand(TEXT("knight.Monster.PoiseBreak"));
				StatusStartFrame = GFrameCounter;
			}
		}
		else
		{
			const auto* Prompt = bPrompt ? FindPrompt(PC.GetWorld()) : nullptr;
			const TCHAR* Category = !bPrompt ? TEXT("Status") : Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::CoreStab ? TEXT("Stab") : TEXT("Execution");
			const FString File = FString::Printf(TEXT("%s_%s.png"), Category, Keys[Index]);
			FScreenshotRequest::RequestScreenshot(GuideShots / File, true, false);
		}
		++Sample;
		SampleAfter = FPlatformTime::Seconds() + (!bPrompt && Sample == 1 ? .4 : .12);
		return false;
	}

	bool Check(bool bPassed, const TCHAR* Label)
	{
		if (!bPassed) ++Failures;
		UE_LOG(LogTemp, Display, TEXT("FinalUltimateEntryCheck %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), Label);
		return bPassed;
	}

	bool Finish()
	{
		if (auto* Definition = ShortenedRaid.Get()) Definition->TimeLimit = OriginalTimeLimit;
		if (HardBoss.IsValid() && UltimateEventHandle.IsValid())
		{
			HardBoss->GetAbilitySystemComponent()->RemoveGameplayEventTagContainerDelegate(
				FGameplayTagContainer(knightMonsterTags::Event_FinalUltimate), UltimateEventHandle);
		}
		UE_LOG(LogTemp, Display, TEXT("FinalUltimateEntryCheck COMPLETE failures=%d"), Failures);
		if (Game.IsValid() && Game->GetWorld() && Game->GetWorld()->WorldType == EWorldType::PIE && GEditor)
		{
			GEditor->RequestEndPlayMap();
		}
		else
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}

	bool Launch(UKnightGameFlowSubsystem& Flow, FName QuestId)
	{
		FText Reason;
		if (!Check(Flow.RequestStartQuest(QuestId, Reason), TEXT("quest accepted by the lobby travel path")))
		{
			UE_LOG(LogTemp, Error, TEXT("%s: %s"), *QuestId.ToString(), *Reason.ToString());
			return Finish();
		}
		++Step;
		return true;
	}

	static void Capture(const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString(Name), true, false);
	}

	static bool HasPlayerCameraAndControls(const APlayerController& PC)
	{
		const APawn* Pawn = PC.GetPawn();
		const auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		return Pawn && PC.GetViewTarget() == Pawn && !PC.IsMoveInputIgnored() && !PC.IsLookInputIgnored()
			&& ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_InputBlocked);
	}

	static UknightHUDUltimatePrompt* FindPrompt(UWorld* World)
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightHUDUltimatePrompt::StaticClass(), true);
		return Widgets.IsEmpty() ? nullptr : Cast<UknightHUDUltimatePrompt>(Widgets[0]);
	}

	static void ApplyLethalDamage(UAbilitySystemComponent& ASC, AActor* Instigator)
	{
		// Inject the Damage meta attribute so the real damage, death and raid callbacks decide the result.
		UGameplayEffect* Effect = NewObject<UGameplayEffect>();
		FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = UknightCoreAttributeSet::GetDamageAttribute();
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(ASC.GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) + 1.f);
		auto DamageContext = ASC.MakeEffectContext();
		DamageContext.AddInstigator(Instigator, Instigator);
		ASC.ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, DamageContext, 1.f));
	}

	bool IsHardUnsettled(const UknightRaidSubsystem& Raid, const UknightSaveGame& Save) const
	{
		FknightRaidResult Result;
		return (!Raid.GetLastResult(Result) || Result.RunId != HardRunId) && InteractionProbe->Results == 0
			&& Save.Money == HardWallet && Save.ItemCounts.OrderIndependentCompareEqual(HardItems)
			&& !Save.CompletedQuestIds.Contains(HardQuestId) && !Save.AppliedRaidRuns.Contains(HardRunId);
	}

	void CheckFinalSettlement(const FknightRaidResult& Result, const UknightSaveGame& Save)
	{
		auto ExpectedItems = HardItems;
		for (const auto& Stack : Result.Rewards)
		{
			if (Stack.Item) ExpectedItems.FindOrAdd(Stack.Item->GetPrimaryAssetId()) += Stack.Count;
		}
		Check(Result.MoneyEarned > 0 && !Result.Rewards.IsEmpty() && Save.Money == HardWallet + Result.MoneyEarned
			&& Save.ItemCounts.OrderIndependentCompareEqual(ExpectedItems), TEXT("wallet and inventory exactly match the result payout"));
		Check(Save.CompletedQuestIds.Contains(HardQuestId) && Save.AppliedRaidRuns.Contains(HardRunId)
			&& Save.StageRecords.FindRef(Result.StageId).ClearCount == HardClearCount + 1,
			TEXT("hard quest and one clear are recorded for this run"));
	}

	void CheckRejectedAfterFailure(const UknightRaidSubsystem& Raid, const UknightSaveGame& Save,
		AknightRaidGameMode& Mode, AknightMonsterCharacterBase& Boss, EknightRaidFailReason Reason)
	{
		// Inspect before queued travel because the lobby clears the last raid result.
		const FGuid Id = InteractionProbe->LastId;
		FknightRaidResult Result;
		Check(!Mode.NotifyUltimateExecutionFinished(&Boss, Id) && InteractionProbe->Results == 1
			&& InteractionProbe->Defeats == 0 && !Boss.IsDead() && Raid.GetLastResult(Result) && Result.RunId == HardRunId
			&& !Result.bSuccess && Result.FailReason == Reason && Result.Rewards.IsEmpty() && Result.MoneyEarned == 0,
			*FString::Printf(TEXT("%s stays final after the matching execution callback arrives late"), *UEnum::GetValueAsString(Reason)));
		const auto* Prompt = FindPrompt(Mode.GetWorld());
		Check(!Save.CompletedQuestIds.Contains(HardQuestId) && Save.Money == HardWallet
			&& Save.ItemCounts.OrderIndependentCompareEqual(HardItems) && Save.StageRecords.FindRef(Result.StageId).ClearCount == HardClearCount
			&& Mode.GetUltimateRound() == 0 && (!Prompt || Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None),
			TEXT("failure preserves gold, items and clear count and clears ultimate tracking"));
	}

	static void SendKey(APlayerController& PC, FKey Key, EInputEvent Event)
	{
		PC.InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.f : 1.f));
	}

	static void SelectPromptDevice(bool bPad)
	{
		auto& Slate = FSlateApplication::Get();
		if (bPad)
		{
			Slate.ProcessAnalogInputEvent(FAnalogInputEvent(EKeys::Gamepad_RightY, FModifierKeysState(), 0, false, 0, 0, .6f));
			Slate.ProcessAnalogInputEvent(FAnalogInputEvent(EKeys::Gamepad_RightY, FModifierKeysState(), 0, false, 0, 0, 0.f));
		}
		else
		{
			const FKeyEvent Key(EKeys::Insert, FModifierKeysState(), 0, false, 0, 0);
			Slate.ProcessKeyDownEvent(Key);
			Slate.ProcessKeyUpEvent(Key);
		}
	}

	bool RemapKeyboard(UEnhancedInputLocalPlayerSubsystem& Input, const UInputAction* Action)
	{
		const auto* Context = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Knight/Input/IMC_Knight_Combat.IMC_Knight_Combat"));
		if (!Context || !Input.GetUserSettings()) return false;
		for (const auto& Mapping : Context->GetMappings())
		{
			if (Mapping.Action != Action || Mapping.Key.IsGamepadKey() || !Mapping.IsPlayerMappable()) continue;
			FMapPlayerKeyArgs Args;
			Args.MappingName = Mapping.GetMappingName();
			Args.NewKey = EKeys::K;
			Args.Slot = EPlayerMappableKeySlot::First;
			FGameplayTagContainer Failure;
			Input.GetUserSettings()->MapPlayerKey(Args, Failure);
			Input.GetUserSettings()->ApplySettings();
			return Failure.IsEmpty();
		}
		return false;
	}

	// A real input press/release reaches Enhanced Input and GA_Knight_Interact. Position and cut completion are fixtures.
	TOptional<bool> ExerciseInput(AknightRaidGameMode& Mode, AknightMonsterCharacterBase& Boss, int32 Round,
		EknightUltimateInteraction PromptKind, EknightUltimateInteraction RequestKind, bool bPad, bool bRebind)
	{
		const double Now = FPlatformTime::Seconds();
		if (Now < InputAt + .20) return {};
		UWorld* World = Mode.GetWorld();
		APlayerController* PC = World->GetFirstPlayerController();
		auto* Player = CastChecked<AknightCharacter>(PC->GetPawn());
		auto* Prompt = FindPrompt(World);
		auto* Presentation = Player->FindComponentByClass<UknightFinalUltimateExecutionComponent>();
		auto* Input = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		const auto* Action = Player->GetKnightInputConfig()->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Interact, false);
		const auto Move = [&Boss, Player](double Offset)
		{
			Player->SetActorLocation(Boss.GetActorLocation() + FVector(Offset, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
		};
		const double InRangeDistance = PromptKind == EknightUltimateInteraction::CoreStab ? Mode.GetUltimateInteractionRadius(PromptKind) * .8 : 180.;
		// 처형 자리가 있는 보스는 그 자리 위가 범위 안이다. 처형 자리 바닥 표시는 자리 밖에서도 남는다.
		FVector ExecutionSpot = FVector::ZeroVector;
		float ExecutionSpotRadius = 0.f;
		const bool bExecutionSpot = PromptKind == EknightUltimateInteraction::Execution && Presentation
			&& Presentation->GetExecutionSpot(Boss, *Player, ExecutionSpot, ExecutionSpotRadius);
		const auto MoveInRange = [&]()
		{
			if (bExecutionSpot)
			{
				Player->SetActorLocation(ExecutionSpot, false, nullptr, ETeleportType::TeleportPhysics);
				return;
			}
			Move(InRangeDistance);
		};
		switch (InputStep)
		{
		case 0:
			RequestsBefore = InteractionProbe->Requests;
			if (bRebind && !Check(RemapKeyboard(*Input, Action), TEXT("existing user-settings path remaps the interact key"))) return false;
			MoveInRange();
			SelectPromptDevice(bPad);
			break;
		case 1:
			// Game components and Slate observe the new position on separate ticks.
			if (Now < InputAt + 4. && (!Prompt || Prompt->GetDisplayedInteraction() != PromptKind || !Presentation || !Presentation->IsRangeMarkerVisible())) return {};
			if (!GuideShots.IsEmpty() && Prompt && Prompt->GetDisplayedInteraction() == PromptKind && !SampleGuide(*PC, PromptSample, true)) return {};
			for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
				if (Key.IsGamepadKey() == bPad) { InteractionKey = Key; break; }
			if (!Check(Prompt && Prompt->GetDisplayedInteraction() == PromptKind && Presentation && Presentation->IsRangeMarkerVisible() && InteractionKey.IsValid()
				&& Prompt->GetActivePromptKey() == InteractionKey && (!bRebind || InteractionKey == EKeys::K),
				*FString::Printf(TEXT("in-range HUD shows the current %s binding %s in round %d"), bPad ? TEXT("pad") : TEXT("keyboard"), *InteractionKey.ToString(), Round))) return false;
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("UltimatePrompt_%s_%d.png"),
				*DownQuest.ToString(), Round), true, false);
			break;
		case 2:
			if (FScreenshotRequest::IsScreenshotRequested()) return {};
			Move(5000.);
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 3:
			SendKey(*PC, InteractionKey, IE_Released);
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None
				&& Presentation && Presentation->IsRangeMarkerVisible() == bExecutionSpot
				&& InteractionProbe->Requests == RequestsBefore, bExecutionSpot
				? TEXT("leaving the execution spot hides the HUD, keeps the spot marker and a real press cannot approve")
				: TEXT("leaving range hides the HUD and floor marker and a real press cannot approve"));
			MoveInRange();
			break;
		case 4:
			if (FailureRoute == TEXT("TimeUp") && World->GetGameState<AknightRaidGameState>()->GetRemainingRaidTime() > 1.3f)
				return {};
			if (!Check(Prompt && Prompt->GetDisplayedInteraction() == PromptKind, TEXT("returning to range restores the prompt"))) return false;
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 5:
			SendKey(*PC, InteractionKey, IE_Released);
			if (!Check(InteractionProbe->Requests == RequestsBefore + 1 && InteractionProbe->LastBoss.Get() == &Boss
				&& InteractionProbe->LastRound == Round && InteractionProbe->LastKind == RequestKind && InteractionProbe->LastId.IsValid(),
				TEXT("the mapped gameplay key emits one approved boss/round/kind request"))) return false;
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None
				&& Presentation && Presentation->IsSequenceActive() && !Presentation->IsRangeMarkerVisible(),
				TEXT("approval starts the actual cut and immediately hides the prompt and floor marker"));
			break;
		case 6:
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 7:
			SendKey(*PC, InteractionKey, IE_Released);
			Check(InteractionProbe->Requests == RequestsBefore + 1, TEXT("another gameplay press cannot duplicate the pending request"));
			if (RequestKind == EknightUltimateInteraction::CoreStab)
			{
				const auto Id = InteractionProbe->LastId;
				Check(!Mode.NotifyUltimateCoreStabFinished(&Boss, Round, FGuid::NewGuid()), TEXT("wrong completion token cannot end the stab"));
				if (Presentation && Presentation->IsSequenceActive()) return {};
				if (!Check(!Mode.NotifyUltimateCoreStabFinished(&Boss, Round, Id),
					TEXT("normal completion of the authored core stab cut consumes its ID"))) return false;
			}
			else Check(Boss.GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing && !Boss.IsDead(),
				TEXT("execution requested without lethal settlement"));
			InputStep = 0;
			InteractionKey = FKey();
			return true;
		default:
			return false;
		}
		++InputStep;
		InputAt = Now;
		return {};
	}

	// 잔열 1~3회차는 F 상호작용이 없다. 노심 노출 중 가슴 주위에 강한 공격(약공격 4타 등)이 맞아야 찌르기 컷을 요청한다(마지막 처형은 F, ExerciseInput).
	// 막힌 타격은 능력의 HandleBlockedHit로 흉내 낸다(공격 어빌리티는 기본 객체). 위치·컷 종료는 고정 값이다.
	TOptional<bool> ExerciseCoreBreak(AknightRaidGameMode& Mode, AknightMonsterCharacterBase& Boss, UknightGameplayAbility_JanyeolCoreOverload* Ability,
		int32 Round, bool bFinal)
	{
		const double Now = FPlatformTime::Seconds();
		if (Now < InputAt + .20) return {};
		UWorld* World = Mode.GetWorld();
		APlayerController* PC = World->GetFirstPlayerController();
		auto* Player = CastChecked<AknightCharacter>(PC->GetPawn());
		auto* Prompt = FindPrompt(World);
		auto* Presentation = Player->FindComponentByClass<UknightFinalUltimateExecutionComponent>();
		auto* Input = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		const auto* Action = Player->GetKnightInputConfig()->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Interact, false);
		const auto RequestKind = bFinal ? EknightUltimateInteraction::Execution : EknightUltimateInteraction::CoreStab;
		// Bone은 맞은 부위를 정한다(chest = 몸통 가슴, head = 머리).
		const auto HitCore = [&Boss, Player, Ability](const TCHAR* AbilityPath, FName Bone)
		{
			const UClass* const Class = LoadClass<UGameplayAbility>(nullptr, AbilityPath);
			if (!Ability || !Class) return;
			const FVector At = Boss.GetMesh()->GetSocketLocation(Bone);
			FHitResult Hit(&Boss, Boss.GetMesh(), At, (Player->GetActorLocation() - At).GetSafeNormal());
			Hit.ImpactPoint = At;
			Hit.BoneName = Bone;
			Ability->HandleBlockedHit(Player, Hit, Class->GetDefaultObject<UGameplayAbility>());
		};
		static const TCHAR* const LightPath = TEXT("/Game/Knight/Abilities/GA_Knight_Attack_1.GA_Knight_Attack_1_C");
		static const TCHAR* const StrongPath = TEXT("/Game/Knight/Abilities/GA_Knight_Attack_4.GA_Knight_Attack_4_C");
		switch (InputStep)
		{
		case 0:
			RequestsBefore = InteractionProbe->Requests;
			Player->SetActorLocation(Boss.GetActorLocation() + FVector(180, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
			for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
				if (!Key.IsGamepadKey()) { InteractionKey = Key; break; }
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None && Presentation && !Presentation->IsRangeMarkerVisible(),
				*FString::Printf(TEXT("round %d core shows no interaction prompt or floor marker"), Round));
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 1:
			SendKey(*PC, InteractionKey, IE_Released);
			Check(InteractionProbe->Requests == RequestsBefore, TEXT("the interact key cannot stab Janyeol's core"));
			HitCore(LightPath, TEXT("chest"));
			Check(InteractionProbe->Requests == RequestsBefore, TEXT("a light hit on the core cannot break it"));
			HitCore(StrongPath, TEXT("head"));
			Check(InteractionProbe->Requests == RequestsBefore, TEXT("a strong hit away from the core cannot break it"));
			break;
		case 2:
			HitCore(StrongPath, TEXT("chest"));
			if (!Check(InteractionProbe->Requests == RequestsBefore + 1 && InteractionProbe->LastBoss.Get() == &Boss
				&& InteractionProbe->LastRound == Round && InteractionProbe->LastKind == RequestKind && InteractionProbe->LastId.IsValid(),
				*FString::Printf(TEXT("a strong attack on the core emits one approved request in round %d"), Round))) return false;
			Check(Presentation && Presentation->IsSequenceActive(), TEXT("the core break starts the actual cut"));
			break;
		case 3:
			HitCore(StrongPath, TEXT("chest"));
			Check(InteractionProbe->Requests == RequestsBefore + 1, TEXT("another strong hit cannot duplicate the pending request"));
			if (!bFinal)
			{
				const auto Id = InteractionProbe->LastId;
				Check(!Mode.NotifyUltimateCoreStabFinished(&Boss, Round, FGuid::NewGuid()), TEXT("wrong completion token cannot end the stab"));
				if (Presentation && Presentation->IsSequenceActive()) return {};
				if (!Check(!Mode.NotifyUltimateCoreStabFinished(&Boss, Round, Id),
					TEXT("normal completion of the authored core stab cut consumes its ID"))) return false;
			}
			else Check(Boss.GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing && !Boss.IsDead(),
				TEXT("execution requested without lethal settlement"));
			InputStep = 0;
			InteractionKey = FKey();
			return true;
		default:
			return false;
		}
		++InputStep;
		InputAt = Now;
		return {};
	}

	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Game.IsValid() || Now > Deadline)
		{
			Check(false, *FString::Printf(TEXT("runtime timeout at step %d"), Step));
			return Finish();
		}
		UWorld* World = Game->GetWorld();
		if (!World || !World->HasBegunPlay()) return true;
		auto* Flow = Game->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Saves = Game->GetSubsystem<UknightSaveSubsystem>();
		auto* Raid = Game->GetSubsystem<UknightRaidSubsystem>();
		if (Saves->IsSaveInFlight() || Flow->IsTravelPending()) return true;
		if (Step == 0)
		{
			if (!Check(!Saves->DoesSlotExist(TEXT("FinalUltimate")) && Saves->SelectSlot(TEXT("FinalUltimate")),
				TEXT("fresh isolated save selected"))) return Finish();
			Saves->GetSaveGame()->bHasTutorialProgressData = true;
			Saves->GetSaveGame()->TutorialProgress = EKnightTutorialProgress::Completed;
			if (!DownQuest.IsNone())
			{
				for (FName Id : {FName(TEXT("Quest_0001")), FName(TEXT("Quest_0002")), FName(TEXT("Quest_0003"))})
					Saves->GetSaveGame()->CompletedQuestIds.Add(Id);
			}
			NormalWallet = Saves->GetSaveGame()->Money;
			Saves->RequestSave();
			if (!Check(Flow->RequestOpenMainMenu(), TEXT("opens the lobby"))) return Finish();
			++Step;
			return true;
		}
		if (Step == 1 || Step == 4 || Step == 10)
		{
			if (Flow->GetCurrentFlowState() != EKnightFlowState::MainMenu) return true;
			if (!DownQuest.IsNone()) return Launch(*Flow, DownQuest);
			return Launch(*Flow, Step == 1 ? KnightProgressionIds::JanyeolNormalQuest : FName(TEXT("Quest_Janyeol_Hard")));
		}

		auto* Mode = World->GetAuthGameMode<AknightRaidGameMode>();
		const auto* State = World->GetGameState<AknightRaidGameState>();
		if (!Mode || !State) return true;
		const auto Phase = State->GetRaidPhase();
		if (Step == 30)
		{
			auto* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			const bool bAtDown = FailureRoute == TEXT("ReadyAbandon");
			const auto Expected = bAtDown ? EknightFinalUltimatePhase::ExecutionReady : EknightFinalUltimatePhase::Active;
			if (Boss->GetFinalUltimatePhase() != Expected) return true;
			if (ExceptionStartedAt == 0.) ExceptionStartedAt = Now;
			if (Now - ExceptionStartedAt < 3.5) return true;
			auto* PC = World->GetFirstPlayerController();
			auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
			if (!Check(ASC != nullptr, TEXT("player has an ability system"))) return Finish();
			Check(ASC->HasMatchingGameplayTag(knightGameplayTags::State_LockOn_Blocked) == !bAtDown,
				TEXT("Janhyang darkness blocks lock-on during Active and releases it by ExecutionReady"));
			Check(bAtDown ? State->GetRecordedRaidTime() > PausedRecord : FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f),
				TEXT("record clock respects the active and execution-ready boundaries"));
			if (FailureRoute == TEXT("ActiveDeath"))
			{
				ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
				ApplyLethalDamage(*ASC, Boss);
				CheckRejectedAfterFailure(*Raid, *Saves->GetSaveGame(), *Mode, *Boss, EknightRaidFailReason::KnightDestroyed);
				Step = 32;
			}
			else
			{
				SendKey(*PC, EKeys::Escape, IE_Pressed);
				SendKey(*PC, EKeys::Escape, IE_Released);
				Step = 31;
			}
			return true;
		}
		if (Step == 31)
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightPauseMenu::StaticClass(), false);
			auto* Menu = Widgets.IsEmpty() ? nullptr : Cast<UknightPauseMenu>(Widgets[0]);
			if (!Check(Menu && Menu->IsActivated() && UGameplayStatics::IsGamePaused(World), TEXT("Escape opens the real pause menu"))) return Finish();
			auto* Abandon = Cast<UCommonButtonBase>(Menu->GetWidgetFromName(TEXT("Btn_Abandon")));
			if (!Check(Abandon != nullptr, TEXT("pause menu offers abandon"))) return Finish();
			Abandon->OnClicked().Broadcast();
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightConfirmModal::StaticClass(), false);
			auto* Modal = Widgets.IsEmpty() ? nullptr : Cast<UknightConfirmModal>(Widgets[0]);
			if (!Check(Modal && Modal->IsActivated(), TEXT("abandon requires confirmation"))) return Finish();
			Modal->Confirm();
			CheckRejectedAfterFailure(*Raid, *Saves->GetSaveGame(), *Mode, *HardBoss.Get(), EknightRaidFailReason::Abandoned);
			Step = 10;
			return true;
		}
		if (Step == 32)
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightRaidResultScreen::StaticClass(), false);
			if (Widgets.IsEmpty() || !CastChecked<UknightRaidResultScreen>(Widgets[0])->IsActivated()) return true;
			auto* PC = World->GetFirstPlayerController();
			auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
			Check(Phase == EknightRaidPhase::Failed && ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_LockOn_Blocked),
				TEXT("failure result opens and the darkness lock is released"));
			Capture(TEXT("ActiveDeathResult.png"));
			Step = 10; // The result screen's existing return timer takes us to the lobby.
			return true;
		}
		if (Step == 3)
		{
			FknightRaidResult Result;
			Check(Phase == EknightRaidPhase::Success && Raid->GetLastResult(Result) && Result.bSuccess
				&& Result.QuestContext.Difficulty == EKnightQuestDifficulty::Normal, TEXT("normal death settles the actual normal quest result"));
			Check(Saves->GetSaveGame()->CompletedQuestIds.Contains(KnightProgressionIds::JanyeolNormalQuest)
				&& Result.MoneyEarned > 0 && Saves->GetSaveGame()->Money == NormalWallet + Result.MoneyEarned,
				TEXT("normal clear saves completion and pays the reported gold"));
			if (Phase != EknightRaidPhase::Success) return Finish();
			++Step;
			Mode->RequestReturnToLobby();
			return true;
		}
		if (Step == 6)
		{
			auto* Boss = HardBoss.Get();
			auto* PC = World->GetFirstPlayerController();
			auto* Camera = PC->GetPawn()->FindComponentByClass<UknightFinalUltimateCameraComponent>();
			if (!Boss || !Camera) return Finish();
			if (Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing)
			{
				if (bCapturedIntro) return true;
				bCapturedIntro = true;
				Check(Camera->IsPlayingShot() && PC->IsMoveInputIgnored() && PC->IsLookInputIgnored() && UltimateEvents == 0,
					TEXT("actual intro shot owns the camera and input while the attack waits"));
				Check(IsHardUnsettled(*Raid, *Saves->GetSaveGame())
					&& FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f),
					TEXT("the record is frozen and no reward is granted during the real intro"));
				Capture(TEXT("UltimateIntro.png"));
				return true;
			}
			if (!Check(bCapturedIntro && bCameraRestoredAtAttack && UltimateEvents == 1 && Mode->GetUltimateRound() == 1,
				TEXT("real intro restores view and controls before exactly one GAS attack and round one"))) return Finish();
			Check(!Mode->NotifyUltimateIntroFinished(Boss), TEXT("repeat intro callback cannot restart the active pattern"));
			Check(State->GetElapsedRaidTime() > RawAtLethal + .25f && State->GetRemainingRaidTime() < RemainingAtLethal - .25f,
				TEXT("the raid deadline runs during the intro"));
			RawAtStart = State->GetElapsedRaidTime();
			Step = DownQuest.IsNone() ? 7 : 20;
			if (FailureRoute == TEXT("ActiveDeath") || FailureRoute == TEXT("ActiveAbandon") || FailureRoute == TEXT("ReadyAbandon"))
				Step = 30;
			return true;
		}
		if (Step == 7 || Step == 8)
		{
			AknightMonsterCharacterBase* Boss = HardBoss.Get();
			if (!Boss) { Check(false, TEXT("hard boss survives to execution")); return Finish(); }
			if (Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing)
			{
				Step = 21;
				return true;
			}
			if (Step == 7)
			{
				if (State->GetElapsedRaidTime() < RawAtStart + 2.f) return true;
				Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f),
					TEXT("record remains frozen while the real ultimate runs"));
				++Step;
			}
			const auto* Spec = Boss->GetAbilitySystemComponent()->FindAbilitySpecFromClass(UknightGameplayAbility_JanyeolCoreOverload::StaticClass());
			auto* Ability = Spec ? Cast<UknightGameplayAbility_JanyeolCoreOverload>(Spec->GetPrimaryInstance()) : nullptr;
			if (!Ability || !Ability->IsActive())
			{
				Check(false, TEXT("Janyeol ultimate ability ended before execution"));
				return Finish();
			}
			// 1~3회차는 노심 노출 중 강한 공격 → 찌르기 컷. 3회차 컷이 끝나면 잔열이 서서 헐떡이고(Down),
			// 처형 준비가 되면 다른 보스와 같이 F → 처형(4페이즈).
			const bool bDownPhase = Ability->Stage == EknightCoreOverloadStage::Down;
			if (InputStep == 0)
			{
				if (bDownPhase)
				{
					if (LastStabbedRound < UknightGameplayAbility_JanyeolCoreOverload::RoundCount || !Mode->IsUltimateDownReady()) return true;
				}
				else if (Ability->Stage != EknightCoreOverloadStage::CoreExposed || Ability->Round <= LastStabbedRound) return true;
			}
			const int32 Round = InputStep == 0 ? Ability->Round : RoundBeingTested;
			if (InputStep == 0)
			{
				RoundBeingTested = Round;
				bTestingDownedCore = bDownPhase;
				if (bDownPhase)
				{
					Check(Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::ExecutionReady && Mode->GetUltimateRound() == Round
						&& Boss->IsFinalExecutionStanding()
						&& !Boss->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown),
						TEXT("round 3 core break leaves Janyeol standing exhausted, ready for execution"));
				}
				else
				{
					Check(Round == LastStabbedRound + 1 && Mode->GetUltimateRound() == Round && Boss->GetFinalUltimateRound() == Round,
						*FString::Printf(TEXT("actual core exposure follows forwarded round %d"), Round));
					Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f), TEXT("record stays paused at core exposure"));
				}
			}
			const bool bFinal = bTestingDownedCore;
			const auto InputResult = bFinal
				? ExerciseInput(*Mode, *Boss, Round, EknightUltimateInteraction::Execution, EknightUltimateInteraction::Execution, false, false)
				: ExerciseCoreBreak(*Mode, *Boss, Ability, Round, false);
			if (!InputResult.IsSet()) return true;
			if (!InputResult.GetValue()) return Finish();
			if (!bFinal)
			{
				Check(!Mode->NotifyUltimateExecutionFinished(Boss, InteractionProbe->LastId)
					&& !Boss->IsDead() && IsHardUnsettled(*Raid, *Saves->GetSaveGame()),
					*FString::Printf(TEXT("round %d core stab leaves gold, items and clear unchanged"), Round));
			}
			LastStabbedRound = Round;
			return true;
		}
		if (Step == 20 || Step == 21)
		{
			auto* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			const bool bDown = Step == 20;
			if (bDown && InputStep == 0)
			{
				if (Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::ExecutionReady) return true;
				APawn* Player = World->GetFirstPlayerController()->GetPawn();
				// 처형 자리가 있으면 그 자리 위로(자리는 다운 자세가 잡혀 처형이 열린 뒤에 정해진다).
				FVector Stand = Boss->GetActorLocation() + FVector(180, 0, 0);
				float SpotRadius = 0.f;
				if (const auto* Execution = Player->FindComponentByClass<UknightFinalUltimateExecutionComponent>();
					Execution && Mode->IsUltimateExecutionOffered())
				{
					Execution->GetExecutionSpot(*Boss, *Player, Stand, SpotRadius);
				}
				Player->SetActorLocation(Stand, false, nullptr, ETeleportType::TeleportPhysics);
				if (Mode->GetAvailableUltimateInteraction(Player) != EknightUltimateInteraction::Execution) return true;
				Check(Mode->GetUltimateRound() == 1, TEXT("the actual pattern completes, reaches the real down loop and opens execution"));
			}
			// 잔열은 4페이즈에서 F로 처형이 이미 요청됐다. 남은 확인만 같은 입력 단계로 잇는다.
			const auto InputResult = ExerciseInput(*Mode, *Boss, bDown ? 1 : 3, EknightUltimateInteraction::Execution, EknightUltimateInteraction::Execution,
				bDown && DownQuest == TEXT("Quest_Heukgwan_Hard"), false);
			if (!InputResult.IsSet()) return true;
			if (!InputResult.GetValue()) return Finish();
			if (!bDown) Check(Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing, TEXT("pressing F on the exhausted Janyeol enters execution"));
			Check(IsHardUnsettled(*Raid, *Saves->GetSaveGame()), TEXT("execution request alone has no result or reward"));
			RawAtExecution = State->GetElapsedRaidTime();
			Step = 9;
			return true;
		}
		if (Step == 9)
		{
			auto* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			const FGuid Id = InteractionProbe->LastId;
			auto* PC = World->GetFirstPlayerController();
			auto* Execution = PC->GetPawn()->FindComponentByClass<UknightFinalUltimateExecutionComponent>();
			if (FailureRoute == TEXT("TimeUp"))
			{
				if (Phase != EknightRaidPhase::Failed) return true;
				CheckRejectedAfterFailure(*Raid, *Saves->GetSaveGame(), *Mode, *Boss, EknightRaidFailReason::TimeUp);
				Check(Execution && !Execution->IsSequenceActive() && HasPlayerCameraAndControls(*PC),
					TEXT("deadline cancels the active cut and restores camera and controls"));
				Step = 10;
				Mode->RequestReturnToLobby();
				return true;
			}
			if (!FailureRoute.IsNone())
			{
				if (FailureRoute == TEXT("Death"))
				{
					auto* PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
					PlayerASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
					ApplyLethalDamage(*PlayerASC, Boss);
					Check(PlayerASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead), TEXT("player enters the real GAS death path"));
				}
				else Mode->AbandonRaid();
				CheckRejectedAfterFailure(*Raid, *Saves->GetSaveGame(), *Mode, *Boss,
					FailureRoute == TEXT("Death") ? EknightRaidFailReason::KnightDestroyed : EknightRaidFailReason::Abandoned);
				Check(Execution && !Execution->IsSequenceActive() && !Execution->IsRangeMarkerVisible(),
					TEXT("failure clears the live cut and marker"));
				Step = 10;
				if (FailureRoute == TEXT("Death")) Mode->RequestReturnToLobby();
				return true;
			}
			if (!bCheckedCut)
			{
				bCheckedCut = true;
				Check(Execution && Execution->IsSequenceActive() && PC->IsMoveInputIgnored() && IsHardUnsettled(*Raid, *Saves->GetSaveGame()),
					TEXT("actual final cut holds input and settlement"));
				Check(!Mode->NotifyUltimateExecutionFinished(nullptr, Id) && !Mode->NotifyUltimateExecutionFinished(Boss, FGuid::NewGuid())
					&& !Mode->NotifyUltimateCoreStabFinished(Boss, Mode->GetUltimateRound(), Id),
					TEXT("wrong boss, ID and callback type cannot consume the pending cut"));
			}
			if (Execution && Execution->IsSequenceActive())
			{
				if (!bCapturedResult && State->GetElapsedRaidTime() >= RawAtExecution + .55f)
				{
					bCapturedResult = true;
					Capture(TEXT("UltimateExecution.png"));
				}
				return true;
			}
			if (!Check(Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Finished
				&& InteractionProbe->Defeats == 1, TEXT("the actual cut timeline completes and uses the normal death path once"))) return Finish();
			Check(!Mode->NotifyUltimateExecutionFinished(Boss, Id), TEXT("duplicate execution completion is rejected"));
			Boss->OnMonsterDefeated.Broadcast(Boss, PC->GetPawn());
			Mode->NotifyObjectiveCompleted();
			FknightRaidResult Result;
			if (!Check(InteractionProbe->Results == 1 && Raid->GetLastResult(Result) && Result.RunId == HardRunId
				&& Result.bSuccess && Result.QuestContext.QuestId == HardQuestId
				&& FMath::IsNearlyEqual(Result.ElapsedTime, State->GetRecordedRaidTime(), .005f)
				&& Result.ElapsedTime > PausedRecord && State->GetElapsedRaidTime() > Result.ElapsedTime + 1.f,
				TEXT("exactly one result uses the resumed record clock and excludes the pattern"))) return Finish();
			CheckFinalSettlement(Result, *Saves->GetSaveGame());
			bCapturedResult = false;
			Step = 22;
			return true;
		}
		if (Step == 22)
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			// 처형으로 끝나면 결과 화면은 처형 여운 컷과 복귀 블렌드가 끝난 뒤에 열린다(AknightHUD::TickUltimateShot).
			const APawn* const ResultPawn = World->GetFirstPlayerController()->GetPawn();
			const auto* UltimateCamera = ResultPawn ? ResultPawn->FindComponentByClass<UknightFinalUltimateCameraComponent>() : nullptr;
			if (UltimateCamera && UltimateCamera->IsShotOnScreen()) return true;
			if (!bCapturedResult)
			{
				bCapturedResult = true;
				Capture(TEXT("UltimateResult.png"));
				return true;
			}
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightRaidResultScreen::StaticClass(), false);
			const int32 ActiveResults = Widgets.FilterByPredicate([](const UUserWidget* Widget)
			{
				return CastChecked<UknightRaidResultScreen>(Widget)->IsActivated();
			}).Num();
			Check(ActiveResults == 1, TEXT("one normal raid result widget is active"));
			const FString SlotName = TEXT("KnightProgress_Test_") + SaveNamespace + TEXT("_FinalUltimate");
			const auto* Disk = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UknightSaveSubsystem::UserIndex));
			const auto* Live = Saves->GetSaveGame();
			Check(Disk && Saves->HasPersistedQuestCompletion(HardQuestId) && Disk->AppliedRaidRuns.Contains(HardRunId)
				&& Disk->Money == Live->Money && Disk->ItemCounts.OrderIndependentCompareEqual(Live->ItemCounts),
				TEXT("isolated slot on disk contains the single payout"));
			if (!DownQuest.IsNone()) return Finish();
			Step = 10;
			Mode->RequestReturnToLobby();
			return true;
		}

		if (FailureRoute == TEXT("TimeUp") && !ShortenedRaid.IsValid())
		{
			if (auto* Definition = const_cast<UknightRaidDefinition*>(Mode->GetRaidDefinition()))
			{
				// This is the loaded process-local definition. No package is saved or marked dirty.
				ShortenedRaid = Definition;
				OriginalTimeLimit = Definition->TimeLimit;
				Definition->TimeLimit = 75.f;
			}
		}
		if (Mode->IsBossEntranceBlocking()) Mode->SkipBossEntrance();
		if (DownQuest == TEXT("Quest_Heukgwan_Hard") && Mode->IsBossEncounterPending() && !bStartedApproach
			&& Phase == EknightRaidPhase::Approach)
		{
			APawn* Pawn = World->GetFirstPlayerController()->GetPawn();
			for (TActorIterator<AknightRaidIntroTrigger> It(World); It; ++It)
			{
				Pawn->SetActorLocation(It->GetActorLocation(), false, nullptr, ETeleportType::TeleportPhysics);
				if (Mode->TryStartBossEntrance(*It, Cast<AknightCharacter>(Pawn))) { bStartedApproach = true; break; }
			}
		}
		if (Mode->IsBossEncounterPending() || (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat)) return true;
		if (Step == 11)
		{
			if (RetryStart < 0.f) { RetryStart = State->GetElapsedRaidTime(); return true; }
			if (State->GetElapsedRaidTime() < RetryStart + 1.f) return true;
			auto* NewBoss = Mode->GetTargetMonsters().IsEmpty() ? nullptr : Mode->GetTargetMonsters()[0].Get();
			Check(Raid->GetCurrentRunId() != HardRunId && NewBoss && NewBoss != HardBoss.Get() && Mode->GetUltimateRound() == 0
				&& NewBoss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Disabled,
				TEXT("retry has a fresh run, boss and round state"));
			Check(!Mode->NotifyUltimateIntroFinished(HardBoss.Get()) && FMath::IsNearlyEqual(State->GetRecordedRaidTime(), State->GetElapsedRaidTime(), .005f),
				TEXT("stale intro is rejected and the retry record clock runs normally"));
			Check(!Mode->NotifyUltimateExecutionFinished(NewBoss, InteractionProbe->LastId),
				TEXT("the previous run's execution ID is rejected even with the new boss"));
			const auto* Prompt = FindPrompt(World);
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None,
				TEXT("retry displays no stale interaction prompt"));
			const auto* PC = World->GetFirstPlayerController();
			const auto* Cut = PC->GetPawn()->FindComponentByClass<UknightFinalUltimateExecutionComponent>();
			const auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
			Check(!UGameplayStatics::IsGamePaused(World) && ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_LockOn_Blocked),
				TEXT("retry is unpaused with no old darkness lock"));
			Check(HasPlayerCameraAndControls(*PC) && Cut && !Cut->IsSequenceActive() && !Cut->IsRangeMarkerVisible(),
				TEXT("retry has a usable player camera, normal controls and no old cut or marker"));
			return Finish();
		}
		if (!GuideShots.IsEmpty() && StatusSample < 6)
		{
			auto* PC = World->GetFirstPlayerController();
			auto* Boss = Mode->GetTargetMonsters().IsEmpty() ? nullptr : Mode->GetTargetMonsters()[0].Get();
			if (!PC || !PC->GetPawn() || !Boss) return true;
			if (SampleAfter == 0.)
			{
				AimAtBoss(*PC, *Boss, 1150.f);
				SampleAfter = Now + 3.;
				auto* Settings = PC->GetLocalPlayer()->GetSubsystem<UknightSettingsSubsystem>();
				auto* Loaded = Settings->GetSharedSettings();
				UE_LOG(LogTemp, Display, TEXT("CombatGuide initial saved size=%d scale=%.2f"), int32(Loaded->CombatGuideTextSize),
					UknightSettingsSubsystem::GetCombatGuideScale(PC->GetLocalPlayer()));
			}
			if (!SampleGuide(*PC, StatusSample, false)) return true;
		}
		if (!DownQuest.IsNone() && Step == 2) Step = 5;
		const bool bHard = Step == 5;
		FKnightQuestRunContext Context;
		if (!Check(Raid->GetActiveQuestRunContext(Context) && (DownQuest.IsNone() ? Context.StageId == TEXT("Stage_0001") : Context.QuestId == DownQuest)
			&& Context.Difficulty == (bHard ? EKnightQuestDifficulty::Hard : EKnightQuestDifficulty::Normal),
			TEXT("normal and hard travel use the same map with distinct accepted difficulty"))) return Finish();
		AknightMonsterCharacterBase* Boss = Mode->GetTargetMonsters().IsEmpty() ? nullptr : Mode->GetTargetMonsters()[0].Get();
		if (!Check(Boss && !Boss->IsDead(), TEXT("active raid target is alive"))) return Finish();
		auto* ASC = Boss->GetAbilitySystemComponent();
		const auto* Stats = ASC->GetSet<UknightCoreAttributeSet>();
		if (!Check(Stats && Stats->GetHealth() > 0.f && !Mode->TryHandleBossLethalDamage(Boss),
			TEXT("non-lethal call cannot start final ultimate"))) return Finish();
		if (bHard)
		{
			InteractionProbe.Reset(NewObject<UknightFinalUltimateInteractionProbe>());
			Mode->OnUltimateInteractionRequested.AddUniqueDynamic(InteractionProbe.Get(), &UknightFinalUltimateInteractionProbe::Capture);
			Raid->OnRaidResultRecorded.AddUniqueDynamic(InteractionProbe.Get(), &UknightFinalUltimateInteractionProbe::RecordResult);
			Boss->OnMonsterDefeated.AddUniqueDynamic(InteractionProbe.Get(), &UknightFinalUltimateInteractionProbe::RecordDefeat);
			HardBoss = Boss;
			HardRunId = Context.RunId;
			HardQuestId = Context.QuestId;
			HardWallet = Saves->GetSaveGame()->Money;
			HardItems = Saves->GetSaveGame()->ItemCounts;
			HardClearCount = Saves->GetSaveGame()->StageRecords.FindRef(Context.StageId).ClearCount;
			PausedRecord = State->GetRecordedRaidTime();
			RawAtLethal = State->GetElapsedRaidTime();
			RemainingAtLethal = State->GetRemainingRaidTime();
			UltimateEventHandle = ASC->AddGameplayEventTagContainerDelegate(FGameplayTagContainer(knightMonsterTags::Event_FinalUltimate),
				FGameplayEventTagMulticastDelegate::FDelegate::CreateLambda([this, World](FGameplayTag, const FGameplayEventData*)
				{
					++UltimateEvents;
					bCameraRestoredAtAttack = HasPlayerCameraAndControls(*World->GetFirstPlayerController());
				}));
		}
		APawn* Player = World->GetFirstPlayerController()->GetPawn();
		ApplyLethalDamage(*ASC, Player);
		Check(Stats->GetHealth() == 0.f, TEXT("gameplay effect takes the boss to zero health"));
		if (bHard)
		{
			Check(!Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing
				&& ASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable), TEXT("hard lethal damage enters protected preparation"));
			Check(Mode->TryHandleBossLethalDamage(Boss) && Mode->TryHandleBossLethalDamage(Boss), TEXT("duplicate game mode calls consume lethal damage"));
			Stats->OnOutOfHealth.Broadcast(Player, Player, nullptr, 1.f, 0.f, 0.f);
			Check(!Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing,
				TEXT("repeated attribute zero signal does not enter the original death path"));
			Check(!Mode->NotifyUltimateExecutionFinished(Boss, FGuid::NewGuid()), TEXT("out-of-order execution callback is rejected"));
			Mode->NotifyObjectiveCompleted();
			// Hold the fixture open until it has a real execution ID, even in the late-death check.
			if (auto* PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player))
			{
				PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
				if (FParse::Param(FCommandLine::Get(), TEXT("KnightUltimateTwoHanded")))
				{
					PlayerASC->SetLooseGameplayTagCount(knightGameplayTags::State_Stance_TwoHanded, 1);
				}
			}
		}
		else
		{
			Check(Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Disabled,
				TEXT("normal lethal damage runs the original boss death"));
		}
		++Step;
		return true;
	}
};

FAutoConsoleCommandWithWorld FinalUltimateEntryCheck(TEXT("knight.FinalUltimateEntryCheck"), TEXT("Checks normal and hard raid lethal damage in a fresh test profile."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		FString SaveNamespace;
		if (!World || !FPaths::ProjectSavedDir().Contains(TEXT("FinalUltimateEntryCheck"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), SaveNamespace)
			|| !SaveNamespace.StartsWith(TEXT("FinalUltimateEntryCheck"))) return;
		auto Run = MakeShared<FFinalUltimateEntryCheck>();
		Run->Game = World->GetGameInstance();
		Run->SaveNamespace = SaveNamespace;
		FParse::Value(FCommandLine::Get(), TEXT("KnightGuideShots="), Run->GuideShots);
		FString Down;
		if (FParse::Value(FCommandLine::Get(), TEXT("KnightUltimateDownQuest="), Down)) Run->DownQuest = FName(*Down);
		FString Failure;
		if (FParse::Value(FCommandLine::Get(), TEXT("KnightUltimateFailure="), Failure)) Run->FailureRoute = FName(*Failure);
		Run->Deadline = FPlatformTime::Seconds() + 650.;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }), .1f);
	}));
}
#endif
