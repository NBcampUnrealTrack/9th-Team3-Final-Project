#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Foundation/knightActivatableWidget.h"
#include "knightTutorialDefeatScreen.generated.h"

class UBackgroundBlur;
class UknightButtonBase;
class USoundBase;
class UWidget;

/**
 * 튜토리얼에서 플레이어가 쓰러졌을 때 AknightHUD가 UI.Layer.Menu에 여는 패배 창.
 *
 * 게임은 AKnightTutorialGameMode가 멈춰 둔다(사망 순간 정지). 화면을 검게 덮고 블러를 건 뒤, 레이드 결과창과 같은
 * 보고 패널(외곽선이 한 바퀴 그려지고 모서리 브래킷이 남는 연출)에 "재시작하시겠습니까?"와 버튼 두 개를 띄운다.
 * 재시작은 같은 튜토리얼을 처음부터, 로비로 돌아가기는 메인 메뉴로 나간다. Esc는 무시한다(실수로 닫히지 않게).
 *
 * 등장 연출은 게임이 멈춘 동안에도 돌아야 해서 월드 시간이 아니라 FTSTicker(실시간)로 진행한다.
 *
 * 레이아웃은 WBP_KnightTutorialDefeat(knightUIEditorLibrary::BuildTutorialDefeat). 필수: Btn_Restart, Btn_Lobby.
 * 선택: Img_Dim, Blur_Background, Report.
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightTutorialDefeatScreen : public UknightActivatableWidget
{
	GENERATED_BODY()

public:
	UknightTutorialDefeatScreen(const FObjectInitializer& ObjectInitializer);

	/** 검사·테스트용: 버튼을 누른 것과 같다. */
	void ChooseRestart();
	void ChooseLobby();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	UPROPERTY(EditAnywhere, Category="Knight|Defeat")
	TObjectPtr<USoundBase> OpenSound;

	/** 외곽선·브래킷 색. 레이드 결과창의 실패색과 같다. */
	UPROPERTY(EditAnywhere, Category="Knight|Defeat")
	FLinearColor AccentColor = FLinearColor(FColor(0xE5, 0x48, 0x4D));

	/** 검은 막과 블러가 다 올라오는 시간(실시간 초). */
	UPROPERTY(EditAnywhere, Category="Knight|Defeat", meta=(ClampMin=0.01, Units="s"))
	float FadeDuration = 0.35f;

	/** 블러가 다 올라왔을 때의 세기. */
	UPROPERTY(EditAnywhere, Category="Knight|Defeat", meta=(ClampMin=0))
	float BlurStrength = 18.f;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Defeat", meta=(BindWidget))
	TObjectPtr<UknightButtonBase> Btn_Restart;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Defeat", meta=(BindWidget))
	TObjectPtr<UknightButtonBase> Btn_Lobby;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Defeat", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_Dim;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Defeat", meta=(BindWidgetOptional))
	TObjectPtr<UBackgroundBlur> Blur_Background;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Defeat", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Report;

private:
	bool TickMotion(float DeltaTime);
	void ApplyMotion();
	void StopTicker();

	FTSTicker::FDelegateHandle Ticker;
	double OpenedAt = 0.;
	float Elapsed = 0.f;
	bool bChosen = false;
};
