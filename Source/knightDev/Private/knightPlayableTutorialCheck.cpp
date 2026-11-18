// Opt-in standalone Editor playthrough. Inputs go through Enhanced Input and the normal GAS abilities.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Containers/Ticker.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightProgressionSubsystem.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/KnightTutorialLessonPopup.h"
#include "Tutorial/KnightTutorialBindings.h"
#include "Blueprint/WidgetTree.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "Input/knightInputBufferComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/Button.h"
#include "Components/SkeletalMeshComponent.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Combat/knightTargetLockComponent.h"
#include "EngineUtils.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "knightCharacter.h"
#include "UnrealClient.h"
#include "GameplayEffect.h"
#include "Framework/Application/SlateApplication.h"
#include "HUD/knightHUDHint.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
struct FPlayableTutorialRun
{
	TWeakObjectPtr<UGameInstance> Game;
	FString Out;
	int32 Route = 0, Last = -1, Frame = 0;
	double Since = 0, Pulse = 0, NextShot = 0, NextLog = 0, Deadline = 0;
	double HoldGuardUntil = 0;
	double LastContactTime = 0;
	float LastMonsterHealth = 0;
	bool bRecord = false;
	bool bDeathCheck = false;
	bool bRead = false;
	bool bLethalHit = false;
	bool bSentSkip = false;
	bool bPadDown = false;
	bool bCapturedLobby = false;
	TWeakObjectPtr<UWorld> BeforeDeath;
	uint64 LastTapFrame = 0;
	TWeakObjectPtr<AknightMonsterCharacterBase> Target;
	TWeakObjectPtr<UWorld> PopupWorld;
	TSet<EKnightLesson> DismissedLessons;
	TWeakObjectPtr<UKnightTutorialLessonPopup> SampledPopup;
	uint64 FirstPopupFrame = 0;
	double SampleTime = 0;
	uint64 DismissedFrame = 0;
	int32 PrimaryBeforeClick = 0;
	TSharedRef<int32> PrimaryActivations = MakeShared<int32>(0);
	TSharedRef<int32> GuardAttempts = MakeShared<int32>(0);
	bool bRequestedPopupShot = false;
	bool bTestedModalInput = false;
	double WorldAtSample = 0;
	float MonsterHP = 0, PlayerHP = 0, AttackAtSample = 0;
	FVector PlayerAtSample, MonsterAtSample;
	TWeakObjectPtr<UAnimMontage> SampledMontage;
	FMapPlayerKeyArgs PrimaryMapping;
	FKey OriginalPrimary;
	int32 RemapStep = 0;
	uint64 RemapFrame = 0;

