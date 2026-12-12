#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Character/knightPartHealthComponent.h"
#include "Containers/Ticker.h"
#include "FieldNotificationId.h"
#include "Fonts/SlateFontInfo.h"
#include "knightHUDFrameStatus.generated.h"

class APawn;
class UImage;
class UProgressBar;
class UknightVM_PlayerStatus;

/**
 * Blueprint of the Knight at the bottom left of the HUD: one line drawing per part (head, torso, arms, legs) whose color
 * shows the part's health, and a silhouette that fills from the feet up as the Knight's poise is taken (full = groggy).
 *
 * Widgets are found by name: Img_PartHead, Img_PartTorso, Img_PartArms, Img_PartLegs and Bar_Groggy (a bottom-to-top
 * progress bar whose fill image is the silhouette, so the fill is clipped instead of stretched).
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightHUDFrameStatus : public UUserWidget
{
	GENERATED_BODY()

public:
	UknightHUDFrameStatus(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_PartHead;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_PartTorso;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_PartArms;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_PartLegs;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_Groggy;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor NormalColor = FLinearColor(FColor(0x7F, 0xB8, 0xE0));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor DamagedColor = FLinearColor(FColor(0xFF, 0x9A, 0x2A));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor BrokenColor = FLinearColor(FColor(0xFF, 0x3B, 0x30));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor GroggyColor = FLinearColor(FColor(0xF2, 0xC2, 0x30, 0x8C));

	/**
	 * 그로기 실루엣이 오르는 빠르기(1초에 전체의 몇 배). 4면 빈 게이지가 가득 차는 데 0.25초다.
	 * 맞아서 수치가 한 번에 올라도 실루엣은 이 빠르기로 차올라 오른 것이 눈에 보인다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Groggy", meta=(ClampMin=0.1))
	float GroggyRiseSpeed = 4.f;

	/**
	 * 그로기 실루엣이 줄어드는 빠르기(1초에 전체의 몇 배). 2.5면 가득 찬 게이지가 비는 데 0.4초다.
	 * 그로기가 풀려 수치가 한 번에 0이 되어도 실루엣은 이 빠르기로 빠진다. 평소 천천히 회복할 때는 수치를 그대로 따라간다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Groggy", meta=(ClampMin=0.1))
	float GroggyFallSpeed = 2.5f;

	/** Part health fraction at or below which its outline turns DamagedColor. Broken parts (by tag) use BrokenColor. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0, ClampMax=1))
	float DamagedThreshold = 0.3f;

	/** 방어력 감소(방깎) 다이어그램 브래킷 및 활성 칸 색상(딥 바이올렛, #9E58F0). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown")
	FLinearColor DefenseDownColor = FLinearColor(FColor(0x9E, 0x58, 0xF0));

	/** 방어력 감소 홀로그램 색수차 고스트 색(기존 HUD 조종석 톤과 통일, #5FC8F0). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown")
	FLinearColor DefenseDownGhostColor = FLinearColor(FColor(0x5F, 0xC8, 0xF0, 0x44));

	/** 방어력 감소 DEF 수치 텍스트 색상(라일락-프로스트, #E4DCFA). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown")
	FLinearColor DefenseDownTextColor = FLinearColor(FColor(0xE4, 0xDC, 0xFA));

	/** 방어력 감소 텔레메트리 배경 플레이트 색상(반투명 조종석 다크 네이비, #0A111D 30% 알파). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown")
	FLinearColor DefenseDownPlateColor = FLinearColor(FColor(0x0A, 0x11, 0x1D, 0x4C));

	/** 중첩이 올라갈 때만 재생하는 홀로그램 BootFlicker 점등 시간(초). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown", meta=(ClampMin=0.05, Units="s"))
	float DefenseDownBootFlickerTime = 0.20f;

private:
	friend struct FKnightRaidHUDFeedbackCheck;

	void HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId);
	void Refresh();
	void RefreshPartColors();
	void StartPartFlash(EknightBodyPart Part);
	bool TickPartFlash(float DeltaTime);
	void UpdateDefenseDownState(int32 NewStacks);
	bool TickDefenseDown(float DeltaTime);
	bool TickGroggy(float DeltaTime);

	TWeakObjectPtr<UknightVM_PlayerStatus> ViewModel;
	TWeakObjectPtr<APawn> HitPawn;
	TWeakObjectPtr<APawn> DefenseDownPawn;
	FDelegateHandle HitHandle;
	FTSTicker::FDelegateHandle HitTicker;
	FTSTicker::FDelegateHandle DefenseDownTicker;
	FTSTicker::FDelegateHandle GroggyTicker;
	TWeakObjectPtr<APawn> GroggyPawn;
	/** 그로기 실루엣에 지금 그리는 값과 따라갈 값(0..1). */
	float GroggyShown = 0.f;
	float GroggyTarget = 0.f;
	FSlateFontInfo DefenseDownFont;
	float PartFlashLeft[knightPartHealth::PartCount] = {};
	int32 DisplayedDefenseDownStacks = 0;
	float DefenseDownShownTime = 0.f;
	float DefenseDownFlickerElapsed = 0.f;
	bool bDefenseDownBootFlicker = false;
};
