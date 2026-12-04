#pragma once

#include "CommonActivatableWidget.h"
#include "KnightTutorialLessonPopup.generated.h"

UENUM(BlueprintType)
enum class EKnightTutorialNotice : uint8 { Briefing, Guard, Groggy, WeaponSkill };

class UButton;
class UFont;
class UImage;
class UTextBlock;
class UknightTutorialBindings;

/** A paused tutorial briefing. Confirming its last page returns control to the game mode. */
UCLASS()
class KNIGHT_API UKnightTutorialLessonPopup : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	UKnightTutorialLessonPopup(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintCallable, Category="Tutorial")
	void Configure(EKnightTutorialNotice InNotice);
	EKnightTutorialNotice GetNotice() const { return Notice; }
	UButton* GetStartButton() const { return StartButton; }
	UButton* GetBackButton() const { return BackButton; }
	int32 GetPageIndex() const { return PageIndex; }
	FSimpleDelegate OnConfirmed;
	void SetWeaponSkillDescription(const FText& Text);

protected:
	virtual void NativeOnActivated() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	void RefreshPage();
	void PresentWeaponSkillIfActive();
	FText WeaponSkillDescription;
	UFUNCTION() void NextOrClose();
	UFUNCTION() void PreviousPage();

	int32 PageIndex = 0;
	EKnightTutorialNotice Notice = EKnightTutorialNotice::Briefing;
	bool bConfirmed = false;
	UPROPERTY(Transient) TObjectPtr<UFont> Font;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Title;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PageNumber;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FirstHeading;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> FirstInput;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SecondHeading;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> SecondInput;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Note;
	UPROPERTY(Transient) TObjectPtr<UImage> Example;
	UPROPERTY(Transient) TObjectPtr<UButton> StartButton;
	UPROPERTY(Transient) TObjectPtr<UButton> BackButton;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> NextLabel;
};
