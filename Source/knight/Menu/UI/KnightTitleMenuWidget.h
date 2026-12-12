#pragma once

#include "CoreMinimal.h"
#include "KnightMenuWidgetBase.h"
#include "KnightTitleMenuWidget.generated.h"

class UCommonButtonBase;
class UPanelWidget;
class UKnightSaveSlotCard;
class UKnightSettingsWidget;
class UKnightMenuVideoBackgroundWidget;
class USoundBase;
class UMediaSource;
class UMaterialInterface;
class UTexture2D;
class UTextBlock;

UENUM(BlueprintType)
enum class EKnightTitlePage : uint8
{
	Home,
	SaveSelect,
	Settings
};

/** Before the menu: startup logos (first time only), then "press any key", then the menu items appear. */
enum class EKnightTitleIntroPhase : uint8
{
	StudioLogo,
	EngineLogo,
	FadeIn,
	PressKey,
	Reveal,
	Menu
};

/** C++ parent for the title root WBP. Pages are direct Switcher_Pages children. */
UCLASS()
class KNIGHT_API UKnightTitleMenuWidget : public UKnightMenuWidgetBase
{
	GENERATED_BODY()
	friend class UknightSaveSelectCheckCommandlet;

public:
	UFUNCTION(BlueprintPure, Category="Knight|Menu")
	EKnightTitlePage GetCurrentPage() const { return CurrentPage; }

	UFUNCTION(BlueprintCallable, Category="Knight|Menu")
	bool ShowPage(EKnightTitlePage NewPage);

