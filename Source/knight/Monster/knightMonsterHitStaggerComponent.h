#pragma once

#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "knightMonsterHitStaggerComponent.generated.h"

class UAbilitySystemComponent;
class UAnimSequence;
class USoundBase;
struct FGameplayEffectSpec;

/**
 * 공격하지 않을 때 맞으면 맞은 방향의 피격 애니메이션을 몸 전체로 재생하고, 그동안 다음 행동을 멈춘다(State.Monster.Reacting).
 * 몸집이 작은 몬스터(튜토리얼 Minotaur)가 맞은 것이 보이게 한다. 공격 중에는 경직하지 않는다(덧셈 움찔 HitFlinch만 보인다).
 * 짧은 시간에 여러 번 경직하면 잠시 경직하지 않아(경직 잠금) 계속 맞기만 하지 않는다.
 * 약공격은 피격 애니메이션 앞부분만 짧게 틀어 움찔만 하고, 강공격(HeavyAttackTags)은 끝까지 틀되 HeavyWeight만큼만 섞는다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent, DisplayName="Knight Monster Hit Stagger"))
class KNIGHT_API UknightMonsterHitStaggerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterHitStaggerComponent();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 방향별 피격 애니메이션. 여러 개면 번갈아 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger")
	TArray<TObjectPtr<UAnimSequence>> Front;

	UPROPERTY(EditDefaultsOnly, Category="Stagger")
	TArray<TObjectPtr<UAnimSequence>> Back;

	/** 왼쪽에서 맞았을 때. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger")
	TArray<TObjectPtr<UAnimSequence>> Left;

	UPROPERTY(EditDefaultsOnly, Category="Stagger")
	TArray<TObjectPtr<UAnimSequence>> Right;

	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0.1))
	float PlayRate = 1.f;

	/**
	 * 끄면 몸 전체 피격 애니메이션을 틀지 않고 경직(행동 멈춤)만 LightDuration 동안 건다.
	 * 맞은 모습은 몬스터 정의의 맞은 뼈 움찔(HitFlinch.bBonePunch)이 보여 준다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Stagger")
	bool bPlayStaggerAnimation = true;

	/** 경직이 시작될 때 SoundAttachName에 붙여 한 번 튼다(신음). 경직하지 않는 피격(덧셈 움찔)에는 나지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger|Sound")
	TObjectPtr<USoundBase> StaggerSound;

	UPROPERTY(EditDefaultsOnly, Category="Stagger|Sound")
	FName SoundAttachName = TEXT("head");

	/** 이 태그가 붙은 공격 어빌리티에 맞으면 강공격 경직, 아니면 약공격 움찔이다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger")
	FGameplayTagContainer HeavyAttackTags;

	/** 강공격 경직을 얼마나 섞을지(1 = 애니메이션 그대로). 나머지는 지금 자세가 남아 동작이 작아진다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0.1, ClampMax=1))
	float HeavyWeight = 0.8f;

	/** 약공격 움찔은 피격 애니메이션 앞부분 이 시간(초)만 틀고 LightBlendOut 동안 원래 자세로 돌아간다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0.05, Units="s"))
	float LightDuration = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0, Units="s"))
	float LightBlendOut = 0.2f;

	/** 약공격 움찔을 얼마나 섞을지. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0.1, ClampMax=1))
	float LightWeight = 0.6f;

	/** 경직이 끝나기 전 이 시간(초)부터 다시 행동할 수 있다(블렌드 아웃과 겹쳐 자연스럽게 이어진다). */
	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0, Units="s"))
	float RecoverEarly = 0.15f;

	/** 이 시간 안에 다시 맞으면 새로 경직하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0, Units="s"))
	float MinInterval = 0.5f;

	/** ChainWindow 안에서 이만큼 경직하면 ArmorTime 동안 경직하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=1))
	int32 MaxChain = 3;

	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0, Units="s"))
	float ChainWindow = 4.f;

	UPROPERTY(EditDefaultsOnly, Category="Stagger", meta=(ClampMin=0, Units="s"))
	float ArmorTime = 3.f;

private:
	void HandleDamaged(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldValue, float NewValue);
	void EndStagger();
	void CutLightStagger();
	UAbilitySystemComponent* GetASC() const;

	FDelegateHandle DamagedHandle;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	double LastStaggerTime = -1.e9;
	double ArmorUntil = -1.e9;
	TArray<double> ChainTimes;
	int32 VariantIndex = 0;
	bool bStaggering = false;
	FTimerHandle EndTimer;
	FTimerHandle CutTimer;
	TWeakObjectPtr<UAnimMontage> LightMontage;
};
