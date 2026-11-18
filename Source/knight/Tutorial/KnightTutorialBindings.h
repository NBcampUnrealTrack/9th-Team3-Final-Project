#pragma once

#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "KnightTutorialBindings.generated.h"

class UVerticalBox;

/** Read-only prompts resolved from the possessed character's currently active Enhanced Input mappings. */
UCLASS()
class KNIGHT_API UknightTutorialBindings : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetActions(const TArray<FGameplayTag>& InActions, const FSlateFontInfo& InFont);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION() void Refresh();
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Rows;
	UPROPERTY(Transient) FSlateFontInfo LabelFont;
	TArray<FGameplayTag> Actions;
};
