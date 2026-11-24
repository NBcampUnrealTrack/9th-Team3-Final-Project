// Isolated standalone raid regression. Uses the real combat and ability paths, with controlled contacts.
#if WITH_EDITOR
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AIController.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "BrainComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HUD/knightHUDFrameStatus.h"
#include "HUD/knightHUDPlayerStatus.h"
#include "HUD/knightHUDRepairKit.h"
#include "Input/knightInputConfig.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Screens/knightRaidResultScreen.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"
#include "ViewModels/knightVM_PlayerStatus.h"
#include "knightCharacter.h"

struct FKnightRaidHUDFeedbackCheck
{
	TWeakObjectPtr<UGameInstance> Instance;
	TWeakObjectPtr<APawn> FirstPawn;
	FString Out, Report;
	int32 Step = 0, Assertions = 0, Failures = 0, BurstHits = 0, RepairHits = 0, RepairInputAttempts = 0;
	double Next = 0., Deadline = 0., NextWorldTime = 0., RepairInputTime = 0.;
	float FullHealth = 0.f, BeforeBurstDisplay = 0.f, LastRepairHealth = 0.f;
	int32 BeforeKits = 0;
	bool bMovedDuringBurst = false, bLastRepairHitHadTrail = false;

	bool Check(bool bPass, const TCHAR* Label)
	{
		++Assertions;
		if (!bPass) ++Failures;
		const FString Line = FString::Printf(TEXT("%s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Label);
		Report += Line + LINE_TERMINATOR;
		UE_LOG(LogTemp, Display, TEXT("RaidHUDFeedback %s"), *Line);
		return bPass;
	}

	bool Finish()
	{
		Report += FString::Printf(TEXT("Assertions=%d Failures=%d\n"), Assertions, Failures);
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false);
		return false;
	}

	void Capture(const TCHAR* Name) const { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }

	template <typename T> static T* FindWidget(UWorld* World)
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, T::StaticClass(), false);
		for (UUserWidget* Widget : Widgets)
			if (Widget->GetWorld() == World) return Cast<T>(Widget);
		return nullptr;
	}

	static EknightHitOutcome Contact(AknightMonsterCharacterBase& Boss, AknightCharacter& Pawn, float Damage, FName Bone)
	{
		FHitResult Hit(&Pawn, Pawn.GetMesh(), Pawn.GetActorLocation(), -Boss.GetActorForwardVector());
		Hit.BoneName = Bone;
		FknightMeleeHitParams Params;
		Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
		Params.BaseDamage = Damage;
		Params.MotionValue = Params.PoiseDamage = Params.HitStopDuration = 0.f;
		Params.bParryBuildsPoise = false;
		return UknightCombatLibrary::ApplyMeleeHit(&Boss, Hit, Params);
	}

	static void Input(UknightAbilitySystemComponent& ASC, FGameplayTag Tag, bool bDown)
	{
		if (bDown) ASC.AbilityInputTagPressed(Tag);
		else ASC.AbilityInputTagReleased(Tag);
		ASC.ProcessAbilityInput(0.f, false);
	}

	bool Tick()
	{
		const double Now = FPlatformTime::Seconds();
		if (!Instance.IsValid() || Now > Deadline)
		{
			Check(false, *FString::Printf(TEXT("runtime timed out at step %d"), Step));
			return Finish();
		}
		auto* GI = Instance.Get();
		auto* World = GI->GetWorld();
		auto* Flow = GI->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Saves = GI->GetSubsystem<UknightSaveSubsystem>();
		if (Now < Next || !World || !World->HasBegunPlay() || Flow->IsTravelPending() || Saves->IsSaveInFlight()
			|| FScreenshotRequest::IsScreenshotRequested()) return true;
		if (Step == 16) return Finish();
		using EFlow = EKnightFlowState;
		if (Step == 0)
		{
			if (Flow->GetCurrentFlowState() != EFlow::MainMenu) return true;
			if (!Check(!Saves->DoesSlotExist(TEXT("HUDFeedback")) && Saves->SelectSlot(TEXT("HUDFeedback")),
				TEXT("fresh isolated profile selected"))) return Finish();
			auto* Save = Saves->GetSaveGame();
			Save->bHasTutorialProgressData = true;
			Save->TutorialProgress = EKnightTutorialProgress::Completed;
			Saves->RequestSave();
			++Step;
			return true;
		}
		if (Step == 1 || Step == 14)
		{
			if (Flow->GetCurrentFlowState() != EFlow::MainMenu) return true;
			if (Step == 14)
				Check(!FindWidget<UknightHUDPlayerStatus>(World) && !FindWidget<UknightHUDRepairKit>(World)
					&& !FindWidget<UknightHUDFrameStatus>(World), TEXT("lobby has no previous combat HUD"));
			FText Reason;
			if (!Check(Flow->RequestStartQuest(KnightProgressionIds::JanyeolNormalQuest, Reason),
				TEXT("launch Janyeol Normal via actual quest flow"))) return Finish();
			++Step;
			return true;
		}

		auto* Mode = World->GetAuthGameMode<AknightRaidGameMode>();
		auto* State = World->GetGameState<AknightRaidGameState>();
		auto* PC = World->GetFirstPlayerController();
		auto* Pawn = PC ? Cast<AknightCharacter>(PC->GetPawn()) : nullptr;
		auto* Boss = Mode && !Mode->GetTargetMonsters().IsEmpty() ? Mode->GetTargetMonsters()[0].Get() : nullptr;
		auto* HUD = FindWidget<UknightHUDPlayerStatus>(World);
		auto* Kit = FindWidget<UknightHUDRepairKit>(World);
		auto* Frame = FindWidget<UknightHUDFrameStatus>(World);
		auto* ASC = Pawn ? Cast<UknightAbilitySystemComponent>(Pawn->GetAbilitySystemComponent()) : nullptr;
		if (!Mode || !State || !HUD || !Kit || !Frame || !ASC) return true;
		const auto Health = UknightCoreAttributeSet::GetHealthAttribute();
		const auto Kits = UknightAttributeSet::GetRepairKitCountAttribute();
		const float CurrentHealth = ASC->GetNumericAttribute(Health);
		const bool bTextMatches = HUD->Txt_Health
			&& HUD->Txt_Health->GetText().EqualTo(FText::AsNumber(FMath::CeilToInt(CurrentHealth)));
		if (Step == 2 || Step == 15)
		{
			if (!Boss || Mode->IsBossEncounterPending() || Mode->IsBossEntranceBlocking()
				|| State->GetRaidPhase() == EknightRaidPhase::Deploy) return true;
			FullHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
			Check(bTextMatches && FMath::IsNearlyEqual(HUD->DisplayedHealth, CurrentHealth / FullHealth)
				&& HUD->GhostPercent == HUD->DisplayedHealth && HUD->RecoveryTimeLeft == 0.f
				&& !Frame->HitTicker.IsValid() && Kit->FlashTimeLeft == 0.f
				&& Frame->ViewModel.IsValid() && Frame->ViewModel->GetBrokenParts() == 0,
				TEXT("initial player HUD matches current pawn with no old damage, guard or repair effects"));
			if (Step == 15)
			{
				Check(FirstPawn.Get() != Pawn, TEXT("retry spawned a new player pawn"));
				Capture(TEXT("08_Retry.png"));
				++Step;
				return true;
			}
			FirstPawn = Pawn;
			if (auto* AI = Cast<AAIController>(Boss->GetController()))
			{
				if (auto* Brain = AI->GetBrainComponent()) Brain->PauseLogic(TEXT("Isolated HUD test contacts"));
				AI->StopMovement();
			}
			const FRotator Facing = (Boss->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D().Rotation();
			PC->SetControlRotation(FRotator(-4.f, Facing.Yaw, 0.f));
			Pawn->SetActorRotation(Facing);
			++Step;
			Next = Now + .35;
			return true;
		}
		if (Step == 13)
		{
			const auto* Result = FindWidget<UknightRaidResultScreen>(World);
			if (State->GetRaidPhase() != EknightRaidPhase::Failed || !Result || !Result->IsActivated()) return true;
			++Step;
			Mode->RequestReturnToLobby();
			return true;
		}
		if (!Boss || World->GetTimeSeconds() < NextWorldTime) return true;

		constexpr int32 Arms = static_cast<int32>(EknightBodyPart::Arms);
		constexpr int32 Legs = static_cast<int32>(EknightBodyPart::Legs);
		const auto MatchesHealth = [ASC, HUD, Health, this]()
		{
			const float Actual = ASC->GetNumericAttribute(Health);
			return FMath::IsNearlyEqual(HUD->HealthPercent, Actual / FullHealth)
				&& HUD->Txt_Health->GetText().EqualTo(FText::AsNumber(FMath::CeilToInt(Actual)));
		};
		switch (Step)
		{
		case 3:
		case 5:
			Input(*ASC, knightGameplayTags::InputTag_Guard, true);
			if (!Check(ASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding)
				&& ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying), TEXT("actual guard ability raised"))) return Finish();
			if (Step == 3) break;
			Check(Contact(*Boss, *Pawn, 3.f, TEXT("spine_03")) == EknightHitOutcome::Parried
				&& Kit->bPerfectFlash && Kit->FlashTimeLeft > .4f,
				TEXT("perfect guard starts strong feedback at its outcome"));
			Input(*ASC, knightGameplayTags::InputTag_Guard, false);
			Capture(TEXT("02_PerfectGuard.png"));
			break;
		case 4:
			if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying)) return true;
			Check(Contact(*Boss, *Pawn, 3.f, TEXT("spine_03")) == EknightHitOutcome::Guarded
				&& !Kit->bPerfectFlash && Kit->FlashTimeLeft > 0.f && Kit->FlashTimeLeft < .3f,
				TEXT("normal guard starts only the short, subdued feedback"));
			Input(*ASC, knightGameplayTags::InputTag_Guard, false);
			NextWorldTime = World->GetTimeSeconds() + .60;
			Capture(TEXT("01_Guard.png"));
			break;
		case 6:
		{
			if (Kit->FlashTicker.IsValid() || Frame->HitTicker.IsValid()) return true;
			const float Start = HUD->DisplayedHealth;
			const auto Outcome = Contact(*Boss, *Pawn, FullHealth * .36f, TEXT("lowerarm_l"));
			Check(Outcome == EknightHitOutcome::Hit && MatchesHealth() && HUD->HealthPercent < Start
				&& HUD->DisplayedHealth == Start && HUD->GhostPercent >= Start,
				TEXT("large hit updates actual health text before the main bar moves"));
			Check(Frame->PartFlashLeft[Arms] > 0.f && Frame->PartFlashLeft[Legs] == 0.f
				&& Frame->PartFlashLeft[0] == 0.f && Frame->PartFlashLeft[1] == 0.f
				&& Frame->ViewModel->IsPartBroken(EknightBodyPart::Arms), TEXT("only impacted arms flash and actual break is recorded"));
			Capture(TEXT("03_LargeHit.png"));
			break;
		}
		case 7:
			if (HUD->DisplayedHealth != HUD->HealthPercent || Frame->HitTicker.IsValid()) return true;
			Check(HUD->DamageElapsed >= .20f && HUD->DamageElapsed <= .25f, TEXT("main bar reaches actual health in about 0.20 seconds"));
			Check(Frame->Img_PartArms->GetColorAndOpacity().Equals(Frame->BrokenColor),
				TEXT("broken arms remain red after the hit flash"));
			Capture(TEXT("04_BrokenArms.png"));
			break;
		case 8:
		{
			const float Start = HUD->DisplayedHealth;
			if (BurstHits > 0) bMovedDuringBurst |= Start < BeforeBurstDisplay;
			BeforeBurstDisplay = Start;
			const float Damage = FMath::Min(FullHealth * .105f, FMath::Max(1.f, CurrentHealth - FullHealth * .22f));
			Check(Contact(*Boss, *Pawn, Damage, TEXT("calf_l")) == EknightHitOutcome::Hit
				&& MatchesHealth() && HUD->DisplayedHealth == Start, TEXT("burst retargets from the currently displayed fill"));
			if (++BurstHits < 4 || (HUD->HealthPercent > .30f && BurstHits < 7)) { Next = Now + .045; return true; }
			Report += FString::Printf(TEXT("Burst %d hits actual %.3f displayed %.3f ghost %.3f\n"),
				BurstHits, HUD->HealthPercent, HUD->DisplayedHealth, HUD->GhostPercent);
			Check(bMovedDuringBurst && HUD->GhostPercent >= HUD->DisplayedHealth && HUD->bLowHealth
				&& Frame->PartFlashLeft[Legs] > 0.f, TEXT("bar keeps moving through the burst; low-health frame and hit leg are active"));
			Capture(TEXT("05_BurstLowHealth.png"));
			break;
		}
		case 9:
			if (!ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing))
			{
				const double WorldTime = World->GetTimeSeconds();
				if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact) || WorldTime - RepairInputTime < .30) return true;
				if (RepairInputAttempts == 3)
				{
					FGameplayTagContainer BlockingState;
					ASC->GetOwnedGameplayTags(BlockingState);
					Check(false, *FString::Printf(TEXT("repair input failed, tags=%s HP=%.2f kits=%.0f"),
						*BlockingState.ToStringSimple(), CurrentHealth, ASC->GetNumericAttribute(Kits)));
					return Finish();
				}
				BeforeKits = FMath::RoundToInt(ASC->GetNumericAttribute(Kits));
				LastRepairHealth = CurrentHealth;
				auto* InputSubsystem = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
				const auto* Config = Pawn->GetKnightInputConfig();
				const auto* Action = Config ? Config->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Item_Use, false) : nullptr;
				if (!Check(InputSubsystem && Action, TEXT("repair uses the live input action"))) return Finish();
				InputSubsystem->InjectInputForAction(Action, FInputActionValue(true), {}, {});
				RepairInputTime = WorldTime;
				++RepairInputAttempts;
				return true;
			}
			if (!Check(ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing) && BeforeKits > 0
				&& FMath::RoundToInt(ASC->GetNumericAttribute(Kits)) == BeforeKits - 1
				&& Kit->Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(BeforeKits - 1)),
				TEXT("real repair ability immediately deducts and displays one kit"))) return Finish();
			break;
		case 10:
			if (CurrentHealth > LastRepairHealth)
			{
				Check(RepairHits >= 2 && bLastRepairHitHadTrail && MatchesHealth() && HUD->RecoveryTimeLeft > 0.f
					&& HUD->GhostPercent == HUD->HealthPercent && HUD->DisplayedHealth == HUD->HealthPercent
					&& HUD->GhostHoldLeft == 0.f && HUD->RecoveryStartHealth < HUD->DisplayedHealth,
					TEXT("real repair amid hits clears damage trail and highlights exactly the recovered interval"));
				Report += FString::Printf(TEXT("Repair %.2f -> %.2f HP, kits %d -> %d\n"), LastRepairHealth,
					CurrentHealth, BeforeKits, FMath::RoundToInt(ASC->GetNumericAttribute(Kits)));
				Capture(TEXT("06_Repair.png"));
				break;
			}
			if (!ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing))
			{
				Check(false, TEXT("repair ability ended without restoring health"));
				return Finish();
			}
			Contact(*Boss, *Pawn, CurrentHealth * .025f, TEXT("spine_03"));
			++RepairHits;
			LastRepairHealth = ASC->GetNumericAttribute(Health);
			bLastRepairHitHadTrail = HUD->GhostPercent > HUD->HealthPercent;
			NextWorldTime = World->GetTimeSeconds() + .08;
			return true;
		case 11:
			if (HUD->RecoveryTimeLeft > 0.f) return true;
			Check(Kit->Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(BeforeKits - 1))
				&& HUD->GhostPercent == HUD->DisplayedHealth, TEXT("repair tint fades and committed kit count remains"));
			Check(Contact(*Boss, *Pawn, FullHealth * 10.f, TEXT("spine_03")) == EknightHitOutcome::Hit
				&& ASC->GetNumericAttribute(Health) == 0.f && MatchesHealth()
				&& HUD->DisplayedHealth == 0.f && HUD->GhostPercent == 0.f && HUD->RecoveryTimeLeft == 0.f,
				TEXT("actual lethal hit resets player health presentation"));
			break;
		case 12:
		{
			const auto* Result = FindWidget<UknightRaidResultScreen>(World);
			if (State->GetRaidPhase() != EknightRaidPhase::Failed || !Result || !Result->IsActivated()) return true;
			Capture(TEXT("07_Defeat.png"));
			break;
		}
		}
		++Step;
		return true;
	}
};

static FAutoConsoleCommandWithWorldAndArgs PlayerHUDFeedbackCommand(
	TEXT("knight.RaidHUDFeedbackCheck"), TEXT("Runs player HUD feedback checks in an isolated RaidHUDFeedback profile."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Namespace;
		if (!World || Args.Num() != 1 || !FPaths::ProjectSavedDir().Contains(TEXT("RaidHUDFeedback"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace)
			|| !Namespace.StartsWith(TEXT("RaidHUDFeedback"))) return;
		auto Run = MakeShared<FKnightRaidHUDFeedbackCheck>();
		Run->Instance = World->GetGameInstance();
		Run->Out = Args[0];
		Run->Deadline = FPlatformTime::Seconds() + 270.;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float) { return Run->Tick(); }));
	}));
#endif
