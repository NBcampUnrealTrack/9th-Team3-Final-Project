#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUD/knightHUDScreenDraw.h"
#include "knightHUDImpactReadout.generated.h"

class UknightAbilitySystemComponent;
class UknightHUDLockOnMarker;
struct FknightDealtHit;

/**
 * 락온 데미지 계기(#1201). 락온한 대상에게 준 피해를 락온 이름판 아래 고정 칸에 다시 쓴다(숫자가 허공에 떠오르지 않는다).
 *   자리: 이름판(대상 이름·부위 이름) 바로 아래, 사선이 꺾이는 쪽 가장자리에 맞춘다. 이름판이 뒤집히면 같이 뒤집힌다.
 *   판독 태그는 계기가 보이는 동안 계기 아래로 비킨다(GetPlateClearance). 락온 위젯 모양은 건드리지 않는다.
 *   숫자: 자릿수가 굴러서 멈추는 카운터. 새 값은 항상 0부터 굴러 올라간다(일반 RollTime, 약점 WeakRollTime, 치명타 CritRollTime).
 *   CRIT·WEAK 표시는 칸 바깥쪽 옆에 붙는다(세로로 쌓이지 않게).
 *   치명타: 숫자 테두리를 강조하고 CritHoldTime 동안 일반·약점 타격이 덮지 못한다. 새 치명타만 덮는다.
 *   파형: 카운터 칸 안 배경에 타격마다 스파이크를 반투명하게 찍는다(높이 = 피해 / WaveFullDamage). 덮지 못한 타격도 찍힌다.
 *   가드에 막혀 줄어든 피해는 회색 숫자, 무적에 흘려진 타격은 칸이 잠깐 어두워진다(숫자는 그대로).
 * 같은 프레임에 같은 대상에게 들어온 피해는 한 번으로 합친다. 락온 대상이 다른 몬스터로 바뀌면 비운다.
 * 값이 없으면 보이지 않는다. 피해가 들어온 순간 FadeInTime에 나타나고, ResetDelay 동안 더 때리지 않으면 FadeOutTime에 사라진 뒤 값을 비운다.
 * 피해는 플레이어 ASC의 OnHitDealt(ApplyMeleeHit)에서 받는다. 시간은 실제 시간이라 히트스톱·슬로 중에도 같은 속도로 굴러간다.
 */
UCLASS(Blueprintable)
class KNIGHTUI_API UknightHUDImpactReadout : public UUserWidget
{
	GENERATED_BODY()

public:
	UknightHUDImpactReadout(const FObjectInitializer& ObjectInitializer);

	/**
	 * 이름판 아래에서 계기가 차지한 세로 길이(칸 + 아래 간격). 판독 태그가 이만큼 내려 그린다.
	 * 나타나고 사라지는 정도(Presence)를 곱해서 태그가 계기 페이드에 맞춰 부드럽게 오르내린다. Target을 보이고 있지 않으면 0.
	 */
	float GetPlateClearance(const AActor* Target) const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	// 숫자가 굴러가는 시간
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float RollTime = 0.22f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float WeakRollTime = 0.3f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float CritRollTime = 0.55f;