	/** Same path as a fixed slot button; useful for UI automation. */
	void SelectFixedSlot(int32 SlotNumber);
	int32 GetSelectedSlotNumber() const { return SelectedSlotNumber; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual EKnightFlowState GetExpectedFlowState() const override { return EKnightFlowState::Title; }
	virtual bool HandleBackRequested() override;
	virtual bool ShouldAllowEscapeToChild() const override;
	virtual UWidget* GetPreferredFocusTarget() const override;
	virtual void SetTravelControlsEnabled(bool bEnabled) override;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> Panel_Home;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> Panel_SaveSelect;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> Panel_Settings;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonButtonBase> Button_StartGame;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonButtonBase> Button_SaveSelect;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UKnightSaveSlotCard> Button_Slot1;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UKnightSaveSlotCard> Button_Slot2;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UKnightSaveSlotCard> Button_Slot3;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonButtonBase> Button_Settings;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonButtonBase> Button_Quit;

	/** Startup logo screen over everything. Without it the title starts at "press any key". */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Panel_Intro;

	/** Black backdrop of Panel_Intro. It also takes the mouse clicks until the menu is shown. */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_IntroBackdrop;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_StudioLogo;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_EngineLogo;

	/** Shown where the menu will be. Without it the menu is shown right away. */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Txt_PressKey;

	/**
	 * 화면 오른쪽 아래에 빌드 버전을 표시한다 (#770). 값은 프로젝트 설정 Description의 Project Version(DefaultGame.ini ProjectVersion).
	 * Shipping이 아닌 빌드는 뒤에 빌드 종류와 실행 방식(예: "Development Packaged" / "Development Editor")을 붙여
	 * QA 캡처에서 구분되게 한다. 로고가 나오는 동안은 숨긴다.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|Title")
	bool bShowBuildVersion = true;

	/** 버전 글씨 크기(픽셀). 글꼴은 Txt_PressKey와 같은 것을 쓴다. */
	UPROPERTY(EditAnywhere, Category="Knight|Title", meta=(EditCondition="bShowBuildVersion", ClampMin=8, ClampMax=48))
	int32 BuildVersionFontSize = 14;

	/** 버전 글씨 색. 메뉴를 가리지 않게 흐리게 둔다. */
	UPROPERTY(EditAnywhere, Category="Knight|Title", meta=(EditCondition="bShowBuildVersion"))
	FLinearColor BuildVersionColor = FLinearColor(1.f, 1.f, 1.f, 0.45f);

	/** Its children appear one by one after a key press. */
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UPanelWidget> VerticalBox_Menu;

	/** Each logo: fade in, hold, fade out, then a short black gap. */
	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0.05, Units="s"))
	float LogoFadeTime = 0.6f;

	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0, Units="s"))
	float LogoHoldTime = 1.6f;

	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0, Units="s"))
	float LogoGapTime = 0.3f;

	/** Logos grow from this scale to 1 while they are on screen. */
	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0.5, ClampMax=1))
	float LogoStartScale = 0.96f;

	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0.2, Units="s"))
	float PressKeyBlinkPeriod = 2.f;

	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0.05, Units="s"))
	float PressKeyFadeOutTime = 0.25f;

	/** Each menu item slides in from the left over this time, the next one this much later. */
	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0.05, Units="s"))
	float ItemRevealTime = 0.3f;

	UPROPERTY(EditAnywhere, Category="Knight|Title Intro", meta=(ClampMin=0, Units="s"))
	float ItemRevealStagger = 0.07f;

	UPROPERTY(EditAnywhere, Category="Knight|Title Intro")
	float ItemRevealOffset = -24.f;

	/** Played when "press any key" is answered. */
	UPROPERTY(EditAnywhere, Category="Knight|Title Intro")
	TObjectPtr<USoundBase> PressKeySound;

	/** The video stays behind every title page and is disabled until a valid source is assigned. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Menu|Video Background")
	bool bUseVideoBackground = false;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Menu|Video Background", meta=(EditCondition="bUseVideoBackground"))
	TObjectPtr<UMediaSource> BackgroundMediaSource;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Menu|Video Background", meta=(EditCondition="bUseVideoBackground"))
	bool bLoopBackgroundVideo = true;

	/** Shown while opening and after an open failure; empty keeps the title's original background. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Menu|Video Background", meta=(EditCondition="bUseVideoBackground"))
	TObjectPtr<UTexture2D> FallbackBackgroundImage;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Menu|Video Background", meta=(ClampMin="0.0", ClampMax="1.0", EditCondition="bUseVideoBackground"))
	float BackgroundDimOpacity = 0.0f;

	/** UI-domain material with a VideoTexture parameter. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Menu|Video Background|Advanced", meta=(EditCondition="bUseVideoBackground"))
	TObjectPtr<UMaterialInterface> BackgroundVideoMaterial;

private:
	UFUNCTION()
	void HandleStartGameClicked();

	UFUNCTION()
	void HandleSaveSelectClicked();

	UFUNCTION()
	void HandleSlot1Clicked();

	UFUNCTION()
	void HandleSlot2Clicked();

	UFUNCTION()
	void HandleSlot3Clicked();

	UFUNCTION()
	void HandleSaveFinished(bool bSuccess);
	UFUNCTION() void HandleSlotDeleted(int32 SlotNumber, bool bSuccess);
	void RequestSlotDeletion(int32 SlotNumber);
	void HandleDeleteAnswer(bool bConfirmed);
	bool IsDeleteInputBlocked() const;
	TWeakObjectPtr<UUserWidget> DeleteModal;
	int32 DeleteSlotNumber = 0;
	bool bDeletingSlot = false;
	bool bRestoreDeleteFocus = false;
	bool bClosingTitle = false;
	double DeleteInputReadyTime = 0.0;

	UFUNCTION()
	void HandleSettingsClicked();
	UFUNCTION() void HandleSettingsClosed();

	UFUNCTION()
	void HandleQuitClicked();

	bool ApplyPage(EKnightTitlePage NewPage, bool bAllowDuringTravel);
	void RefreshSlots();
	void HandleSlotFocused(int32 SlotNumber);
	/** The slot whose file was written last, or 0 when no slot has been saved yet. */
	int32 FindLatestSlot() const;
	void OpenLobby();
	void EnsureSettingsWidget();
	void EnsureVideoBackground();
	void UpdateVideoBackground();
	/** 오른쪽 아래 빌드 버전 글씨를 코드로 만든다 (#770). 루트가 CanvasPanel이 아니거나 bShowBuildVersion이 꺼져 있으면 만들지 않는다. */
	void EnsureBuildVersionLabel();

	void EnterIntroPhase(EKnightTitleIntroPhase NewPhase);
	/** A key or click before the menu: skips the logos, or answers "press any key". */
	void AdvanceIntro();
	void TickIntro(float DeltaTime);
	void ShowLogo(UWidget* Logo, float Time) const;
	void SetMenuItemsReveal(float Time) const;
	bool IsMenuShown() const { return IntroPhase == EKnightTitleIntroPhase::Menu; }

	UPROPERTY(Transient)
	TObjectPtr<UKnightSettingsWidget> SettingsWidget;
	UPROPERTY(Transient)
	TObjectPtr<UKnightMenuVideoBackgroundWidget> VideoBackgroundWidget;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> BuildVersionText;

	EKnightTitleIntroPhase IntroPhase = EKnightTitleIntroPhase::Menu;
	float IntroPhaseTime = 0.f;
	EKnightTitlePage CurrentPage = EKnightTitlePage::Home;
	FVector2D AuthoredStatusTranslation = FVector2D::ZeroVector;
	bool bAwaitingInitialSave = false;
	int32 SelectedSlotNumber = 1;
};
