#pragma once

#include "Components/ActorComponent.h"
#include "KnightTutorialEntrance.generated.h"

class ACineCameraActor;
class AknightMonsterCharacterBase;
class UAnimInstance;
class UAbilitySystemComponent;
class UAnimMontage;
class UAnimSequence;
class UAnimSequenceBase;
class UPointLightComponent;

/** Plays once per visit, on the trainer already placed in the tutorial map. */
UCLASS()
class KNIGHT_API UKnightTutorialEntrance : public UActorComponent
{
	GENERATED_BODY()
public:
	UKnightTutorialEntrance();
	static const FName TrainerHeadBone;
	bool Start(APlayerController& InPlayer, AknightMonsterCharacterBase& InTrainer);
	void Abort();
	bool IsPlaying() const { return bPlaying; }
	bool HasPlayed() const { return bStarted; }
	float GetElapsedSeconds() const { return Elapsed; }
	float GetWalkDuration() const;
	FSimpleMulticastDelegate OnFinished;

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	enum class EViewHandoff : uint8 { None, FadeOut, CoveredCut, FadeIn };
	void TickViewHandoff(float DeltaSeconds);
	void UpdateCamera(float DeltaSeconds);
	void PlaySoundsInRange(UAnimSequenceBase& Track, float From, float To);
	void Finish(bool bNotify);

	UPROPERTY() TObjectPtr<UAnimSequence> Walk;
	UPROPERTY() TObjectPtr<UAnimMontage> Roar;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> RoarMotion;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> PreviousAnimClass;
	UPROPERTY(Transient) TObjectPtr<ACineCameraActor> Camera;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Fill;
	TWeakObjectPtr<APlayerController> Player;
	TWeakObjectPtr<AknightMonsterCharacterBase> Trainer;
	TWeakObjectPtr<AActor> OriginalView;
	TWeakObjectPtr<UAbilitySystemComponent> BlockedInput;
	FVector StartPosition = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	FVector SmoothedHead = FVector::ZeroVector;
	EViewHandoff ViewHandoff = EViewHandoff::None;
	bool bOwnsCameraFade = false;
	float FadeElapsed = 0.f;
	float Elapsed = 0.f;
	bool bStarted = false;
	bool bPlaying = false;
	bool bReturning = false;
	bool bRoaring = false;
	bool bPreviousCursor = false;
};

