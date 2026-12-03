#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "Engine/DataAsset.h"
#include "knightRaidIntroDefinition.generated.h"

class UAnimSequence;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;

/** Presentation-only tracks for the real raid actor. Shared by normal/hard through the raid definition. */
UCLASS(BlueprintType)
class KNIGHT_API UknightRaidIntroDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	/** Start at the loading gate with the boss visible, without arming an approach volume. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Entrance") bool bStartOnRaidReady = false;
	/** Waiting visibility affects presentation only. Combat stays gated until the director finishes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Approach") bool bVisibleOnApproach = false;
	/** Place the arriving player this many centimetres outside the encounter volume. Zero uses PlayerStart. */
	UPROPERTY(EditAnywhere, Category="Approach", meta=(ClampMin="0", Units="cm")) float ApproachSpawnDistance = 0.f;
	/** Optional pose-only takeoff/flight/landing track. Both contact markers are clip times. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight") TObjectPtr<UAnimSequence> Flight;
	UPROPERTY(EditAnywhere, Category="Flight", meta=(Units="s", ClampMin="0")) float LiftOffTime = 0.f;
	/** Seconds from first airborne frame to contact, independent of the clip length. */
	UPROPERTY(EditAnywhere, Category="Flight", meta=(Units="s", ClampMin="0.1")) float FlightDuration = 4.6f;
	/** Normalized airborne time to arc progress. Use increasing, unweighted keys from (0,0) to (1,1). */
	UPROPERTY(EditAnywhere, Category="Flight") FRuntimeFloatCurve FlightProgress;
	/** Apex height above the higher of the two endpoint capsules. */
	UPROPERTY(EditAnywhere, Category="Flight", meta=(Units="cm", ClampMin="0")) float JumpHeight = 0.f;
	/** Fraction of the ascent height climbed straight up before easing toward the landing mark. Zero uses the original arc. */
	UPROPERTY(EditAnywhere, Category="Flight", meta=(ClampMin="0", ClampMax="0.98")) float VerticalRiseFraction = 0.f;
	UPROPERTY(EditAnywhere, Category="Flight", meta=(Units="s", ClampMin="0")) float TouchdownTime = 0.f;
	UPROPERTY(EditAnywhere, Category="Flight", meta=(Units="cm", ClampMin="0")) float LandingShake = 0.f;
	UPROPERTY(EditAnywhere, Category="Flight", meta=(Units="s", ClampMin="0.01")) float LandingShakeDuration = .20f;
	UPROPERTY(EditAnywhere, Category="Flight") TObjectPtr<USoundBase> LandingSound;
	/** The first planted toe in the flight clip. Dust is projected onto the surface under it. */
	UPROPERTY(EditAnywhere, Category="Flight") FName LandingContactBone;
	/** Point on the underside of the foot, in LandingContactBone local space. */
	UPROPERTY(EditAnywhere, Category="Flight") FVector LandingSoleOffset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Flight") TObjectPtr<UNiagaraSystem> LandingDust;
	UPROPERTY(EditAnywhere, Category="Flight") FVector LandingDustScale = FVector::OneVector;
	/** Grounded, shot-only foot puffs, low directional grit and a projected dust front. */
	UPROPERTY(EditAnywhere, Category="Flight|Ground FX") TObjectPtr<UNiagaraSystem> PerchDust;
	UPROPERTY(EditAnywhere, Category="Flight|Ground FX") TObjectPtr<UNiagaraSystem> LandingDrift;
	UPROPERTY(EditAnywhere, Category="Flight|Ground FX") TObjectPtr<UMaterialInterface> LandingGroundMaterial;
	float TravelDuration() const;
	float LandingTime() const { return LiftOffTime + FlightDuration; }
	bool HasValidFlightCurve() const;
	/** Optional one-shot pose at the opening perch, sampled across CloseDuration. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UAnimSequence> Opening;
	/** Hold the opening pose before playing its movement within CloseDuration. */
	UPROPERTY(EditAnywhere, Category="Animation", meta=(Units="s", ClampMin="0")) float OpeningHoldTime = 0.f;
	UPROPERTY(EditAnywhere, Category="Janyeol") TObjectPtr<UNiagaraSystem> RoarFlame;
	UPROPERTY(EditAnywhere, Category="Janyeol") TObjectPtr<UNiagaraSystem> RoarHeat;
	UPROPERTY(EditAnywhere, Category="Janyeol") TObjectPtr<UNiagaraSystem> StepDust;
	UPROPERTY(EditAnywhere, Category="Janyeol") TObjectPtr<USoundBase> StepSound;
	UPROPERTY(EditAnywhere, Category="Janyeol") TObjectPtr<USoundBase> RoarFlameSound;
	UPROPERTY(EditAnywhere, Category="Water Pass") TObjectPtr<UNiagaraSystem> WaterPassSplash;
	/** Surface response to the wing pass in the distant lake, outside the pawn-centred ripple texture. */
	UPROPERTY(EditAnywhere, Category="Water Pass") TObjectPtr<UMaterialInterface> WaterWakeMaterial;
	UPROPERTY(EditAnywhere, Category="Water Pass") TObjectPtr<USoundBase> WaterPassSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UAnimSequence> Idle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UAnimSequence> Walk;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UAnimSequence> Roar;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") FName HeadBone;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ClampMin="0.1")) float CloseDuration = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ClampMin="0.1")) float WalkDuration = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ClampMin="0.1")) float RoarDuration = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ClampMin="0.1")) float ReturnDuration = 0.5f;
	/** Complete locomotion cycles, with travel derived from the authored planted-foot stride. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Walk", meta=(ClampMin="0.1")) float WalkCycles = 2.f;
	/** World centimetres per cycle at the placed mesh scale. Camera/animation rate change together. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Walk", meta=(ClampMin="0")) float StrideDistance = 400.f;
	/** Follow the walkable floor and apply the combat AnimBP's terrain IK to the sampled intro poses. */
	UPROPERTY(EditAnywhere, Category="Walk") bool bGroundWalk = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(ClampMin="0")) float RoarStartTime = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(ClampMin="0.1")) float RoarPlayRate = 1.f;
	/** Actor-facing coordinates from the head; centimetres, independent of viewport resolution. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera") FVector CloseOffset = FVector(600, 120, 50);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera") FVector WideOffset = FVector(1500, 250, 100);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera") FVector RoarOffset = FVector(1400, 180, -150);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera") FVector FocusOffset = FVector::ZeroVector;
	/** Cut to the player's shoulder on the approach to touchdown. */
	UPROPERTY(EditAnywhere, Category="Camera|Landing") bool bUseLandingShot = false;
	/** Preferred horizontal distance from the player to the landed boss's capsule center. */
	UPROPERTY(EditAnywhere, Category="Flight", meta=(EditCondition="bUseLandingShot", Units="cm", ClampMin="0")) float LandingPlayerDistance = 1900.f;
	/** Centimetres from the player's feet in shot space (forward, right, up). */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot")) FVector ShoulderOffset = FVector(-355., 145., 78.);
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot", ClampMin="30", ClampMax="110")) float ShoulderFOV = 78.f;
	/** Sample the player's head at the handoff, before idle animation can move the lens. */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot")) FName PlayerRoarSocket = TEXT("head");
	/** Centimetres from the head in shot space (toward the boss, right, up). */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot", Units="cm")) FVector RoarEyeOffset = FVector(-280., 135., 4.);
	/** Upper-body composition mark in centimetres from the landed capsule, in boss-facing axes. */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot", Units="cm")) FVector RoarAimOffset = FVector(300., 0., 210.);
	/** Horizontal field of view for the roar at a 2.39:1 crop. */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot", ClampMin="30", ClampMax="110")) float RoarShotFOV = 78.f;
	/** Ease into the head-anchored shot before the roar, after the landing impulse has settled. */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot", Units="s", ClampMin="0.1")) float RoarReframeDuration = 1.4f;
	/** Keep the cinematic key beside the airborne subject when the camera cuts back to the player. */
	UPROPERTY(EditAnywhere, Category="Camera|Landing", meta=(EditCondition="bUseLandingShot")) FVector LandingKeyOffset = FVector(1050., -1100., 750.);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="20", ClampMax="100")) float FieldOfView = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="0")) float FocusSpeed = 4.f;
	/** Presentation-only color gain in stops; does not override the map's auto-exposure settings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(DisplayName="Highlight Gain (Stops)")) float ExposureBias = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Sound") TObjectPtr<USoundBase> RoarSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Sound", meta=(ClampMin="0")) float SoundDelay = 0.2f;
	/** Small camera translation in cm, only around the roar onset. Zero disables it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="0")) float RoarShake = 1.5f;
	/** Temporary camera-side fill in lumens at close-up distance; compensated during the dolly and faded before combat. Zero disables it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Lighting", meta=(ClampMin="0")) float FillIntensity = 30000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Lighting") FLinearColor FillColor = FLinearColor(1.f, 0.88f, 0.72f);
};
