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
#include "EngineUtils.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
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
	double ChargeUntil = 0., NextCharge = 0., NextLock = 0., NextKit = 0.;
	double LastContactTime = 0;
	float LastMonsterHealth = 0;
	bool bRecord = false;
	bool bRecordEntrance = false;
	bool bDeathCheck = false;
	bool bRead = false;
	bool bLethalHit = false;
	bool bSentSkip = false;
	bool bCapturedLobby = false;
	TWeakObjectPtr<UWorld> BeforeDeath;
	TWeakObjectPtr<AknightMonsterCharacterBase> Target;
	TWeakObjectPtr<UWorld> Visit;
	TWeakObjectPtr<ATriggerBox> ExitTrigger;
	FVector TunnelStart, IntroPlayer, IntroMonster, MonsterAtApproach;
	double IntroAt = -1., ApproachAt = -1., NextEntranceFrame = 0.;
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
	struct FCombatEvidence
	{
		TSet<FName> MonsterPatterns;
		int32 HeavyHits = 0;
		bool bHeavyKill = false;
	};
	TSharedRef<FCombatEvidence> Combat = MakeShared<FCombatEvidence>();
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
			bool bFoundCap = false;
			Popup->WidgetTree->ForEachWidget([&](UWidget* Child)
			{
				auto* Row = Cast<UknightTutorialBindings>(Child);
				if (!Row || !Row->IsVisible()) return;
				Row->WidgetTree->ForEachWidget([&](UWidget* Item)
				{
					if (const auto* Text = Cast<UTextBlock>(Item); Text && Text->GetText().ToString() == TEXT("K")) bFoundCap = true;
				});
			});
			const bool bRemapped = RemapStep == 1;
			const auto Keys = Input->QueryKeysMappedToAction(Action);
			if (bFoundCap != bRemapped || !Keys.Contains(bRemapped ? EKeys::K : OriginalPrimary))
			{
				TArray<FString> Names;
				for (FKey Key : Keys) Names.Add(Key.ToString());
				return End(false, FString::Printf(TEXT("live keycap mismatch: remapped=%d K-visible=%d active keys=[%s]"),
					bRemapped, bFoundCap, *FString::Join(Names, TEXT(", "))));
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
		IntroAt = ApproachAt = -1.;
		NextEntranceFrame = 0.;
		EntranceFrame = 0;
		SampleTime = 0;
		DismissedFrame = PageChangedFrame = 0;
		NavigationStep = 0;
		bTunnelShot = bSawJump = bFeetShot = bFaceShot = bClosed = bApproachChecked = bPageShot = bRepairShot = false;
		bApproachShot = false;
		MaxApproachSpeed = NextHintSample = 0.;
		Last = -1;
		Combat = MakeShared<FCombatEvidence>();
		ChargeUntil = NextCharge = NextLock = NextKit = 0.;
		*PrimaryActivations = 0;
		Pawn.GetAbilitySystemComponent()->AbilityActivatedCallbacks.AddLambda([Count = PrimaryActivations](UGameplayAbility* Ability)
		{
			const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
			if (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Attack_Primary)) ++*Count;
		});
		auto* ASC = Monster.GetAbilitySystemComponent();
		ASC->AbilityActivatedCallbacks.AddLambda([Evidence = Combat](UGameplayAbility* Ability)
		{
			if (Ability && Ability->IsA<UknightGameplayAbility_MonsterAttack>())
			{
				const FName Name = Ability->GetClass()->GetFName();
				if (!Evidence->MonsterPatterns.Contains(Name))
					UE_LOG(LogTemp, Display, TEXT("FreeTutorial AI chose attack %s"), *Name.ToString());
				Evidence->MonsterPatterns.Add(Name);
			}
		});
		if (const auto* Core = ASC->GetSet<UknightCoreAttributeSet>())
			Core->OnDamaged.AddLambda([Evidence = Combat, Player = TWeakObjectPtr<AknightCharacter>(&Pawn)]
				(AActor* Instigator, AActor*, const FGameplayEffectSpec* Spec, float Damage, float OldHealth, float NewHealth)
			{
				if (Instigator != Player.Get() || !Spec) return;
				const auto* Ability = Spec->GetEffectContext().GetAbilityInstance_NotReplicated();
				if (const auto* Heavy = Cast<UknightGameplayAbility_HeavyAttack>(Ability))
				{
					++Evidence->HeavyHits;
					if (NewHealth <= 0.f)
					{
						Evidence->bHeavyKill = true;
						UE_LOG(LogTemp, Display, TEXT("FreeTutorial ordinary lethal hit: ability=%s chargedRelease=%d HP %.1f -> %.1f, heavyHits=%d"),
							*GetNameSafe(Heavy->GetClass()), Heavy->IsChargedReleaseHit(), OldHealth, NewHealth, Evidence->HeavyHits);
					}
				}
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
			if (!bTunnelShot || bSawJump || Travel < 300. || DistanceToCentre < -20. || DistanceToCentre > HalfDepth + 125.)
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
		}
		const double Travel = FVector::Dist2D(MonsterAtApproach, Monster.GetActorLocation());
		const double Speed = Monster.GetVelocity().Size2D();
		if (Range > 440.) MaxApproachSpeed = FMath::Max(MaxApproachSpeed, Speed);
		if (Now - ApproachAt > 52.)
			return End(false, FString::Printf(TEXT("trainer failed to attack an idle learner: range %.0f -> %.0f, player %s, trainer %s"),
				ApproachStartRange, Range, *Pawn.GetActorLocation().ToString(), *Monster.GetActorLocation().ToString()));
		if (!bApproachShot && Travel > 90. && !FScreenshotRequest::IsScreenshotRequested())
		{
			FScreenshotRequest::RequestScreenshot(Out / TEXT("PracticeApproach.png"), true, false);
			bApproachShot = true;
		}
		// Leave every input released until ordinary combat AI commits its first attack.
		if (!Combat->MonsterPatterns.IsEmpty())
		{
			if (Travel < 90. || MaxApproachSpeed > 180. || *PrimaryActivations != 0 || Combat->HeavyHits != 0)
				return End(false, FString::Printf(TEXT("invalid unprompted approach: travel %.0f, distant speed %.0f, primary=%d, hits=%d"),
					Travel, MaxApproachSpeed, *PrimaryActivations, Combat->HeavyHits));
			bApproachChecked = true;
			FScreenshotRequest::RequestScreenshot(Out / TEXT("FreeCombat.png"), true, false);
			UE_LOG(LogTemp, Display, TEXT("FreeTutorial AI attacked the idle player without first being hit; range %.0f -> %.0f cm, approach %.2fs, distant max speed %.1f"),
				ApproachStartRange, Range, Now - ApproachAt, MaxApproachSpeed);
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
		if (!Placement || !Placement->GetAnchors().Minimum.Equals(FVector2D(1.,0.))) return;
		if (bTunnel)
		{
			if (Label && Label->IsVisible() && !Label->GetText().IsEmpty()) return;
			bool bMove = false, bJump = false;
			auto* Binding = Cast<UknightTutorialBindings>(Row);
			if (!Binding) return;
			Binding->WidgetTree->ForEachWidget([&](UWidget* Child)
			{
				if (const auto* Text = Cast<UTextBlock>(Child))
				{
					bMove |= Text->GetText().ToString() == TEXT("이동");
					bJump |= Text->GetText().ToString() == TEXT("점프");
				}
			});
			if (!bMove || !bJump) return;
		}
		UE_LOG(LogTemp, Display, TEXT("TutorialSequence game running, top-right %s"), *Row->GetName());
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
			return End((bDeathCheck || (bClosed && bFeetShot && bFaceShot && bApproachChecked && Combat->MonsterPatterns.Num() >= 2 && Combat->bHeavyKill && *PrimaryActivations == 0))
				&& P->GetTutorialProgress() == Expected && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),
				bDeathCheck ? TEXT("lethal damage, fresh tunnel restart, skip persisted, return to hangar") : FString::Printf(TEXT("free fight complete from a normal heavy attack; AI patterns=%d, primary=%d, charged-weapon hits=%d; returned to hangar, completed policy"), Combat->MonsterPatterns.Num(), *PrimaryActivations, Combat->HeavyHits));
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
		if (bDeathCheck && Lesson == EKnightLesson::Battle && !bLethalHit)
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
			Last = int32(Lesson); Since = Now; Pulse = Now + .35;
			NextLog = Now;
			LastContactTime = Now;
			LastMonsterHealth = Monster->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			if (Lesson == EKnightLesson::Tunnel) NextShot = Now;
			UE_LOG(LogTemp, Display, TEXT("PlayableTutorial actual lesson %d pawn=%s monster=%s"), Last, *Pawn->GetActorLocation().ToString(), *Monster->GetActorLocation().ToString());
			FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("Lesson%02d.png"), Last), true, false);
		}
		if (Lesson == EKnightLesson::Battle && bClosed && !bApproachChecked && !bDeathCheck)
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
		using namespace knightGameplayTags;
		if (Lesson == EKnightLesson::Saving) return true;
		const FRotator Yaw(0, PC->GetControlRotation().Yaw, 0);
		auto Move = [&](FVector Direction)
		{
			const FVector Local = Yaw.UnrotateVector(Direction.GetSafeNormal2D());
			Press(InputTag_Move, FInputActionValue(FVector2D(Local.Y, Local.X)));
		};
		if (Lesson == EKnightLesson::Tunnel)
		{
			if (Now - Since > .4) Move(FVector::ForwardVector);
			return true;
		}
		auto* ASC = Pawn->GetAbilitySystemComponent();
		const float HP = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
		const float MaxHP = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
		if (Now >= NextLog)
		{
			NextLog = Now + 5.;
			UE_LOG(LogTemp, Display, TEXT("FreeTutorial range=%.0f playerHP=%.1f monsterHP=%.1f heavyHits=%d patterns=%d"),
				Distance, HP, LastMonsterHealth, Combat->HeavyHits, Combat->MonsterPatterns.Num());
		}
		if (Monster->FindComponentByClass<UknightTutorialMonsterComponent>()->IsFrozen())
			return End(false, TEXT("training freeze during free combat"));
		if (ASC->HasMatchingGameplayTag(State_Repairing)) return true;
		if (HP > 0.f && HP <= MaxHP * .72f && ASC->GetNumericAttribute(UknightAttributeSet::GetRepairKitCountAttribute()) >= 1.f && Now >= NextKit)
		{
			Press(InputTag_Item_Use);
			NextKit = Now + .35;
			return true;
		}
		if (Distance < 850. && !ASC->HasMatchingGameplayTag(State_LockedOn) && Now >= NextLock)
		{
			Press(InputTag_LockOn);
			NextLock = Now + 1.;
		}
		if (Distance > 175.)
		{
			FVector Direction = Offset.GetSafeNormal2D();
			if (Now - LastContactTime > 7. && FMath::Fmod(Now - LastContactTime, 7.) < 2.)
				Direction = FMath::Lerp(Direction, FVector(0, -FMath::Sign(Pawn->GetActorLocation().Y), 0), .7).GetSafeNormal();
			Move(Direction);
		}
		if (Now >= NextCharge && Distance < 395.)
		{
			ChargeUntil = Now + 1.35;
			NextCharge = ChargeUntil + .95;
		}
		if (Now < ChargeUntil) Press(InputTag_Attack_Secondary);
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
