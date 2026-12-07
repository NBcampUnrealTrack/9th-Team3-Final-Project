#pragma once

#include "CoreMinimal.h"
#include "knightMonsterRushEffects.generated.h"

class ACharacter;
class UAudioComponent;
class UknightAttackTrailComponent;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;

/** 달리는 동안 뼈 끝에서 뒤로 남기는 가는 꼬리 하나. Base → Tip 뼈 중 Tip 쪽 끝만 띠로 그린다. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterRushTrail
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category="Trail")
	FName BaseSocket;

	UPROPERTY(EditDefaultsOnly, Category="Trail")
	FName TipSocket;

	/** Base에서 Tip 쪽으로 이만큼(0~1) 올라간 곳부터 그린다. 1에 가까울수록 꼬리가 가늘다. */
	UPROPERTY(EditDefaultsOnly, Category="Trail", meta=(ClampMin=0, ClampMax=0.99))
	float BaseRatio = 0.93f;

	/** 꼬리 길이는 대략 달리는 속도 x Lifetime이다. */
	UPROPERTY(EditDefaultsOnly, Category="Trail", meta=(ClampMin=0.05, Units="s"))
	float Lifetime = 0.35f;
};

/**
 * 돌진처럼 빠르게 달려드는 공격의 연출. 몸에 바람 줄기(WindEffect)를 붙이거나 뼈 끝에서 가는 꼬리(Trails)를 남기고, 땅에 닿아 있는 동안 몸 뒤에
 * 흙먼지(TrailDust)를 일정 간격으로 남기고, 달리는 동안 발구름 루프(LoopSound)를 몸에 붙여 튼다. 같은 달리기 애니메이션이라도 공격으로 달려드는 것임을 보여 준다.
 * 어빌리티가 Start, Tick, Stop을 부른다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterRushEffects
{
	GENERATED_BODY()

	/** 캡슐(스케일 1)에 붙는 바람 줄기. */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<UNiagaraSystem> WindEffect;

	/** 바람 줄기 위치(액터 기준, X가 정면). */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	FVector WindOffset = FVector::ZeroVector;

	/**
	 * 날개 끝·꼬리 끝처럼 실루엣 가장자리에서 뒤로 남는 가는 꼬리. 월드에 남으므로 몸 위를 가로지르지 않는다.
	 * 끝 쪽이 느리면(TrailMinSpeed 아래) 그리지 않아 멈출 때 꼬리가 뭉치지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TArray<FknightMonsterRushTrail> Trails;

	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<UMaterialInterface> TrailMaterial;

	/** 있으면 몬스터가 분노 중일 때 TrailMaterial 대신 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<UMaterialInterface> EnragedTrailMaterial;

	UPROPERTY(EditDefaultsOnly, Category="Effects", meta=(ClampMin=0, Units="cm/s"))
	float TrailMinSpeed = 1200.f;

	UPROPERTY(EditDefaultsOnly, Category="Effects", meta=(ClampMin=0, Units="cm/s"))
	float TrailFullSpeed = 2200.f;

	/** 몸 뒤 바닥에 남기는 흙먼지. 붙이지 않고 월드에 스폰한다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<UNiagaraSystem> TrailDust;

	/** 흙먼지 위치(액터 기준, X가 정면). 높이는 캡슐 바닥이다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	FVector TrailDustOffset = FVector(-300.f, 0.f, 0.f);

	UPROPERTY(EditDefaultsOnly, Category="Effects", meta=(ClampMin=0.05, Units="s"))
	float TrailDustInterval = 0.2f;

	/**
	 * 달리는 동안 이 뼈(발가락 끝 등)가 바닥(캡슐 바닥 높이)에서 FootContactHeight 안으로 내려오는 순간마다 FootStepEffect를 그 아래 바닥에 낸다.
	 * 이펙트는 로컬 +X가 달리는 반대쪽을 보게 돌려 낸다(뒤로 차 내는 흙). 루프 구간 박자와 관계없이 실제로 디딜 때 나온다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TArray<FName> FootBones;

	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<UNiagaraSystem> FootStepEffect;

	/** 있으면 몬스터가 분노 중일 때 FootStepEffect 대신 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<UNiagaraSystem> EnragedFootStepEffect;

	/** 뼈는 살 안쪽에 있으니 발 두께만큼 준다. 디딘 뒤 이 높이보다 FootLiftMargin 더 올라가야 다음 디딤으로 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects", meta=(ClampMin=0, Units="cm"))
	float FootContactHeight = 40.f;

	UPROPERTY(EditDefaultsOnly, Category="Effects", meta=(ClampMin=0, Units="cm"))
	float FootLiftMargin = 50.f;

	/** 달리는 동안 몸에 붙여 반복 재생하는 소리. 반복(Looping)으로 설정된 사운드여야 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects")
	TObjectPtr<USoundBase> LoopSound;

	/** Stop에서 LoopSound가 잦아드는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Effects", meta=(ClampMin=0, Units="s"))
	float LoopSoundFadeOut = 0.4f;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 몸 뒤 바람 줄기(WindEffect)를 붙인다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 WindMinQuality = 0;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 땅 흙먼지(TrailDust)를 남긴다. */
	UPROPERTY(EditDefaultsOnly, Category="Effects|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 TrailDustMinQuality = 0;

	/** 중간(1) 품질일 때 TrailDust 스케일에 곱하는 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Effects|Scalability", meta=(ClampMin=0.1))
	float MediumTrailDustScale = 1.f;

	void Start(ACharacter& Character);
	/** bGrounded가 false면(공중) 흙먼지를 남기지 않는다. */
	void Tick(ACharacter& Character, float DeltaTime, bool bGrounded);
	/** 바람 줄기·꼬리·루프 소리를 끈다. 남은 줄기와 꼬리는 수명까지 남았다가 사라진다. */
	void Stop();

	bool IsActive() const { return bActive; }

private:
	TWeakObjectPtr<UNiagaraComponent> Wind;
	TArray<TWeakObjectPtr<UknightAttackTrailComponent>> TrailComponents;
	/** FootBones와 같은 순서. 지금 바닥을 디디고 있는지. */
	TArray<bool> FootDown;
	TObjectPtr<UNiagaraSystem> ActiveFootStep;

	void TickFootSteps(ACharacter& Character, float GroundZ);
	TWeakObjectPtr<UAudioComponent> LoopAudio;
	float DustTimer = 0.f;
	bool bActive = false;
};
