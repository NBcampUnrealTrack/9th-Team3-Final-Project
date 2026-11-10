#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "knightWeaponWaterComponent.generated.h"

class UMeshComponent;
class UNiagaraSystem;

/**
 * 무기가 물에 닿으면 물보라와 물결을 낸다. 연출 전용이다(판정·피해와 상관없음).
 *
 * 쓰는 법: 나이트(AknightCharacter)가 기본으로 가진다. 값은 BP_Knight의 WeaponWater 컴포넌트에서 조정한다.
 * - 매 프레임 무기 메시(WeaponMeshTag 태그가 붙은 메시)의 StartSocket~EndSocket 사이를 BladeSamples개 점으로 나눠 본다.
 * - 한 점이 지난 프레임과 이번 프레임 사이에 수면을 지나가고(들어가거나 나옴) 그 속도가 MinSplashSpeed 이상이면,
 *   지나간 자리에 물보라(SplashEffect)와 물결(SplashRippleRadius·Depth)을 낸다. 빠를수록 크게.
 * - 칼날이 물속에서 빠르게 움직이면 WakeInterval마다 작은 물결(WakeRipple)을 남긴다.
 * - 근처에 물이 없으면 아무것도 하지 않는다(물 찾기는 점마다 하지만, 무기가 없거나 느리면 건너뛴다).
 *
 * 물결은 UknightWaterRippleSubsystem(얕은 물 시뮬레이션)에, 물보라 기본값은 그 설정(Knight Water Ripple > Splash System)을 쓴다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightWeaponWaterComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightWeaponWaterComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	/** 끄면 아무것도 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water")
	bool bEnabled = true;

	/** 무기 메시를 찾을 컴포넌트 태그. 파츠 컴포넌트가 무기 메시에 붙이는 태그(Weapon). */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water")
	FName WeaponMeshTag = TEXT("Weapon");

	/** 칼날 양 끝 소켓. 근접 판정(Knight Melee Trace)의 기본 소켓과 같다. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water")
	FName StartSocket = TEXT("weapon_start");

	UPROPERTY(EditDefaultsOnly, Category="Weapon Water")
	FName EndSocket = TEXT("weapon_end");

	/** 칼날을 몇 점으로 나눠 볼지. 바뀔 수 있는 값: 많을수록 긴 칼에서 물에 닿는 곳을 놓치지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water", meta=(ClampMin=2, ClampMax=12))
	int32 BladeSamples = 5;

	/** 물보라. 비우면 물결 설정의 가벼운 물보라. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash")
	TObjectPtr<UNiagaraSystem> SplashEffect;

	/** 이 속도보다 느리게 수면을 지나가면 물보라를 내지 않는다(칼을 천천히 담글 때). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float MinSplashSpeed = 300.f;

	/** 이 속도로 지나가면 물보라·물결이 가장 크다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=1, Units="CentimetersPerSecond"))
	float MaxSplashSpeed = 2000.f;

	/** 물보라 배율(느리게 ~ 빠르게). 바뀔 수 있는 값: 0.5~1.2는 휘둘러도 잘 안 튀어 보여서 키웠다. 플레이 테스트로 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0))
	float SplashMinScale = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0))
	float SplashMaxScale = 1.8f;

	/**
	 * 빠르기 비율(0~1)이 이 값 이상이면 가벼운 물보라 대신 무거운 물보라(물결 설정의 Splash Heavy System)를 쓴다. 1보다 크면 끈다.
	 * 바뀔 수 있는 값: 세게 휘두를 때 물기둥이 솟게 한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0))
	float HeavySplashSpeedAlpha = 0.6f;

	/** 무거운 물보라를 쓸 때 배율 = 위 배율 x 이 값(무거운 물보라는 같은 배율에서 더 크다). */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0))
	float HeavySplashScaleRatio = 0.6f;

	/** 수면을 지나갈 때 물결(반지름·세기). 세기는 느리면 절반, 빠르면 그대로. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0, Units="Centimeters"))
	float SplashRippleRadius = 180.f;

	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0))
	float SplashRippleDepth = 18.f;

	/** 물보라끼리 최소 간격. 칼날 여러 점이 한꺼번에 지나가도 한 번만 크게 튀게 한다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Splash", meta=(ClampMin=0, Units="s"))
	float SplashCooldown = 0.12f;

	/** 칼날이 물속에서 이 속도 이상으로 움직이면 WakeInterval마다 작은 물결을 남긴다. 0이면 끈다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Wake", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float WakeMinSpeed = 400.f;

	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Wake", meta=(ClampMin=0.01, Units="s"))
	float WakeInterval = 0.06f;

	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Wake", meta=(ClampMin=0, Units="Centimeters"))
	float WakeRippleRadius = 90.f;

	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Wake", meta=(ClampMin=0))
	float WakeRippleDepth = 8.f;

	/** 물속에서 휘두를 때 물결과 함께 낼 작은 물보라 배율. 0이면 물결만. 바뀔 수 있는 값: 물을 가르는 느낌. */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Wake", meta=(ClampMin=0))
	float WakeSplashScale = 0.6f;

	/**
	 * 칼날이 물에 잠긴 동안 숨길 무기 이펙트(무기 메시에 붙은 나이아가라). 기본: 칼자국 굴절(NS_Trail_refraction).
	 * 굴절 이펙트가 물속에서 수면과 겹쳐 칼끝이 일그러져 보였다. 칼날 점 중 하나라도 물속이면 숨기고, 다 나오면 다시 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Weapon Water|Trail")
	TArray<TObjectPtr<UNiagaraSystem>> HideUnderwaterEffects;

private:
	/** 무기 메시(WeaponMeshTag). 파츠를 바꾸면 메시가 바뀌므로 없거나 사라졌으면 다시 찾는다. */
	UMeshComponent* FindWeaponMesh();

	/** 0~1: MinSplashSpeed에서 0, MaxSplashSpeed에서 1. */
	float GetSpeedAlpha(float Speed) const;

	/** 무기 메시에 붙은 HideUnderwaterEffects 이펙트를 숨기거나 다시 보인다. 바뀔 때만 부른다. */
	void SetUnderwaterEffectsHidden(UMeshComponent* Mesh, bool bHidden);

	bool bEffectsHidden = false;

	TWeakObjectPtr<UMeshComponent> WeaponMesh;

	/** 지난 프레임 칼날 점 위치. 무기가 바뀌거나 점 개수가 달라지면 비운다. */
	TArray<FVector> LastPoints;

	double LastSplashTime = -1.0;
	double LastWakeTime = -1.0;
};
