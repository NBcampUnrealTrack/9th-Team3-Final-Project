#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Foundation/knightActivatableWidget.h"
#include "Raid/knightRaidTypes.h"
#include "knightRaidResultScreen.generated.h"

class UCommonTextBlock;
class UCommonTextStyle;
class UImage;
class UknightButtonBase;
class UknightHUDFinishBanner;
class UPanelWidget;
class USoundBase;
class UTextBlock;
class UWidget;

/**
 * Raid result on UI.Layer.Menu, opened by AknightHUD when the raid phase turns Success or Failed.
 *
 * Shows the report: clear time, best time, broken parts (or the fail reason), rewards, and a countdown to the automatic
 * return. Btn_Return first completes an in-progress reveal. The countdown mirrors the GameMode's return delay
 * (UknightRaidDefinition::SuccessReturnDelay / FailureReturnDelay); the GameMode still owns the travel.
 *
 * AknightHUD의 판독 창이 제목으로 올라온 뒤 시간과 보상을 순서대로 표시한다. 첫 확인 입력은 진행 중인 연출을 끝낸다.
 *
 * Reads the result from UknightRaidSubsystem::GetLastResult without clearing it; the main menu clears it.
 *
 * Layout lives in the Widget Blueprint designer (WBP_KnightRaidResult). Required: Btn_Return (UknightButtonBase).
 * Optional: Img_Dim, Report, Img_ReportAccent, Txt_StageName, Txt_ClearTimeLabel, Txt_ClearTime, Txt_BestTime, Txt_NewRecord, Row_BrokenParts, Txt_BrokenParts,
 * Row_FailReason, Txt_FailReason, Box_Rewards, Txt_NoRewards, Txt_Countdown.
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightRaidResultScreen : public UknightActivatableWidget
{
	GENERATED_BODY()

public:
	UknightRaidResultScreen(const FObjectInitializer& ObjectInitializer);

	/** Fills the screen from a result. Called on activation with the last recorded result; public for tests. */
	void ShowResult(const FknightRaidResult& Result);
	void SetFinishBanner(UknightHUDFinishBanner* Banner);

	/** 귀환 타이머가 열리기 전부터 돌았을 때(실패 판독 창을 먼저 보여 준 경우) 카운트다운을 그 시각(월드 초)에 맞춘다. */
	void SetReturnStartTime(double WorldSeconds);

	/** "mm:ss.cc". */
	static FText FormatRaidTime(float Seconds);

	static FText GetFailReasonText(EknightRaidFailReason Reason);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	UPROPERTY(EditAnywhere, Category="Knight|Result")
	TObjectPtr<USoundBase> SuccessSound;

	UPROPERTY(EditAnywhere, Category="Knight|Result")
	TObjectPtr<USoundBase> FailureSound;

	/** 홀로그램 선과 시간 숫자 색. 판독 창과 같은 정보 색(하늘색), 실패는 빨강. */
	UPROPERTY(EditAnywhere, Category="Knight|Result")
	FLinearColor SuccessColor = FLinearColor(FColor(0x7F, 0xE3, 0xFF));

	UPROPERTY(EditAnywhere, Category="Knight|Result")
	FLinearColor FailureColor = FLinearColor(FColor(0xE5, 0x48, 0x4D));

	/** Text style of the reward rows created at runtime. */
	UPROPERTY(EditAnywhere, Category="Knight|Result")
	TSubclassOf<UCommonTextStyle> RewardTextStyle;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidget))
	TObjectPtr<UknightButtonBase> Btn_Return;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_Dim;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Report;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_ReportAccent;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_StageName;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> Txt_ClearTimeLabel;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_ClearTime;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_BestTime;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_NewRecord;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Row_BrokenParts;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_BrokenParts;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Row_FailReason;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_FailReason;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UPanelWidget> Box_Rewards;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_NoRewards;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Result", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> Txt_Countdown;

private:
	void HandleReturnPressed();
	void HandleReturnClicked();
	void ConfirmResult();
	FText GetStageName(const FknightRaidResult& Result) const;
	void FillRewards(const FknightRaidResult& Result);
	bool TickMotion(float DeltaTime);
	void StopTicker();
	void ApplyReveal(float Elapsed);
	void FinishReveal();
	void RefreshCountdown();

	TWeakObjectPtr<UknightHUDFinishBanner> FinishBanner;
	bool bSuccess = false;
	bool bRevealFinished = false;
	bool bRevealSkippedByButtonPress = false;
	bool bReturnRequested = false;
	double RevealStartTime = 0.0;
	float RevealTime = 0.f;
	/** World time of activation and the GameMode's return delay; the countdown follows world time like the GameMode timer. */
	double StartWorldTime = 0.0;
	float ReturnDelay = -1.f;
	int32 ShownCountdown = -1;
	FTSTicker::FDelegateHandle Ticker;
};