	template<class T> T* Widget(UWorld* W, bool bTopLevelOnly = false)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W, Found, T::StaticClass(), bTopLevelOnly);
		for (auto* Item : Found) if (Item->IsVisible()) return Cast<T>(Item);
		return nullptr;
	}

	bool End(bool OK, const FString& Reason)
	{
		UE_LOG(LogTemp, Display, TEXT("PlayableTutorial %s %s"), OK ? TEXT("PASS") : TEXT("FAIL"), *Reason);
		FFileHelper::SaveStringToFile(Reason, *(Out / (OK ? TEXT("PASS.txt") : TEXT("FAIL.txt"))));
		FPlatformMisc::RequestExit(false);
		return false;
	}

	void SlateClick(const FVector2D& Point)
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const FPointerEvent Press(0, Point, Point, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0, FModifierKeysState());
		Slate.ProcessMouseMoveEvent(Press);
		Slate.ProcessMouseButtonDownEvent(nullptr, Press);
		Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, Point, Point, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState()));
	}

	void SlateKey(FKey Key)
	{
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
	}

	TOptional<bool> CheckReboundPrimary(AknightCharacter* Pawn, UKnightTutorialLessonPopup* Popup)
	{
		if (RemapStep == 3) return {};
		auto* Input = Popup->GetOwningLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		auto* Settings = Input ? Input->GetUserSettings() : nullptr;
		auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
		if (!Profile) return End(false, TEXT("isolated Enhanced Input profile unavailable"));
		const auto* Action = Pawn->GetKnightInputConfig()->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Attack_Primary);
		if (RemapStep == 0)
		{
			for (const auto& Row : Profile->GetPlayerMappingRows())
				for (const auto& Mapping : Row.Value.Mappings)
					if (Mapping.GetAssociatedInputAction() == Action && Mapping.GetCurrentKey() == EKeys::LeftMouseButton)
					{
						PrimaryMapping.MappingName = Row.Key;
						PrimaryMapping.Slot = Mapping.GetSlot();
						OriginalPrimary = Mapping.GetCurrentKey();
					}
			if (!OriginalPrimary.IsValid()) return End(false, TEXT("actual default primary mouse mapping missing"));
			PrimaryMapping.NewKey = EKeys::K;
		}
		else if (RemapStep == 1 || RemapStep == 2)
		{
			if (GFrameCounter < RemapFrame + 3) return true;
			UknightTutorialBindings* Bindings = nullptr;
			Popup->WidgetTree->ForEachWidget([&Bindings](UWidget* Child)
			{
				if (auto* Row = Cast<UknightTutorialBindings>(Child)) Bindings = Row;
			});
			bool bFoundCap = false;
			if (Bindings) Bindings->WidgetTree->ForEachWidget([&](UWidget* Child)
			{
				if (auto* Text = Cast<UTextBlock>(Child); Text && Text->GetText().ToString() == TEXT("K")) bFoundCap = true;
			});
			const bool bRemapped = RemapStep == 1;
			const auto Keys = Input->QueryKeysMappedToAction(Action);
			if (!Bindings || bFoundCap != bRemapped || !Keys.Contains(bRemapped ? EKeys::K : OriginalPrimary))
			{
				TArray<FString> Names;
				for (FKey Key : Keys) Names.Add(Key.ToString());
				return End(false, FString::Printf(TEXT("live keycap mismatch: remapped=%d bindings=%s K-visible=%d active keys=[%s]"),
					bRemapped, *GetNameSafe(Bindings), bFoundCap, *FString::Join(Names, TEXT(", "))));
			}
			if (bRemapped) PrimaryMapping.NewKey = OriginalPrimary;
			else
			{
				++RemapStep;
				UE_LOG(LogTemp, Display, TEXT("TutorialPopup PASS isolated primary mouse -> K -> mouse, resolved input and live UMG verified"));
				return {};
			}
		}
		FGameplayTagContainer Errors;
		Settings->MapPlayerKey(PrimaryMapping, Errors);
		if (!Errors.IsEmpty()) return End(false, TEXT("could not remap isolated primary key"));
		Settings->ApplySettings();
		FModifyContextOptions Options;
		Options.bForceImmediately = true;
		Input->RequestRebuildControlMappings(Options);
		RemapFrame = GFrameCounter;
		++RemapStep;
		return true;
	}

	// An unset result hands control to the existing course input driver.
	TOptional<bool> CheckBriefing(UWorld* W, AKnightTutorialGameMode* GM, AknightCharacter* Pawn, AknightMonsterCharacterBase* Monster)
	{
		const auto Lesson = GM->GetLesson();
		auto* PlayerASC = Pawn->GetAbilitySystemComponent();
		auto* MonsterASC = Monster->GetAbilitySystemComponent();
		auto* Trainer = Monster->FindComponentByClass<UknightTutorialMonsterComponent>();
		if (PopupWorld.Get() != W)
		{
			PopupWorld = W;
			DismissedLessons.Reset();
			SampledPopup.Reset();
			DismissedFrame = 0;
			*GuardAttempts = 0;
			PlayerASC->AbilityActivatedCallbacks.AddLambda([Count = PrimaryActivations](UGameplayAbility* Ability)
			{
				const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
				if (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Attack_Primary)) ++*Count;
			});
			MonsterASC->AbilityActivatedCallbacks.AddLambda([Count = GuardAttempts](UGameplayAbility* Ability)
			{
				if (Ability && Ability->GetClass()->GetFName() == TEXT("GA_Minotaur_Attack2_C")) ++*Count;
			});
		}
		if (DismissedFrame)
		{
			auto* Buffer = Pawn->FindComponentByClass<UknightInputBufferComponent>();
			if (*PrimaryActivations != PrimaryBeforeClick || (Buffer && Buffer->HasBufferedInput(knightGameplayTags::InputTag_Attack_Primary)))
				return End(false, TEXT("dismissal activated or buffered a light attack"));
			if (GFrameCounter < DismissedFrame + 3) return true;
			if (GM->IsLessonPopupOpen() || W->IsPaused())
				return End(false, TEXT("practice button failed to restore gameplay"));
			if (Lesson == EKnightLesson::Counter && !Trainer->IsFrozen())
				return End(false, TEXT("practice button released the trainer's independent counter freeze"));
			UE_LOG(LogTemp, Display, TEXT("TutorialPopup PASS lesson=%d resumed, no primary activation/buffer; trainerFrozen=%d"), int32(Lesson), Trainer->IsFrozen());
			DismissedFrame = 0;
		}
		if (!GM->IsLessonPopupOpen())
		{
			if (Lesson == EKnightLesson::Saving || DismissedLessons.Contains(Lesson)) return {};
			return true; // Wait for initial loading/possession and the real instruction widget.
		}
		if (DismissedLessons.Contains(Lesson)) return End(false, TEXT("same lesson reopened its popup"));
		auto* Popup = Widget<UKnightTutorialLessonPopup>(W, true);
		auto* Button = Popup ? Popup->GetStartButton() : nullptr;
		if (!Button || Button->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
		if (!W->IsPaused()) return End(false, TEXT("visible lesson popup without a world pause"));
		if (SampledPopup.Get() != Popup)
		{
			SampledPopup = Popup;
			FirstPopupFrame = GFrameCounter;
			SampleTime = 0;
			bRequestedPopupShot = false;
			bTestedModalInput = false;
		}
		if (GFrameCounter < FirstPopupFrame + 2) return true;
		auto* Anim = Monster->GetMesh()->GetAnimInstance();
		auto* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		const float AttackPosition = Montage ? Anim->Montage_GetPosition(Montage) : 0.f;
		const auto Health = UknightCoreAttributeSet::GetHealthAttribute();
		if (SampleTime == 0)
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			SampleTime = FPlatformTime::Seconds();
			WorldAtSample = W->GetTimeSeconds();
			PlayerAtSample = Pawn->GetActorLocation();
			MonsterAtSample = Monster->GetActorLocation();
			MonsterHP = MonsterASC->GetNumericAttribute(Health);
			PlayerHP = PlayerASC->GetNumericAttribute(Health);
			SampledMontage = Montage;
			AttackAtSample = AttackPosition;
			// Keep a rendered sample even when input or a subsequent freeze assertion fails.
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("Popup%02d_Initial.png"), int32(Lesson)), true, false);
			return true;
		}
		if (!bTestedModalInput)
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			bTestedModalInput = true;
			const auto& Surface = Popup->GetCachedGeometry();
			SlateClick(Surface.LocalToAbsolute(FVector2D(4,4)));
			SlateKey(EKeys::Escape);
			if (!GM->IsLessonPopupOpen()) return End(false, TEXT("outside click or Escape closed lesson popup"));
			if (Lesson == EKnightLesson::LockOn) SlateKey(EKeys::Gamepad_DPad_Down);
			return true;
		}
		if (FPlatformTime::Seconds() - SampleTime < .45 || GFrameCounter < FirstPopupFrame + 5) return true;
		const double ClockDelta = W->GetTimeSeconds() - WorldAtSample;
		const double PlayerDistance = FVector::Dist(Pawn->GetActorLocation(), PlayerAtSample);
		const double MonsterDistance = FVector::Dist(Monster->GetActorLocation(), MonsterAtSample);
		const float MonsterHPDelta = MonsterASC->GetNumericAttribute(Health) - MonsterHP;
		const float PlayerHPDelta = PlayerASC->GetNumericAttribute(Health) - PlayerHP;
		if (ClockDelta != 0 || PlayerDistance > .01 || MonsterDistance > .01 || MonsterHPDelta != 0
			|| PlayerHPDelta != 0 || SampledMontage.Get() != Montage || !FMath::IsNearlyEqual(AttackAtSample, AttackPosition))
			return End(false, FString::Printf(TEXT("lesson=%d freeze delta: clock=%.9f player_cm=%.3f monster_cm=%.3f player_HP=%.3f monster_HP=%.3f montage=%s->%s phase=%.4f->%.4f"),
				int32(Lesson), ClockDelta, PlayerDistance, MonsterDistance, PlayerHPDelta, MonsterHPDelta,
				*GetNameSafe(SampledMontage.Get()), *GetNameSafe(Montage), AttackAtSample, AttackPosition));
		if (!bRequestedPopupShot)
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("Popup%02d.png"), int32(Lesson)), true, false);
			bRequestedPopupShot = true;
			return true;
		}
		if (FScreenshotRequest::IsScreenshotRequested()) return true;
		if (Lesson == EKnightLesson::LightCombo)
			if (const auto Remap = CheckReboundPrimary(Pawn, Popup); Remap.IsSet()) return Remap.GetValue();
		PrimaryBeforeClick = *PrimaryActivations;
		if (Lesson == EKnightLesson::LockOn)
		{
			if (!Button->HasUserFocus(Popup->GetOwningPlayer())) return End(false, TEXT("practice button lost controller focus"));
			SlateKey(EKeys::Gamepad_FaceButton_Bottom);
		}
		else
		{
			const FGeometry& G = Button->GetCachedGeometry();
			SlateClick(G.LocalToAbsolute(G.GetLocalSize() * .5));
		}
		DismissedLessons.Add(Lesson);
		DismissedFrame = GFrameCounter;
		UE_LOG(LogTemp, Display, TEXT("TutorialPopup PASS lesson=%d freeze, Escape/outside blocked, dispatch=%s"),
			int32(Lesson), Lesson == EKnightLesson::LockOn ? TEXT("pad confirm") : TEXT("Slate mouse click"));
		return true;
	}

	bool Tick(float)
	{
		const double Real = FPlatformTime::Seconds();
		if (Real > Deadline || !Game.IsValid()) return End(false,TEXT("timeout or game instance ended"));
		auto* W = Game->GetWorld();
		if (!W || !W->HasBegunPlay()) return true;
		auto* F = Game->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* S = Game->GetSubsystem<UknightSaveSubsystem>();
		auto* P = Game->GetSubsystem<UknightProgressionSubsystem>();
		if (F->IsTravelPending() || S->IsSaveInFlight() || Game->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus()) return true;
		if (Route == 0)
		{
			if (bRead)
			{
				const auto Expected = bDeathCheck ? EKnightTutorialProgress::Skipped : EKnightTutorialProgress::Completed;
				const bool bLoaded = S->DoesSlotExist(TEXT("Training")) && S->SelectSlot(TEXT("Training"));
				return End(bLoaded && P->GetTutorialProgress() == Expected && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked()
					&& !P->IsQuestCompleted(TEXT("Quest_0001")), TEXT("read actual playthrough save in a fresh process and verify progression"));
			}
			if (S->DoesSlotExist(TEXT("Training")) || !S->SelectSlot(TEXT("Training"))) return End(false,TEXT("fresh isolated slot required"));
			S->RequestSave(); ++Route; return true;
		}
		if (Route == 1) { if (F->RequestOpenMainMenu()) ++Route; return true; }
		if (Route == 2)
		{
			if (auto* Menu = Widget<UKnightMainMenuWidget>(W); Menu && Menu->ShowPage(EKnightMainMenuPage::Stage)) { ++Route; Pulse = Real + 1.0; }
			return true;
		}
		if (Route == 3)
		{
			if (Real < Pulse) return true;
			Pulse = Real + 1.0;
			auto* Menu = Widget<UKnightMainMenuWidget>(W);
			auto* Map = Widget<UKnightQuestMenuWidget>(W);
			if (!Menu || !Map || !Menu->SelectQuest(TEXT("Quest_0004")) || !Map->GetFocusButton() || !Map->GetFocusButton()->GetIsEnabled()) return true;
			auto* Button = Cast<UCommonButtonBase>(Map->GetFocusButton());
			if (!Button) return End(false,TEXT("map deploy button unavailable"));
			Button->OnClicked().Broadcast();
			if (F->IsTravelPending()) ++Route;
			return true;
		}
		if (Route == 5 && !F->IsInTutorial() && Widget<UKnightMainMenuWidget>(W))
		{
			if (!bCapturedLobby)
			{
				bCapturedLobby = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("Hangar.png"), true, false);
				return true;
			}
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			const auto Expected = bDeathCheck ? EKnightTutorialProgress::Skipped : EKnightTutorialProgress::Completed;
			return End(P->GetTutorialProgress() == Expected && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),
				bDeathCheck ? TEXT("lethal damage, fresh tunnel restart, skip persisted, return to hangar") : TEXT("return to hangar after weapon finisher, completed policy"));
		}
		if (!F->IsInTutorial()) return true;
		Route = 5;
		auto* GM = W->GetAuthGameMode<AKnightTutorialGameMode>();
		auto* PC = Game->GetFirstLocalPlayerController();
		auto* Pawn = PC ? Cast<AknightCharacter>(PC->GetPawn()) : nullptr;
		if (!Pawn || !GM) return true;
		if (!Target.IsValid())
			for (TActorIterator<AknightMonsterCharacterBase> It(W); It; ++It) if (It->FindComponentByClass<UknightTutorialMonsterComponent>()) { Target = *It; break; }
		auto* Monster = Target.Get();
		const auto Lesson = GM->GetLesson();
		if (!Monster) return true;
		if (const auto Checked = CheckBriefing(W, GM, Pawn, Monster); Checked.IsSet()) return Checked.GetValue();
		if (bDeathCheck && Lesson == EKnightLesson::LockOn && !bLethalHit)
		{
			bLethalHit = true;
			BeforeDeath = W;
			auto* ASC = Pawn->GetAbilitySystemComponent();
			auto* Effect = NewObject<UGameplayEffect>();
			auto& Hit = Effect->Modifiers.AddDefaulted_GetRef();
			Hit.Attribute = UknightCoreAttributeSet::GetDamageAttribute();
			Hit.ModifierOp = EGameplayModOp::Additive;
			Hit.ModifierMagnitude = FScalableFloat(ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()) + 1);
			ASC->ApplyGameplayEffectToSelf(Effect, 1.f, ASC->MakeEffectContext());
			return true;
		}
		if (bLethalHit)
		{
			if (BeforeDeath.Get() != W && !bSentSkip)
			{
				TActorIterator<APlayerStart> Start(W);
				if (Lesson != EKnightLesson::Tunnel || !P->RequiresTutorial() || !Start ||
					FVector::Dist(Pawn->GetActorLocation(), Start->GetActorLocation()) > 120.f || PC->IsMoveInputIgnored() ||
					Monster->FindComponentByClass<UknightTutorialMonsterComponent>()->IsAIEnabled())
					return End(false,TEXT("death restart did not reset player, monster and lesson"));
				bSentSkip = true;
				IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Knight.SkipTutorial"), *GLog, W);
			}
			return true;
		}
		auto* Input = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		auto* Config = Pawn->GetKnightInputConfig();
		if (!Input || !Config) return true;
		auto Press = [&](FGameplayTag Tag, FInputActionValue Value = FInputActionValue(true))
		{
			auto* Action = Config->FindNativeInputActionForTag(Tag, false);
			if (!Action) Action = Config->FindAbilityInputActionForTag(Tag, false);
			if (Action) Input->InjectInputForAction(Action, Value, {}, {});
		};
		const double Now = W->GetTimeSeconds();
		if (Last != int32(Lesson))
		{
			if (Lesson == EKnightLesson::Battle)
			{
				// The learner and the slam must be on the same floor, including under the tunnel pipes.
				const double FeetGap = FMath::Abs(Monster->GetCharacterMovement()->GetActorFeetLocation().Z - Pawn->GetCharacterMovement()->GetActorFeetLocation().Z);
				if (FeetGap > 150.) return End(false, FString::Printf(TEXT("slam landed %.0f cm above/below the learner"), FeetGap));
			}
			Last = int32(Lesson); Since = Now; Pulse = Now + .35;
			HoldGuardUntil = 0; NextLog = Now;
			LastContactTime = Now;
			LastMonsterHealth = Monster->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			if (Lesson == EKnightLesson::Tunnel) NextShot = Now;
			UE_LOG(LogTemp, Display, TEXT("PlayableTutorial actual lesson %d pawn=%s monster=%s"), Last, *Pawn->GetActorLocation().ToString(), *Monster->GetActorLocation().ToString());
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("Lesson%02d.png"), Last), true, false);
		}
		if (bRecord && Now >= NextShot && !FScreenshotRequest::IsScreenshotRequested())
		{
			NextShot = Now + .16;
			UE_LOG(LogTemp, Display, TEXT("PlayableTutorial frame=%d gameTime=%.4f"), Frame, Now);
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("frame%05d.png"), Frame++), true, false);
		}
		if (Lesson == EKnightLesson::Battle)
		{
			const float Health = Monster->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			if (Health < LastMonsterHealth) LastContactTime = Now;
			LastMonsterHealth = Health;
		}
		if (Now - (Lesson == EKnightLesson::Battle ? LastContactTime : Since) > 90)
			return End(false,FString::Printf(TEXT("lesson %d stalled"), Last));
		const FVector Offset = Monster->GetActorLocation() - Pawn->GetActorLocation();
		const double Distance = Offset.Size2D();
		const bool Frozen = Monster->FindComponentByClass<UknightTutorialMonsterComponent>()->IsFrozen();
		if (Now >= NextLog)
		{
			NextLog = Now + 4;
			FString Hint; TArray<FGameplayTag> Keys; GM->GetHint(Hint, Keys);
			UE_LOG(LogTemp, Display, TEXT("PlayableTutorial step=%d distance=%.0f xyz=%s frozen=%d hp=%.1f hint=%s"), Last, Distance, *Pawn->GetActorLocation().ToString(), Frozen,
				Monster->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()), *Hint);
		}
		using namespace knightGameplayTags;
		const double ApproachDistance = Lesson == EKnightLesson::Roll ? 650. : 170.;
		const bool Walking = Lesson == EKnightLesson::Tunnel || (Lesson != EKnightLesson::Rage && Lesson != EKnightLesson::Saving
			&& Distance > ApproachDistance && !(Lesson == EKnightLesson::Roll && Frozen));
		if (Walking && Now - Since > .4)
		{
			FVector Direction = Lesson == EKnightLesson::Tunnel ? FVector::ForwardVector : Offset.GetSafeNormal2D();
			if (Lesson == EKnightLesson::Battle && Now - LastContactTime > 6. && FMath::Fmod(Now - LastContactTime, 7.) < 2.)
			{
				// Leave the edge of the rail where a straight approach can push against a wall.
				Direction = FMath::Lerp(Direction, FVector(0, -FMath::Sign(Pawn->GetActorLocation().Y), 0), .7).GetSafeNormal();
			}
			if (Lesson == EKnightLesson::LightCombo && FMath::Fmod(Now - Since, 10.) > 8.)
				Direction = Direction.RotateAngleAxis(50.f, FVector::UpVector);
			const FRotator Yaw(0,PC->GetControlRotation().Yaw,0);
			const FVector Local = Yaw.UnrotateVector(Direction);
			Press(InputTag_Move,FInputActionValue(FVector2D(Local.Y,Local.X)));
		}
		auto Tap = [&](FGameplayTag Tag, double Interval)
		{
			if (Now >= Pulse && GFrameCounter > LastTapFrame + 1) { Press(Tag); Pulse = Now + Interval; LastTapFrame = GFrameCounter; }
		};
		const double Elapsed = Now - Since;
		// Use stocked repair kits during a safe teaching window, before the boss regains control.
		// The item ability spends the kit and applies the heal after its normal use time.
		const bool bRepairOpportunity = Lesson == EKnightLesson::Groggy || (Lesson == EKnightLesson::Roll && Frozen);
		if (bRepairOpportunity)
		{
			auto* ASC = Pawn->GetAbilitySystemComponent();
			if (ASC->HasMatchingGameplayTag(State_Repairing)) return true;
			if (ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) < .82f * ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute())
				&& ASC->GetNumericAttribute(UknightAttributeSet::GetRepairKitCountAttribute()) > 0.f)
			{
				Tap(InputTag_Item_Use, .4);
				return true;
			}
		}
		if ((Lesson == EKnightLesson::Guard || Lesson == EKnightLesson::PerfectGuard) && !Frozen)
		{
			auto* ASC = Pawn->GetAbilitySystemComponent();
			if (ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) < .5f * ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute())
				&& FMath::Fmod(Elapsed, 4.) < .15)
				Press(InputTag_Item_Use);
		}
		switch (Lesson)
		{
		case EKnightLesson::Tunnel:
			if (bDeathCheck && Elapsed > .9)
			{
				const FKeyEvent Key(EKeys::Gamepad_FaceButton_Bottom, FModifierKeysState(), 0, false, 0, 0);
				if (bPadDown) { FSlateApplication::Get().ProcessKeyUpEvent(Key); bPadDown = false; }
				else if (Now >= Pulse) { FSlateApplication::Get().ProcessKeyDownEvent(Key); bPadDown = true; Pulse = Now + 2.1; }
				if (Elapsed > 1.5 && Elapsed < 2)
				{
					if (auto* Hint = Widget<UknightHUDHint>(W))
						if (auto* Label = Cast<UTextBlock>(Hint->GetWidgetFromName(TEXT("Txt_HintKey"))))
							UE_LOG(LogTemp,Display,TEXT("PlayableTutorial injected pad hint: %s"), *Label->GetText().ToString());
				}
			}
			else if (!bDeathCheck && Elapsed > .9) Tap(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump")), 2.1);
			break;
		case EKnightLesson::LockOn: if (Distance < 850) Tap(InputTag_LockOn,1.2); break;
		case EKnightLesson::LightCombo:
		case EKnightLesson::Groggy:
		case EKnightLesson::Counter: if (Distance < 310) Tap(InputTag_Attack_Primary,.19); break;
		case EKnightLesson::Battle:
		{
			auto* ASC = Pawn->GetAbilitySystemComponent();
			const float HP = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			const float MaxHP = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
			if (HP < 0.65f * MaxHP && FMath::Fmod(Elapsed, 4.) < 0.65) Tap(InputTag_Item_Use,.4);
			else if (Distance < 310 && FMath::Fmod(Elapsed, 5.) < 0.65) Tap(knightWeaponSkill::InputTag_Skill,.4);
			else if (Distance < 310) Tap(InputTag_Attack_Primary,.19);
			break;
		}
		case EKnightLesson::Guard:
			// Release the stance between practice swings so the learner can walk back into reach.
			// Deliberately miss the first practice swing to cover a retry within the same lesson.
			if (*GuardAttempts >= 2 && FMath::Fmod(Elapsed, 6.) < 4.) Press(InputTag_Guard);
			break;
		case EKnightLesson::PerfectGuard:
			// A real guard press stays down through contact even on a fast rendering frame.
			if (Frozen) HoldGuardUntil = Now + .55;
			if (Now < HoldGuardUntil) Press(InputTag_Guard);
			break;
		case EKnightLesson::Roll:
			if (Frozen)
			{
				const FRotator Yaw(0, PC->GetControlRotation().Yaw, 0);
				const FVector Away = Yaw.UnrotateVector(-Offset.GetSafeNormal2D());
				Press(InputTag_Move, FInputActionValue(FVector2D(Away.Y, Away.X)));
				Tap(InputTag_Boost, .5);
			}
			break;
		case EKnightLesson::Charge: if (FMath::Fmod(Elapsed,3.8) < 1.9) Press(InputTag_Attack_Secondary); break;
		case EKnightLesson::Finisher: Tap(knightWeaponSkill::InputTag_Skill,1); break;
		default: break;
		}
		return true;
	}
};

FAutoConsoleCommandWithWorldAndArgs GPlayableTutorialCheck(TEXT("knight.PlayableTutorialCheck"),TEXT("Isolated tutorial playthrough. Output directory, optional Record, Death or Read."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
	{
		FString Namespace;
		if (!W || Args.IsEmpty() || !FPaths::ProjectSavedDir().Contains(TEXT("PlayableTutorialTest")) ||
			!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace) || !Namespace.StartsWith(TEXT("PlayableTutorial"))) return;
		auto Run = MakeShared<FPlayableTutorialRun>();
		Run->Game = W->GetGameInstance(); Run->Out = Args[0]; Run->Deadline = FPlatformTime::Seconds() + 680;
		Run->bRecord = Args.Contains(TEXT("Record"));
		Run->bDeathCheck = Args.Contains(TEXT("Death"));
		Run->bRead = Args.Contains(TEXT("Read"));
		IFileManager::Get().MakeDirectory(*Run->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT){return Run->Tick(DT);}));
	}));
}
#endif
