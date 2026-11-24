// Opt-in standalone Editor playthrough. Inputs go through Enhanced Input and the normal GAS abilities.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Containers/Ticker.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "Input/knightInputPromptDevice.h"
#include "InputKeyEventArgs.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightRaidResultScreen.h"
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
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "knightCharacter.h"
#include "UnrealClient.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "Kismet/GameplayStatics.h"
#include "GameplayEffect.h"
#include "Framework/Application/SlateApplication.h"
#include "HUD/knightHUDHint.h"
#include "HUD/knightHUDLayout.h"
#include "Combat/knightTargetLockComponent.h"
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
	bool bGroggyCheck = false;
	bool bCheckGuard = false, bLeaveUnguarded = false, bGuardExclusions = false;
	int32 ExclusionStep = 0;
	FVector AttackTestStart;
	TWeakObjectPtr<UClass> ExclusionAbility;
	float HealthBeforeWhiff = 0.f;
	double GuardPausedAt = -1., GuardWorldTime = 0.;
	float GuardPosition = 0.f;
	TWeakObjectPtr<UAnimMontage> GuardMontage;
	bool bGuardClosed = false;
	bool bLethalGroggyCheck = false;
	bool bClickedLobbyStage = false;
	bool bSawCombatHUD = false;
	bool bSawRoll = false, bRequestedSlam = false, bCapturedSkillGuide = false, bSkillGuideClosed = false;
	bool bCapturedExhaustion = false;
	bool bTestedMiss = false, bReturnedToTarget = false;
	FVector FightingPosition;
	double EarliestFinisher = 0., NextSlamAttempt = 0.;
	bool bRead = false;
	bool bPromptSeed = false, bPromptRestore = false;
	int32 PromptDeviceStep = 0;
	FVector2D PromptTextPosition;
	uint64 PromptPressedFrame = 0;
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
		int32 AttackNumber = 0, ShownForAttack = INDEX_NONE;
		double GuardedAt = -1., DamagedAt = -1.;
		bool bLaterContact = false;
		TArray<EknightRaidFinishStage> FinishStages;
		float LethalElapsed = 0.f;
		double DeathWorldTime = 0.;
		int32 HeavyHits = 0;
		int32 Knockdowns = 0, Recoveries = 0;
		int32 DownHitsAfterClose = 0;
		bool bGroggyClosed = false;
		bool bHeavyDepletion = false;
		int32 OrdinaryDownHits = 0, SkillHits = 0;
		bool bSawSlow = false;
		int32 SkillActivations = 0;
		float LethalPoiseDamage = 0.f;
	};
	TSharedRef<FCombatEvidence> Combat = MakeShared<FCombatEvidence>();
	double GroggyPauseAt = 0., GroggyWorldTime = 0.;
	float GroggyAnimPosition = 0.f, GroggyTimeRemaining = 0.f;
	uint64 GroggyClosedFrame = 0;
	bool bCapturedDown = false, bCapturedGroggyPopup = false, bCapturedSecondDown = false;
	int64 StartingMoney = 0, QuestGold = 0;
	int32 DeathShotIndex = 0;
	double ReportShownAt = -1., BannerAt = -1.;
	bool bSawDeathShot = false, bCapturedBanner = false, bSawReport = false, bConfirmedReport = false;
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

	UTextBlock* FindPromptText(UKnightTutorialLessonPopup* Popup, const FString& Expected)
	{
		UTextBlock* Found = nullptr;
		Popup->WidgetTree->ForEachWidget([&](UWidget* Child)
		{
			auto* Row = Cast<UknightTutorialBindings>(Child);
			if (!Row || !Row->IsVisible() || !Row->WidgetTree) return;
			Row->WidgetTree->ForEachWidget([&](UWidget* Item)
			{
				if (auto* Text = Cast<UTextBlock>(Item); Text && Text->GetText().ToString() == Expected)
					Found = Text;
			});
		});
		return Found;
	}

	TOptional<bool> CheckPromptDevice(UKnightTutorialLessonPopup* Popup)
	{
		if (PromptDeviceStep == 3) return {};
		auto* Device = Popup->GetOwningLocalPlayer()->GetSubsystem<UknightInputPromptDevice>();
		auto* Label = FindPromptText(Popup, TEXT("연속 입력으로 콤보"));
		if (!Device || !Label || Label->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
		const FVector2D Position = Label->GetCachedGeometry().GetAbsolutePosition();
		if (PromptDeviceStep == 0)
		{
			PromptTextPosition = Position;
			SlateKey(EKeys::Gamepad_DPad_Down);
		}
		else if (PromptDeviceStep == 1)
		{
			if (!Device->IsGamepad() || !Position.Equals(PromptTextPosition, 1.f)
				|| FindPromptText(Popup, TEXT("미지정")))
				return End(false, TEXT("pad prompts did not resolve or shifted the tutorial text"));
			FScreenshotRequest::RequestScreenshot(Out / TEXT("Tutorial_Gamepad.png"), true, false);
		}
		else
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			SlateKey(EKeys::Escape); // Switch the glyphs without closing the required briefing.
			if (Device->IsGamepad()) return End(false, TEXT("keyboard did not restore tutorial prompts"));
			UE_LOG(LogTemp, Display, TEXT("TutorialPrompts PASS keyboard to pad to keyboard; tutorial label stayed aligned"));
		}
		++PromptDeviceStep;
		return true;
	}

	TOptional<bool> CheckReboundPrimary(AknightCharacter* Pawn, UKnightTutorialLessonPopup* Popup)
	{
		if (RemapStep == 3) return {};
		auto* Input = Popup->GetOwningLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		auto* Settings = Input ? Input->GetUserSettings() : nullptr;
		auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
		if (!Profile) return End(false, TEXT("isolated Enhanced Input profile unavailable"));
		const auto* Action = Pawn->GetKnightInputConfig()->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Attack_Primary);
		if (bPromptRestore)
		{
			if (!Input->QueryKeysMappedToAction(Action).Contains(EKeys::K) || !FindPromptText(Popup, TEXT("K")))
				return End(false, TEXT("restarted profile did not load K or render the K keycap"));
			FScreenshotRequest::RequestScreenshot(Out / TEXT("Tutorial_Restarted_K.png"), true, false);
			RemapStep = 3;
			return true;
		}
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
			if (bRemapped && bPromptSeed)
			{
				Settings->SaveSettings();
				RemapStep = 3;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("Tutorial_Remapped_K.png"), true, false);
				return true;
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

	void ButtonClick(UWidget& Button)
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
		GuardPausedAt = -1.;
		bGuardClosed = false;
		GroggyPauseAt = 0.;
		GroggyClosedFrame = 0;
		bCapturedDown = bCapturedGroggyPopup = bCapturedSecondDown = false;
		auto* RaidState = W->GetGameState<AknightRaidGameState>();
		if (RaidState)
			RaidState->OnFinishStageChanged.AddLambda([Evidence = Combat, State = TWeakObjectPtr<AknightRaidGameState>(RaidState)](EknightRaidFinishStage Stage)
			{
				Evidence->FinishStages.Add(Stage);
				if (Stage == EknightRaidFinishStage::Slow && State.IsValid())
				{
					Evidence->LethalElapsed = State->GetElapsedRaidTime();
					Evidence->DeathWorldTime = State->GetWorld()->GetTimeSeconds();
				}
			});
		ChargeUntil = NextCharge = NextLock = NextKit = 0.;
		*PrimaryActivations = 0;
		auto* Trainer = Monster.FindComponentByClass<UknightTutorialMonsterComponent>();
		Trainer->OnResolvedPlayerHit.AddLambda([Evidence = Combat](const UGameplayAbility* Ability, float Damage)
		{
			if (!Ability || !Evidence->bHeavyDepletion || Damage <= 0.f) return;
			if (Ability->IsA<UknightGameplayAbility_WeaponSkill>()) ++Evidence->SkillHits;
			else if (!Ability->IsA<UknightGameplayAbility_HeavyAttack>()) ++Evidence->OrdinaryDownHits;
		});
		Pawn.GetAbilitySystemComponent()->AbilityActivatedCallbacks.AddLambda([Count = PrimaryActivations, Evidence = Combat](UGameplayAbility* Ability)
		{
			if (Ability && Ability->IsA<UknightGameplayAbility_WeaponSkill>()) ++Evidence->SkillActivations;
			const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
			if (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Attack_Primary)) ++*Count;
		});
		auto* ASC = Monster.GetAbilitySystemComponent();
		if (bCheckGuard)
		{
			auto* PlayerASC = Pawn.GetAbilitySystemComponent();
			const auto RecordContact = [Evidence = Combat, Trainer = TWeakObjectPtr<AActor>(&Monster)](const AActor* Source, bool bGuard)
			{
				if (!Trainer.IsValid() || Source != Trainer.Get() || Evidence->ShownForAttack == INDEX_NONE) return;
				UE_LOG(LogTemp, Display, TEXT("GuardCheck %s contact at world %.4f, attack %d (shown for %d)"),
					bGuard ? TEXT("guarded") : TEXT("damaged"), Source->GetWorld()->GetTimeSeconds(), Evidence->AttackNumber, Evidence->ShownForAttack);
				if (Evidence->AttackNumber != Evidence->ShownForAttack) Evidence->bLaterContact = true;
				else
				{
					double& At = bGuard ? Evidence->GuardedAt : Evidence->DamagedAt;
					if (At < 0.) At = Source->GetWorld()->GetTimeSeconds();
				}
			};
			for (const FGameplayTag Event : {knightGameplayTags::Event_Guarded.GetTag(), FGameplayTag::RequestGameplayTag(TEXT("Event.ParrySucceeded"))})
				PlayerASC->GenericGameplayEventCallbacks.FindOrAdd(Event).AddLambda([RecordContact](const FGameplayEventData* Data)
				{
					if (Data) RecordContact(Data->Instigator.Get(), true);
				});
			PlayerASC->GetSet<UknightCoreAttributeSet>()->OnDamaged.AddLambda([RecordContact](AActor* Source, AActor*, const FGameplayEffectSpec*, float, float Old, float New)
			{
				if (New < Old) RecordContact(Source, false);
			});
		}
		if (bLethalGroggyCheck)
		{
			ASC->OnGameplayEffectAppliedDelegateToSelf.AddLambda([Evidence = Combat](UAbilitySystemComponent*, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle)
			{
				if (!Evidence->bHeavyDepletion || !Cast<UknightGameplayAbility_HeavyAttack>(Spec.GetEffectContext().GetAbilityInstance_NotReplicated())) return;
				const auto* PoiseDamage = Spec.GetModifiedAttribute(UknightCoreAttributeSet::GetPoiseDamageAttribute());
				if (PoiseDamage)
				{
					Evidence->LethalPoiseDamage = PoiseDamage->TotalMagnitude;
					UE_LOG(LogTemp, Display, TEXT("LethalGroggyCheck lethal strike also dealt %.2f poise damage against 1 poise"), PoiseDamage->TotalMagnitude);
				}
			});
		}
		if (bGroggyCheck)
		{
			// Extend this isolated encounter so both ordinary poise breaks can occur before a lethal blow.
			for (auto* Participant : {ASC, Pawn.GetAbilitySystemComponent()})
			{
				const auto MaxHealth = UknightCoreAttributeSet::GetMaxHealthAttribute();
				const float Initial = Participant->GetNumericAttribute(MaxHealth);
				Participant->SetNumericAttributeBase(MaxHealth, Initial * 4.f);
				Participant->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), Initial * 4.f);
				UE_LOG(LogTemp, Display, TEXT("GroggyCheck isolated health fixture %s %.1f -> %.1f"), *GetNameSafe(Participant->GetAvatarActor()), Initial, Initial*4.f);
			}
		}
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown, EGameplayTagEventType::NewOrRemoved)
			.AddLambda([Evidence = Combat](FGameplayTag, int32 Count)
			{
				if (Count > 0) ++Evidence->Knockdowns;
				else ++Evidence->Recoveries;
				UE_LOG(LogTemp, Display, TEXT("GroggyCheck Minotaur actual knockdown count=%d recovered=%d"), Evidence->Knockdowns, Evidence->Recoveries);
			});
		ASC->AbilityActivatedCallbacks.AddLambda([Evidence = Combat](UGameplayAbility* Ability)
		{
			if (Ability && Ability->IsA<UknightGameplayAbility_MonsterAttack>())
			{
				if (CastChecked<UknightGameplayAbility_MonsterAttack>(Ability)->CountsAsAttack()) ++Evidence->AttackNumber;
				const FName Name = Ability->GetClass()->GetFName();
				if (!Evidence->MonsterPatterns.Contains(Name))
					UE_LOG(LogTemp, Display, TEXT("FreeTutorial AI chose attack %s"), *Name.ToString());
				Evidence->MonsterPatterns.Add(Name);
			}
		});
		if (const auto* Core = ASC->GetSet<UknightCoreAttributeSet>())
			Core->OnDamaged.AddLambda([Evidence = Combat, Player = TWeakObjectPtr<AknightCharacter>(&Pawn), TargetMesh = TWeakObjectPtr<USkeletalMeshComponent>(Monster.GetMesh())]
				(AActor* Instigator, AActor*, const FGameplayEffectSpec* Spec, float Damage, float OldHealth, float NewHealth)
			{
				if (Instigator != Player.Get() || !Spec) return;
				const auto* Ability = Spec->GetEffectContext().GetAbilityInstance_NotReplicated();
				if (Evidence->bGroggyClosed && Evidence->Knockdowns == 1 && !Evidence->Recoveries && NewHealth < OldHealth)
				{
					auto* Anim = TargetMesh.IsValid() ? TargetMesh->GetAnimInstance() : nullptr;
					auto* Down = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
					if (Down && Down->GetFName() == TEXT("AM_Minotaur_Down") && Anim->Montage_GetCurrentSection(Down) == TEXT("Loop"))
					{
						++Evidence->DownHitsAfterClose;
						UE_LOG(LogTemp, Display, TEXT("GroggyCheck struck grounded trainer after Close: %s HP %.1f -> %.1f"), *GetNameSafe(Ability), OldHealth, NewHealth);
					}
				}
				if (const auto* Heavy = Cast<UknightGameplayAbility_HeavyAttack>(Ability))
				{
					++Evidence->HeavyHits;
					if (NewHealth <= 0.f)
					{
						Evidence->bHeavyDepletion = true;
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
		// Exercise both directions. Close is available on the second page.
		static constexpr int32 PagePath[] = {0,1,0,1};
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
			if (bPromptSeed || bPromptRestore)
				if (const auto Checked = CheckPromptDevice(Popup); Checked.IsSet()) return Checked.GetValue();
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

	// Only in the isolated test: make the placed trainer perform a real swing out of reach,
	// then an unguardable attack at the normal encounter position. Neither may interrupt the fight.
	bool CheckGuardExclusions(AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		auto* Trainer = Monster.FindComponentByClass<UknightTutorialMonsterComponent>();
		auto* MonsterASC = Monster.GetAbilitySystemComponent();
		const float HP = Pawn.GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
		if (ExclusionStep && ExclusionAbility.IsValid())
		{
			const auto* Spec = MonsterASC->FindAbilitySpecFromClass(ExclusionAbility.Get());
			if (!Spec) return End(false, TEXT("exclusion test attack spec missing"));
			if (Spec->IsActive()) return true;
			if (ExclusionStep == 2)
			{
				MonsterASC->RemoveLooseGameplayTag(knightGameplayTags::State_Unguardable);
				return End(true, TEXT("Out-of-range Attack5 missed without a guard notice; Attack4 with the real unguardable tag played without a notice."));
			}
			if (HP != HealthBeforeWhiff) return End(false, TEXT("out-of-range swing unexpectedly damaged player"));
			MonsterASC->AddLooseGameplayTag(knightGameplayTags::State_Unguardable);
			if (!Pawn.TeleportTo(AttackTestStart, Pawn.GetActorRotation())) return End(false, TEXT("cannot restore test position"));
		}
		else
		{
			Trainer->SetAIEnabled(false);
			AttackTestStart = Pawn.GetActorLocation();
			HealthBeforeWhiff = HP;
			if (!Pawn.TeleportTo(TunnelStart, Pawn.GetActorRotation()) || FVector::Dist2D(Pawn.GetActorLocation(), Monster.GetActorLocation()) < 1000.)
				return End(false, TEXT("cannot place test defender outside the swing"));
		}
		const FString Name = ExclusionStep ? TEXT("GA_Minotaur_Attack4") : TEXT("GA_Minotaur_Attack5");
		const FString Path = FString::Printf(TEXT("/Game/Knight/Creatures/Minotaur/Abilities/%s.%s_C"), *Name, *Name);
		auto* Attack = LoadClass<UGameplayAbility>(nullptr, *Path);
		if (!Attack || !Trainer->ForceAttack(Attack)) return End(false, TEXT("could not activate exclusion test attack"));
		ExclusionAbility = Attack;
		++ExclusionStep;
		UE_LOG(LogTemp, Display, TEXT("GuardCheck exclusion %s, target at %.0f cm"), *Name, FVector::Dist2D(Pawn.GetActorLocation(), Monster.GetActorLocation()));
		return true;
	}

	TOptional<bool> CheckGuard(UWorld& World, AKnightTutorialGameMode& GM, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		if (!bClosed || !GM.IsLessonPopupOpen()) return {};
		auto* Popup = Widget<UKnightTutorialLessonPopup>(&World, true);
		if (!Popup || Popup->GetNotice() != EKnightTutorialNotice::Guard) return {};
		if (bGuardExclusions) return End(false, TEXT("guard notice shown for excluded attack"));
		if (bGuardClosed) return End(false, TEXT("guard notice repeated on a subsequent attack"));
		auto* Close = Popup->GetStartButton();
		if (!Close || Close->GetCachedGeometry().GetLocalSize().IsNearlyZero() || FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* Anim = Monster.GetMesh()->GetAnimInstance();
		auto* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		const auto* Label = Cast<UTextBlock>(Popup->GetWidgetFromName(TEXT("NextLabel")));
		if (!World.IsPaused() || !Montage || !Label || Label->GetText().ToString() != TEXT("닫기") || Popup->GetBackButton()->GetIsEnabled())
			return End(false, TEXT("expected a paused attack montage and single-page guard notice"));
		const float Position = Anim->Montage_GetPosition(Montage);
		if (GuardPausedAt < 0.)
		{
			GuardPausedAt = FPlatformTime::Seconds();
			GuardWorldTime = World.GetTimeSeconds();
			GuardPosition = Position;
			GuardMontage = Montage;
			Combat->ShownForAttack = Combat->AttackNumber;
			PrimaryBeforeClick = *PrimaryActivations;
			SlateKey(EKeys::Escape);
			if (!GM.IsLessonPopupOpen()) return End(false, TEXT("Escape dismissed guard notice"));
			FScreenshotRequest::RequestScreenshot(Out / TEXT("GuardNotice.png"), true, false);
			UE_LOG(LogTemp, Display, TEXT("GuardCheck paused %s at %.4f, attack %d"), *Montage->GetName(), Position, Combat->AttackNumber);
			return true;
		}
		if (Montage != GuardMontage.Get() || Position != GuardPosition || GuardWorldTime != World.GetTimeSeconds())
			return End(false, TEXT("guard notice did not hold the world and same attack pose"));
		if (FPlatformTime::Seconds() - GuardPausedAt < .6) return true;
		ButtonClick(*Close);
		bGuardClosed = true;
		if (World.IsPaused() || GM.IsLessonPopupOpen() || Montage != Anim->GetCurrentActiveMontage() || Position != Anim->Montage_GetPosition(Montage))
			return End(false, TEXT("Close did not resume the same guard windup"));
		return true;
	}

	TOptional<bool> CheckGroggy(UWorld& World, AKnightTutorialGameMode& GM, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		if (!bClosed || Visit.Get() != &World) return {};
		auto* Anim = Monster.GetMesh()->GetAnimInstance();
		auto* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		const auto Section = Montage ? Anim->Montage_GetCurrentSection(Montage) : NAME_None;
		const bool bDownLoop = Montage && Montage->GetFName() == TEXT("AM_Minotaur_Down") && Section == TEXT("Loop");
		if (GM.IsLessonPopupOpen())
		{
			if (bLethalGroggyCheck) return End(false, TEXT("groggy notice interrupted the lethal-only encounter"));
			if (!World.IsPaused() || Combat->Knockdowns != 1 || Combat->Recoveries != 0 || Combat->bGroggyClosed || !bDownLoop)
				return End(false, FString::Printf(TEXT("groggy notice outside first grounded loop: entries=%d recoveries=%d montage=%s section=%s"), Combat->Knockdowns, Combat->Recoveries,
					*GetNameSafe(Montage), *Section.ToString()));
			auto* Popup = Widget<UKnightTutorialLessonPopup>(&World, true);
			auto* Close = Popup ? Popup->GetStartButton() : nullptr;
			if (!Close || Close->GetCachedGeometry().GetLocalSize().IsNearlyZero() || FScreenshotRequest::IsScreenshotRequested()) return true;
			auto HasText = [Popup](FName Name, const TCHAR* Expected)
			{
				const auto* Text = Cast<UTextBlock>(Popup->GetWidgetFromName(Name));
				return Text && Text->GetText().ToString() == Expected;
			};
			if (!HasText(TEXT("LessonTitle"), TEXT("그로기")) || !HasText(TEXT("FirstHeading"), TEXT("적이 쓰러져 있는 동안은 공격 기회입니다."))
				|| !HasText(TEXT("NextLabel"), TEXT("닫기")) || Popup->GetBackButton()->GetIsEnabled())
				return End(false, TEXT("incorrect single-page groggy instructions or button"));
			const float Position = Anim->Montage_GetPosition(Montage);
			const auto* Reaction = Cast<UknightGameplayAbility_MonsterReaction>(Monster.GetAbilitySystemComponent()->GetAnimatingAbility());
			const float Remaining = Reaction ? Reaction->GetKnockdownPoseTimeRemaining(Section) : 0.f;
			if (GroggyPauseAt == 0.)
			{
				GroggyPauseAt = FPlatformTime::Seconds();
				GroggyWorldTime = World.GetTimeSeconds();
				GroggyAnimPosition = Position;
				GroggyTimeRemaining = Remaining;
				SlateClick(Popup->GetCachedGeometry().LocalToAbsolute(FVector2D(4,4)));
				SlateKey(EKeys::Escape);
				if (!GM.IsLessonPopupOpen()) return End(false, TEXT("groggy notice closed via Escape or outside click"));
			}
			if (World.GetTimeSeconds() != GroggyWorldTime || !FMath::IsNearlyEqual(Position, GroggyAnimPosition) ||
				Remaining <= 0.f || !FMath::IsNearlyEqual(Remaining, GroggyTimeRemaining))
				return End(false, TEXT("paused world or down montage advanced"));
			if (!bCapturedDown || !bCapturedGroggyPopup)
			{
				const bool bWithUI = bCapturedDown;
				FScreenshotRequest::RequestScreenshot(Out / (bWithUI ? TEXT("GroggyPopup.png") : TEXT("GroundedTrainer.png")), bWithUI, false);
				if (bWithUI) bCapturedGroggyPopup = true;
				else bCapturedDown = true;
				return true;
			}
			const double Wait = FPlatformTime::Seconds() - GroggyPauseAt;
			if (Wait < 2.) return true;
			PrimaryBeforeClick = *PrimaryActivations;
			ButtonClick(*Close);
			if (GM.IsLessonPopupOpen()) return End(false, TEXT("groggy Close failed to dismiss notice"));
			Combat->bGroggyClosed = true;
			GroggyClosedFrame = GFrameCounter;
			ChargeUntil = NextCharge = 0.;
			UE_LOG(LogTemp, Display, TEXT("GroggyCheck Closed after %.2fs real, world %.4f, AM_Minotaur_Down:Loop %.4f and attack window %.3fs held"), Wait, GroggyWorldTime, GroggyAnimPosition, GroggyTimeRemaining);
			return true;
		}
		if (GroggyClosedFrame)
		{
			const auto* Buffer = Pawn.FindComponentByClass<UknightInputBufferComponent>();
			if (World.IsPaused() || !bDownLoop || *PrimaryActivations != PrimaryBeforeClick ||
				(Buffer && Buffer->HasBufferedInput(knightGameplayTags::InputTag_Attack_Primary)))
				return End(false, TEXT("groggy Close leaked primary input or consumed the attack opportunity"));
			if (GFrameCounter < GroggyClosedFrame + 3) return true;
			GroggyClosedFrame = 0;
		}
		if (bGroggyCheck && Combat->Recoveries >= 1 && (!Combat->bGroggyClosed || !Combat->DownHitsAfterClose))
			return End(false, TEXT("first recovery without a paused notice and actual follow-up damage"));
		if (bGroggyCheck && bDownLoop && Combat->Knockdowns == 2 && !bCapturedSecondDown && !FScreenshotRequest::IsScreenshotRequested())
		{
			FScreenshotRequest::RequestScreenshot(Out / TEXT("SecondGroggy.png"), true, false);
			bCapturedSecondDown = true;
		}
		if (bGroggyCheck && Combat->Recoveries >= 2 && !FScreenshotRequest::IsScreenshotRequested())
			return End(bCapturedSecondDown && !World.IsPaused(), FString::Printf(TEXT("Two real poise breaks and recoveries, one paused notice, no Close primary input, %d grounded follow-up hit(s), second loop unpaused."), Combat->DownHitsAfterClose));
		return {};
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
			if (bLethalGroggyCheck)
			{
				// Only the next real hit decides the outcome. Cap poise here to prevent natural regeneration before contact.
				auto* ASC = Monster.GetAbilitySystemComponent();
				ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetMaxPoiseAttribute(), 1.f);
				ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute(), 1.f);
				ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), 1.f);
				UE_LOG(LogTemp, Display, TEXT("LethalGroggyCheck isolated trainer prepared at 1 HP and 1 poise before first player attack"));
			}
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

	bool CheckSettlement(UWorld& World, AknightMonsterCharacterBase& Monster, UKnightGameFlowSubsystem& Flow, UknightProgressionSubsystem& Progress)
	{
		auto* State = World.GetGameState<AknightRaidGameState>();
		auto* PC = World.GetFirstPlayerController();
		if (!State || !PC || Combat->LethalElapsed <= 0.f || !FMath::IsNearlyEqual(State->GetElapsedRaidTime(), Combat->LethalElapsed, .002f))
			return End(false, TEXT("raid clock was not captured/stopped at the lethal hit"));

		const auto Stage = State->GetFinishStage();
		if (Stage == EknightRaidFinishStage::Slow && UGameplayStatics::GetGlobalTimeDilation(&World) < .99f) Combat->bSawSlow = true;
		auto* Report = Widget<UknightRaidResultScreen>(&World);
		if (Stage == EknightRaidFinishStage::Slow && PC->GetViewTarget() && PC->GetViewTarget() != PC->GetPawn())
		{
			const auto* Anim = Monster.GetMesh()->GetAnimInstance();
			const auto* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
			static constexpr float ShotSamples[] = { .05f, .16f, .27f };
			if (Montage && Montage->GetFName() == TEXT("AM_Minotaur_Death") && Anim->Montage_GetPosition(Montage) > 0.f
				&& DeathShotIndex < UE_ARRAY_COUNT(ShotSamples) && World.GetTimeSeconds() - Combat->DeathWorldTime >= ShotSamples[DeathShotIndex]
				&& !FScreenshotRequest::IsScreenshotRequested())
			{
				UE_LOG(LogTemp, Display, TEXT("TutorialResult real montage=%s camera=%s target=%s time=%.3f clock=%.4f"), *Montage->GetPathName(),
					*PC->GetViewTarget()->GetName(), *Monster.GetName(), World.GetTimeSeconds() - Combat->DeathWorldTime, Combat->LethalElapsed);
				if (!bSawDeathShot) Flow.SkipTutorial(); // A late console skip must never replace a confirmed kill.
				bSawDeathShot = true;
				const FString Name = DeathShotIndex == 0 ? TEXT("MinotaurDeath.png") : FString::Printf(TEXT("MinotaurDeath%d.png"), DeathShotIndex + 1);
				FScreenshotRequest::RequestScreenshot(Out / Name, true, false);
				++DeathShotIndex;
			}
		}
		if (Stage == EknightRaidFinishStage::Banner && !bCapturedBanner)
		{
			if (BannerAt < 0.) BannerAt = World.GetTimeSeconds();
			if (World.GetTimeSeconds() - BannerAt > 2. && !FScreenshotRequest::IsScreenshotRequested())
			{
				bCapturedBanner = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("KillBanner.png"), true, false);
			}
		}
		if (Stage != EknightRaidFinishStage::Done)
		{
			if (Report && Report->IsActivated()) return End(false, TEXT("raid report opened before the finish presentation ended"));
			return true;
		}
		if (!Report || !Report->IsActivated()) return true;
		auto* Button = Cast<UCommonButtonBase>(Report->GetWidgetFromName(TEXT("Btn_Return")));
		if (!Button || !Button->GetIsEnabled() || Button->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
		if (bConfirmedReport || (bSawReport && World.GetTimeSeconds() - ReportShownAt < 22.)) return true;

		const TArray<EknightRaidFinishStage> ExpectedStages = { EknightRaidFinishStage::Slow, EknightRaidFinishStage::Return,
			EknightRaidFinishStage::Impact, EknightRaidFinishStage::Banner, EknightRaidFinishStage::Done };
		FknightRaidResult Result;
		if (Combat->FinishStages != ExpectedStages || !bSawDeathShot || !World.GetGameInstance()->GetSubsystem<UknightRaidSubsystem>()->GetLastResult(Result)
			|| !Result.bSuccess || Result.StageId != TEXT("Stage_0004") || !Result.RunId.IsValid()
			|| !FMath::IsNearlyEqual(Result.ElapsedTime, Combat->LethalElapsed, .002f) || Result.MoneyEarned != QuestGold
			|| Progress.GetMoney() != StartingMoney + QuestGold || Progress.GetTutorialProgress() != EKnightTutorialProgress::Completed)
			return End(false, FString::Printf(TEXT("invalid committed tutorial report: stages=%d montage=%d lethal=%.4f report=%.4f stage=%s award=%lld wallet=%lld"),
				Combat->FinishStages.Num(), bSawDeathShot, Combat->LethalElapsed, Result.ElapsedTime, *Result.StageId.ToString(), Result.MoneyEarned, Progress.GetMoney()));
		const auto* ClearTime = Cast<UTextBlock>(Report->GetWidgetFromName(TEXT("Txt_ClearTime")));
		bool bVisibleGold = false;
		const FString Amount = TEXT("+") + FText::AsNumber(QuestGold).ToString();
		Report->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (const auto* Line = Cast<UTextBlock>(Widget))
			{
				const FString Text = Line->GetText().ToString();
				bVisibleGold |= Line->IsVisible() && Text.Contains(Amount) && (Text.Contains(TEXT("돈")) || Text.Contains(TEXT("골드")));
			}
		});
		if (!ClearTime || !ClearTime->GetText().EqualTo(knightRaidTime::FormatClearTime(Combat->LethalElapsed)) || !bVisibleGold)
			return End(false, TEXT("rendered report text does not match the clock at death and paid gold"));
		if (!bSawReport)
		{
			bSawReport = true;
			ReportShownAt = World.GetTimeSeconds();
			FScreenshotRequest::RequestScreenshot(Out / TEXT("TutorialResult.png"), true, false);
			UE_LOG(LogTemp, Display, TEXT("TutorialResult showing %s clock=%s paid=%lld wallet=%lld->%lld; withholding confirmation"),
				*Report->GetClass()->GetPathName(), *ClearTime->GetText().ToString(), Result.MoneyEarned, StartingMoney, Progress.GetMoney());
			Flow.CompleteTutorial(); // Duplicate completion after settlement may not pay or travel.
		}
		// Wait longer than the normal raid's 20s automatic return, still on the tutorial map.
		if (!bConfirmedReport && World.GetTimeSeconds() - ReportShownAt >= 22. && !FScreenshotRequest::IsScreenshotRequested())
		{
			bConfirmedReport = true;
			UE_LOG(LogTemp, Display, TEXT("TutorialResult after %.2fs without input still on %s; clock=%s wallet=%lld. Clicking %s."),
				World.GetTimeSeconds() - ReportShownAt, *World.GetName(), *ClearTime->GetText().ToString(), Progress.GetMoney(), *Button->GetName());
			ButtonClick(*Button);
		}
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
			const auto* Catalog = UKnightQuestSettings::LoadCatalog();
			const auto* Quest = Catalog ? Catalog->FindQuest(TEXT("Quest_0004")) : nullptr;
			if (!Quest || Quest->MoneyReward <= 0) return End(false, TEXT("tutorial quest has no configured gold"));
			QuestGold = Quest->MoneyReward;
			if (bRead)
			{
				const auto Expected = bDeathCheck ? EKnightTutorialProgress::Skipped : EKnightTutorialProgress::Completed;
				const bool bLoaded = S->DoesSlotExist(TEXT("Training")) && S->SelectSlot(TEXT("Training"));
				UE_LOG(LogTemp, Display, TEXT("TutorialResult reloaded isolated Training wallet=%lld expected=%lld progress=%s"), P->GetMoney(),
					bDeathCheck ? int64(0) : QuestGold, *UEnum::GetValueAsString(P->GetTutorialProgress()));
				return End(bLoaded && P->GetTutorialProgress() == Expected && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked()
					&& P->GetMoney() == (bDeathCheck ? 0 : QuestGold)
					&& !P->IsQuestCompleted(TEXT("Quest_0001")), TEXT("read actual playthrough save in a fresh process and verify progression"));
			}
			if (S->DoesSlotExist(TEXT("Training")) || !S->SelectSlot(TEXT("Training"))) return End(false,TEXT("fresh isolated slot required"));
			StartingMoney = P->GetMoney();
			S->RequestSave(); ++Route; return true;
		}
		if (Route == 1)
		{
			const bool bPromptRunInLobby = (bPromptSeed || bPromptRestore) && Widget<UKnightMainMenuWidget>(W);
			if (bPromptRunInLobby || F->RequestOpenMainMenu()) ++Route;
			return true;
		}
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
			auto* Menu = Widget<UKnightMainMenuWidget>(W);
			if (!bClickedLobbyStage)
			{
				auto* Deploy = Menu->GetWidgetFromName(TEXT("Button_Stage"));
				if (!Deploy || Deploy->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
				ButtonClick(*Deploy);
				bClickedLobbyStage = true;
				return true;
			}
			if (Menu->GetCurrentPage() != EKnightMainMenuPage::Stage) return true;
			const int32 RequiredPatterns = bLethalGroggyCheck ? 1 : 2;
			return End((bDeathCheck || (bClosed && bFeetShot && bFaceShot && bApproachChecked && bSawCombatHUD && Combat->MonsterPatterns.Num() >= RequiredPatterns && Combat->bHeavyDepletion && Combat->OrdinaryDownHits > 0 && bReturnedToTarget && Combat->SkillHits > 0 && bSawRoll && Combat->bSawSlow))
				&& (bDeathCheck ? !bSawReport : bConfirmedReport) && P->GetMoney() == StartingMoney + (bDeathCheck ? 0 : QuestGold)
				&& FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(W), 1.f) && !W->IsPaused()
				&& P->GetTutorialProgress() == Expected && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),
				bDeathCheck ? TEXT("lethal damage, fresh tunnel restart, skip persisted, return to hangar") : FString::Printf(TEXT("no trainer health display; weapon skill finisher after ordinary contact and skill miss; AI patterns=%d, primary=%d, charged-weapon hits=%d, knockdowns=%d; returned to hangar, completed policy"), Combat->MonsterPatterns.Num(), *PrimaryActivations, Combat->HeavyHits, Combat->Knockdowns));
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
		if (auto* Layout = Widget<UknightHUDLayout>(W))
		{
			if (Layout->GetWidgetFromName(TEXT("TrainerHealthBar")) || Layout->GetWidgetFromName(TEXT("TrainerHealthLabel")))
				return End(false, TEXT("the tutorial HUD still contains the trainer health display"));
			bSawCombatHUD |= Lesson == EKnightLesson::Battle && bClosed;
		}
		if (!bDeathCheck && Lesson == EKnightLesson::Saving)
		{
			if (GM->IsLessonPopupOpen() || W->IsPaused()) return End(false, TEXT("notice interrupted lethal-hit settlement"));
			if (bGroggyCheck) return End(false, TEXT("trainer died before two grounded opportunities"));
			if (bLethalGroggyCheck && (Combat->HeavyHits != 1 || Combat->LethalPoiseDamage < 1.f || Combat->Knockdowns != 0 || !Monster->IsDead()))
				return End(false, TEXT("expected the first heavy hit to cross both thresholds and begin the death sequence with zero knockdowns"));
			return CheckSettlement(*W, *Monster, *F, *P);
		}
		auto* Trainer = Monster->FindComponentByClass<UknightTutorialMonsterComponent>();
		if (Trainer->IsExhaustedForFinish() && GM->IsLessonPopupOpen())
		{
			auto* Popup = Widget<UKnightTutorialLessonPopup>(W, true);
			auto* Close = Popup ? Popup->GetStartButton() : nullptr;
			if (!Close || Close->GetCachedGeometry().GetLocalSize().IsNearlyZero() || FScreenshotRequest::IsScreenshotRequested()) return true;
			const auto* ASC = Monster->GetAbilitySystemComponent();
			auto* Text = Cast<UTextBlock>(Popup->GetWidgetFromName(TEXT("FirstHeading")));
			if (!W->IsPaused() || bSkillGuideClosed || Popup->GetNotice() != EKnightTutorialNotice::WeaponSkill ||
				ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) != 0.f || Monster->IsDead() ||
				!ASC->GetCurrentMontage() || ASC->GetCurrentMontage()->GetFName() != TEXT("AM_Minotaur_Exhaust") ||
				ASC->GetCurrentMontageSectionName() != TEXT("Loop") || !Text || Text->GetText().ToString() != TEXT("무기별 고유의 무기 스킬을 사용할 수 있습니다."))
				return End(false, TEXT("weapon guide outside the living zero-HP exhaustion loop, or incorrect copy"));
			if (!bCapturedSkillGuide)
			{
				bCapturedSkillGuide = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("WeaponSkillGuide.png"), true, false);
				SlateKey(EKeys::Escape);
				return true;
			}
			ButtonClick(*Close);
			bSkillGuideClosed = !GM->IsLessonPopupOpen() && !W->IsPaused();
			if (!bSkillGuideClosed) return End(false, TEXT("skill guide did not release control"));
			EarliestFinisher = W->GetTimeSeconds() + .5;
			return true;
		}
		if (const auto Checked = CheckGuard(*W, *GM, *Pawn, *Monster); Checked.IsSet()) return Checked.GetValue();
		if (const auto Checked = CheckGroggy(*W, *GM, *Pawn, *Monster); Checked.IsSet()) return Checked.GetValue();
		if (const auto Checked = CheckBriefing(W, GM, Pawn, Monster); Checked.IsSet()) return Checked.GetValue();
		if ((bPromptSeed || bPromptRestore) && bClosed && GFrameCounter >= DismissedFrame + 4)
		{
			if (!PromptPressedFrame)
			{
				PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::K, IE_Pressed, 1.f, false, FPlatformTime::Cycles64()));
				PromptPressedFrame = GFrameCounter;
				return true;
			}
			if (GFrameCounter < PromptPressedFrame + 4) return true;
			PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::K, IE_Released, 0.f, false, FPlatformTime::Cycles64()));
			return End(*PrimaryActivations > PrimaryBeforeClick, bPromptRestore
				? TEXT("restarted isolated profile rendered K and the displayed key activated the real combat ability")
				: TEXT("live remap saved, device prompts switched, and the displayed K activated the real combat ability"));
		}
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
		if (GM->ShouldShowRollHint() && !bSawRoll)
		{
			auto* Hint = Widget<UknightHUDHint>(W);
			auto* Row = Hint ? Hint->GetWidgetFromName(TEXT("RollBindings")) : nullptr;
			if (Row && Row->IsVisible() && !W->IsPaused() && !FScreenshotRequest::IsScreenshotRequested())
			{
				auto* Binding = CastChecked<UknightTutorialBindings>(Row);
				bool bUnmapped = false;
				Binding->WidgetTree->ForEachWidget([&](UWidget* Child)
				{
					if (auto* Label = Cast<UTextBlock>(Child)) bUnmapped |= Label->GetText().ToString() == TEXT("미지정");
				});
				if (bUnmapped) return End(false, TEXT("roll hint has no mapped input glyph"));
				bSawRoll = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("Roll.png"), true, false);
			}
		}
		if (!GM->ShouldShowRollHint() && !bSawRoll && !bRequestedSlam && bApproachChecked && !bCheckGuard && !bGuardExclusions && !bGroggyCheck && !bDeathCheck)
		{
			// Exercise the real leap with the deployed trainer, independent of the AI's weighted draw.
			// Some patterns cannot be cancelled during startup; retry once the attack's recovery permits it.
			if (Now < NextSlamAttempt) return true;
			NextSlamAttempt = Now + 1.0;
			const auto Slam = LoadClass<UGameplayAbility>(nullptr, TEXT("/Game/Knight/Creatures/Minotaur/Abilities/GA_Minotaur_LeapSlam.GA_Minotaur_LeapSlam_C"));
			bRequestedSlam = Trainer->ForceAttack(Slam);
			if (!bRequestedSlam && Now - ApproachAt > 45.) return End(false, TEXT("cannot activate actual tutorial leap after recovery"));
			return true;
		}
		if (bGuardExclusions && bApproachChecked) return CheckGuardExclusions(*Pawn, *Monster);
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
		if (Trainer->IsExhaustedForFinish())
		{
			if (!bSkillGuideClosed || Now < EarliestFinisher) return true;
			if (ASC->HasMatchingGameplayTag(State_Dead)) return End(false, TEXT("player died during exhaustion"));
			if (!bCapturedExhaustion)
			{
				if (*PrimaryActivations != 0) return End(false, TEXT("closing the skill guide leaked a light attack"));
				bCapturedExhaustion = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("CheolsanZeroHP.png"), true, false);
				return true;
			}
			if (!Combat->OrdinaryDownHits)
			{
				if (Distance > 120.) Move(Offset);
				if (GFrameCounter % 5 == 0) Press(InputTag_Attack_Primary);
				return true;
			}
			if (!bTestedMiss)
			{
				if (Trainer->HasConfirmedFinisher() || Monster->IsDead()) return End(false, TEXT("ordinary hit killed the exhausted trainer"));
				FightingPosition = Pawn->GetActorLocation();
				// Either fighter can be pushed back into the tunnel. Pick the farther known walkable
				// encounter endpoint and face away, so the sword sweep genuinely misses.
				if (auto* Lock = Pawn->FindComponentByClass<UknightTargetLockComponent>()) Lock->ClearLockOn();
				const FVector TargetLocation = Monster->GetActorLocation();
				const FVector MissPosition = FVector::DistSquared2D(TunnelStart, TargetLocation) > FVector::DistSquared2D(IntroMonster, TargetLocation)
					? TunnelStart : IntroMonster;
				const FRotator Away = (MissPosition - TargetLocation).GetSafeNormal2D().Rotation();
				PC->SetControlRotation(Away);
				if (!Pawn->TeleportTo(MissPosition, Away) || FVector::Dist2D(Pawn->GetActorLocation(), TargetLocation) < 900.)
					return End(false, TEXT("cannot place the real weapon swing outside reach"));
				UE_LOG(LogTemp, Display, TEXT("FinisherCheck: miss setup at %.0f cm facing away"), FVector::Dist2D(Pawn->GetActorLocation(), TargetLocation));
				bTestedMiss = true;
				EarliestFinisher = Now + 1.;
				return true;
			}
			if (!bReturnedToTarget && Combat->SkillActivations > 0)
			{
				if (UknightGameplayAbility_WeaponSkill* Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(ASC); Skill && Skill->IsActive()) return true;
				if (Combat->SkillHits || Monster->IsDead() || !Pawn->TeleportTo(FightingPosition, (Monster->GetActorLocation() - FightingPosition).GetSafeNormal2D().Rotation()))
					return End(false, TEXT("missed skill changed exhausted trainer or could not restore test position"));
				bReturnedToTarget = true;
				UE_LOG(LogTemp, Display, TEXT("FinisherCheck: real ordinary hit and real out-of-range weapon skill left trainer alive at zero."));
				return true;
			}
			if (bReturnedToTarget)
			{
				PC->SetControlRotation(FRotator(0, Offset.Rotation().Yaw, 0));
				if (Distance > 120.) Move(Offset);
			}
			if (GFrameCounter % 6 == 0) Press(knightWeaponSkill::InputTag_Skill);
			return true;
		}
		if (bCheckGuard)
		{
			if (!ASC->HasMatchingGameplayTag(State_LockedOn) && Now >= NextLock)
			{
				Press(InputTag_LockOn);
				NextLock = Now + 1.;
			}
			// Walk back into reach for the next swing if guard push or knockback separated the fighters.
			if ((!bGuardClosed || Now - GuardWorldTime > 1.8) && Distance > 170.)
			{
				FVector Direction = Offset.GetSafeNormal2D();
				if (Now - Since > 7. && FMath::Fmod(Now - Since, 7.) < 2.)
					Direction = FMath::Lerp(Direction, FVector(0, -FMath::Sign(Pawn->GetActorLocation().Y), 0), .7).GetSafeNormal();
				Move(Direction);
			}
			if (!bGuardClosed) return true;
			const auto* Buffer = Pawn->FindComponentByClass<UknightInputBufferComponent>();
			if (*PrimaryActivations != PrimaryBeforeClick || (Buffer && Buffer->HasBufferedInput(InputTag_Attack_Primary)))
				return End(false, TEXT("guard Close leaked an attack"));
			const double Contact = bLeaveUnguarded ? Combat->DamagedAt : Combat->GuardedAt;
			if (!bLeaveUnguarded && Now - GuardWorldTime < 1.8 && Contact < 0.) Press(InputTag_Guard);
			if (Combat->bLaterContact)
				return End(Contact > GuardWorldTime && (bLeaveUnguarded ? Combat->GuardedAt < 0. : true),
					FString::Printf(TEXT("%s: %s, paused pose %.3f, same attack contact %.3fs after Close, later attack hit without another notice, primary inputs %d."),
						*GetNameSafe(GuardMontage.Get()), bLeaveUnguarded ? TEXT("unguarded damage") : TEXT("guarded"), GuardPosition, Contact - GuardWorldTime, *PrimaryActivations));
			return true;
		}
		if (bGroggyCheck && Combat->bGroggyClosed && !Combat->Recoveries && !Combat->DownHitsAfterClose)
		{
			// A fresh primary press after the click-leak check must deal actual damage in the grounded loop.
			if ((GFrameCounter % 4) == 0) Press(InputTag_Attack_Primary);
			return true;
		}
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

FAutoConsoleCommandWithWorldAndArgs GPlayableTutorialCheck(TEXT("knight.PlayableTutorialCheck"),TEXT("Isolated tutorial playthrough. Output directory, optional Groggy, LethalGroggy, Record, RecordEntrance, Death or Read."),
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
		Run->bGuardExclusions = Args.Contains(TEXT("GuardExclusions"));
		Run->bLeaveUnguarded = Args.Contains(TEXT("GuardMiss"));
		Run->bCheckGuard = Run->bLeaveUnguarded || Args.Contains(TEXT("Guard"));
		Run->bGroggyCheck = Args.Contains(TEXT("Groggy"));
		Run->bLethalGroggyCheck = Args.Contains(TEXT("LethalGroggy"));
		Run->bRead = Args.Contains(TEXT("Read"));
		Run->bPromptSeed = Args.Contains(TEXT("PromptSeed"));
		Run->bPromptRestore = Args.Contains(TEXT("PromptRestore"));
		IFileManager::Get().MakeDirectory(*Run->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT){return Run->Tick(DT);}));
	}));
}
#endif
