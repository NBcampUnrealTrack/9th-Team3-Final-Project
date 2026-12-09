// Opt-in editor-only tests. No production random seed, reward override or user profile mutation.
#if WITH_EDITOR
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Cheats/KnightCheatSubsystem.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Item/knightItemDefinitions.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterPartComponent.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "UnrealClient.h"
#include "Screens/knightRaidResultScreen.h"
#include "System/knightGameplayTags.h"

namespace
{
struct FHardRewardsCheck
{
	TWeakObjectPtr<UGameInstance> GI;
	FString Mode, Out, Report, SaveNamespace;
	int32 Step=0, RunIndex=0, Assertions=0, Failures=0;
	int32 SocketTipStep = 0;
	double Deadline=0, Next=0;
	float NormalHP=0, NormalAttack=0, NormalSpeed=0, NormalDamage=0;
	FString NormalClassPath;
	TMap<FPrimaryAssetId,int32> BeforeItems;
	int64 BeforeMoney=0;
	FknightRaidResult LiveResult;
	FVector2D Pointer = FVector2D::ZeroVector;
	const TCHAR* NormalIds[3]={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003")};
	const TCHAR* HardIds[3]={TEXT("Quest_Janyeol_Hard"),TEXT("Quest_Janhyang_Hard"),TEXT("Quest_Heukgwan_Hard")};
	void Check(bool Pass, const FString& Label)
	{
		++Assertions; Failures+=!Pass;
		Report+=FString::Printf(TEXT("%s %s\n"),Pass?TEXT("PASS"):TEXT("FAIL"),*Label);
		UE_LOG(LogTemp,Display,TEXT("HardRewardsCheck %s %s"),Pass?TEXT("PASS"):TEXT("FAIL"),*Label);
	}
	bool Finish()
	{
		Report+=FString::Printf(TEXT("assertions=%d failures=%d\n"),Assertions,Failures);
		FFileHelper::SaveStringToFile(Report,*(Out/(Mode+TEXT(".txt"))));
		UE_LOG(LogTemp,Display,TEXT("HardRewardsCheck COMPLETE mode=%s assertions=%d failures=%d"),*Mode,Assertions,Failures);
		if (Mode == TEXT("SocketPIE")) return false;
		FPlatformMisc::RequestExit(false); return false;
	}
	FknightRaidResult Record(const UKnightQuestDefinition& Q, bool Success, EknightRaidFailReason Reason, bool Parts,
		float TargetHealthRatio = -1.f)
	{
		auto* Raid=GI->GetSubsystem<UknightRaidSubsystem>();
		auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>();
		FknightRaidResult R; R.StageId=Q.StageId; R.bSuccess=Success; R.FailReason=Reason;
		R.TargetHealthRatio = TargetHealthRatio;
		R.RunId=Raid->BeginRun(Q.StageId,Q.QuestId,Q.BossId,Q.Difficulty,Saves->GetActiveSlotId());
		if(Parts) for(const auto& P:Q.PartBreakRewards) R.BrokenParts.AddTag(P.Reward.RequiredBrokenPart);
		if(!Raid->RecordResult(R)) Check(false,TEXT("result accepted"));
		Raid->GetLastResult(R); Raid->EndRun(); return R;
	}
	bool CheckDefeatPayout(const FknightRaidResult& Result, const UKnightQuestDefinition& Quest,
		const TMap<FPrimaryAssetId, int32>& StartingItems, int64 StartingMoney, int64 ExpectedGold) const
	{
		const auto* Save = GI->GetSubsystem<UknightSaveSubsystem>()->GetSaveGame();
		if (Result.bSuccess || !Result.ClearRewardsEarned.IsEmpty() || Result.FirstBossSocketSlotsEarned != 0
			|| Result.MoneyEarned != ExpectedGold || Save->Money != StartingMoney + ExpectedGold) return false;
		TMap<FPrimaryAssetId, int32> ExpectedInventory = StartingItems;
		TMap<FPrimaryAssetId, int32> ExpectedParts;
		for (const FknightItemStack& Stack : Result.PartBreakRewardsEarned)
		{
			if (!Stack.Item || !Quest.PartBreakRewards.ContainsByPredicate([&](const auto& Entry)
			{
				return Entry.Reward.Item == Stack.Item && Result.BrokenParts.HasTagExact(Entry.Reward.RequiredBrokenPart)
					&& Stack.Count >= Entry.Reward.MinCount && Stack.Count <= Entry.Reward.MaxCount;
			})) return false;
			const FPrimaryAssetId Id = Stack.Item->GetPrimaryAssetId();
			ExpectedInventory.FindOrAdd(Id) += Stack.Count;
			ExpectedParts.FindOrAdd(Id) += Stack.Count;
		}
		if (Result.FailReason != EknightRaidFailReason::Abandoned)
		{
			for (const auto& Entry : Quest.PartBreakRewards)
				if (Entry.Reward.Chance >= 1.f && Result.BrokenParts.HasTagExact(Entry.Reward.RequiredBrokenPart)
					&& !ExpectedParts.Contains(Entry.Reward.Item->GetPrimaryAssetId())) return false;
		}
		else if (!ExpectedParts.IsEmpty()) return false;
		if (Result.Rewards.Num() != ExpectedParts.Num()) return false;
		for (const FknightItemStack& Stack : Result.Rewards)
			if (!Stack.Item || ExpectedParts.FindRef(Stack.Item->GetPrimaryAssetId()) != Stack.Count) return false;
		return ExpectedInventory.OrderIndependentCompareEqual(Save->ItemCounts);
	}
	void RewardBatch(const UKnightQuestDefinition& Q)
	{
		auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>(); auto* Save=Saves->GetSaveGame();
		auto* Raid=GI->GetSubsystem<UknightRaidSubsystem>();
		TMap<FPrimaryAssetId,int32> Draws;
		bool AllValid=true, NoDuplicate=true;
		const bool bExpectSocket = Q.Difficulty == EKnightQuestDifficulty::Hard;
		for(int32 Sample=0;Sample<100;++Sample)
		{
			const auto Before=Save->ItemCounts; const int64 Money=Save->Money;
			const FknightRaidResult R=Record(Q,true,EknightRaidFailReason::None,true);
			TMap<FPrimaryAssetId,int32> Paid;
			int32 Sockets=0;
			for(const auto& Stack:R.Rewards)
			{
				if(!Stack.Item) { AllValid=false; continue; }
				const auto Id=Stack.Item->GetPrimaryAssetId(); Paid.FindOrAdd(Id)+=Stack.Count;
				if(const auto* S=Cast<UknightSocketItemDefinition>(Stack.Item))
				{
					Sockets+=Stack.Count; Draws.FindOrAdd(Id)++;
					AllValid &= Q.HardSocketRewardPool.Contains(S) && Stack.Count==1;
				}
				AllValid &= Save->ItemCounts.FindRef(Id)==Before.FindRef(Id)+Stack.Count;
			}
			AllValid &= Sockets==(bExpectSocket?1:0) && Save->Money==Money+Q.MoneyReward;
			for(const auto& L:Q.ClearRewards)
			{
				const int32 N=Paid.FindRef(L.Item->GetPrimaryAssetId());
				AllValid &= (N==0 && L.Chance<1.f) || (N>=L.MinCount && N<=L.MaxCount);
			}
			AllValid &= R.PartBreakRewardsEarned.Num()==Q.PartBreakRewards.Num();
			for(const auto& P:Q.PartBreakRewards) AllValid &= Paid.FindRef(P.Reward.Item->GetPrimaryAssetId())==1;
			const auto PaidBefore=Save->ItemCounts; const int64 MoneyBefore=Save->Money;
			NoDuplicate &= !Raid->RecordResult(R); Raid->OnRaidResultRecorded.Broadcast(R);
			NoDuplicate &= PaidBefore.OrderIndependentCompareEqual(Save->ItemCounts) && MoneyBefore==Save->Money;
		}
		Check(AllValid,Q.QuestId.ToString()+TEXT(": 100 clears with correct difficulty-specific socket, material and part rewards"));
		Check(NoDuplicate,Q.QuestId.ToString()+TEXT(": duplicate result callbacks never pay again"));
		if(Q.Difficulty==EKnightQuestDifficulty::Hard)
		{
			Check(Draws.Num()==Q.HardSocketRewardPool.Num(),Q.QuestId.ToString()+TEXT(": every local candidate was drawn"));
			for(const auto& D:Draws) Report+=FString::Printf(TEXT("DRAW %s %s %d/100\n"),*Q.QuestId.ToString(),*D.Key.ToString(),D.Value);
		}
		for (const auto Reason : {EknightRaidFailReason::KnightDestroyed, EknightRaidFailReason::TimeUp, EknightRaidFailReason::Abandoned})
		{
			const auto Before = Save->ItemCounts;
			const int64 Money = Save->Money;
			const auto R = Record(Q, false, Reason, true, 0.75f);
			const int64 ExpectedGold = Reason == EknightRaidFailReason::Abandoned ? 0 : FMath::RoundToInt64(Q.MoneyReward / 4.0);
			Check(CheckDefeatPayout(R, Q, Before, Money, ExpectedGold),
				Q.QuestId.ToString() + TEXT(": defeat grants only eligible parts and 25% gold; abandon grants zero"));
		}
	}
	void MovePointer(FVector2D Position)
	{
		const FPointerEvent Event(0, Position, Pointer, TSet<FKey>(), FKey(), 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Event);
		Pointer = Position;
	}
	static void Press(FKey Key)
	{
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
	}
	bool CheckSortieSocketUI(UKnightQuestMenuWidget& Panel, const UKnightQuestDefinition& Quest)
	{
		UButton* Buttons[2] = {};
		bool bHasHeading = false, bHasExplanation = false;
		FString Tooltip;
		const FString Percentage = FText::AsPercent(.5f).ToString();
		Panel.WidgetTree->ForEachWidget([&](UWidget* Child)
		{
			if (const auto* Text = Cast<UTextBlock>(Child))
			{
				const FString Value = Text->GetText().ToString();
				bHasHeading |= Value == TEXT("클리어 보상 · 소켓 1개 확정");
				bHasExplanation |= Value == TEXT("두 종류 중 하나를 같은 확률로 획득");
				if (Value.EndsWith(Percentage) && Child->GetParent() && Child->GetParent()->IsA<UKnightQuestPanelFrame>()
					&& Child->GetParent()->IsVisible()) Tooltip = Value;
			}
			if (const auto* Image = Cast<UImage>(Child))
			{
				UButton* Button = nullptr;
				for (auto* Parent = Child->GetParent(); Parent && !Button; Parent = Parent->GetParent()) Button = Cast<UButton>(Parent);
				if (!Button || !Image->GetBrush().GetResourceObject()) return;
				for (int32 I = 0; I < 2; ++I)
					if (Image->GetBrush().GetResourceObject() == Quest.HardSocketRewardPool[I]->Icon.Get()) Buttons[I] = Button;
			}
		});
		const FString Prefix = Quest.QuestId.ToString() + TEXT(": ");
		auto ExpectTooltip = [&](int32 Index) { return Tooltip == Quest.HardSocketRewardPool[Index]->DisplayName.ToString() + TEXT(" · ") + Percentage; };
		auto* PC = Panel.GetOwningPlayer();
		if (SocketTipStep == 0)
		{
			Check(Buttons[0] && Buttons[1] && Buttons[0] != Buttons[1] && bHasHeading && bHasExplanation && Tooltip.IsEmpty(),
				Prefix + TEXT("initial sortie UI shows exactly the authored candidate icons and guarantee; no socket odds until inspection"));
			if (Failures) return true;
			const FGeometry& Geometry = Buttons[1]->GetCachedGeometry();
			MovePointer(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f));
		}
		else if (SocketTipStep == 1)
		{
			Check(ExpectTooltip(1), Prefix + TEXT("mouse hover shows the matching socket tooltip at 50%"));
			Press(EKeys::Gamepad_RightShoulder);
		}
		else if (SocketTipStep == 2)
		{
			Check(Buttons[0] && Buttons[0]->HasUserFocus(PC) && ExpectTooltip(0), Prefix + TEXT("pad shoulder focuses the first candidate and shows its 50% tooltip"));
			Press(EKeys::Gamepad_DPad_Right);
		}
		else if (SocketTipStep == 3)
		{
			Check(Buttons[1] && Buttons[1]->HasUserFocus(PC) && ExpectTooltip(1), Prefix + TEXT("pad navigation focuses the second candidate and shows its 50% tooltip"));
			FScreenshotRequest::RequestScreenshot(Out / (Quest.QuestId.ToString() + TEXT("-Sortie.png")), true, false);
		}
		else if (SocketTipStep == 4)
		{
			Press(EKeys::Gamepad_RightShoulder);
		}
		else
		{
			Check(Tooltip.IsEmpty() && !Panel.HasSocketRewardFocus(), Prefix + TEXT("pad exits candidate details; odds hidden again"));
			const auto* Launch = Panel.GetFocusButton();
			Check(Launch && (Launch->HasUserFocus(PC) || Launch->HasUserFocusedDescendants(PC)), Prefix + TEXT("pad focus returns to sortie button"));
			MovePointer(FVector2D::ZeroVector);
			SocketTipStep = 0;
			return true;
		}
		++SocketTipStep;
		Next = FPlatformTime::Seconds() + .25;
		return false;
	}
	bool CheckSocketPIE(UWorld& World, UKnightGameFlowSubsystem& Flow, UknightRaidSubsystem& Raid,
		UknightSaveGame& Save, const UKnightQuestCatalog& Catalog)
	{
		if (World.WorldType != EWorldType::PIE || Flow.IsTravelPending()) return true;
		const auto* Loading = GI->GetSubsystem<ULoadingScreenManager>();
		if (Loading && Loading->GetLoadingScreenDisplayStatus()) return true;
		if (RunIndex == 3)
		{
			if (Flow.GetCurrentFlowState() != EKnightFlowState::MainMenu) return true;
			if (Step == 1)
			{
				for (const TCHAR* Id : NormalIds) RewardBatch(*Catalog.FindQuest(Id));
				for (const TCHAR* Id : HardIds) RewardBatch(*Catalog.FindQuest(Id));
				Step = 2;
				return true;
			}
			return Finish();
		}
		const auto* Quest = Catalog.FindQuest(HardIds[RunIndex]);
		if (Step == 1)
		{
			if (Flow.GetCurrentFlowState() != EKnightFlowState::MainMenu)
			{
				Flow.RequestOpenMainMenu();
				return true;
			}
			TArray<UUserWidget*> Menus;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, Menus, UKnightMainMenuWidget::StaticClass(), false);
			if (Menus.IsEmpty() || !CastChecked<UKnightMainMenuWidget>(Menus[0])->SelectQuest(Quest->QuestId)) return true;
			Step = 2;
			Next = FPlatformTime::Seconds() + 2.;
			return true;
		}
		if (Step == 2)
		{
			TArray<UUserWidget*> Panels;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, Panels, UKnightQuestMenuWidget::StaticClass(), false);
			for (auto* Widget : Panels)
			{
				auto* Panel = CastChecked<UKnightQuestMenuWidget>(Widget);
				if (Panel->GetSelectedQuestId() != Quest->QuestId || Panel->IsPanelChanging()) continue;
				if (!CheckSortieSocketUI(*Panel, *Quest)) return true;
				if (Failures) return Finish();
				BeforeItems = Save.ItemCounts;
				FText Reason;
				Check(Flow.RequestStartQuest(Quest->QuestId, Reason), Quest->QuestId.ToString() + TEXT(": live PIE sortie ") + Reason.ToString());
				if (Failures) return Finish();
				Step = 3;
				return true;
			}
			return true;
		}
		auto* GameMode = World.GetAuthGameMode<AknightRaidGameMode>();
		const auto* State = World.GetGameState<AknightRaidGameState>();
		if (!GameMode || !State) return true;
		if (Step == 3)
		{
			if (State->GetRaidPhase() == EknightRaidPhase::None || GameMode->GetTargetMonsters().IsEmpty()) return true;
			FKnightQuestRunContext Context;
			Check(Raid.GetActiveQuestRunContext(Context) && Context.QuestId == Quest->QuestId && Context.Difficulty == EKnightQuestDifficulty::Hard,
				TEXT("live raid is the intended Hard quest"));
			FText Feedback;
			Check(GI->GetSubsystem<UKnightCheatSubsystem>()->ExecuteCommand(TEXT("MonsterKill"), Feedback) && Raid.GetLastResult(LiveResult)
				&& LiveResult.bSuccess && LiveResult.RunId == Context.RunId, TEXT("MonsterKill invoked the actual boss death and clear settlement"));
			if (Failures) return Finish();
			Step = 4;
			return true;
		}
		if (Step == 4)
		{
			TArray<UUserWidget*> Screens;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, Screens, UknightRaidResultScreen::StaticClass(), false);
			auto* Active = Screens.FindByPredicate([](UUserWidget* Widget) { return CastChecked<UknightRaidResultScreen>(Widget)->IsActivated(); });
			if (!Active) return true;
			const UknightSocketItemDefinition* Winner = nullptr;
			int32 SocketCount = 0;
			for (const auto& Stack : LiveResult.ClearRewardsEarned)
			{
				if (const auto* Socket = Cast<UknightSocketItemDefinition>(Stack.Item)) { Winner = Socket; SocketCount += Stack.Count; }
			}
			Check(SocketCount == 1 && Winner && Quest->HardSocketRewardPool.Contains(Winner), TEXT("one configured socket awarded by live settlement"));
			if (Failures) return Finish();
			int32 SocketRows = 0;
			bool bWinnerIcon = false;
			(*Active)->WidgetTree->ForEachWidget([&](UWidget* Child)
			{
				if (const auto* Label = Cast<UTextBlock>(Child); Label && Child->GetParent())
				{
					const FString Text = Label->GetText().ToString();
				for (const UknightSocketItemDefinition* Socket : Quest->HardSocketRewardPool)
						SocketRows += Text.StartsWith(Socket->DisplayName.ToString()) ? 1 : 0;
					if (Text == Winner->DisplayName.ToString() + TEXT(" ×1"))
						for (const auto* Sibling : Child->GetParent()->GetAllChildren())
							if (const auto* Image = Cast<UImage>(Sibling)) bWinnerIcon |= Image->GetBrush().GetResourceObject() == Winner->Icon.Get();
				}
				if (auto* Scroll = Cast<UScrollBox>(Child)) Scroll->ScrollToEnd();
			});
			Check(SocketRows == 1 && bWinnerIcon, Quest->QuestId.ToString() + TEXT(": result shows only awarded socket icon and ") + Winner->DisplayName.ToString() + TEXT(" ×1"));
			const FString Slot = TEXT("KnightProgress_Test_") + SaveNamespace + TEXT("_") + Mode;
			const auto* Disk = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, UknightSaveSubsystem::UserIndex));
			bool bExact = Disk && Disk->AppliedRaidRuns.Contains(LiveResult.RunId);
			for (const UknightSocketItemDefinition* Socket : Quest->HardSocketRewardPool)
			{
				const auto Id = Socket->GetPrimaryAssetId();
				const int32 Expected = BeforeItems.FindRef(Id) + (Socket == Winner ? 1 : 0);
				bExact &= Save.ItemCounts.FindRef(Id) == Expected && Disk && Disk->ItemCounts.FindRef(Id) == Expected;
			}
			Check(bExact, TEXT("winner increments exactly once in inventory and on disk"));
			Step = 5;
			Next = FPlatformTime::Seconds() + 1.2;
			return true;
		}
		if (Step == 5)
		{
			FScreenshotRequest::RequestScreenshot(Out / (Quest->QuestId.ToString() + TEXT(".png")), true, false);
			Step = 6;
			Next = FPlatformTime::Seconds() + .8;
			return true;
		}
		if (Failures) return Finish();
		GameMode->RequestReturnToLobby();
		++RunIndex;
		Step = 1;
		return true;
	}
	bool Tick(float)
	{
		if(FPlatformTime::Seconds()>Deadline) { Check(false,TEXT("bounded timeout")); return Finish(); }
		if(!GI.IsValid()) { Check(false,TEXT("game instance")); return Finish(); }
		auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>(); auto* Progress=GI->GetSubsystem<UknightProgressionSubsystem>();
		auto* Raid=GI->GetSubsystem<UknightRaidSubsystem>(); auto* Flow=GI->GetSubsystem<UKnightGameFlowSubsystem>();
		const auto* Catalog=UKnightQuestSettings::LoadCatalog();
		if(!Saves || !Progress || !Raid || !Flow || !Catalog) { Check(false,TEXT("dependencies")); return Finish(); }
		if(Saves->IsSaveInFlight() || FPlatformTime::Seconds()<Next) return true;
		if(Saves->IsSaveRecoveryPending()) { Check(false,TEXT("isolated save")); return Finish(); }
		if(Step==0)
		{
			FText Why; Check(Catalog->HasValidHardSocketPools(Why),TEXT("catalog local pools valid and disjoint: ")+Why.ToString());
			TSet<FPrimaryAssetId> All;
			for(int32 B=0;B<3;++B)
			{
				const auto* N=Catalog->FindQuest(NormalIds[B]); const auto* H=Catalog->FindQuest(HardIds[B]);
				if(!N || !H || !N->HasValidConfiguration(Why) || !H->HasValidConfiguration(Why))
				{ Check(false,TEXT("six valid quest assets: ")+Why.ToString()); return Finish(); }
				Check(H->bContentEnabled && H->StageId==N->StageId && H->BossDefinition==N->BossDefinition
					&& H->PrerequisiteQuestIds==TArray<FName>{N->QuestId},TEXT("hard reuses normal stage/boss and requires its own normal clear"));
				Check(N->ClearRewards.Num()==4 && H->ClearRewards.Num()==6,TEXT("normal four and hard six material rows"));
				for(const UknightSocketItemDefinition* S:H->HardSocketRewardPool) All.Add(S->GetPrimaryAssetId());
			}
			Check(All.Num()==6,TEXT("six sockets assigned exactly once"));
			if(Mode==TEXT("Restore"))
			{
				Check(Saves->DoesSlotExist(TEXT("Rewards")) && Saves->SelectSlot(TEXT("Rewards")),TEXT("reload isolated rewards slot in a new process"));
				const auto* Save=Saves->GetSaveGame(); FString Expected;
				FFileHelper::LoadFileToString(Expected,*(Out/TEXT("Expected.txt")));
				TArray<FString> Lines; Expected.ParseIntoArrayLines(Lines); bool Exact=Save && Lines.Num()==All.Num()+2;
				if(Exact)
				{
					Exact &= Save->Money==FCString::Atoi64(*Lines[0]) && Save->AppliedRaidRuns.Num()==FCString::Atoi(*Lines[1]);
					for(int32 I=2;I<Lines.Num();++I) { FString Id,Count; Lines[I].Split(TEXT("="),&Id,&Count); Exact &= Save->ItemCounts.FindRef(FPrimaryAssetId(Id))==FCString::Atoi(*Count); }
				}
				Check(Exact,TEXT("socket duplicates, money and all settlement receipts persisted exactly"));
				return Finish();
			}
			Check(!Saves->DoesSlotExist(Mode) && Saves->SelectSlot(Mode),TEXT("fresh isolated test slot"));
			if(Failures) return Finish();
			auto* Save=Saves->GetSaveGame(); Save->bHasTutorialProgressData=true; Save->TutorialProgress=EKnightTutorialProgress::Completed;
			// Fixture-only prerequisites; combat below still uses actual stage travel, part and death callbacks.
			Save->CompletedQuestIds.Add(TEXT("Quest_0001")); Save->CompletedQuestIds.Add(TEXT("Quest_0002"));
			Save->CompletedQuestIds.Add(TEXT("Quest_0003"));
			Save->StageRecords.FindOrAdd(TEXT("Stage_0001")).ClearCount=1; Save->StageRecords.FindOrAdd(TEXT("Stage_0002")).ClearCount=1;
			if (Mode == TEXT("SocketPIE")) for (const auto& Id : All) Save->ItemCounts.Add(Id, 1);
			Saves->RequestSave(); Step=1; return true;
		}
		if (Mode == TEXT("SocketPIE"))
		{
			auto* World = GI->GetWorld();
			return !World || CheckSocketPIE(*World, *Flow, *Raid, *Saves->GetSaveGame(), *Catalog);
		}
		if(Mode==TEXT("Rewards"))
		{
			if(Step<=3)
			{
				const int32 B=Step++-1; RewardBatch(*Catalog->FindQuest(NormalIds[B])); RewardBatch(*Catalog->FindQuest(HardIds[B])); return true;
			}
			if(Step==4)
			{
				auto* Save=Saves->GetSaveGame(); const auto Before=Save->ItemCounts; const auto Equipped=Save->EquippedSocketItems;
				const auto Quests=Save->CompletedQuestIds; const int64 Money=Save->Money; FText Feedback;
				Check(GI->GetSubsystem<UKnightCheatSubsystem>()->ExecuteCommand(TEXT("show me the money"),Feedback),TEXT("actual cheat command accepted"));
				bool Exact=Save->Money==Money+999999 && Save->EquippedSocketItems==Equipped && Save->CompletedQuestIds.Num()==Quests.Num();
				for(int32 B=0;B<3;++B) for(const UknightSocketItemDefinition* S:Catalog->FindQuest(HardIds[B])->HardSocketRewardPool)
					Exact &= Save->ItemCounts.FindRef(S->GetPrimaryAssetId())==Before.FindRef(S->GetPrimaryAssetId())+1;
				Check(Exact,TEXT("cheat adds one of all six, no equipment or progression change")); Step=5; return true;
			}
			const auto* Save=Saves->GetSaveGame(); FString Expected=FString::Printf(TEXT("%lld\n%d\n"),Save->Money,Save->AppliedRaidRuns.Num());
			for(int32 B=0;B<3;++B) for(const UknightSocketItemDefinition* S:Catalog->FindQuest(HardIds[B])->HardSocketRewardPool)
				Expected+=FString::Printf(TEXT("%s=%d\n"),*S->GetPrimaryAssetId().ToString(),Save->ItemCounts.FindRef(S->GetPrimaryAssetId()));
			FFileHelper::SaveStringToFile(Expected,*(Out/TEXT("Expected.txt"))); return Finish();
		}
		UWorld* World=GI->GetWorld();
		if(Step==1)
		{
			if(Flow->IsTravelPending()) return true;
			if(Flow->GetCurrentFlowState()!=EKnightFlowState::MainMenu) { Flow->RequestOpenMainMenu(); return true; }
			if(RunIndex>=9) return Finish();
			const auto* Q=Catalog->FindQuest(RunIndex%3==0?NormalIds[RunIndex/3]:HardIds[RunIndex/3]);
			FText Reason; Check(Flow->RequestStartQuest(Q->QuestId,Reason),TEXT("actual launch ")+Q->QuestId.ToString()+TEXT(" ")+Reason.ToString());
			if(Failures) return Finish(); Step=2; return true;
		}
		auto* GM=World?Cast<AknightRaidGameMode>(World->GetAuthGameMode()):nullptr;
		auto* GS=World?World->GetGameState<AknightRaidGameState>():nullptr;
		if(Step==2)
		{
			if(!GM || !GS || (GS->GetRaidPhase()!=EknightRaidPhase::Explore && GS->GetRaidPhase()!=EknightRaidPhase::Combat)) return true;
			const auto* Q=Catalog->FindQuest(RunIndex%3==0?NormalIds[RunIndex/3]:HardIds[RunIndex/3]);
			AknightMonsterCharacterBase* Boss=nullptr;
			for(const auto& M:GM->GetTargetMonsters()) if(M.IsValid() && M->GetMonsterDefinition()==Q->BossDefinition) Boss=M.Get();
			if(!Boss) { Check(false,TEXT("real stage target")); return Finish(); }
			auto* ASC=Boss->GetAbilitySystemComponent();
			const float HP=ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
			const float Attack=ASC->GetNumericAttribute(UknightCoreAttributeSet::GetAttackPowerAttribute());
			const float Speed=Boss->GetCharacterMovement()->MaxWalkSpeed;
			const float Health=ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			auto Probe=ASC->MakeOutgoingSpec(UknightGameplayEffect_Damage::StaticClass(),1,ASC->MakeEffectContext());
			Probe.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage,100.f);
			ASC->ApplyGameplayEffectSpecToSelf(*Probe.Data);
			const float Damage=Health-ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(),Health);
			const FString Stats=FString::Printf(TEXT("LIVE quest=%s map=%s HP=%.2f Attack=%.2f Speed=%.2f ProbeDamage=%.2f retry=%d"),*Q->QuestId.ToString(),*World->GetMapName(),HP,Attack,Speed,Damage,RunIndex%3);
			Report+=Stats+TEXT("\n"); UE_LOG(LogTemp,Display,TEXT("%s"),*Stats);
			if(RunIndex%3==0) { NormalHP=HP; NormalAttack=Attack; NormalSpeed=Speed; NormalDamage=Damage; NormalClassPath=Boss->GetClass()->GetPathName(); }
			else Check(FMath::IsNearlyEqual(HP,NormalHP*1.5f) && FMath::IsNearlyEqual(Attack,NormalAttack*1.5f)
				&& Speed==NormalSpeed && Boss->GetClass()->GetPathName()==NormalClassPath
				&& NormalDamage>0 && FMath::IsNearlyEqual(Damage,NormalDamage*1.5f,.02f),
				TEXT("actual hard/retry HP and damage x1.5, same class and movement speed"));
			BeforeItems=Saves->GetSaveGame()->ItemCounts; BeforeMoney=Saves->GetSaveGame()->Money;
			for(const auto& P:Q->PartBreakRewards)
			{
				const auto Tag=P.Reward.RequiredBrokenPart;
				Boss->GetPartComponent()->ApplyPartDamage(Tag,1000000,GI->GetFirstLocalPlayerController()->GetPawn());
				Boss->GetPartComponent()->ApplyPartDamage(Tag,1000000,GI->GetFirstLocalPlayerController()->GetPawn());
				Check(Boss->GetPartComponent()->IsPartBroken(Tag),TEXT("actual part damage/break event: ")+Tag.ToString());
				Check(!GM->RecordBrokenPart(Raid->GetCurrentRunId(),Q->BossId,Boss,Tag),TEXT("duplicate confirmed break rejected"));
			}
			if(RunIndex%3==1)
			{
				UGameplayEffect* LethalEffect=NewObject<UGameplayEffect>(); LethalEffect->DurationPolicy=EGameplayEffectDurationType::Instant;
				FGameplayModifierInfo& Mod=LethalEffect->Modifiers.AddDefaulted_GetRef(); Mod.Attribute=UknightCoreAttributeSet::GetDamageAttribute();
				Mod.ModifierOp=EGameplayModOp::Additive; Mod.ModifierMagnitude=FScalableFloat(10000000.f);
				ASC->ApplyGameplayEffectToSelf(LethalEffect,1,ASC->MakeEffectContext());
				Check(Boss->IsDead(),TEXT("test damage ran actual boss death -> GameMode completion path"));
			}
			else if(RunIndex%3==0) GM->AbandonRaid(); else GM->NotifyPlayerDefeated();
			Check(Raid->GetLastResult(LiveResult),TEXT("capture settlement before the menu clears last result"));
			Step=3; return true;
		}
		if(Step==3)
		{
			const FknightRaidResult& R=LiveResult;
			if(RunIndex%3==1)
			{
				if(GS && GS->IsFinishPresentationPlaying()) return true;
				int32 SocketCount=0; for(const auto& S:R.Rewards) if(Cast<UknightSocketItemDefinition>(S.Item)) SocketCount+=S.Count;
				Check(R.bSuccess && SocketCount==1 && R.PartBreakRewardsEarned.Num()==2 && R.BrokenParts.Num()==2,
					TEXT("actual death settlement: one socket, two distinct recorded part bonuses"));
				Step=5; Next=FPlatformTime::Seconds()+4; return true;
			}
			const auto* Quest = Catalog->FindQuest(RunIndex % 3 == 0 ? NormalIds[RunIndex / 3] : HardIds[RunIndex / 3]);
			const double DamageRatio = R.FailReason == EknightRaidFailReason::Abandoned || R.TargetHealthRatio < 0.f
				? 0.0 : 1.0 - static_cast<double>(R.TargetHealthRatio);
			Check(Quest && CheckDefeatPayout(R, *Quest, BeforeItems, BeforeMoney, FMath::RoundToInt64(Quest->MoneyReward * DamageRatio)),
				TEXT("actual defeat or abandonment uses the matching payout rules"));
			Step=4;
		}
		if(Step==5)
		{
			FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("HardResult_%d.png"),RunIndex/3),true,false);
			Step=6; Next=FPlatformTime::Seconds()+1; return true;
		}
		if(Step==6)
		{
			TArray<UUserWidget*> Widgets; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UknightRaidResultScreen::StaticClass(),false);
			Check(!Widgets.IsEmpty(),TEXT("actual result widget displayed"));
			for(auto* W:Widgets) W->WidgetTree->ForEachWidget([](UWidget* Child){ if(auto* Scroll=Cast<UScrollBox>(Child)) Scroll->SetScrollOffset(Scroll->GetScrollOffsetOfEnd()*.65f); });
			Step=7; Next=FPlatformTime::Seconds()+1; return true;
		}
		if(Step==7)
		{
			FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("HardResultParts_%d.png"),RunIndex/3),true,false);
			Step=4; Next=FPlatformTime::Seconds()+1; return true;
		}
		if(Step==4)
		{
			if(GM) GM->RequestReturnToLobby();
			else if(Flow->GetCurrentFlowState()!=EKnightFlowState::MainMenu && !Flow->IsTravelPending()) Flow->RequestOpenMainMenu();
			++RunIndex; Step=1; Next=FPlatformTime::Seconds()+2;
		}
		return true;
	}
};
void StartHardRewardsCheck(const TArray<FString>& Args,UWorld* World)
{
	FString Namespace,UserDir,Out;
	if(!World || Args.Num()!=1 || (Args[0]!=TEXT("Rewards") && Args[0]!=TEXT("Restore") && Args[0]!=TEXT("Combat") && Args[0]!=TEXT("SocketPIE"))
		|| !FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace) || !Namespace.StartsWith(TEXT("HardRewardsTest"))
		|| !FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir) || !UserDir.Contains(TEXT("HardRewardsTest"))
		|| !FParse::Value(FCommandLine::Get(),TEXT("HardRewardsOut="),Out))
	{ UE_LOG(LogTemp,Error,TEXT("HardRewardsCheck requires isolated HardRewardsTest namespace/UserDir and HardRewardsOut")); return; }
	if (Args[0] == TEXT("SocketPIE") && World->WorldType != EWorldType::PIE) return;
	auto Test=MakeShared<FHardRewardsCheck>(); Test->GI=World->GetGameInstance(); Test->Mode=Args[0]; Test->Out=Out; Test->SaveNamespace=Namespace;
	Test->Deadline=FPlatformTime::Seconds()+1800;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float D){return Test->Tick(D);}),.15f);
}
FAutoConsoleCommandWithWorldAndArgs HardRewardsCommand(TEXT("knight.HardRewardsCheck"),TEXT("Isolated Rewards, Restore or Combat check"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartHardRewardsCheck),ECVF_Cheat);
}
#endif
