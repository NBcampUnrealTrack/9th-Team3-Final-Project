#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "HUD/knightHUDScreenDraw.h"
#include "knightHUDAuraContamination.generated.h"

/**
 * 몬스터 오라(흑관 분노 가루) 오염 게이지. 왼쪽 아래 기체 상태 패널(UknightHUDFrameStatus) 오른쪽 위에 판 없이 세그먼트 링과 위아래 원호 괄호를 띄우고, 링이 오라 안에 머문 시간만큼 찬다.
 * 가득 차면 피해가 들어가는 동안 붉게 깜빡이고, 오라 밖에서는 식은 색으로 바뀌어 같은 속도로 빠진다. 게이지가 0이고 밖이면 숨는다.
 * 값은 AknightCharacter::GetAuraContamination 등(오라를 가진 몬스터가 판정 주기마다 넣음)을 읽는다.
 *
 * WBP_HUDLayout에서 화면 전체로 늘려 두면 기체 상태 패널 오른쪽 위 모서리 + FrameCornerOffset 위치에 NativePaint로 직접 그린다(자식 위젯 없음).
 * 패널을 찾지 못하면 예전처럼 화면 가운데 + PanelOffset에 그린다.
 * 공격 경고·몬스터 판독과 같은 조종석 화면 질감(knightHUDDraw)을 쓴다.
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightHUDAuraContamination : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** 링 가운데가 기체 상태 패널 오른쪽 위 모서리(방어력 감소 홀로그램 괄호 모서리)에서 떨어진 거리. 패널 오른쪽 바깥, 위 괄호 높이에 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout")
	FVector2D FrameCornerOffset = FVector2D(40.f, 30.f);

	/** 기체 상태 패널을 찾지 못했을 때만: 링 가운데가 화면 가운데(조준점)에서 떨어진 거리. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout")
	FVector2D PanelOffset = FVector2D(92.f, 64.f);

	/** 링 뒤 원형 그림자 반지름(RingRadius 배율). 판 없이 밝은 바닥에서 링이 묻히지 않을 만큼만 깐다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=1))
	float ShadeRadiusScale = 1.25f;

	/** 위아래 원호 괄호 반지름(RingRadius 배율). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=1))
	float BracketRadiusScale = 1.45f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=4))
	float RingRadius = 20.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=1))
	float RingThickness = 4.8f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=4, ClampMax=24))
	int32 Segments = 10;

	/** 차오르는 동안. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor FillingColor = FLinearColor(FColor(0xA9, 0x8C, 0xFF));

	/** 가득 차서 피해가 들어가는 동안(깜빡임). 검보라와 진한 붉은색의 중간: 차오를 때의 보라보다 무겁게 가라앉은 색. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor DamagingColor = FLinearColor(FColor(0x7A, 0x16, 0x52));

	/** 오라 밖에서 빠지는 동안. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor DrainingColor = FLinearColor(FColor(0x6F, 0x92, 0xBE));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor EmptySegmentColor = FLinearColor(FColor(0x5F, 0xD8, 0xF0, 0x60));

	/** 원호 괄호. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor FrameColor = FLinearColor(FColor(0x5F, 0xD8, 0xF0, 0x70));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor ShadeColor = FLinearColor(FColor(0x0A, 0x11, 0x1D, 0x4C));

	/** 위쪽 괄호 바깥의 짧은 경고 점선 호. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor HazardColor = FLinearColor(FColor(0xFF, 0xB3, 0x47, 0x90));

	/** 가득 찼을 때 깜빡이는 빠르기(초당 번 수). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0.5))
	float BlinkRate = 4.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float FadeOutTime = 0.35f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=0, ClampMax=1))
	float BaseOpacity = 1.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen")
	FLinearColor GhostColor = FLinearColor(FColor(0x5F, 0xC8, 0xF0, 0x40));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=0))
	float GhostOffset = 1.2f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=0, Units="s"))
	float BootFlickerTime = 0.18f;

private:
	bool Tick(float DeltaTime);
	knightHUDDraw::FScreenLook GetScreenLook() const;
	/** 링 가운데(이 위젯 로컬 좌표). */
	FVector2f GetRingCenter(const FGeometry& AllottedGeometry) const;
	class UknightHUDFrameStatus* FindFrameStatus() const;

	mutable TWeakObjectPtr<class UknightHUDFrameStatus> FrameStatus;

	FTSTicker::FDelegateHandle Ticker;
	float Ratio = 0.f;
	bool bInside = false;
	bool bDamaging = false;
	/** 보이기 시작한 뒤 흐른 시간(켜질 때 깜빡임, 주사선). */
	float ShownTime = 0.f;
	/** 0..1, 사라질 때 옅어진다. */
	float Fade = 0.f;
	bool bShown = false;
};
