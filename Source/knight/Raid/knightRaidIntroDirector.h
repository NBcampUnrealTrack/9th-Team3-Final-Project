#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Animation/AnimationAsset.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "knightRaidIntroDirector.generated.h"

class ACineCameraActor;
class AknightMonsterCharacterBase;
class AknightRaidGameState;
class UProceduralMeshComponent;
class UWaterBodyComponent;
class UknightRaidIntroDefinition;
class UknightRaidIntroLetterbox;
class UPointLightComponent;
class UAudioComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UAnimSequence;
class UknightAbilitySystemComponent;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UGameViewportClient;
class FRenderCommandFence;

/** Transient, per-entry camera/animation/audio tracks. Never creates a second boss or edits combat data. */
UCLASS(NotBlueprintable, Transient)
class KNIGHT_API AknightRaidIntroDirector : public AActor
{
	GENERATED_BODY()
public:
	AknightRaidIntroDirector();
	static FVector FindWalkStart(AknightMonsterCharacterBase& Boss, const UknightRaidIntroDefinition& Definition);
	bool Start(AknightMonsterCharacterBase& InBoss, APlayerController& InPC, const UknightRaidIntroDefinition& InDefinition, const FTransform& CombatTransform);
	void Skip();
	void Stop(bool bResumeCombat);
	bool IsPlaying() const { return bPlaying; }
	float GetPresentationTime() const { return Elapsed; }
	bool IsRoarCameraSettled() const { return bInRoarShot && Elapsed >= RoarPushEndsAt; }
	bool IsLandingCameraWide() const { return bInLandingShot && !bInRoarShot; }
	bool IsLandingSoundPending() const { return LandingSoundViewport.IsValid() || LandingSoundFence.IsValid(); }
	UNiagaraComponent* GetLandingDust() const;
	const FTransform& GetCombatTransform() const { return FinalTransform; }
	TFunction<void()> OnDone;
	virtual void Tick(float DeltaSeconds) override;
protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	void Pose(UAnimSequence* Sequence, float Time, bool bSnapGround = false);
	void UpdateCamera(float DeltaSeconds, bool bInitial = false);
	void FrameTakeoff(const FVector& Eye, float Weight, float DeltaSeconds);
	void TickHeukgwanGroundCues(float PreviousTime, float Time);
	void StopHeukgwanGroundCues();
	void UpdateLandingFront(float Time);
	void EmitGroundDust(UNiagaraSystem* System, FVector Mark, FVector Direction, const FVector& Scale);
	void FrameLanding(float WalkEnd, FVector& Eye, FVector& CollisionOrigin);
	void FrameJanyeol(float DeltaSeconds, bool bInitial, FVector& Eye, FVector& Aim, float& FOV);
	void FrameJanhyang(float DeltaSeconds, bool bInitial, FVector& Eye, FVector& Aim, float& FOV);
	void PrepareJanhyangPass();
	void SampleJanhyangPass(float TravelTime);
	void TickJanhyangCues(float PreviousTime, float Time);
	void StartJanhyangWake(const FVector& Contact, const FVector& Heading);
	void StopJanhyangWake();
	void UpdateJanhyangSurface();
	TWeakObjectPtr<UProceduralMeshComponent> WaterWake;
	TWeakObjectPtr<UWaterBodyComponent> WakeLake;
	FVector WingContact = FVector::ZeroVector;
	bool bHasWingContact = false;
	void TickJanyeolCues(float PreviousTime, float Time);
	void UpdateJanyeolFirelight(float PoseTime);
	void StopJanyeolLights();
	void StopShotEffects();
	void CheckLandingContact(float TravelTime);
	void OnLandingViewportDrawn();
	void CancelPendingLandingSound();
	void PrepareLandingGroundOffset();
	void ApplyLandingMeshOffset(double Height);
	void BeginReturn();
	void RestoreBoss(bool bCommitOpening);
	UPROPERTY(Transient) TObjectPtr<const UknightRaidIntroDefinition> Definition;
	UPROPERTY(Transient) TObjectPtr<ACineCameraActor> Camera;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Fill;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Voice;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> LandingAudio;
	TWeakObjectPtr<UGameViewportClient> LandingSoundViewport;
	TSharedPtr<FRenderCommandFence> LandingSoundFence;
	TWeakObjectPtr<UNiagaraComponent> LandingDust;
	TWeakObjectPtr<UNiagaraComponent> JanyeolFlame;
	TWeakObjectPtr<UNiagaraComponent> JanyeolHeat;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> JanyeolJawLight;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> JanyeolSandLight;
	TWeakObjectPtr<UAudioComponent> JanyeolFlameAudio;
	TArray<TWeakObjectPtr<UNiagaraComponent>> ShotEffects;
	TArray<TWeakObjectPtr<UAudioComponent>> ShotSounds;
	knightCinematicCamera::EFilmPreset BossFilmPreset = knightCinematicCamera::EFilmPreset::Default;
	UPROPERTY(Transient) TObjectPtr<UknightRaidIntroLetterbox> Bars;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TWeakObjectPtr<APlayerController> PC;
	TWeakObjectPtr<AActor> OriginalView;
	TWeakObjectPtr<AknightRaidGameState> RaidState;
	TWeakObjectPtr<UknightAbilitySystemComponent> BlockedPlayerASC;
	FTransform FinalTransform;
	FVector WalkStart = FVector::ZeroVector;
	FQuat LaunchRotation = FQuat::Identity;
	FVector Focus = FVector::ZeroVector;
	FVector InitialHead = FVector::ZeroVector;
	FVector PreviousCameraBossLocation = FVector::ZeroVector;
	TEnumAsByte<EAnimationMode::Type> SavedAnimationMode;
	TSubclassOf<UAnimInstance> SavedAnimClass;
	TEnumAsByte<EMovementMode> SavedMovementMode;
	uint8 SavedCustomMovementMode = 0;
	bool bSavedMeshTick = true;
	EVisibilityBasedAnimTickOption SavedVisibilityTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	bool bSavedCursor = false;
	bool bPlaying = false;
	bool bReturning = false;
	bool bRestoredBoss = false;
	float LandingImpactAt = -1.f;
	UPROPERTY(Transient) TObjectPtr<UDecalComponent> LandingFront;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LandingFrontMaterial;
	FVector DustOrigin = FVector::ZeroVector;
	FVector DustHeading = FVector::ZeroVector;
	float DustReach = 0.f;
	int32 NextDustMark = 0;
	double LandingGroundOffset = 0.;
	double AppliedLandingOffset = 0.;
	float LandingCameraDrop = 0.f;
	bool bSoundStarted = false;
	bool bPlayerBlocked = false;
	bool bCameraAnchored = false;
	bool bInLandingShot = false;
	bool bInRoarShot = false;
	float RoarPushEndsAt = 0.f;
	bool bRoarShakePlayed = false;
	FVector LocalPlayerHeadAtReframe = FVector::ZeroVector;
	FTransform RoarBlendFrom;
	float RoarBlendFromFOV = 0.f;
	float EntryFOV = 90.f;
	// Wall-rate playback time and the sampled animation/cue time diverge only inside the edit.
	float PlaybackTime = 0.f;
	float PlaybackRate = 1.f;
	bool bUseSpeedEdit = true;
	float SampleSourceTime(float& Rate) const;
	static constexpr float ThroatGlowPose = 5.08f;
	static constexpr float WingSkimPhase = 14.f / 32.f;
	float Elapsed = 0.f;
	float ReturnTime = 0.f;
	float ReturnLightIntensity = 0.f;
	float EffectiveWalkCycles = 0.f;
	double ArcCoefficient = 0.;
	double FlightApexProgress = .5;
	double VerticalEndProgress = 0.;
	double FlightPathProgress = 0.;
	bool bUseFlightCurve = false;
};
