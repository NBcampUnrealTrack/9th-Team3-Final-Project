#pragma once

#include "CommonActivatableWidget.h"
#include "KnightTutorialLessonPopup.generated.h"

class UButton;
class UFont;
class UImage;
class UTextBlock;
class UknightTutorialBindings;
enum class EKnightLesson : uint8;

/** The game mode owns the pause; this widget signals only a confirmed practice-button click. */
UCLASS()
class KNIGHT_API UKnightTutorialLessonPopup : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	UKnightTutorialLessonPopup(const FObjectInitializer& ObjectInitializer);
	void SetLesson(EKnightLesson InLesson);
	UButton* GetStartButton() const { return StartButton; }
	FSimpleDelegate OnStartPractice;

protected:
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	void RefreshLesson();
	UFUNCTION() void StartPractice();

	EKnightLesson Lesson{};
	bool bConfirmed = false;
	UPROPERTY(Transient) TObjectPtr<UFont> Font;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Title;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Description;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Condition;
	UPROPERTY(Transient) TObjectPtr<UImage> Example;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> Bindings;
	UPROPERTY(Transient) TObjectPtr<UButton> StartButton;
};
