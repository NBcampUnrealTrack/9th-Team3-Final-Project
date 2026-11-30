#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "KnightCombatHaptics.generated.h"

class APlayerController;
class UForceFeedbackEffect;

/** These indices are stored in the combat haptics profile. Append new events before Count. */
UENUM(BlueprintType)
enum class EKnightHapticEvent : uint8
{
	Light1H1, Light2H1, Light1H2, Light2H2, Light1H3, Light2H3, Light1H4, Light2H4,
	Charge1H, Charge2H,
	Run1H, Run2H, Lunge1H, Lunge2H, Jump1H, Jump2H, Plunge1H, Plunge2H, Counter1H, Counter2H,
	Danjeol1H, Danjeol2H, Janyeol1H, Janyeol2H, Janhyang1H, Janhyang2H, Heukgwan1H, Heukgwan2H,
	Damaged, Guarded, Parried,
	JanyeolRoar, JanhyangRoar, HeukgwanRoar, MinotaurRoar,
	JanyeolBodyDrop, JanyeolBackSpike, JanyeolGroundFire, JanhyangDive,
	HeukgwanWindLeapRock, HeukgwanRockThrow, KnightRoll, KnightKnockdown,
	ChargeHold1H, ChargeHold2H, ChargeFull1H, ChargeFull2H,
	Count UMETA(Hidden)
};

UENUM(BlueprintType)
enum class EKnightHapticPattern : uint8
{
	Pulse UMETA(DisplayName="짧은 충격"),
	DoublePulse UMETA(DisplayName="두 번 울림"),
	HeavyImpact UMETA(DisplayName="묵직한 충격"),
	Sweep UMETA(DisplayName="점점 강해짐"),
	Rumble UMETA(DisplayName="지속 떨림")
};

USTRUCT(BlueprintType)
struct KNIGHTCOMBATHAPTICSRUNTIME_API FKnightHapticSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics")
	EKnightHapticPattern Pattern = EKnightHapticPattern::Pulse;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics", meta=(ClampMin="0", ClampMax="1"))
	float Strength = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics", meta=(ClampMin="0", Units="s"))
	float Duration = 0.12f;

	/** Starting strength of a hold ramp or the impact strength of an uncharged release. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics", meta=(ClampMin="0", ClampMax="1"))
	float MinStrength = 0.f;

	// The combat haptics editor exposes these distances on the two rock landing entries.
	UPROPERTY()
	float FullStrengthDistanceMeters = 3.f;

	UPROPERTY()
	float CutoffDistanceMeters = 15.f;
};

UCLASS(BlueprintType)
class KNIGHTCOMBATHAPTICSRUNTIME_API UKnightHapticProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UKnightHapticProfile();
	virtual void PostLoad() override;

	UPROPERTY(EditAnywhere, EditFixedSize, BlueprintReadOnly, Category="Haptics")
	TArray<FKnightHapticSettings> Entries;
};

struct KNIGHTCOMBATHAPTICSRUNTIME_API FKnightCombatHaptics
{
	/** Returns the project's authored profile, or nullptr when it cannot be found. */
	static UKnightHapticProfile* LoadProfile();

	static bool IsChargeHold(EKnightHapticEvent Event);
	static bool UsesDistanceFalloff(EKnightHapticEvent Event);
	static float GetDistanceScale(const FKnightHapticSettings& Settings, double DistanceMeters);

	/** Builds a one-shot effect. For hold previews, Duration is the preview length. */
	static UForceFeedbackEffect* MakeEffect(UObject* Outer, const FKnightHapticSettings& Settings,
		EKnightHapticEvent Event, float ChargeAlpha = 1.f);

	static void Play(APlayerController* Controller, EKnightHapticEvent Event, float ChargeAlpha = 1.f);
	static void PlayRockLanding(APlayerController* Controller, EKnightHapticEvent Event, double DistanceMeters);

	/** Starts the remaining portion of the ramp on the gameplay charge clock. */
	static UForceFeedbackEffect* StartChargeHold(APlayerController* Controller, EKnightHapticEvent Event,
		float FullChargeSeconds, float ElapsedChargeSeconds = 0.f);

	/** Stops only the ramp belonging to this activation, including after cancellation or repossession. */
	static void StopChargeHold(APlayerController* Controller, UForceFeedbackEffect* Effect);
};
