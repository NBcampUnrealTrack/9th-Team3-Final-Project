#include "SKnightCombatHaptics.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Modules/ModuleManager.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"

namespace
{
	const FName TabName(TEXT("KnightCombatHaptics"));
}

class FKnightCombatHapticsEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (IsRunningCommandlet())
		{
			return;
		}
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateRaw(this, &ThisClass::SpawnTab))
			.SetDisplayName(NSLOCTEXT("KnightCombatHaptics", "Title", "전투 진동"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &ThisClass::RegisterMenu));
	}

	virtual void ShutdownModule() override
	{
		if (IsRunningCommandlet())
		{
			return;
		}
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			if (TSharedPtr<SDockTab> Tab = OpenTab.Pin())
			{
				if (TSharedPtr<SKnightCombatHaptics> Editor = OpenEditor.Pin())
				{
					Editor->StopPreview();
				}
				Tab->SetCanCloseTab(SDockTab::FCanCloseTab());
				Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback());
				Tab->SetContent(SNullWidget::NullWidget);
				Tab->RequestCloseTab();
			}
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
		}
	}

private:
	using ThisClass = FKnightCombatHapticsEditorModule;

	void RegisterMenu()
	{
		FToolMenuOwnerScoped Owner(this);
		UToolMenu* Tools = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
		FToolMenuSection& Section = Tools->FindOrAddSection("Knight", FText::FromString(TEXT("Knight")));
		Section.AddMenuEntry("OpenKnightCombatHaptics", NSLOCTEXT("KnightCombatHaptics", "Title", "전투 진동"),
			NSLOCTEXT("KnightCombatHaptics", "MenuTip", "공격과 방어 진동을 비교하고 연결된 패드로 재생합니다."),
			FSlateIcon(), FToolMenuExecuteAction::CreateLambda([](const FToolMenuContext&) { FGlobalTabmanager::Get()->TryInvokeTab(TabName); }));
	}

	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
	{
		TSharedRef<SKnightCombatHaptics> Editor = SNew(SKnightCombatHaptics);
		TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)[Editor];
		Editor->AttachTab(Tab);
		OpenEditor = Editor;
		OpenTab = Tab;
		return Tab;
	}

	TWeakPtr<SKnightCombatHaptics> OpenEditor;
	TWeakPtr<SDockTab> OpenTab;
};

IMPLEMENT_MODULE(FKnightCombatHapticsEditorModule, KnightCombatHapticsEditor)