	/** 치명타 값을 다른 타격이 덮지 못하는 시간. 이 시간 동안 숫자 테두리를 강조한다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float CritHoldTime = 0.55f;

	/** 무적에 흘려진 타격에 칸이 어두워졌다 돌아오는 시간. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float NullifiedDimTime = 0.12f;

	/** 마지막 피해 뒤 이만큼 더 피해가 없으면 계기가 사라지고, 숫자·부위 이름·태그를 비운다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0.1, Units="s"))
	float ResetDelay = 5.f;

	/** 피해가 들어온 순간 계기가 나타나는 시간. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float FadeInTime = 0.08f;

	/** ResetDelay가 지나 계기가 사라지는 시간. 다 사라진 뒤에 값을 비운다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float FadeOutTime = 0.2f;

	// 파형
	/** 파형 투명도. 0.35를 넘기면 숫자 뒤 큰 스파이크가 숫자를 흐리기 시작한다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Wave", meta=(ClampMin=0, ClampMax=1))
	float WaveOpacity = 0.25f;

	/** 스파이크가 칸 높이를 꽉 채우는 피해. 이보다 크면 칸 위에서 잘린다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Wave", meta=(ClampMin=1))
	float WaveFullDamage = 2600.f;

	/** 스파이크가 왼쪽(뒤집히면 오른쪽)으로 흘러가는 속도(슬레이트 단위/초). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Wave", meta=(ClampMin=1))
	float WaveSpeed = 24.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Wave", meta=(ClampMin=0.1, Units="s"))
	float WaveLifetime = 3.5f;

	// 배치
	/** 이름판 아래 모서리에서 계기 칸까지 거리. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout")
	FVector2D PlateGap = FVector2D(0.f, 6.f);

	/** 계기 칸 아래에서 판독 태그까지 거리. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=0))
	float ClearanceGap = 8.f;

	/** 칸 옆 가장자리에서 CRIT·WEAK 표시까지 거리. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=0))
	float TagGap = 5.f;

	/** 화면 아래 가장자리에서 이만큼 위에만 놓는다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=0))
	float BottomMargin = 48.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout", meta=(ClampMin=1, ClampMax=7))
	int32 DigitCount = 5;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout")
	FVector2D DigitCell = FVector2D(15.f, 22.f);

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Layout")
	FVector2D CounterPadding = FVector2D(3.f, 4.f);

	// 모양
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor NormalColor = FLinearColor(FColor(0xF4, 0xF8, 0xFC));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor CritColor = FLinearColor(FColor(0xFF, 0xB0, 0x20));

	/** 판독 태그의 반격 기회(약점 노출) 색과 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor WeakColor = FLinearColor(FColor(0x5F, 0xD8, 0xF0));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor GuardedColor = FLinearColor(FColor(0x7A, 0x7F, 0x87));

	/** 아직 쓰지 않는 앞자리(0). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor IdleDigitColor = FLinearColor(FColor(0x3A, 0x43, 0x4C));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor FrameColor = FLinearColor(FColor(0x8A, 0x93, 0x9C));

	/** 밝은 불꽃·몸 위에서도 숫자가 읽히도록 진하게 깐다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor PlateColor = FLinearColor(FColor(0x0A, 0x11, 0x1D, 0xD9));

	/** 숫자 둘레의 어두운 테두리(밝은 배경 대비). 치명타 강조 중에는 강조 테두리가 대신한다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor DigitShadowColor = FLinearColor(0.f, 0.f, 0.f, 0.7f);

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style", meta=(ClampMin=0))
	int32 DigitShadowSize = 1;

	/** 무적 타격에 칸을 덮는 어두운 색. 알파가 세기다. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FLinearColor NullifiedColor = FLinearColor(0.f, 0.f, 0.f, 0.55f);

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FSlateFontInfo DigitFont;

	/** CRIT·WEAK 표시. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FSlateFontInfo LabelFont;

	/** 치명타 숫자 테두리 두께. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style", meta=(ClampMin=0))
	int32 CritOutlineSize = 2;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FText CritLabel;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Style")
	FText WeakLabel;

	// 화면 질감(판독 태그와 같은 값)
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen")
	FLinearColor GhostColor = FLinearColor(FColor(0x5F, 0xC8, 0xF0, 0x40));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=0))
	float GhostOffset = 1.5f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=1))
	float ScanlineSpacing = 3.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=0, ClampMax=1))
	float ScanlineOpacity = 0.18f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Screen", meta=(ClampMin=0.1, Units="s"))
	float SweepPeriod = 0.9f;

private:
	enum class EKind : uint8 { Normal, Weak, Crit };

	struct FSpike
	{
		float Time = 0.f;
		float Damage = 0.f;
		EKind Kind = EKind::Normal;
		bool bGuarded = false;
	};

	void HandleHitDealt(const FknightDealtHit& Hit);
	/** 값만 0으로 되돌린다(대상은 그대로). */
	void ResetValue();
	void BindPlayer();
	void Clear();
	UknightHUDLockOnMarker* FindLockOnMarker() const;
	knightHUDDraw::FScreenLook GetScreenLook() const;
	FLinearColor GetValueColor() const;
	float GetShownValue() const;
	FVector2D GetCounterSize() const;

	TWeakObjectPtr<UknightAbilitySystemComponent> BoundASC;
	FDelegateHandle HitHandle;
	mutable TWeakObjectPtr<UknightHUDLockOnMarker> LockOnMarker;

	/** 지금 보이는 값의 대상. 락온이 다른 몬스터로 넘어가면 비운다. */
	TWeakObjectPtr<const AActor> ShownTarget;

	/** 위젯이 켜진 뒤 실제 시간. */
	float Now = 0.f;
	float Value = 0.f;
	float RollStart = -100.f;
	float RollDuration = 0.f;
	EKind Kind = EKind::Normal;
	bool bGuarded = false;
	bool bHasValue = false;
	float CritHoldUntil = -100.f;
	float LastHitTime = -100.f;
	float NullifiedTime = -100.f;
	/** 계기가 보이는 정도(0 숨김 ~ 1 다 보임). 페이드 인·아웃이 움직인다. */
	float Presence = 0.f;
	/** 같은 프레임 피해를 합치려고 마지막으로 값을 쓴 프레임. */
	uint64 LastHitFrame = 0;
	/** 그 프레임의 피해가 숫자에 쓰였는지(치명타 유지 중에 막혔으면 false). 같은 프레임 피해도 똑같이 따른다. */
	bool bLastFrameShown = false;
	TArray<FSpike> Spikes;
};
