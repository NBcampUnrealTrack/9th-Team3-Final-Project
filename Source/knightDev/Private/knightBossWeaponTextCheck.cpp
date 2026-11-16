// Opt-in text-only asset regression using a COPY of an existing profile and real maintenance widgets.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightItemDefinitions.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightProgressionSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"

namespace KnightBossWeaponTextCheck
{
struct FRun
{
	TWeakObjectPtr<UGameInstance> GI;
	TStrongObjectPtr<UknightSaveGame> Before;
	TArray<TStrongObjectPtr<UknightWeaponItemDefinition>> Weapons;
	TArray<FString> Names{TEXT("염혼"),TEXT("공명"),TEXT("몰락")};
	struct FStep { FString Name; TFunction<bool()> Fn; };
	TArray<FStep> Steps;
	FString Out,Report;
	int32 Step=0,Checks=0,Failures=0;
	double Next=0,Deadline=0,MenuReady=0;
	UWorld* World() const { return GI->GetWorld(); }
	UknightSaveSubsystem* Saves() const { return GI->GetSubsystem<UknightSaveSubsystem>(); }
	UKnightMainMenuWidget* Menu() const
	{
		TArray<UUserWidget*> All;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),All,UKnightMainMenuWidget::StaticClass(),false);
		for(auto* W:All)if(W->IsInViewport())return Cast<UKnightMainMenuWidget>(W);return nullptr;
	}
	UKnightMaintenanceWidget* UI() const
	{
		TArray<UUserWidget*> All;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),All,UKnightMaintenanceWidget::StaticClass(),false);
		for(auto* W:All)if(W->IsVisible())return Cast<UKnightMaintenanceWidget>(W);return nullptr;
	}
	void Check(bool OK,const TCHAR* Label)
	{
		++Checks;Failures+=!OK;Report+=FString::Printf(TEXT("%s %s\n"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
		UE_LOG(LogTemp,Display,TEXT("BossWeaponTextCheck %s %s"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
	}
	void Wait(const TCHAR* Name,TFunction<bool()> Fn){Steps.Add({Name,MoveTemp(Fn)});}
	void Do(const TCHAR* Name,TFunction<void()> Fn){Wait(Name,[Fn=MoveTemp(Fn)](){Fn();return true;});}
	void Invoke(UWidget* W)
	{
		auto* B=Cast<UCommonButtonBase>(W);Check(B!=nullptr,TEXT("existing UI action exists"));if(B)B->OnClicked().Broadcast();
	}
	FString Text(UUserWidget* W,const TCHAR* Field) const
	{
		const auto* T=W?Cast<UTextBlock>(W->GetWidgetFromName(Field)):nullptr;return T?T->GetText().ToString():FString();
	}
	UKnightMaintenanceEntryWidget* Row(int32 Index, const TCHAR* ListName=TEXT("List_Items")) const
	{
		const auto* List=UI()?Cast<UPanelWidget>(UI()->GetWidgetFromName(ListName)):nullptr;
		if(List)for(auto* C:List->GetAllChildren())if(auto* R=Cast<UKnightMaintenanceEntryWidget>(C);R&&R->GetPart()==Weapons[Index].Get())return R;
		return nullptr;
	}
	void Preserved()
	{
		const auto* D=Saves()->GetSaveGame();Check(D&&Before.IsValid(),TEXT("existing profile copy loads"));if(!D||!Before.IsValid())return;
		Check(D->ItemCounts.OrderIndependentCompareEqual(Before->ItemCounts),TEXT("all owned item IDs and quantities unchanged"));
		Check(D->EquippedItems.OrderIndependentCompareEqual(Before->EquippedItems),TEXT("equipped slot-to-item IDs unchanged"));
		Check(D->ItemUpgradeLevels.OrderIndependentCompareEqual(Before->ItemUpgradeLevels)
			&&D->WeaponUpgradeFailures.OrderIndependentCompareEqual(Before->WeaponUpgradeFailures)
			&&D->WeaponUpgradeBonusPoints.OrderIndependentCompareEqual(Before->WeaponUpgradeBonusPoints),TEXT("upgrade levels and failure compensation unchanged"));
		Check(D->Money==Before->Money&&D->EquippedSocketItems==Before->EquippedSocketItems,TEXT("currency and socket equipment unchanged"));
		for(int32 I=0;I<Weapons.Num();++I)
		{
			const auto ID=Weapons[I]->GetPrimaryAssetId();Check(D->ItemCounts.FindRef(ID)==Before->ItemCounts.FindRef(ID),TEXT("boss weapon ownership resolves with unchanged ID and quantity"));
			UE_LOG(LogTemp,Display,TEXT("BossWeaponTextCheck item=%s name=%s count=%d level=%d"),*ID.ToString(),*Weapons[I]->DisplayName.ToString(),D->ItemCounts.FindRef(ID),D->ItemUpgradeLevels.FindRef(ID));
		}
	}
	void Shot(const FString& Name){Do(TEXT("render capture"),[this,Name](){FScreenshotRequest::RequestScreenshot(Out/(Name+TEXT(".png")),true,false);});}
	void Build()
	{
		Do(TEXT("load unchanged existing profile bytes"),[this](){
			TArray<uint8> Bytes;Check(FFileHelper::LoadFileToArray(Bytes,*(Out/TEXT("ExistingProfile.sav"))),TEXT("read isolated original save copy"));
			Before.Reset(Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
			for(const TCHAR* Boss:{TEXT("Janyeol"),TEXT("Janhyang"),TEXT("Heukgwan")})
			{
				const FString Path=FString::Printf(TEXT("/Game/Knight/Data/Equipment/%s/DA_Equipment_%s_Weapon"),Boss,Boss);
				Weapons.Emplace(LoadObject<UknightWeaponItemDefinition>(nullptr,*Path));
			}
			Check(Saves()->DoesSlotExist(TEXT("Default"))&&Saves()->SelectFixedSlot(1),TEXT("load pre-existing copied slot without creating a new profile"));Preserved();
		});
		Wait(TEXT("save reader ready"),[this](){return !Saves()->IsSaveInFlight();});
		Do(TEXT("supply missing weapons in isolated fixture only"),[this](){
			// The original copied profile has already passed the full identity comparison.
			// Add only absent weapons to this test namespace to cover all three owned UI rows.
			for(const auto& Weapon:Weapons)
			{
				const auto ID=Weapon->GetPrimaryAssetId();
				if(Saves()->GetSaveGame()->ItemCounts.FindRef(ID)>0)continue;
				GI->GetSubsystem<UknightProgressionSubsystem>()->AddItem(Weapon.Get(),1);
				Before->ItemCounts.Add(ID,1);
				Report+=TEXT("FIXTURE added missing weapon to isolated profile only: ")+ID.ToString()+TEXT("\n");
				Check(Saves()->GetSaveGame()->ItemCounts.FindRef(ID)==1,TEXT("missing weapon available for UI coverage in test namespace"));
			}
		});
		Wait(TEXT("isolated fixture save ready"),[this](){return !Saves()->IsSaveInFlight();});
		Do(TEXT("existing lobby navigation"),[this](){Check(GI->GetSubsystem<UKnightGameFlowSubsystem>()->RequestOpenMainMenu(),TEXT("lobby accepts existing profile"));});
		Wait(TEXT("lobby and loading finished"),[this](){
			if(!Menu()||GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus()){MenuReady=0;return false;}
			if(MenuReady==0)MenuReady=FPlatformTime::Seconds();return FPlatformTime::Seconds()-MenuReady>2.5;
		});
		Do(TEXT("existing maintenance submenu"),[this](){Check(Menu()->ShowPage(EKnightMainMenuPage::Maintenance),TEXT("maintenance accepts copied progression"));});
		Do(TEXT("existing crafting route"),[this](){Invoke(Menu()->GetWidgetFromName(TEXT("MaintenanceChoiceCrafting")));});
		Wait(TEXT("crafting entrance complete"),[this](){return UI()&&!UI()->IsTransitionActive();});
		Do(TEXT("weapon recipe category"),[this](){Invoke(UI()->GetWidgetFromName(TEXT("Btn_SlotWeapon")));});
		for(int32 I=0;I<3;++I)
		{
			Do(TEXT("select actual weapon recipe"),[this,I](){Invoke(Row(I));});
			Do(TEXT("recipe name and detail"),[this,I](){Check(Text(Row(I),TEXT("Txt_Name"))==Names[I],TEXT("real crafting row uses new display name"));Check(Text(UI(),TEXT("Txt_PartName"))==Names[I],TEXT("crafting detail uses new display name"));});
			Shot(FString::Printf(TEXT("Craft_%d"),I+1));
		}
		Do(TEXT("equipment tab"),[this](){Invoke(UI()->GetWidgetFromName(TEXT("Btn_Weapon")));});
		Do(TEXT("select equipped weapon slot"),[this](){auto* L=Cast<UPanelWidget>(UI()->GetWidgetFromName(TEXT("List_Items")));Invoke(L&&L->GetChildrenCount()?L->GetChildAt(0):nullptr);});
		Do(TEXT("equipped label identity"),[this](){Preserved();
			for(int32 I=0;I<3;++I)if(Saves()->GetSaveGame()->EquippedItems.FindKey(Weapons[I]->GetPrimaryAssetId()))
				Check(Text(UI(),TEXT("Txt_PartName"))==Names[I],TEXT("equipped weapon detail retains identity and shows new name"));
		});Shot(TEXT("Equipment_Equipped"));
		Do(TEXT("existing replacement picker"),[this](){Invoke(UI()->GetWidgetFromName(TEXT("EquipmentNearbyReplace")));});
		Do(TEXT("owned equipment picker labels"),[this](){
			const auto* L=Cast<UPanelWidget>(UI()->GetWidgetFromName(TEXT("RuntimeEquipmentPickerList")));FString Labels;
			if(L)for(auto* C:L->GetAllChildren())Labels+=Text(Cast<UUserWidget>(C),TEXT("Txt_Label"))+TEXT("\n");
			for(const auto& Name:Names)Check(Labels.Contains(Name),TEXT("owned equipment list uses new name"));
		});Shot(TEXT("Equipment_OwnedList"));
		Do(TEXT("cancel inspection only"),[this](){UI()->HandleBack();Preserved();Check(UI()->Open(EKnightMaintenanceDestination::Enhancement),TEXT("existing enhancement screen opens without an attempt"));});
		Wait(TEXT("enhancement ready"),[this](){return UI()&&!UI()->IsTransitionActive();});
		for(int32 I=0;I<3;++I)
		{
			Do(TEXT("select owned enhancement target"),[this,I](){Check(UI()->OpenEnhancementWeapon(Weapons[I]->GetPrimaryAssetId()),TEXT("existing enhancement accepts exact saved weapon ID"));});
			Do(TEXT("enhancement labels"),[this,I](){Check(Text(Row(I,TEXT("EnhancementOwnedWeapons")),TEXT("Txt_Name"))==Names[I],TEXT("enhancement weapon row uses new name"));Check(Text(UI(),TEXT("EnhancementWeaponName"))==Names[I],TEXT("central enhancement title uses new name"));});
			Shot(FString::Printf(TEXT("Enhancement_%d"),I+1));
		}
		Do(TEXT("inspection did not mutate inventory"),[this](){Preserved();UI()->Close();});
	}
	bool Tick(float)
	{
		const double Now=FPlatformTime::Seconds();
		if(!GI.IsValid()||Now>Deadline){Check(false,TEXT("runtime step timeout"));Finish();return false;}
		if(Now<Next||FScreenshotRequest::IsScreenshotRequested())return true;
		if(Step==Steps.Num()){Finish();return false;}
		if(Steps[Step].Fn()){UE_LOG(LogTemp,Display,TEXT("BossWeaponTextCheck STEP %d %s"),Step,*Steps[Step].Name);++Step;Next=Now+1.;Deadline=Now+180.;}
		return true;
	}
	void Finish(){Report+=FString::Printf(TEXT("TOTAL checks=%d failures=%d step=%d/%d\n"),Checks,Failures,Step,Steps.Num());FFileHelper::SaveStringToFile(Report,*(Out/TEXT("Results.txt")));UE_LOG(LogTemp,Display,TEXT("BossWeaponTextCheck COMPLETE checks=%d failures=%d"),Checks,Failures);FPlatformMisc::RequestExit(false);}
};
static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("knight.UI.CheckBossWeaponText"),TEXT("BossWeaponTextTest isolated UserDir and namespace only; output folder must contain ExistingProfile.sav."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World){
		FString UserDir,NS;if(!World||Args.Num()!=1||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir)||!UserDir.Contains(TEXT("BossWeaponTextTest"))
			||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),NS)||!NS.StartsWith(TEXT("BossWeaponTextTest")))return;
		auto Run=MakeShared<FRun>();Run->GI=World->GetGameInstance();Run->Out=Args[0];Run->Next=FPlatformTime::Seconds()+5;Run->Deadline=FPlatformTime::Seconds()+240;Run->Build();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Delta){return Run->Tick(Delta);}));
	}));
}
#endif
