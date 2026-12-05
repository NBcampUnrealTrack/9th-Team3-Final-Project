// Opt-in standalone Editor playthrough. Inputs go through Enhanced Input and the normal GAS abilities.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "knightLandingRecording.h"
#include "CommonButtonBase.h"
#include "Containers/Ticker.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "Input/knightInputPromptDevice.h"
#include "InputKeyEventArgs.h"
#include "LoadingScreenManager.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Settings/KnightSettingsWidget.h"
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
#include "Components/PostProcessComponent.h"
#include "GameFramework/WorldSettings.h"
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
#include "Monster/knightMonsterMovementComponent.h"
#include "Screens/knightTutorialDefeatScreen.h"
#include "EngineUtils.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterChargeRam.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterLeapSlam.h"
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
	bool bSentSkillPress = false;
	bool bRecordEntrance = false;
	bool bDeathCheck = false;
	/** Like Death, but the learner picks "return to lobby" on the defeat screen. */
	bool bDefeatLobby = false;
	bool IsDefeatCase() const { return bDeathCheck || bDefeatLobby; }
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
	bool bSawRoll = false, bCapturedSkillGuide = false, bSkillGuideClosed = false;
	bool bTestedMiss = false, bReturnedToTarget = false;
	FVector FightingPosition;
	double EarliestFinisher = 0.;
	bool bRead = false;
	bool bPromptSeed = false, bPromptRestore = false, bDefaultAttack = false;
	int32 DefaultAttackStep = 0;
	double AttackInputAt = 0.;
	int32 PromptDeviceStep = 0;
	FVector2D PromptTextPosition;
	uint64 PromptPressedFrame = 0;
	bool bLethalHit = false;
	double LethalAt = 0., DefeatSeenAt = -1.;
	bool bDefeatShot = false, bSentRestart = false;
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
	uint64 DismissedFrame = 0;
	int32 PrimaryBeforeClick = 0;
	TSharedRef<int32> PrimaryActivations = MakeShared<int32>(0);
	TSharedRef<int32> ChargeActivations = MakeShared<int32>(0);
	struct FCombatEvidence
	{
		TSet<FName> MonsterPatterns;
		int32 AttackNumber = 0, ShownForAttack = INDEX_NONE;
		double GuardedAt = -1., DamagedAt = -1.;
		bool bLaterContact = false;
		TArray<EknightRaidFinishStage> FinishStages;
		float LethalElapsed = 0.f;
		double DeathWorldTime = 0.;
		bool bRageRoarStarted = false, bRageRoarEnded = false, bFirstAttackWasLeap = false;
		int32 AttacksAfterRage = 0;
		float LeapStartRange = 0.f, LeapMaxRange = 0.f;
		int32 HeavyHits = 0;
		int32 Knockdowns = 0, Recoveries = 0;
		int32 DownHitsAfterClose = 0;
		bool bGroggyClosed = false;
		bool bHeavyDepletion = false;
		int32 OrdinaryDownHits = 0, SkillHits = 0;
		bool bSawSlow = false;
		int32 SkillActivations = 0, GuardCommits = 0, RollCommits = 0;
		float LethalPoiseDamage = 0.f;
	};
	TSharedRef<FCombatEvidence> Combat = MakeShared<FCombatEvidence>();
	bool bCapturedSecondDown = false;
	int64 StartingMoney = 0, QuestGold = 0;
	int32 DeathShotIndex = 0;
	double ReportShownAt = -1., BannerAt = -1.;
	bool bSawDeathShot = false, bCapturedBanner = false, bSawReport = false, bConfirmedReport = false;
	bool bTunnelShot = false, bSawJump = false, bFeetShot = false, bFaceShot = false;
	bool bClosed = false, bApproachChecked = false, bRepairShot = false;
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

	UTextBlock* FindPromptText(UknightHUDHint* Popup, const FString& Expected, FName Group = NAME_None)
	{
		UTextBlock* Found = nullptr;
		Popup->WidgetTree->ForEachWidget([&](UWidget* Child)
		{
			auto* Row = Cast<UknightTutorialBindings>(Child);
			if (!Row || !Row->IsVisible() || !Row->WidgetTree || (!Group.IsNone() && Row->GetFName() != Group)) return;
			Row->WidgetTree->ForEachWidget([&](UWidget* Item)
			{
				if (auto* Text = Cast<UTextBlock>(Item); Text && Text->GetText().ToString() == Expected)
					Found = Text;
			});
		});
		return Found;
	}

	TOptional<bool> CheckPromptDevice(UknightHUDHint* Popup)
	{
		if (PromptDeviceStep == 3) return {};
		auto* Device = Popup->GetOwningLocalPlayer()->GetSubsystem<UknightInputPromptDevice>();
		auto* Label = FindPromptText(Popup, TEXT("일반 공격 · 짧게 누르기"));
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
				|| FindPromptText(Popup, TEXT("미지정"), TEXT("CombatBindings")))
				return End(false, TEXT("pad prompts did not resolve or shifted the tutorial text"));
			FScreenshotRequest::RequestScreenshot(Out / TEXT("Tutorial_Gamepad.png"), true, false);
		}
		else
		{
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			SlateKey(EKeys::F10); // Switch glyphs without invoking a mapped combat or menu action.
			if (Device->IsGamepad()) return End(false, TEXT("keyboard did not restore tutorial prompts"));
			UE_LOG(LogTemp, Display, TEXT("TutorialPrompts PASS keyboard to pad to keyboard; tutorial label stayed aligned"));
		}
		++PromptDeviceStep;
		return true;
	}

	TOptional<bool> CheckReboundPrimary(AknightCharacter* Pawn, UknightHUDHint* Popup)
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

	void BeginVisit(UWorld* W, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		Visit = W;
		TunnelStart = Pawn.GetActorLocation();
		for (TActorIterator<ATriggerBox> It(W); It; ++It)
			if (It->ActorHasTag(TEXT("Tutorial.TunnelExit"))) { ExitTrigger = *It; break; }
		IntroAt = ApproachAt = -1.;
		NextEntranceFrame = 0.;
		EntranceFrame = 0;
		DismissedFrame = 0;
		bTunnelShot = bSawJump = bFeetShot = bFaceShot = bClosed = bApproachChecked = bRepairShot = false;
		bApproachShot = false;
		MaxApproachSpeed = NextHintSample = 0.;
		Last = -1;
		Combat = MakeShared<FCombatEvidence>();
		GuardPausedAt = -1.;
		bGuardClosed = false;
		bSawRage = bSawRoll = bGuardShot = bRollShot = false;
		HealthAfterLanding.Reset();
		MaxRageRange = 0.;
		FocusStableSince = -1.;
		HeldGuideKey = FKey();
		bCapturedSecondDown = false;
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
		*ChargeActivations = 0;
		Pawn.GetAbilitySystemComponent()->AbilityCommittedCallbacks.AddLambda([Evidence = Combat](UGameplayAbility* Ability)
		{
			const auto* Spec = Ability->GetCurrentAbilitySpec();
			if (!Spec) return;
			if (Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Guard)) ++Evidence->GuardCommits;
			if (Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Boost)) ++Evidence->RollCommits;
			if (Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Boost) ||
				Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Guard) || Ability->IsA<UknightGameplayAbility_WeaponSkill>())
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide committed %s guards=%d rolls=%d"), *GetNameSafe(Ability), Evidence->GuardCommits, Evidence->RollCommits);
		});
		auto* Trainer = Monster.FindComponentByClass<UknightTutorialMonsterComponent>();
		Trainer->OnResolvedPlayerHit.AddLambda([Evidence = Combat](const UGameplayAbility* Ability, float Damage)
		{
			if (!Ability || !Evidence->bHeavyDepletion || Damage <= 0.f) return;
			if (Ability->IsA<UknightGameplayAbility_WeaponSkill>()) ++Evidence->SkillHits;
			else if (!Ability->IsA<UknightGameplayAbility_HeavyAttack>()) ++Evidence->OrdinaryDownHits;
		});
		Pawn.GetAbilitySystemComponent()->AbilityActivatedCallbacks.AddLambda([Count = PrimaryActivations, Charges = ChargeActivations, Evidence = Combat](UGameplayAbility* Ability)
		{
			if (Ability && Ability->IsA<UknightGameplayAbility_WeaponSkill>()) ++Evidence->SkillActivations;
			const auto* Spec = Ability ? Ability->GetCurrentAbilitySpec() : nullptr;
			if (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Attack_Primary)) ++*Count;
			if (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(knightGameplayTags::InputTag_Attack_Secondary)) ++*Charges;
		});
		auto* ASC = Monster.GetAbilitySystemComponent();
		for (const auto& Spec : ASC->GetActivatableAbilities())
		{
			const auto* Attack = Cast<UknightGameplayAbility_MonsterAttack>(Spec.Ability);
			if (Attack && Attack->GetRollLessonDuration() >= 0.f)
			{
				const auto& Selection = Attack->GetSelection();
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide leap range %.0f..%.0f follow-up only=%d"), Selection.MinRange, Selection.MaxRange, Selection.bOnlyAsFollowUp);
			}
		}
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
		ASC->OnAbilityEnded.AddLambda([Evidence = Combat](const FAbilityEndedData& Data)
		{
			if (Data.AbilityThatEnded && Data.AbilityThatEnded->GetClass()->GetFName() == TEXT("GA_Minotaur_EnrageRoar_C") && !Data.bWasCancelled)
			{
				Evidence->bRageRoarEnded = true;
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide actual rage roar finished"));
			}
		});
		ASC->AbilityActivatedCallbacks.AddLambda([Evidence = Combat, Defender = TWeakObjectPtr<AknightCharacter>(&Pawn)](UGameplayAbility* Ability)
		{
			if (Ability && Ability->GetClass()->GetFName() == TEXT("GA_Minotaur_EnrageRoar_C"))
				Evidence->bRageRoarStarted = true;
			if (Ability && Ability->IsA<UknightGameplayAbility_MonsterAttack>())
			{
				if (CastChecked<UknightGameplayAbility_MonsterAttack>(Ability)->CountsAsAttack())
				{
					++Evidence->AttackNumber;
					if (Evidence->bRageRoarStarted && ++Evidence->AttacksAfterRage == 1)
					{
						// 구르기를 가르치는 분노 첫 공격(도약 내리꽂기 또는 돌진).
						const auto* Leap = Cast<UknightGameplayAbility_MonsterAttack>(Ability);
						if (Leap && Leap->GetRollLessonDuration() < 0.f) Leap = nullptr;
						Evidence->bFirstAttackWasLeap = Leap && Evidence->bRageRoarEnded;
						if (Leap && Defender.IsValid())
						{
							Evidence->LeapMaxRange = Leap->GetSelection().MaxRange;
							Evidence->LeapStartRange = FVector::Dist2D(Defender->GetActorLocation(), Leap->GetAvatarActorFromActorInfo()->GetActorLocation());
						}
						UE_LOG(LogTemp, Display, TEXT("TutorialGuide first offensive ability after roar: %s, roar finished=%d, range=%.1f / %.1f"),
							*GetNameSafe(Ability), Evidence->bRageRoarEnded, Evidence->LeapStartRange, Evidence->LeapMaxRange);
					}
				}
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
		if (W->IsPaused() && !GM->IsDefeatPending() && GM->GetCombatHint() != EKnightCombatHint::Guard && GM->GetCombatHint() != EKnightCombatHint::Roll) return End(false, TEXT("unexpected tutorial pause"));
		if (!bClosed && GM->GetLesson() == EKnightLesson::Battle)
		{
			auto* HUDHint = Widget<UknightHUDHint>(W);
			if (!HUDHint || !FindPromptText(HUDHint, TEXT("일반 공격 · 짧게 누르기"))) return true;
			if (bPromptSeed || bPromptRestore)
			{
				if (const auto Checked = CheckPromptDevice(HUDHint); Checked.IsSet()) return Checked.GetValue();
				if (const auto Checked = CheckReboundPrimary(Pawn, HUDHint); Checked.IsSet()) return Checked.GetValue();
			}
			bClosed = true;
			DismissedFrame = GFrameCounter;
		}
		return {};
	}

	bool CheckDefaultAttack(UWorld& World, APlayerController& PC, AknightCharacter& Pawn, UknightTutorialMonsterComponent& Trainer)
	{
		using namespace knightGameplayTags;
		const double Now = World.GetTimeSeconds();
		const auto ClickEvent = [&PC](EInputEvent Event)
		{
			PC.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, Event, Event == IE_Released ? 0.f : 1.f));
		};
		switch (DefaultAttackStep)
		{
		case 0:
		{
			auto* Hint = Widget<UknightHUDHint>(&World);
			if (!Hint || !FindPromptText(Hint, TEXT("차지 강공격 · 길게 누르기"))) return true;
			const auto* Input = PC.GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
			const auto* Config = Pawn.GetKnightInputConfig();
			for (const FGameplayTag Tag : {FGameplayTag(InputTag_Attack_Primary), FGameplayTag(InputTag_Attack_Secondary)})
			{
				TArray<FKey> Keys = Input->QueryKeysMappedToAction(Config->FindAbilityInputActionForTag(Tag));
				Keys.RemoveAll([](FKey Key) { return Key.IsGamepadKey(); });
				if (Keys.Num() != 1 || Keys[0] != EKeys::LeftMouseButton)
					return End(false, TEXT("restore did not leave a single left mouse binding for each attack"));
			}
			if (FindPromptText(Hint, TEXT("K")) || FindPromptText(Hint, TEXT("미지정"), TEXT("CombatBindings")))
				return End(false, TEXT("restored tutorial attack glyph was wrong"));
			Trainer.SetAIEnabled(false); // Isolate gestures from interruptions by the live trainer.
			FScreenshotRequest::RequestScreenshot(Out / TEXT("Tutorial_DefaultAttack.png"), true, false);
			break;
		}
		case 1:
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			ClickEvent(IE_Pressed);
			AttackInputAt = Now;
			break;
		case 2:
			if (Now - AttackInputAt < .08) return true;
			ClickEvent(IE_Released);
			AttackInputAt = Now;
			break;
		case 3:
			if (Now - AttackInputAt < 1.8) return true;
			if (*PrimaryActivations != 1 || *ChargeActivations != 0)
				return End(false, FString::Printf(TEXT("tap activated %d light and %d charge"), *PrimaryActivations, *ChargeActivations));
			ClickEvent(IE_Pressed);
			AttackInputAt = Now;
			break;
		case 4:
			if (Now - AttackInputAt < .7) return true;
			if (*PrimaryActivations != 1 || *ChargeActivations != 1)
				return End(false, FString::Printf(TEXT("hold activated %d light and %d charge"), *PrimaryActivations, *ChargeActivations));
			ClickEvent(IE_Released);
			AttackInputAt = Now;
			break;
		default:
		{
			for (const auto& Spec : Pawn.GetAbilitySystemComponent()->GetActivatableAbilities())
			{
				const auto* Heavy = Cast<UknightGameplayAbility_HeavyAttack>(Spec.GetPrimaryInstance());
				float ReleaseAlpha = 0.f;
				if (Heavy && Heavy->GetHapticReleaseAlpha(ReleaseAlpha) && Heavy->IsChargedReleaseHit()
					&& *PrimaryActivations == 1 && *ChargeActivations == 1)
					return End(true, TEXT("Controls Defaults applied; short left click: light 1 charge 0; hold and release: light 0 charge 1, heavy release confirmed"));
			}
			if (Now - AttackInputAt > .5) return End(false, TEXT("charged attack did not release"));
			return true;
		}
		}
		++DefaultAttackStep;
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

	// One down edge on the currently bound key. Count actual ability commits independently of the guide.
	FKey HeldGuideKey;
	double ReleaseAt = 0.;
	bool bEarly = false, bAbort = false, bPad = false, bGuidesOnly = false, bLeave = false;
	FKnightLandingRecording GuideRecording;
	bool bClipStarted = false, bRecordingRoll = false, bRangeCheck = false;
	bool bInterruptApproach = false, bInterruptedApproach = false;
	double MaxRageRange = 0.;
	TOptional<float> HealthAfterLanding;
	int32 RampSample = 0;
	double EndClipAt = 0.;
	double PromptObservedAt = -1.;
	float CueHealth = 0.f, FrozenMontageTime = 0.f;
	double FrozenWorldTime = 0.;
	FTransform FrozenTransform;
	TArray<FTransform> FrozenBones;
	bool bGuardShot = false, bRollShot = false;
	double FocusStableSince = -1.;
	bool bSawRage = false;
	bool bRollProtected = false;
	double LandedAt = -1.;

	bool PressGuide(UWorld& World, AknightCharacter& Pawn, FGameplayTag Tag)
	{
		auto* PC = CastChecked<APlayerController>(Pawn.GetController());
		auto* Input = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		auto* Action = Pawn.GetKnightInputConfig()->FindAbilityInputActionForTag(Tag);
		for (FKey Key : Input->QueryKeysMappedToAction(Action))
		{
			if (Key.IsGamepadKey() != bPad) continue;
			HeldGuideKey = Key;
			ReleaseAt = World.GetRealTimeSeconds() + (Tag == knightGameplayTags::InputTag_Guard && !bLeaveUnguarded ? 1. : .10);
			UE_LOG(LogTemp, Display, TEXT("TutorialGuide key down %s for %s, cinematic speed %.4f"), *Key.ToString(), *Tag.ToString(), World.GetWorldSettings()->CinematicTimeDilation);
			PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, IE_Pressed, 1.f, false, FPlatformTime::Cycles64()));
			return true;
		}
		return End(false, TEXT("no key mapped to guide action"));
	}

	void StartGuideClip(UWorld& World, bool bRoll)
	{
		if (bClipStarted || !FParse::Param(FCommandLine::Get(), TEXT("KnightLandingRecord"))) return;
		const FString Directory = Out / (bRoll ? TEXT("RollClip") : TEXT("GuardClip"));
		IFileManager::Get().MakeDirectory(*Directory, true);
		GuideRecording.Start(&World, Directory);
		bRecordingRoll = bRoll;
		bClipStarted = true;
	}

	TOptional<bool> CheckDefensiveHint(UWorld& World, AKnightTutorialGameMode& GM, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		const double Real = FPlatformTime::Seconds();
		if (bClipStarted && EndClipAt > 0. && Real >= EndClipAt)
		{
			GuideRecording.Stop(&World);
			bClipStarted = false;
			EndClipAt = 0.;
		}
		if (HeldGuideKey.IsValid() && World.GetRealTimeSeconds() >= ReleaseAt)
		{
			CastChecked<APlayerController>(Pawn.GetController())->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, HeldGuideKey, IE_Released, 0.f, false, FPlatformTime::Cycles64()));
			HeldGuideKey = FKey();
		}
		// Operate the normal third-person look camera for the recording. The locked
		// limb can leave the top of the view during the leap in this narrow tunnel.
		if (bClipStarted && bRecordingRoll && !World.IsPaused() && !bSawRoll)
		{
			auto* PC = CastChecked<APlayerController>(Pawn.GetController());
			if (auto* Lock = Pawn.FindComponentByClass<UknightTargetLockComponent>()) Lock->ClearLockOn();
			const auto* Camera = PC->PlayerCameraManager.Get();
			const FVector Chest = Monster.GetMesh()->GetSocketLocation(TEXT("spine_03"));
			const FRotator Error = ((Chest - Camera->GetCameraLocation()).Rotation() - Camera->GetCameraRotation()).GetNormalized();
			const float Follow = 1.f - FMath::Exp(-12.f * World.GetTime().GetDeltaRealTimeSeconds());
			PC->SetControlRotation(PC->GetControlRotation() + Error * Follow);
		}
		const auto Hint = GM.GetCombatHint();
		const bool bRoll = Hint == EKnightCombatHint::Roll;
		if (!bRoll && Hint != EKnightCombatHint::Guard)
		{
			FocusStableSince = PromptObservedAt = -1.;
			if (!bClipStarted && !bGuardClosed && Combat->AttackNumber > 0)
				StartGuideClip(World, false);
			if (!bClipStarted && Combat->bRageRoarStarted && !bSawRoll)
				StartGuideClip(World, true);
			if (bClipStarted && EndClipAt == 0. && (bRecordingRoll ? bSawRoll : bGuardClosed))
				EndClipAt = Real + 1.8;
			if (bSawRoll && Combat->RollCommits == 1 && LandedAt < 0.)
			{
				bRollProtected |= Pawn.GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable);
				if (Monster.GetCharacterMovement()->IsMovingOnGround())
				{
					LandedAt = World.GetTimeSeconds();
					UE_LOG(LogTemp, Display, TEXT("TutorialGuide landed after roll, invulnerability observed=%d, HP %.1f -> %.1f"),
						bRollProtected, CueHealth, Pawn.GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()));
				}
			}
			if (bSawRoll && !HealthAfterLanding.IsSet() && LandedAt > 0. && World.GetTimeSeconds() >= LandedAt + .2)
				HealthAfterLanding = Pawn.GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			if (bGuidesOnly && bSawRoll && !bClipStarted && Combat->RollCommits > 0 && HealthAfterLanding.IsSet() &&
				Monster.GetCharacterMovement()->IsMovingOnGround() && !HeldGuideKey.IsValid() && !World.IsPaused() &&
				World.GetWorldSettings()->CinematicTimeDilation == 1.f)
			{
				const auto* PP = FindObjectFast<UPostProcessComponent>(&Pawn, TEXT("TutorialGuideGrading"));
				if (Combat->AttacksAfterRage < 2)
				{
					if (World.GetTimeSeconds() - LandedAt > 18.) return End(false, TEXT("ordinary attack selection did not resume after the teaching leap"));
					return true;
				}
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide AI resumed with %d offensive activations since the roar"), Combat->AttacksAfterRage);
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide post-roar travel max range %.1f -> %.1f at leap, allowed %.1f"), MaxRageRange, Combat->LeapStartRange, Combat->LeapMaxRange);
				return End(Combat->bFirstAttackWasLeap && Combat->LeapStartRange <= Combat->LeapMaxRange &&
					(!bRangeCheck || MaxRageRange > Combat->LeapMaxRange + 30.) && (!bInterruptApproach || bInterruptedApproach) && bRollProtected && HealthAfterLanding.GetValue() >= CueHealth && PP && PP->BlendWeight == 0.f && Combat->GuardCommits == 1 && Combat->RollCommits == 1 && bSawRage,
					FString::Printf(TEXT("Guard=%d roll=%d, post-rage landing, both single presses, restored time/colour. Device=%s, phase=%s"),
						Combat->GuardCommits, Combat->RollCommits, bPad ? TEXT("pad") : TEXT("KBM"), bEarly ? TEXT("ramp") : TEXT("paused")));
			}
			return {};
		}
		if (bGuardExclusions && !bRoll) return End(false, TEXT("guard notice shown for excluded attack"));
		auto* HUDHint = Widget<UknightHUDHint>(&World);
		if (!HUDHint || !FindPromptText(HUDHint, TEXT("눌러 계속")) || !FindPromptText(HUDHint, TEXT("기본 이동")) || FindPromptText(HUDHint, TEXT("미지정"), TEXT("CombatBindings")))
			return End(false, TEXT("missing upper-right action or binding"));
		// 구르기를 가르치는 분노 첫 공격: 도약 내리꽂기는 공중에서, 돌진은 달려드는 구간(Dash)에서 안내한다.
		const auto* MonsterASC = Monster.GetAbilitySystemComponent();
		const bool bChargingRam = Cast<UknightGameplayAbility_MonsterChargeRam>(MonsterASC->GetAnimatingAbility()) &&
			MonsterASC->GetCurrentMontageSectionName() == TEXT("Dash");
		if (bRoll && (!bSawRage || (Monster.GetCharacterMovement()->MovementMode != MOVE_Flying && !bChargingRam)))
			return End(false, FString::Printf(TEXT("roll guide outside post-rage leap or charge (rage %d, ability %s, section %s, mode %d)"), bSawRage,
				*GetNameSafe(MonsterASC->GetAnimatingAbility()), *MonsterASC->GetCurrentMontageSectionName().ToString(), int32(Monster.GetCharacterMovement()->MovementMode)));
		if (GM.IsPracticeInputBlocked()) return End(false, TEXT("guide blocked game input"));
		const float Speed = World.GetWorldSettings()->CinematicTimeDilation;
		const auto* PP = FindObjectFast<UPostProcessComponent>(&Pawn, TEXT("TutorialGuideGrading"));
		if (!PP || !PP->GetProperties().bIsEnabled || PP->BlendWeight < 0.f || PP->BlendWeight > 1.f) return End(false, TEXT("invalid scene grading"));
		if ((bRoll ? bSawRoll : bGuardClosed)) return true; // Never send a second press.
		if (!bRoll && GuardPausedAt < 0.)
		{
			GuardPausedAt = World.GetRealTimeSeconds();
			GuardWorldTime = World.GetTimeSeconds();
			GuardMontage = Monster.GetMesh()->GetAnimInstance()->GetCurrentActiveMontage();
			GuardPosition = Monster.GetMesh()->GetAnimInstance()->Montage_GetPosition(GuardMontage.Get());
			Combat->ShownForAttack = Combat->AttackNumber;
		}
		const float HP = Pawn.GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
		if (PromptObservedAt < 0.)
		{
			// Time the ramp from the game mode's start, not from when this check first saw the hint.
			// A slow frame can delay that first sighting by several hundred ms and make a correct ramp look short.
			PromptObservedAt = GM.GetGuideStartedAt() > 0. ? FMath::Min(Real, GM.GetGuideStartedAt()) : Real;
			UE_LOG(LogTemp, Display, TEXT("TutorialGuide %s hint observed %.3fs after guide start"), bRoll ? TEXT("roll") : TEXT("guard"), Real - PromptObservedAt);
			CueHealth = HP;
			RampSample = 0;
			if (bPad)
			{
				SlateKey(EKeys::Gamepad_DPad_Down);
				auto* Device = HUDHint->GetOwningLocalPlayer()->GetSubsystem<UknightInputPromptDevice>();
				if (!Device || !Device->IsGamepad()) return End(false, TEXT("HUD failed to switch to gamepad"));
			}
			StartGuideClip(World, bRoll);
		}
		const double Elapsed = Real - PromptObservedAt;
		if (RampSample < 5 && Elapsed >= RampSample * .28)
		{
			++RampSample;
			const auto* Anim = Monster.GetMesh()->GetAnimInstance();
			UE_LOG(LogTemp, Display, TEXT("TutorialGuide %s ramp %.3fs rate %.3f grade %.3f montage %.4f height %.2f"), bRoll ? TEXT("roll") : TEXT("guard"),
				Elapsed, Speed, PP->BlendWeight, Anim->Montage_GetPosition(Anim->GetCurrentActiveMontage()), Monster.GetActorLocation().Z);
		}
		if (HP != CueHealth) return End(false, TEXT("player took damage before the guide input"));
		if (bEarly)
		{
			if (World.IsPaused()) return End(false, TEXT("missed ramp input window"));
			if (Real - PromptObservedAt < .5 || Speed >= 1.f) return true;
		}
		else
		{
			if (!World.IsPaused())
			{
				if (Real - PromptObservedAt > 1.65) return End(false, TEXT("ramp did not enter explicit pause"));
				return true;
			}
			if (Elapsed < 1.05) return End(false, TEXT("guide paused before the real-time ramp finished"));
			if (PP->BlendWeight < .99f) return End(false, TEXT("scene not desaturated during pause"));
			auto* Mesh = Monster.GetMesh();
			auto* Anim = Mesh->GetAnimInstance();
			const float MontageTime = Anim->Montage_GetPosition(Anim->GetCurrentActiveMontage());
			const auto& Bones = Mesh->GetComponentSpaceTransforms();
			if (FocusStableSince < 0.)
			{
				FocusStableSince = Real;
				FrozenWorldTime = World.GetTimeSeconds();
				FrozenMontageTime = MontageTime;
				FrozenTransform = Monster.GetActorTransform();
				FrozenBones = Bones;
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide %s entered world pause after %.3f real seconds from guide start"), bRoll ? TEXT("roll") : TEXT("guard"), Real - PromptObservedAt);
				// An unrelated gameplay press must not leave the pause or queue an attack.
				auto* PC = CastChecked<APlayerController>(Pawn.GetController());
				PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
				PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
				SlateKey(bPad ? EKeys::Gamepad_DPad_Down : EKeys::F10);
				return true;
			}
			if (World.GetTimeSeconds() != FrozenWorldTime || MontageTime != FrozenMontageTime ||
				!FrozenTransform.Equals(Monster.GetActorTransform()) || FrozenBones.Num() != Bones.Num())
				return End(false, TEXT("world, montage or trainer advanced during explicit pause"));
			for (int32 Index = 0; Index < Bones.Num(); ++Index)
				if (!FrozenBones[Index].Equals(Bones[Index], .001f)) return End(false, TEXT("trainer bone pose advanced during pause"));
			if (Real - FocusStableSince < 3.05) return true;
			bool& bHaveShot = bRoll ? bRollShot : bGuardShot;
			if (!bHaveShot)
			{
				bHaveShot = true;
				UE_LOG(LogTemp, Display, TEXT("TutorialGuide %s %.3fs paused, %d bones and transform unchanged, world %.4f, montage %.4f, HP %.1f"),
					bRoll ? TEXT("roll") : TEXT("guard"), Real - FocusStableSince, Bones.Num(), FrozenWorldTime, FrozenMontageTime, HP);
				FScreenshotRequest::RequestScreenshot(Out / (bRoll ? TEXT("Roll.png") : TEXT("Guard.png")), true, false);
				return true;
			}
		}
		if (!bEarly && FScreenshotRequest::IsScreenshotRequested()) return true;
		if (IsDefeatCase()) return {}; // Die while this guide owns the cinematic multiplier.
		if (bLeave)
		{
			auto* Flow = World.GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
			if (!Flow->RequestOpenMainMenu()) return End(false, TEXT("mid-guide return rejected"));
			return true;
		}
		if (bAbort)
		{
			bSentSkip = true;
			IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Knight.SkipTutorial"), *GLog, &World);
			return true;
		}
		if (bRoll) bSawRoll = true;
		else bGuardClosed = true;
		return PressGuide(World, Pawn, bRoll ? knightGameplayTags::InputTag_Boost : knightGameplayTags::InputTag_Guard);
	}

	TOptional<bool> CheckGroggy(UWorld& World, AKnightTutorialGameMode& GM, AknightCharacter& Pawn, AknightMonsterCharacterBase& Monster)
	{
		if (!bClosed || Visit.Get() != &World) return {};
		auto* Anim = Monster.GetMesh()->GetAnimInstance();
		auto* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		const auto Section = Montage ? Anim->Montage_GetCurrentSection(Montage) : NAME_None;
		const bool bDownLoop = Montage && Montage->GetFName() == TEXT("AM_Minotaur_Down") && Section == TEXT("Loop");
		if (GM.GetCombatHint() == EKnightCombatHint::Groggy && !Combat->bGroggyClosed)
		{
			if (World.IsPaused() || Combat->Knockdowns != 1 || !bDownLoop) return End(false, TEXT("invalid groggy hint"));
			Combat->bGroggyClosed = true;
			FScreenshotRequest::RequestScreenshot(Out / TEXT("Groggy.png"), true, false);
		}
		if (bGroggyCheck && Combat->Recoveries >= 1 && (!Combat->bGroggyClosed || !Combat->DownHitsAfterClose))
			return End(false, TEXT("first recovery without a hint and actual follow-up damage"));
		if (bGroggyCheck && bDownLoop && Combat->Knockdowns == 2 && !bCapturedSecondDown && !FScreenshotRequest::IsScreenshotRequested())
		{
			FScreenshotRequest::RequestScreenshot(Out / TEXT("SecondGroggy.png"), true, false);
			bCapturedSecondDown = true;
		}
		if (bGroggyCheck && Combat->Recoveries >= 2 && !FScreenshotRequest::IsScreenshotRequested())
			return End(bCapturedSecondDown && !World.IsPaused(), FString::Printf(TEXT("Two real poise breaks and recoveries, one non-modal hint, %d grounded follow-up hit(s), second loop unpaused."), Combat->DownHitsAfterClose));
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
			// The trainer may walk or run toward the learner (it runs when the arena start is far), but must not dash or charge.
			const auto* Move = Cast<UknightMonsterMovementComponent>(Monster.GetCharacterMovement());
			const double SpeedLimit = (Move ? Move->GetLocomotionTopSpeed() : 180.) * 1.1;
			if (Travel < 90. || MaxApproachSpeed > SpeedLimit || *PrimaryActivations != 0 || Combat->HeavyHits != 0)
				return End(false, FString::Printf(TEXT("invalid unprompted approach: travel %.0f, distant speed %.0f (limit %.0f), primary=%d, hits=%d"),
					Travel, MaxApproachSpeed, SpeedLimit, *PrimaryActivations, Combat->HeavyHits));
			bApproachChecked = true;
			if (bLethalGroggyCheck)
			{
				// Only the next real hit decides the outcome. Cap poise here to prevent natural regeneration before contact.
				// This case isolates the lethal hit, so the lesson health floor and poise hold must not apply.
				if (auto* Mode = Monster.GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>()) Mode->ReleaseLessonGate();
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
		auto* Row = Hint->GetWidgetFromName(TEXT("ObjectiveBindings"));
		if (!Row || !Row->IsVisible() || Row->GetRenderOpacity() < .95f) return;
		auto* Placement = Cast<UCanvasPanelSlot>(Hint->Slot);
		auto* Label = Cast<UTextBlock>(Hint->GetWidgetFromName(TEXT("Txt_HintBody")));
		if (!Placement || !Placement->GetAnchors().Minimum.Equals(FVector2D(1.,0.))) return;
		if (Label && Label->IsVisible() && !Label->GetText().IsEmpty()) return;
		for (const TCHAR* Expected : {TEXT("기본 이동"), TEXT("수리 키트"), TEXT("구르기"), TEXT("가드")})
			if (!FindPromptText(Hint, Expected)) return;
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
			UE_LOG(LogTemp, Display, TEXT("TutorialResult after %.2fs without input still on %s; clock=%s wallet=%lld. Confirming %s with Enter."),
				World.GetTimeSeconds() - ReportShownAt, *World.GetName(), *ClearTime->GetText().ToString(), Progress.GetMoney(), *Button->GetName());
			Button->SetKeyboardFocus();
			SlateKey(EKeys::Enter);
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
				const auto Expected = (bDeathCheck || bAbort) ? EKnightTutorialProgress::Skipped : EKnightTutorialProgress::Completed;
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
			if (bDefaultAttack)
			{
				auto* Menu = Widget<UKnightMainMenuWidget>(W);
				if (!Menu) return true;
				if (!Menu->ShowPage(EKnightMainMenuPage::Settings)) return true;
				auto* Settings = Widget<UKnightSettingsWidget>(W);
				if (!Settings) return End(false, TEXT("real lobby Settings did not open"));
				Settings->SetTab(1);
				Settings->RestoreDefaults();
				Settings->Apply();
				if (Settings->IsDirty()) return End(false, TEXT("could not apply Controls Defaults"));
				Settings->RequestClose();
				Route = 6;
				return true;
			}
			if (auto* Menu = Widget<UKnightMainMenuWidget>(W); Menu && Menu->ShowPage(EKnightMainMenuPage::Stage)) { ++Route; Pulse = Real + 1.0; }
			return true;
		}
		if (Route == 6)
		{
			if (auto* Menu = Widget<UKnightMainMenuWidget>(W); Menu && Menu->GetCurrentPage() == EKnightMainMenuPage::Home
				&& Menu->ShowPage(EKnightMainMenuPage::Stage)) { Route = 3; Pulse = Real + 1.0; }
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
			if (W->GetWorldSettings()->CinematicTimeDilation != 1.f) return End(false, TEXT("cinematic guide speed persisted into lobby"));
			if (bDefeatLobby)
			{
				// Leaving from the defeat screen keeps the slot's tutorial unfinished, like leaving mid-guide.
				return End(bSentRestart && P->RequiresTutorial() && !W->IsPaused() && !Widget<UknightHUDHint>(W) && FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(W), 1.f),
					TEXT("lethal damage, defeat screen paused the game, lobby button returned to a clean lobby, slot still incomplete"));
			}
			if (bAbort || bLeave)
			{
				const bool bExpectedProgress = bLeave ? P->RequiresTutorial() : P->GetTutorialProgress() == EKnightTutorialProgress::Skipped;
				return End(bExpectedProgress && !W->IsPaused() && !Widget<UknightHUDHint>(W) && UGameplayStatics::GetGlobalTimeDilation(W) == 1.f,
					bLeave ? TEXT("left during actual guide pause, clean lobby, slot still incomplete") : TEXT("skipped during actual guide pause, clean lobby, skipped progress"));
			}
			if (!bCapturedLobby)
			{
				bCapturedLobby = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("Hangar.png"), true, false);
				return true;
			}
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			const auto Expected = (bDeathCheck || bAbort) ? EKnightTutorialProgress::Skipped : EKnightTutorialProgress::Completed;
			auto* Menu = Widget<UKnightMainMenuWidget>(W);
			if (!bClickedLobbyStage)
			{
				auto* Deploy = Cast<UCommonButtonBase>(Menu->GetWidgetFromName(TEXT("Button_Stage")));
				if (!Deploy || Deploy->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
				Deploy->SetKeyboardFocus();
				SlateKey(EKeys::Enter);
				bClickedLobbyStage = true;
				return true;
			}
			if (Menu->GetCurrentPage() != EKnightMainMenuPage::Stage) return true;
			const int32 RequiredPatterns = bLethalGroggyCheck ? 1 : 2;
			return End((bDeathCheck || (bClosed && bFeetShot && bFaceShot && bApproachChecked && bSawCombatHUD && Combat->MonsterPatterns.Num() >= RequiredPatterns && Combat->bHeavyDepletion && Combat->OrdinaryDownHits > 0 && bReturnedToTarget && Combat->SkillHits > 0 && (bLethalGroggyCheck || (bSawRoll && Combat->GuardCommits == 1 && Combat->RollCommits == 1)) && Combat->bSawSlow))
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
		if (!IsDefeatCase() && Lesson == EKnightLesson::Saving)
		{
			if (GM->GetCombatHint() != EKnightCombatHint::None || W->IsPaused()) return End(false, TEXT("notice interrupted lethal-hit settlement"));
			if (bGroggyCheck) return End(false, TEXT("trainer died before two grounded opportunities"));
			if (bLethalGroggyCheck && (Combat->HeavyHits != 1 || Combat->LethalPoiseDamage < 1.f || Combat->Knockdowns != 0 || !Monster->IsDead()))
				return End(false, TEXT("expected the first heavy hit to cross both thresholds and begin the death sequence with zero knockdowns"));
			return CheckSettlement(*W, *Monster, *F, *P);
		}
		auto* Trainer = Monster->FindComponentByClass<UknightTutorialMonsterComponent>();
		if (Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged)) bSawRage = true;
		if (const auto Checked = CheckDefensiveHint(*W, *GM, *Pawn, *Monster); Checked.IsSet()) return Checked.GetValue();
		if (const auto Checked = CheckGroggy(*W, *GM, *Pawn, *Monster); Checked.IsSet()) return Checked.GetValue();
		if (const auto Checked = CheckBriefing(W, GM, Pawn, Monster); Checked.IsSet()) return Checked.GetValue();
		if (bDefaultAttack && bClosed) return CheckDefaultAttack(*W, *PC, *Pawn, *Trainer);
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
		if (IsDefeatCase() && Lesson == EKnightLesson::Battle && !bLethalHit && W->GetWorldSettings()->CinematicTimeDilation < .02f)
		{
			bLethalHit = true;
			LethalAt = FPlatformTime::Seconds();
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
		if (bLethalHit && BeforeDeath.Get() == W && !bSentRestart)
		{
			// Death freezes the game and opens the defeat screen; the learner chooses to restart.
			const double RealNow = FPlatformTime::Seconds();
			auto* Defeat = Widget<UknightTutorialDefeatScreen>(W);
			if (!GM->IsDefeatPending() || !Defeat)
			{
				if (RealNow - LethalAt > 8.) return End(false, TEXT("defeat screen did not open after lethal damage"));
				return true;
			}
			if (DefeatSeenAt < 0.) DefeatSeenAt = RealNow;
			if (!W->IsPaused()) return End(false, TEXT("game kept running behind the defeat screen"));
			if (RealNow - DefeatSeenAt < 1.) return true;
			if (!bDefeatShot)
			{
				bDefeatShot = true;
				FScreenshotRequest::RequestScreenshot(Out / TEXT("Defeat.png"), true, false);
				return true;
			}
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			auto* Restart = Defeat->GetWidgetFromName(TEXT("Btn_Restart"));
			auto* Lobby = Defeat->GetWidgetFromName(TEXT("Btn_Lobby"));
			if (!Restart || !Lobby) return End(false, TEXT("defeat screen is missing its buttons"));
			const FGeometry& Geometry = (bDefeatLobby ? Lobby : Restart)->GetCachedGeometry();
			UE_LOG(LogTemp, Display, TEXT("TutorialDefeat screen shown %.2fs after lethal damage; clicking %s"), DefeatSeenAt - LethalAt, bDefeatLobby ? TEXT("lobby") : TEXT("restart"));
			SlateClick(Geometry.GetAbsolutePosition() + Geometry.GetAbsoluteSize() * .5f);
			bSentRestart = true;
			return true;
		}
		if (bLethalHit)
		{
			if (BeforeDeath.Get() == W && FPlatformTime::Seconds() - DefeatSeenAt > 15.)
				return End(false, bDefeatLobby ? TEXT("lobby button did not leave the tutorial") : TEXT("restart button did not reload the tutorial"));
			if (BeforeDeath.Get() != W && !bSentSkip)
			{
				TActorIterator<APlayerStart> Start(W);
				if (Lesson != EKnightLesson::Tunnel || W->GetWorldSettings()->CinematicTimeDilation != 1.f || FindObjectFast<UPostProcessComponent>(Pawn, TEXT("TutorialGuideGrading")) != nullptr || !P->RequiresTutorial() || !Start ||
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
		// Like a real learner following the attack notice, leave the tunnel when the trainer waits outside it.
		if (Lesson == EKnightLesson::Battle && GM->IsTrainerWaitingOutside())
		{
			const FVector Local = FRotator(0, PC->GetControlRotation().Yaw, 0).UnrotateVector((Monster->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D());
			Press(knightGameplayTags::InputTag_Move, FInputActionValue(FVector2D(Local.Y, Local.X)));
		}
		if (Lesson == EKnightLesson::Battle && bClosed && !bApproachChecked && !IsDefeatCase())
			if (const auto Checked = CheckApproach(W, *Pawn, *Monster); Checked.IsSet()) return Checked.GetValue();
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
			if (!bCapturedSkillGuide && GM->GetCombatHint() != EKnightCombatHint::WeaponSkill) return true;
			if (Now < EarliestFinisher) return true;
			if (ASC->HasMatchingGameplayTag(State_Dead)) return End(false, TEXT("player died during exhaustion"));
			if (!bCapturedSkillGuide)
			{
				const auto* TrainerASC = Monster->GetAbilitySystemComponent();
				auto* Hint = Widget<UknightHUDHint>(W);
				if (TrainerASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) != 0.f ||
					TrainerASC->GetCurrentMontageSectionName() != TEXT("Loop") || !Hint || !FindPromptText(Hint, TEXT("무기 스킬")))
					return End(false, TEXT("no skill guide in living zero HP exhaust loop"));
				FScreenshotRequest::RequestScreenshot(Out / TEXT("WeaponSkillGuide.png"), true, false);
				bCapturedSkillGuide = true;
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
			if (!bSkillGuideClosed)
			{
				if (Combat->SkillActivations == 0)
				{
					if (!HeldGuideKey.IsValid() && !bSentSkillPress)
					{
						auto* Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(ASC);
						auto* Spec = Skill ? ASC->FindAbilitySpecFromClass(Skill->GetClass()) : nullptr;
						if (!Spec || !Skill->CanActivateAbility(Spec->Handle, ASC->AbilityActorInfo.Get())) return true;
						bSentSkillPress = true;
						return PressGuide(*W, *Pawn, knightWeaponSkill::InputTag_Skill);
					}
					return true;
				}
				if (GM->GetCombatHint() == EKnightCombatHint::WeaponSkill) return End(false, TEXT("committed skill did not dismiss hint"));
				bSkillGuideClosed = true;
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
		if (bCheckGuard || (!bGuardClosed && !bLethalGroggyCheck) || (HeldGuideKey.IsValid() && bGuardClosed && !bSawRoll))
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
		// Leave selection and locomotion to the real trainer during the first rage opener.
		if (bSawRage && !bSawRoll && !bGroggyCheck && !bLethalGroggyCheck)
		{
			MaxRageRange = FMath::Max(MaxRageRange, Distance);
			if (bInterruptApproach && Combat->bRageRoarEnded && Combat->AttacksAfterRage == 0 && !bInterruptedApproach)
			{
				if (auto* AI = Monster->GetController<AAIController>(); AI && AI->GetMoveStatus() == EPathFollowingStatus::Moving)
				{
					AI->StopMovement();
					bInterruptedApproach = true;
					UE_LOG(LogTemp, Display, TEXT("TutorialGuide fixture interrupted the first path request at %.0f cm"), Distance);
				}
			}
			// Keep both the takeoff and landing visible in the player's normal lock-on camera.
			// Move only during the roar and crouch; the leap chooses its own destination at the apex.
			const bool bLeapCrouch = Combat->bFirstAttackWasLeap && Monster->GetCharacterMovement()->IsMovingOnGround();
			if (bRangeCheck && (!Combat->bRageRoarEnded || bLeapCrouch) && Distance < 640.) Move(-Offset);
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
		Run->bLeave = Args.Contains(TEXT("Leave"));
		Run->bPad = Args.Contains(TEXT("Pad"));
		Run->bGuidesOnly = Args.Contains(TEXT("Guides"));
		Run->bRangeCheck = Args.Contains(TEXT("Range"));
		Run->bInterruptApproach = Args.Contains(TEXT("InterruptApproach"));
		Run->bEarly = Args.Contains(TEXT("Early"));
		Run->bAbort = Args.Contains(TEXT("Abort"));
		Run->bDeathCheck = Args.Contains(TEXT("Death"));
		Run->bDefeatLobby = Args.Contains(TEXT("DefeatLobby"));
		Run->bGuardExclusions = Args.Contains(TEXT("GuardExclusions"));
		Run->bLeaveUnguarded = Args.Contains(TEXT("GuardMiss"));
		Run->bCheckGuard = Run->bLeaveUnguarded || Args.Contains(TEXT("Guard"));
		Run->bGroggyCheck = Args.Contains(TEXT("Groggy"));
		Run->bLethalGroggyCheck = Args.Contains(TEXT("LethalGroggy"));
		Run->bRead = Args.Contains(TEXT("Read"));
		Run->bPromptSeed = Args.Contains(TEXT("PromptSeed"));
		Run->bPromptRestore = Args.Contains(TEXT("PromptRestore"));
		Run->bDefaultAttack = Args.Contains(TEXT("DefaultAttack"));
		IFileManager::Get().MakeDirectory(*Run->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT){return Run->Tick(DT);}));
	}));
}
#endif
