#pragma once

#include "Components/ActorComponent.h"
#include "Tutorial/KnightTutorialFootfall.h"
#include "KnightTutorialEntrance.generated.h"

class ACineCameraActor;
class AknightMonsterCharacterBase;
class UAnimInstance;
class UAbilitySystemComponent;
class UAnimMontage;
class UAnimSequence;
class UAnimSequenceBase;
class UPointLightComponent;
class UknightRaidIntroLetterbox;

/** 철산 조우 컷신의 길이·카메라 값. 레이드 보스 등장 정의(UknightRaidIntroDefinition)가 맡는 값을 튜토리얼 게임 모드 BP에서 조정한다. */
USTRUCT(BlueprintType)
struct FKnightTutorialEntranceSettings
{
	GENERATED_BODY()

	/** 얼굴 컷에서 카메라가 가슴에서 얼굴로 올라가는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(Units="s", ClampMin="0.1"))
	float FaceRise = 1.25f;
	/** 얼굴이 다 드러난 뒤 포효 전까지 플레이어를 노려보는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(Units="s", ClampMin="0"))
	float FaceHold = 1.1f;
	/** 포효 클립이 끝난 뒤 대기 자세로 숨을 고르며 머무는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(Units="s", ClampMin="0"))
	float RoarTail = .4f;
	/** 터널 시점에서 문간 컷으로 넘어가는 검은 화면 전환의 절반 길이. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(Units="s", ClampMin="0.05"))
	float EntryFadeHalf = .21f;
	/** 플레이어 시점으로 돌아가는 검은 화면 전환의 절반 길이. 레이드 등장의 복귀 시간과 맞춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(Units="s", ClampMin="0.05"))
	float ReturnFadeHalf = .4f;
	/** 문간 컷이 열린 뒤 위아래 레터박스 막이 다 들어오기까지 걸리는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Letterbox", meta=(Units="s", ClampMin="0.01"))
	float LetterboxOpenTime = .3f;
	/** 포효하는 동안 얼굴로 밀고 들어간 끝의 수평 화각. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="20", ClampMax="100"))
	float RoarPushFOV = 60.f;
	/** 포효 시작부터 끝 화각까지 밀고 들어가는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(Units="s", ClampMin="0.1"))
	float RoarPushTime = 2.8f;
	/** 포효 목소리가 터질 때 카메라를 아래로 누르는 거리. 흔들림 설정 배율을 따르며 0이면 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(Units="cm", ClampMin="0"))
	float RoarShake = 1.5f;
};

/** Plays once per visit, on the trainer already placed in the tutorial map. */
UCLASS()
class KNIGHT_API UKnightTutorialEntrance : public UActorComponent
{
	GENERATED_BODY()
public:
	UKnightTutorialEntrance();
	static const FName TrainerHeadBone;
	bool Start(APlayerController& InPlayer, AknightMonsterCharacterBase& InTrainer, const AActor* TunnelExit = nullptr);
	void Abort();
	bool IsPlaying() const { return bPlaying; }
	bool HasPlayed() const { return bStarted; }
	float GetElapsedSeconds() const { return Elapsed; }
	float GetWalkDuration() const;
	/** 문간 컷이 열린 뒤 포효가 시작되는 시각(초). */
	float GetRoarStartSeconds() const;
	/** 레이드 등장처럼 남은 컷을 건너뛰고 검은 화면을 거쳐 플레이어 시점으로 돌아간다. 문간 컷이 열린 뒤에만 받는다. */
	UFUNCTION(BlueprintCallable, Category="Tutorial")
	void Skip();
	FSimpleMulticastDelegate OnFinished;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Presentation")
	FKnightTutorialEntranceSettings Settings;

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	enum class EViewHandoff : uint8 { None, FadeOut, CoveredCut, FadeIn };
	void TickViewHandoff(float DeltaSeconds);
	void UpdateCamera();
	void SetUpDoorwayShot(const AActor* TunnelExit);
	void PlaySoundsInRange(UAnimSequenceBase& Track, float From, float To);
	void UpdateLetterbox(float DeltaSeconds);
	void BeginReturn();
	void Finish(bool bNotify);

	UPROPERTY() FKnightTutorialFootfall Footfall;
	UPROPERTY() TObjectPtr<UAnimSequence> Walk;
	UPROPERTY() TObjectPtr<UAnimSequence> Idle;
	UPROPERTY() TObjectPtr<UAnimMontage> Roar;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> RoarMotion;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> PreviousAnimClass;
	UPROPERTY(Transient) TObjectPtr<ACineCameraActor> Camera;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Fill;
	UPROPERTY(Transient) TObjectPtr<UknightRaidIntroLetterbox> Bars;
	TWeakObjectPtr<APlayerController> Player;
	TWeakObjectPtr<AknightMonsterCharacterBase> Trainer;
	TWeakObjectPtr<AActor> OriginalView;
	TWeakObjectPtr<UAbilitySystemComponent> BlockedInput;
	FVector StartPosition = FVector::ZeroVector;
	FVector OriginalMeshLocation = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	FVector StrideDirection = FVector::ForwardVector;
	FVector DoorwayEye = FVector::ZeroVector;
	FVector DoorwayAim = FVector::ZeroVector;
	FVector FaceEye = FVector::ZeroVector;
	FVector ChestAim = FVector::ZeroVector;
	FVector FaceAim = FVector::ZeroVector;
	float WarningElapsed = 0.f;
	bool bDoorwayVisible = false;
	bool bPlanted = false;
	bool bFaceShot = false;
	EViewHandoff ViewHandoff = EViewHandoff::None;
	bool bOwnsCameraFade = false;
	float FadeElapsed = 0.f;
	float Elapsed = 0.f;
	float LetterboxAge = 0.f;
	float RoarCueAt = -1.f;
	bool bOnCamera = false;
	bool bSkipped = false;
	bool bEntranceInput = false;
	bool bStarted = false;
	bool bPlaying = false;
	bool bReturning = false;
	bool bRoaring = false;
	bool bPreviousCursor = false;
};

