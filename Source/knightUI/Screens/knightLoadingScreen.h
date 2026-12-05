#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "knightLoadingScreen.generated.h"

class UCommonTextBlock;

/**
 * Loading screen shown by the CommonLoadingScreen plugin (Project Settings > Common Loading Screen) while a level
 * travel is pending, the next map loads, and until the new level is ready (the raid holds it until the raid starts).
 *
 * The plugin adds it to the game viewport and keeps it across the level change, so it must not use the world, the
 * player controller or anything else that belongs to a level. While the map itself loads the game thread is blocked
 * and the dots stop; they move before and after that.
 * (패키지·독립 실행에서는 그동안 UknightLoadingScreenMovieSubsystem이 같은 모양의 화면을 별도 스레드에서 그려 점이 계속 돈다.)
 *
 * Layout lives in the Widget Blueprint designer (WBP_KnightLoadingScreen). Optional: Txt_Tip, Img_Dot_0 .. Img_Dot_2.
 */
UCLASS(Abstract, Blueprintable)
class KNIGHTUI_API UknightLoadingScreen : public UUserWidget
{
	GENERATED_BODY()

public:
	UknightLoadingScreen(const FObjectInitializer& ObjectInitializer);

	const TArray<FText>& GetTips() const { return Tips; }
	float GetDotInterval() const { return DotInterval; }
	float GetDimDotOpacity() const { return DimDotOpacity; }

	/**
	 * 이번 로딩에 보여 줄 팁. 같은 프레임 안에서는 같은 팁을 돌려준다(맵 로딩 직전 UMG 화면과 MoviePlayer 화면이 같은 프레임에 만들어지므로 둘이 같은 팁을 띄운다).
	 */
	static FText PickSharedTip(const TArray<FText>& InTips);

	/** 지금 켜져 있을 점 번호(0~2). 실제 시간 기준이라 어느 화면에서 계산해도 같은 점이 켜진다. */
	static int32 GetLitDotIndex(float Interval);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** One is picked at random each time the screen shows. */
	UPROPERTY(EditAnywhere, Category="Knight|Loading", meta=(MultiLine=true))
	TArray<FText> Tips;

	/** Time each dot stays lit. */
	UPROPERTY(EditAnywhere, Category="Knight|Loading", meta=(ClampMin=0.05, Units="s"))
	float DotInterval = 0.35f;

	UPROPERTY(EditAnywhere, Category="Knight|Loading", meta=(ClampMin=0, ClampMax=1))
	float DimDotOpacity = 0.25f;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Loading", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_Tip;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Loading", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_Dot_0;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Loading", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_Dot_1;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Loading", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_Dot_2;

private:
	void ShowDots(int32 LitIndex);

	int32 LitDot = -1;
	FText SelectedTip;
};
