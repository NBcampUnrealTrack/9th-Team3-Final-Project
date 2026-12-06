#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Foundation/knightActivatableWidget.h"
#include "knightPauseMenu.generated.h"

class UknightButtonBase;
class USoundBase;
enum class EknightConfirmResult : uint8;

/**
 * In-raid pause menu on UI.Layer.Menu. Opened and closed with Esc through AknightHUD. Replaces the editor-only
 * WBP_FlowTestReturn overlay for players.
 *
 * Owns the pause until Resume, including while hidden for the shared settings screen.
 * Abandon asks through the confirm modal, then gives up the raid.
 *
 * Layout lives in the Widget Blueprint designer (WBP_KnightPauseMenu). Required names: Btn_Resume, Btn_Settings,
 * Btn_Abandon (UknightButtonBase). Optional: Btn_Quit. 없으면 Btn_Abandon과 같은 버튼을 바로 아래에 만들어 넣는다(#760).
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightPauseMenu : public UknightActivatableWidget
{
	GENERATED_BODY()

public:
	UknightPauseMenu(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category="Knight|Pause")
	void Resume();

	/** Whether the pause menu may open now: not once the raid has ended. */
	static bool CanOpen(const UWorld* World);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool NativeOnHandleBackAction() override;

	/** Played when Esc resumes. The buttons play their own sounds from their style. */
	UPROPERTY(EditAnywhere, Category="Knight|Pause")
	TObjectPtr<USoundBase> ResumeSound;

	UPROPERTY(EditAnywhere, Category="Knight|Pause|Motion", meta=(ClampMin=0, Units="s"))
	float IntroDuration = 0.12f;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Pause", meta=(BindWidget))
	TObjectPtr<UknightButtonBase> Btn_Resume;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Pause", meta=(BindWidget))
	TObjectPtr<UknightButtonBase> Btn_Settings;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Pause", meta=(BindWidget))
	TObjectPtr<UknightButtonBase> Btn_Abandon;

	/** 바탕화면으로 게임 종료(확인 창을 거친다). WBP에 없으면 NativeOnInitialized가 Btn_Abandon을 본떠 만든다 (#760). */
	UPROPERTY(BlueprintReadOnly, Category="Knight|Pause", meta=(BindWidgetOptional))
	TObjectPtr<UknightButtonBase> Btn_Quit;

private:
	void HandleSettingsClicked();
	void HandleSettingsClosed();
	void HandleAbandonClicked();
	void HandleAbandonAnswered(EknightConfirmResult Result);
	void RefreshAbandonLock();
	void EnsureQuitButton();
	void HandleQuitClicked();
	void HandleQuitAnswered(EknightConfirmResult Result);
	/** 저장 중이면 끝날 때까지(최대 QuitSaveWaitSeconds) 기다렸다가 종료한다. */
	bool TickQuit(float DeltaTime);
	bool TickIntro(float DeltaTime);
	void StopIntro();

	bool bPausedGame = false;
	bool bSettingsOpen = false;
	TWeakObjectPtr<UWidget> ReturnFocus;
	ESlateVisibility ContentVisibilityBeforeSettings = ESlateVisibility::Visible;
	float IntroTime = 0.f;
	FDelegateHandle SettingsClosedHandle;
	FTSTicker::FDelegateHandle IntroTicker;
	FTSTicker::FDelegateHandle QuitTicker;
	float QuitWaitTime = 0.f;
};
