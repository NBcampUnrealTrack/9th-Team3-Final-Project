#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "knightStatusFeedbackComponent.generated.h"

class UAbilitySystemComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class USoundBase;

/**
 * 상태이상 하나의 피드백 설정. 걸려 있는 동안 몸 색·테두리와 화면 가장자리 색을 내고, 걸릴 때·풀릴 때 한 번씩 알린다.
 * 값은 모두 조정용이다(데이터 에셋 UknightStatusFeedbackSet에서 고친다).
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightStatusFeedback
{
	GENERATED_BODY()

	/**
	 * 걸려 있는 동안 어빌리티 시스템에 붙어 있는 태그. 이 태그가 생기면 시작하고 없어지면 끝난다.
	 * 화상은 GameplayCue.Burn(화상 효과가 걸린 동안 켜 두는 큐 태그)을 쓴다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Status")
	FGameplayTag StatusTag;

	/** 몸에 겹쳐 그릴 머티리얼(본체·장착 파츠·무기). 비우면 몸 효과가 없다. BodyColorParameter·BodyIntensityParameter 값을 받는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	TObjectPtr<UMaterialInterface> BodyOverlay;

	/** 몸 테두리·달아오른 색. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	FLinearColor BodyColor = FLinearColor(6.f, 1.2f, 0.2f, 1.f);

	/** 몸 효과 세기(1 = 머티리얼 그대로). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body", meta=(ClampMin=0))
	float BodyIntensity = 0.3f;

	/** 몸 효과가 숨 쉬듯 밝아졌다 어두워지는 정도(0 = 고정, 0.3 = ±30%)와 한 번 오가는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body", meta=(ClampMin=0, ClampMax=1))
	float BodyPulseAmount = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body", meta=(ClampMin=0.05, Units="s"))
	float BodyPulseTime = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	FName BodyColorParameter = TEXT("Color");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	FName BodyIntensityParameter = TEXT("Intensity");

	/** 화면 테두리 전체에 끼는 색(바깥으로 갈수록 진함). 세기 0이면 화면 효과가 없다. 카메라 매니저의 상태이상 테두리(HoldStatusEdge)를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Screen")
	FLinearColor ScreenTint = FLinearColor(1.f, 0.25f, 0.05f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Screen", meta=(ClampMin=0, ClampMax=1))
	float ScreenStrength = 0.45f;

	/** 걸려 있는 동안 화면 가장자리가 한 번씩 조여 오는 간격(초). 지속 피해 주기와 맞추면 피해가 들어가는 박자로 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Screen", meta=(ClampMin=0.1, Units="s"))
	float ScreenPulseInterval = 0.5f;

	/** 걸리는 순간 몸 효과가 잠깐 이 배율로 밝아졌다가 ApplyFlashTime 동안 돌아온다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove", meta=(ClampMin=1))
	float ApplyFlashScale = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove", meta=(ClampMin=0.01, Units="s"))
	float ApplyFlashTime = 0.4f;

	/** 걸릴 때·풀릴 때 한 번 나는 소리. 비우면 소리 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove")
	TObjectPtr<USoundBase> ApplySound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove")
	TObjectPtr<USoundBase> RemoveSound;
};

/** 상태이상별 피드백 목록. 새 상태이상은 여기에 한 줄 추가하면 된다. 여러 개가 같이 걸리면 위에 있는 것이 보인다. */
UCLASS(BlueprintType)
class KNIGHT_API UknightStatusFeedbackSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status", meta=(TitleProperty="StatusTag"))
	TArray<FknightStatusFeedback> Statuses;
};

/**
 * 상태이상(화상 등)에 걸린 것을 플레이어가 알아채게 한다. 연출 전용이다(피해·판정과 상관없음).
 *
 * 쓰는 법: 나이트(AknightCharacter)가 기본으로 가진다. BP_Knight의 StatusFeedback 컴포넌트에서 FeedbackSet을 고른다.
 * - 목록의 StatusTag가 어빌리티 시스템에 생기면: 걸리는 소리 + 몸에 겹치기 머티리얼(테두리·달아오른 색) + 화면 가장자리 색.
 * - 걸려 있는 동안: 몸 효과가 숨 쉬듯 변하고, 화면 가장자리가 ScreenPulseInterval마다 조여 온다.
 * - 태그가 없어지면: 몸 효과를 지우고 풀리는 소리를 낸다. 화면 가장자리는 카메라 쪽에서 스스로 걷힌다.
 *
 * 몸 겹치기는 다른 겹치기(파괴 부위 그을림, 슈퍼아머 빛남)가 없는 메시에만 넣고, 슈퍼아머가 켜지는 동안에는 비켜 준다.
 * 화면 효과와 소리는 이 캐릭터를 조종하는 로컬 플레이어에게만 낸다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightStatusFeedbackComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightStatusFeedbackComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 상태이상별 설정. 비우면 아무것도 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback")
	TObjectPtr<UknightStatusFeedbackSet> FeedbackSet;

	/** 장착이 바뀌어 새로 생긴 메시에 몸 효과를 다시 입히는 간격(초). */
	UPROPERTY(EditDefaultsOnly, Category="Status Feedback", meta=(ClampMin=0.05, Units="s"))
	float OverlayRefreshInterval = 0.25f;

private:
	/** 목록의 태그가 생기거나 없어질 때. */
	void HandleStatusTagChanged(const FGameplayTag Tag, int32 NewCount);

	/** 슈퍼아머가 켜지면 몸 겹치기를 비켜 주고, 꺼지면 다시 입힌다. */
	void HandleSuperArmorChanged(const FGameplayTag Tag, int32 NewCount);

	/** 지금 걸려 있는 것 중 목록에서 가장 위에 있는 것으로 보이는 효과를 맞춘다. */
	void RefreshActiveStatus(bool bPlaySounds);

	/** 겹치기가 없는 메시에 몸 효과를 입힌다. */
	void ApplyOverlay();

	/** 이 컴포넌트가 입힌 몸 효과만 지운다(그 사이 다른 겹치기로 바뀐 메시는 그대로 둔다). */
	void ClearOverlay();

	/** 이 캐릭터를 조종하는 로컬 플레이어인지. */
	bool IsLocallyViewed() const;

	const FknightStatusFeedback* GetActiveStatus() const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> OverlayInstance;

	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
	TArray<TWeakObjectPtr<UMeshComponent>> OverlayMeshes;
	TMap<FGameplayTag, FDelegateHandle> TagHandles;
	FDelegateHandle SuperArmorHandle;

	/** 보이는 상태이상의 목록 번호. 없으면 INDEX_NONE. */
	int32 ActiveIndex = INDEX_NONE;
	bool bSuperArmor = false;
	float ActiveTime = 0.f;
	float OverlayRefreshAge = 0.f;
	float ScreenPulseAge = 0.f;
};
