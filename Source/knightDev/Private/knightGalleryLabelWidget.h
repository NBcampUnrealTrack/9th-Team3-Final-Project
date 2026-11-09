#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "knightGalleryLabelWidget.generated.h"

class UTextBlock;
class UVerticalBox;

/**
 * 모션 전시 맵 설명판(#538). 위젯 에셋 없이 코드로 글자 줄을 만든다(한글 폰트를 쓰려고 UMG를 쓴다).
 * 감독(AknightMotionGalleryDirector)이 월드 공간 위젯 컴포넌트에 넣어 나이트가 처음 선 자리 위에 고정해 둔다.
 * SetLines로 줄들을 바꾼다. 첫 줄은 크게(이름), 나머지는 작게.
 */
UCLASS()
class UknightGalleryLabelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 줄 수와 글꼴을 정한다. RebuildWidget 전에 부른다. */
	void Setup(int32 InLineCount, UObject* InFont, int32 InTitleSize, int32 InLineSize);

	/** 줄 글자를 바꾼다. 줄 수보다 많으면 버린다. 첫 줄 색은 TitleColor. */
	void SetLines(const TArray<FString>& Lines, const FLinearColor& TitleColor);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> TextLines;

	UPROPERTY()
	TObjectPtr<UObject> Font;

	int32 LineCount = 3;
	int32 TitleSize = 28;
	int32 LineSize = 18;
};
