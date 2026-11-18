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
#include "Tutorial/KnightTutorialEntrance.h"
#include "Engine/TriggerBox.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CapsuleComponent.h"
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
	bool bRecordEntrance = false;
	bool bDeathCheck = false;
	bool bRead = false;
	bool bLethalHit = false;
	bool bSentSkip = false;
	bool bPadDown = false;
	bool bCapturedLobby = false;
	TWeakObjectPtr<UWorld> BeforeDeath;
	uint64 LastTapFrame = 0;
	TWeakObjectPtr<AknightMonsterCharacterBase> Target;
	TWeakObjectPtr<UWorld> Visit;
	TWeakObjectPtr<ATriggerBox> ExitTrigger;
	FVector TunnelStart, IntroPlayer, IntroMonster, MonsterAtApproach;
	double IntroAt = -1., ApproachAt = -1., SettledAt = -1., NextEntranceFrame = 0.;
	int32 EntranceFrame = 0;
	double ApproachStartRange = 0., MaxApproachSpeed = 0., NextHintSample = 0.;
	bool bApproachShot = false;
	float PlayerHP = 0, MonsterHP = 0, AttackAtSample = 0;
	double WorldAtSample = 0, SampleTime = 0;
	FVector PlayerAtSample, MonsterAtSample;
	TWeakObjectPtr<UAnimMontage> SampledMontage;
	uint64 DismissedFrame = 0, PageChangedFrame = 0;
	int32 PrimaryBeforeClick = 0, NavigationStep = 0;
	TSharedRef<int32> PrimaryActivations = MakeShared<int32>(0);
	TSharedRef<int32> GuardAttempts = MakeShared<int32>(0);
	bool bTunnelShot = false, bSawJump = false, bFeetShot = false, bFaceShot = false;
	bool bClosed = false, bApproachChecked = false, bPageShot = false, bRepairShot = false;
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

	void ButtonClick(UButton& Button)
	{
		const FGeometry& Geometry = Button.GetCachedGeometry();
		SlateClick(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5));
	}

	void BeginVisit(UWorld* W, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		Visit = W;
		TunnelStart = Pawn.GetActorLocation();
		for (TActorIterator<ATriggerBox> It(W); It; ++It)
			if (It->ActorHasTag(TEXT("Tutorial.TunnelExit"))) { ExitTrigger = *It; break; }
		IntroAt = ApproachAt = SettledAt = -1.;
		NextEntranceFrame = 0.;
		EntranceFrame = 0;
		SampleTime = 0;
		DismissedFrame = PageChangedFrame = 0;
		NavigationStep = 0;
		bTunnelShot = bSawJump = bFeetShot = bFaceShot = bClosed = bApproachChecked = bPageShot = bRepairShot = false;
		bApproachShot = false;
		MaxApproachSpeed = NextHintSample = 0.;
		Last = -1;
		*GuardAttempts = 0;
		Pawn.GetAbilitySystemComponent()->AbilityActivatedCallbacks.AddLambda([Count = PrimaryActivations](UGameplayAbility* Ability)
		{
			const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
			if (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Attack_Primary)) ++*Count;
		});
		Monster.GetAbilitySystemComponent()->AbilityActivatedCallbacks.AddLambda([Count = GuardAttempts](UGameplayAbility* Ability)
		{
			if (Ability && Ability->GetClass()->GetFName() == TEXT("GA_Minotaur_Attack2_C")) ++*Count;
		});
	}

	TOptional<bool> CheckEntrance(UWorld* W, AknightCharacter* Pawn, AknightMonsterCharacterBase* Monster, UKnightTutorialEntrance* Entrance)
	{
		auto* PC = Cast<APlayerController>(Pawn->GetController());
		if (!ExitTrigger.IsValid() || !PC || !Entrance || W->IsPaused() || bClosed)
			return End(false, TEXT("invalid or repeated tutorial entrance"));
		const double Now = W->GetTimeSeconds();
		if (IntroAt < 0.)
		{
			IntroAt = Now;
			IntroPlayer = Pawn->GetActorLocation();
			IntroMonster = Monster->GetActorLocation();
			const double Travel = FVector::Dist2D(IntroPlayer, TunnelStart);
			FVector Origin, Extent;
			ExitTrigger->GetActorBounds(false, Origin, Extent);
			const FVector Axis = (Origin - TunnelStart).GetSafeNormal2D();
			const double DistanceToCentre = FVector::DotProduct(Origin - IntroPlayer, Axis);
			const double HalfDepth = FVector::DotProduct(Extent, Axis.GetAbs());
			if (!bTunnelShot || !bSawJump || Travel < 300. || DistanceToCentre < -20. || DistanceToCentre > HalfDepth + 125.)
				return End(false, FString::Printf(TEXT("entrance outside exit approach: travel=%.0f centre=%.0f halfDepth=%.0f jump=%d"), Travel, DistanceToCentre, HalfDepth, bSawJump));
			PrimaryBeforeClick = *PrimaryActivations;
			UE_LOG(LogTemp, Display, TEXT("TutorialSequence exit reached: player=%s trigger=%s extent=%s walked=%.0f cm jump=%d"),
				*IntroPlayer.ToString(), *Origin.ToString(), *Extent.ToString(), Travel, bSawJump);
		}
		const double Elapsed = Entrance->GetElapsedSeconds();
		const double Walk = Entrance->GetWalkDuration();
		if (FVector::Dist2D(IntroPlayer, Pawn->GetActorLocation()) > 8. || *PrimaryActivations != PrimaryBeforeClick)
			return End(false, TEXT("player moved or attacked during the entrance"));
		if (!bFeetShot && Elapsed >= .60 * Walk && !FScreenshotRequest::IsScreenshotRequested())
		{
			if (!PC->GetViewTarget() || !PC->GetViewTarget()->ActorHasTag(TEXT("Tutorial.MinotaurCamera")))
				return End(false, TEXT("low shot is not using the tutorial camera"));
			FScreenshotRequest::RequestScreenshot(Out / TEXT("EntranceFeet.png"), true, false);
			bFeetShot = true;
			SlateKey(EKeys::W);
			SlateClick(FSlateApplication::Get().GetCursorPos());
			UE_LOG(LogTemp, Display, TEXT("TutorialSequence low shot t=%.2f trainer=%s camera=%s moveIgnored=%d"), Elapsed,
				*Monster->GetActorLocation().ToString(), *PC->PlayerCameraManager->GetCameraLocation().ToString(), PC->IsMoveInputIgnored());
		}
		if (!bFaceShot && Elapsed >= Walk + 1.1 && !FScreenshotRequest::IsScreenshotRequested())
		{
			const double Stepped = FVector::Dist2D(IntroMonster, Monster->GetActorLocation());
			if (Stepped < 15.) return End(false, TEXT("trainer did not advance during entrance"));
			FScreenshotRequest::RequestScreenshot(Out / TEXT("EntranceFace.png"), true, false);
			bFaceShot = true;
			UE_LOG(LogTemp, Display, TEXT("TutorialSequence upper shot t=%.2f trainer advance=%.1f cm camera=%s"),
				Elapsed, Stepped, *PC->PlayerCameraManager->GetCameraLocation().ToString());
		}
		if (bRecordEntrance && Elapsed >= NextEntranceFrame && !FScreenshotRequest::IsScreenshotRequested())
		{
			NextEntranceFrame = Elapsed + .10;
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("EntranceFrame%03d.png"), EntranceFrame++), true, false);
		}
		return true;
	}

	TOptional<bool> CheckBriefing(UWorld* W, AKnightTutorialGameMode* GM, AknightCharacter* Pawn, AknightMonsterCharacterBase* Monster)
	{
		if (Visit.Get() != W) BeginVisit(W, *Pawn, *Monster);
		if (GM->IsTutorialEntrancePlaying())
			return CheckEntrance(W, Pawn, Monster, GM->FindComponentByClass<UKnightTutorialEntrance>());
		if (DismissedFrame)
		{
			auto* Buffer = Pawn->FindComponentByClass<UknightInputBufferComponent>();
			if (*PrimaryActivations != PrimaryBeforeClick || (Buffer && Buffer->HasBufferedInput(knightGameplayTags::InputTag_Attack_Primary)))
				return End(false, TEXT("Close activated or buffered a light attack"));
			if (GFrameCounter < DismissedFrame + 3) return true;
			if (GM->IsLessonPopupOpen() || W->IsPaused()) return End(false, TEXT("Close failed to restore gameplay"));
			DismissedFrame = 0;
			UE_LOG(LogTemp, Display, TEXT("TutorialSequence PASS all pages shared a single pause; Close resumed without primary attack/buffer"));
		}
		if (!GM->IsLessonPopupOpen())
		{
			if (!bClosed && GM->GetLesson() != EKnightLesson::Tunnel && !bLethalHit)
				return End(false, TEXT("combat practice started before closing the briefing"));
			if (W->IsPaused()) return End(false, TEXT("world unexpectedly paused during practice"));
			return {};
		}
		if (!bFeetShot || !bFaceShot || bClosed || !W->IsPaused())
			return End(false, TEXT("briefing opened outside the post-entrance pause"));
		auto* Popup = Widget<UKnightTutorialLessonPopup>(W, true);
		auto* Next = Popup ? Popup->GetStartButton() : nullptr;
		auto* Previous = Popup ? Popup->GetBackButton() : nullptr;
		if (!Next || !Previous || Next->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
		if (FScreenshotRequest::IsScreenshotRequested() || GFrameCounter < PageChangedFrame + 3) return true;
		// Exercise both directions. The third page's primary activation is the only closure.
		static constexpr int32 PagePath[] = {0,1,0,1,2};
		if (!ensure(NavigationStep < UE_ARRAY_COUNT(PagePath)) || Popup->GetPageIndex() != PagePath[NavigationStep])
			return End(false, FString::Printf(TEXT("page navigation step %d landed on %d"), NavigationStep, Popup->GetPageIndex()));
		auto* Anim = Monster->GetMesh()->GetAnimInstance();
		auto* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		const float AttackPosition = Montage ? Anim->Montage_GetPosition(Montage) : 0.f;
		const auto Health = UknightCoreAttributeSet::GetHealthAttribute();
		auto* PlayerASC = Pawn->GetAbilitySystemComponent();
		auto* MonsterASC = Monster->GetAbilitySystemComponent();
		if (SampleTime == 0)
		{
			SampleTime = FPlatformTime::Seconds();
			WorldAtSample = W->GetTimeSeconds();
			PlayerAtSample = Pawn->GetActorLocation();
			MonsterAtSample = Monster->GetActorLocation();
			MonsterHP = MonsterASC->GetNumericAttribute(Health);
			PlayerHP = PlayerASC->GetNumericAttribute(Health);
			SampledMontage = Montage;
			AttackAtSample = AttackPosition;
			SlateClick(Popup->GetCachedGeometry().LocalToAbsolute(FVector2D(4,4)));
			SlateKey(EKeys::Escape);
			if (!GM->IsLessonPopupOpen()) return End(false, TEXT("outside click or Escape closed the briefing"));
			return true;
		}
		if (FPlatformTime::Seconds() - SampleTime < .4) return true;
		if (WorldAtSample != W->GetTimeSeconds() || !Pawn->GetActorLocation().Equals(PlayerAtSample, .01)
			|| !Monster->GetActorLocation().Equals(MonsterAtSample, .01) || MonsterHP != MonsterASC->GetNumericAttribute(Health)
			|| PlayerHP != PlayerASC->GetNumericAttribute(Health) || SampledMontage.Get() != Montage || !FMath::IsNearlyEqual(AttackAtSample, AttackPosition))
			return End(false, TEXT("world time, transform, HP or montage advanced while reading the combat briefing"));
		const int32 Page = PagePath[NavigationStep];
		if (!bPageShot)
		{
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("CombatPage%d.png"), Page+1), true, false);
			bPageShot = true;
			return true;
		}
		if (NavigationStep == 0)
			if (const auto Remap = CheckReboundPrimary(Pawn, Popup); Remap.IsSet()) return Remap.GetValue();
		if (NavigationStep == 0)
		{
			SlateKey(EKeys::Gamepad_DPad_Down);
			if (!Next->HasUserFocus(Popup->GetOwningPlayer())) return End(false, TEXT("Next lacks controller focus on the first page"));
			SlateKey(EKeys::Gamepad_FaceButton_Bottom);
		}
		else if (NavigationStep == 1)
		{
			ButtonClick(*Previous);
		}
		else
		{
			PrimaryBeforeClick = *PrimaryActivations;
			ButtonClick(*Next);
		}
		UE_LOG(LogTemp, Display, TEXT("TutorialSequence page %d verified, world clock %.5f, navigation step %d"), Page+1, WorldAtSample, NavigationStep);
		if (++NavigationStep == UE_ARRAY_COUNT(PagePath))
		{
			bClosed = true;
			DismissedFrame = GFrameCounter;
		}
		PageChangedFrame = GFrameCounter;
		bPageShot = false;
		return true;
	}

	TOptional<bool> CheckApproach(UWorld* W, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		const double Now = W->GetTimeSeconds();
		const double Range = FVector::Dist2D(Pawn.GetActorLocation(), Monster.GetActorLocation());
		if (ApproachAt < 0.)
		{
			ApproachAt = Now;
			ApproachStartRange = Range;
			MonsterAtApproach = Monster.GetActorLocation();
			PlayerAtSample = Pawn.GetActorLocation();
			PlayerHP = Pawn.GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
		}
		const double Travel = FVector::Dist2D(MonsterAtApproach, Monster.GetActorLocation());
		const double Speed = Monster.GetVelocity().Size2D();
		MaxApproachSpeed = FMath::Max(MaxApproachSpeed, Speed);
		if (FVector::Dist2D(Pawn.GetActorLocation(), PlayerAtSample) > 30. || *GuardAttempts != 0 ||
			Pawn.GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) < PlayerHP)
			return End(false, TEXT("standing learner moved or was attacked before lock-on"));
		if (Now - ApproachAt > 45.)
		{
			const auto* Capsule = Monster.GetCapsuleComponent();
			const FVector Start = Monster.GetActorLocation();
			const FVector Forward = (Pawn.GetActorLocation() - Start).GetSafeNormal2D();
			FHitResult Hit;
			W->SweepSingleByProfile(Hit, Start, Start + 100.f * Forward, FQuat::Identity, Capsule->GetCollisionProfileName(),
				Capsule->GetCollisionShape(-1.f), FCollisionQueryParams(SCENE_QUERY_STAT(VerifyTrainerApproach), false, &Monster));
			return End(false, FString::Printf(TEXT("trainer approach stalled: range %.0f -> %.0f, player %s, trainer %s, obstruction %s at %s"),
				ApproachStartRange, Range, *Pawn.GetActorLocation().ToString(), *Start.ToString(), *GetNameSafe(Hit.GetActor()), *Hit.ImpactPoint.ToString()));
		}
		if (!bApproachShot && Travel > 90. && !FScreenshotRequest::IsScreenshotRequested())
		{
			FScreenshotRequest::RequestScreenshot(Out / TEXT("PracticeApproach.png"), true, false);
			bApproachShot = true;
		}
		if (Range > 275. || Speed > 12.) SettledAt = -1.;
		else if (SettledAt < 0.) SettledAt = Now;
		else if (Now - SettledAt >= .7 && !FScreenshotRequest::IsScreenshotRequested())
		{
			if (Travel < 90. || MaxApproachSpeed > 180.)
				return End(false, FString::Printf(TEXT("trainer approach travel %.0f, max speed %.0f"), Travel, MaxApproachSpeed));
			bApproachChecked = true;
			FScreenshotRequest::RequestScreenshot(Out / TEXT("PracticeRange.png"), true, false);
			UE_LOG(LogTemp, Display, TEXT("TutorialSequence trainer approached stationary player: range %.0f -> %.0f cm, elapsed %.2fs, peak speed %.1f cm/s, settled for %.2fs"),
				ApproachStartRange, Range, Now - ApproachAt, MaxApproachSpeed, Now - SettledAt);
			return {};
		}
		return true;
	}

	void CaptureHint(UWorld* W, bool bTunnel)
	{
		if (FScreenshotRequest::IsScreenshotRequested() || NextHintSample > W->GetTimeSeconds()) return;
		NextHintSample = W->GetTimeSeconds() + .15;
		auto* Hint = Widget<UknightHUDHint>(W);
		if (!Hint || Hint->GetRenderOpacity() < .95f) return;
		auto* Row = Hint->GetWidgetFromName(bTunnel ? TEXT("ObjectiveBindings") : TEXT("RepairBindings"));
		if (!Row || !Row->IsVisible() || Row->GetRenderOpacity() < .95f) return;
		auto* Placement = Cast<UCanvasPanelSlot>(Hint->Slot);
		auto* Label = Cast<UTextBlock>(Hint->GetWidgetFromName(TEXT("Txt_HintBody")));
		if (!Placement || !Placement->GetAnchors().Minimum.Equals(FVector2D(1.,0.)) || !Label || Label->GetText().IsEmpty()) return;
		UE_LOG(LogTemp, Display, TEXT("TutorialSequence game running, top-right %s: %s"), *Row->GetName(), *Label->GetText().ToString());
		FScreenshotRequest::RequestScreenshot(Out / (bTunnel ? TEXT("TunnelMovement.png") : TEXT("PracticeRepair.png")), true, false);
		if (bTunnel) bTunnelShot = true;
		else bRepairShot = true;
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
			return End((bDeathCheck || (bClosed && bFeetShot && bFaceShot && bApproachChecked))
				&& P->GetTutorialProgress() == Expected && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),
				bDeathCheck ? TEXT("lethal damage, fresh tunnel restart, skip persisted, return to hangar") : TEXT("return to hangar after weapon finisher, completed policy"));
		}
		if (!F->IsInTutorial()) return true;
		Route = 5;
		auto* GM = W->GetAuthGameMode<AKnightTutorialGameMode>();
		auto* PC = Game->GetFirstLocalPlayerController();
		auto* Pawn = PC ? Cast<AknightCharacter>(PC->GetPawn()) : nullptr;
		if (!Pawn || !GM) return true;
		if (!Target.IsValid() || Target->GetWorld() != W)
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
		if (Lesson == EKnightLesson::Tunnel && IntroAt < 0.)
		{
			bSawJump |= Pawn->JumpCurrentCount > 0 && Pawn->GetVelocity().Z > 0.;
			if (!bTunnelShot && FVector::Dist2D(Pawn->GetActorLocation(), TunnelStart) >= 60.) CaptureHint(W, true);
		}
		else if (bClosed && !bRepairShot) CaptureHint(W, false);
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
		if (Lesson == EKnightLesson::LockOn && bClosed && !bApproachChecked && !bDeathCheck)
			if (const auto Checked = CheckApproach(W, *Pawn, *Monster); Checked.IsSet()) return Checked.GetValue();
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

FAutoConsoleCommandWithWorldAndArgs GPlayableTutorialCheck(TEXT("knight.PlayableTutorialCheck"),TEXT("Isolated tutorial playthrough. Output directory, optional Record, RecordEntrance, Death or Read."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
	{
		FString Namespace;
		if (!W || Args.IsEmpty() || !FPaths::ProjectSavedDir().Contains(TEXT("PlayableTutorialTest")) ||
			!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace) || !Namespace.StartsWith(TEXT("PlayableTutorial"))) return;
		auto Run = MakeShared<FPlayableTutorialRun>();
		Run->Game = W->GetGameInstance(); Run->Out = Args[0]; Run->Deadline = FPlatformTime::Seconds() + 680;
		Run->bRecord = Args.Contains(TEXT("Record"));
		Run->bRecordEntrance = Args.Contains(TEXT("RecordEntrance"));
		Run->bDeathCheck = Args.Contains(TEXT("Death"));
		Run->bRead = Args.Contains(TEXT("Read"));
		IFileManager::Get().MakeDirectory(*Run->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT){return Run->Tick(DT);}));
	}));
}
#endif
