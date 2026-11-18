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
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Combat/knightTargetLockComponent.h"
#include "EngineUtils.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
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

	template<class T> T* Widget(UWorld* W)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W, Found, T::StaticClass(), false);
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
		const bool Walking = Lesson == EKnightLesson::Tunnel || (Lesson != EKnightLesson::Rage && Lesson != EKnightLesson::Saving && Distance > 170);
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
			if (FMath::Fmod(Elapsed, 6.) < 4.) Press(InputTag_Guard);
			break;
		case EKnightLesson::PerfectGuard:
			// A real guard press stays down through contact even on a fast rendering frame.
			if (Frozen) HoldGuardUntil = Now + .55;
			if (Now < HoldGuardUntil) Press(InputTag_Guard);
			break;
		case EKnightLesson::Roll: if (Frozen) { Press(InputTag_Move,FInputActionValue(FVector2D(1,0))); Tap(InputTag_Boost,.5); } break;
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
