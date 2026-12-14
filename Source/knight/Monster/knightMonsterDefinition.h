#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Monster/knightMonsterReadout.h"
#include "knightMonsterDefinition.generated.h"

class UAnimMontage;
class UMaterialInterface;
class UAnimSequence;
class UGameplayEffect;
class UknightAbilitySet;
class UknightAbilityTagRelationshipMapping;
class UknightGameplayAbility_MonsterAttack;
class UknightMonsterPartData;
class UNiagaraSystem;
class UPhysicsAsset;
class USoundBase;
class UCameraShakeBase;

/** 몬스터 기준으로 공격이 들어온 쪽. */
UENUM(BlueprintType)
enum class EknightHitSide : uint8
{
	Front,
	Back,
	Left,
	Right
};

/**
 * 맞을 때마다 지금 동작 위에 덧셈으로 얹는 움찔(Knight Hit Flinch 애님 노드). 공격이 들어온 쪽마다 피격 애니메이션 하나.
 * 공격을 끊지 않는 연출이다. 애니메이션이 비어 있는 쪽은 움찔하지 않는다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterHitFlinch
{
	GENERATED_BODY()

	/** 정면에서 맞았을 때(몸이 뒤로 젖혀지는 애니메이션). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch")
	TObjectPtr<UAnimSequence> Front;

	/** 뒤에서 맞았을 때(몸이 앞으로 쏠리는 애니메이션). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch")
	TObjectPtr<UAnimSequence> Back;

	/** 왼쪽에서 맞았을 때(몸이 오른쪽으로 밀리는 애니메이션). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch")
	TObjectPtr<UAnimSequence> Left;

	/** 오른쪽에서 맞았을 때(몸이 왼쪽으로 밀리는 애니메이션). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch")
	TObjectPtr<UAnimSequence> Right;

	/** 피해가 0이면 MinStrength, FullDamage 이상이면 MaxStrength(피격 애니메이션을 얼마나 얹을지, 1 = 그대로). 그 사이는 비례. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=1))
	float FullDamage = 60.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=0, ClampMax=1))
	float MinStrength = 0.06f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=0, ClampMax=1))
	float MaxStrength = 0.15f;

	/** 피격 애니메이션 재생 속도. 큰 몬스터는 짧고 날카롭게 움찔하도록 빠르게 돌린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=0.1))
	float PlayRate = 2.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=0, Units="s"))
	float BlendIn = 0.05f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=0, Units="s"))
	float BlendOut = 0.3f;

	/** 이 시간 안에 다시 맞으면 더 센 타격일 때만 처음부터 다시 움찔한다(연타에 자세가 계속 튀지 않게). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch", meta=(ClampMin=0, Units="s"))
	float MinInterval = 0.15f;

	/**
	 * 이 태그를 가진 공격 어빌리티로 맞으면 강공격 움찔을 쓴다(플레이어 강공격은 Ability.Attack.Heavy).
	 * 비어 있으면 공격 종류를 나누지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Heavy", meta=(Categories="Ability"))
	FGameplayTagContainer HeavyAttackTags;

	/** 강공격 움찔 세기 배율(피해량으로 정한 세기에 곱한다, 최대 1). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Heavy", meta=(ClampMin=1))
	float HeavyStrengthScale = 1.5f;

	/** 강공격 움찔 재생 속도 배율. 0.5면 두 배 길게 움찔한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Heavy", meta=(ClampMin=0.1, ClampMax=1))
	float HeavyPlayRateScale = 0.5f;

	/** 이 태그 중에는 움찔 세기에 WeakStrengthScale을 곱한다(잔열 다운: 쓰러진 몸이 크게 튀지 않게). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Weak", meta=(Categories="State"))
	FGameplayTagContainer WeakTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Weak", meta=(ClampMin=0, ClampMax=1))
	float WeakStrengthScale = 0.5f;

	/**
	 * 켜면 몸 전체 피격 애니메이션 대신 맞은 뼈(와 그 부모 일부)만 맞은 쪽에서 밀려 짧게 젖혔다가 되돌아온다.
	 * 몸집이 작아 몸 전체가 흔들리면 어색한 몬스터(철산)에 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Bone Punch")
	bool bBonePunch = false;

	/** 피해가 0일 때와 FullDamage 이상일 때 젖히는 각도. 강공격은 HeavyStrengthScale을 곱한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Bone Punch", meta=(ClampMin=0, Units="deg", EditCondition="bBonePunch"))
	float BonePunchMinAngle = 5.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Bone Punch", meta=(ClampMin=0, Units="deg", EditCondition="bBonePunch"))
	float BonePunchMaxAngle = 14.f;

	/** 젖혔다가 원래 자세로 돌아오기까지 걸리는 시간. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Bone Punch", meta=(ClampMin=0.05, Units="s", EditCondition="bBonePunch"))
	float BonePunchTime = 0.3f;

	/** 젖히는 각도 중 부모 뼈가 나눠 맡는 몫. 맞은 뼈만 꺾여 관절이 부러져 보이지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Flinch|Bone Punch", meta=(ClampMin=0, ClampMax=0.9, EditCondition="bBonePunch"))
	float BonePunchParentShare = 0.4f;
};

/** 몬스터가 살아 있는 동안 몸에 붙여 계속 트는 소리 하나. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterLoopSound
{
	GENERATED_BODY()

	/** 반복(Looping)으로 설정된 사운드여야 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound")
	TObjectPtr<USoundBase> Sound;

	/** 붙일 뼈나 소켓. None이면 메시 원점. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound")
	FName AttachName;

	/** 켜면 처음부터가 아니라 첫 타깃을 찾았을 때(교전 시작) 튼다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound")
	bool bWaitForEngage = false;

	/** 이 태그가 붙어 있는 동안은 소리를 줄여 둔다(포효·다운 같은 반응 중에 그르렁이 겹치지 않게). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound")
	FGameplayTagContainer MuteTags;

	/** 비어 있지 않으면 이 태그 중 하나가 붙어 있을 때만 들린다(그로기 중 숨소리, 결정 거두기 충전음). MuteTags가 우선한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound")
	FGameplayTagContainer RequiredTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound", meta=(ClampMin=0, Units="s"))
	float FadeTime = 0.5f;

	/**
	 * 0보다 크면 내내 들리게 두지 않고 이 시간만큼만 들린 뒤 RestTime 동안 줄여 둔다(가끔 그르렁거리는 소리).
	 * 짧은 반복음이 계속 깔리면 같은 소리가 되풀이되는 게 귀에 띄어서 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound", meta=(ClampMin=0, Units="s"))
	float BurstTime = 0.f;

	/** BurstTime을 쓸 때 다시 들릴 때까지 쉬는 시간. 매번 이 범위에서 무작위로 고른다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Sound", meta=(EditCondition="BurstTime > 0"))
	FFloatInterval RestTime = FFloatInterval(6.f, 10.f);
};

/**
 * 분노 동안 몸 색을 바꾸는 머티리얼 전환(흑관 흰색 ↔ 검은색). Material은 두 상태의 텍스처를 함께 가진 전환용 머티리얼로,
 * SpreadOrigin(번지기 시작점, 월드), SpreadRadius(번진 반경), SpreadInvert(1이면 원래 색이 번짐: 분노 해제) 파라미터를 받는다.
 * 분노 진입은 TriggerMontage가 TriggerTime에 닿을 때(포효 절정), 해제는 분노가 풀리는 즉시 시작한다. Material이 비어 있으면 쓰지 않는다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterEnrageMaterial
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material")
	TObjectPtr<UMaterialInterface> Material;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material", meta=(ClampMin=0))
	int32 MaterialIndex = 0;

	/** 번지기 시작하는 뼈나 소켓. 매 프레임 그 위치를 따라간다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material")
	FName OriginSocket;

	/** 분노 진입 전환을 시작할 몽타주(분노 포효)와 그 위치(초). 비어 있으면 분노가 시작될 때 바로 번진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material")
	TObjectPtr<UAnimMontage> TriggerMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material", meta=(ClampMin=0, Units="s"))
	float TriggerTime = 0.f;

	/** 포효가 이 시간 안에 나오지 않으면(다운 등으로 밀림) 그냥 번진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material", meta=(ClampMin=0, Units="s"))
	float FallbackDelay = 20.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material", meta=(ClampMin=0.05, Units="s"))
	float EnterTime = 1.8f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material", meta=(ClampMin=0.05, Units="s"))
	float ExitTime = 1.5f;

	/** 다 번졌을 때의 반경. 시작점에서 몸 끝까지 덮을 만큼 크게 잡는다(경계 노이즈 포함). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material", meta=(ClampMin=1, Units="cm"))
	float MaxRadius = 3500.f;

	/** 진입 전환이 시작되는 순간 OriginSocket에 붙여 한 번 내는 효과(몸에서 기운이 터져 나옴). 비우면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material|Effect")
	TObjectPtr<UNiagaraSystem> EnterEffect;

	/** 진입 전환부터 분노가 풀릴 때까지 OriginSocket에 붙여 두는 계속 생성 효과(몸에서 피어오르는 기운). 비우면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enrage Material|Effect")
	TObjectPtr<UNiagaraSystem> LoopEffect;
};

/**
 * 걸을 때 발이 땅을 딛는 순간 발밑에 이는 작은 흙먼지. 발마다 발 고정 커브(FootLock_<발 뼈>)가 Threshold를 넘어서는 순간을
 * 딛는 순간으로 본다(걷기 블렌드스페이스, 회전 애니에 구운 커브). 노티파이를 넣지 않아도 걸음과 맞는다. Effect가 비어 있으면 쓰지 않는다.
 * 몽타주가 없을 때(걷기·둘레 걷기)는 수평 속도가 MinSpeed 이상일 때만, 몽타주 중에는 AllowedMontages(회전)일 때만 낸다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterFootDust
{
	GENERATED_BODY()

	/** 발밑에 스폰하는 일회성 먼지. 바닥 위치에 회전 없이, Scale 배율로 스폰한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust")
	TObjectPtr<UNiagaraSystem> Effect;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust", meta=(ClampMin=0.01))
	float Scale = 1.f;

	/** 먼지를 내는 발 뼈. 커브 이름은 FootLock_ + 뼈 이름이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust")
	TArray<FName> Feet;

	/** 발 고정 커브가 이 값을 아래에서 위로 넘는 순간이 딛는 순간이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust", meta=(ClampMin=0.01, ClampMax=1))
	float Threshold = 0.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float MinSpeed = 50.f;

	/** 이 몽타주 중에는 속도와 상관없이 낸다(제자리 회전). 다른 몽타주(공격 등) 중에는 내지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust")
	TArray<TObjectPtr<UAnimMontage>> AllowedMontages;

	/** 같은 발이 다시 먼지를 내기까지의 최소 간격. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust", meta=(ClampMin=0, Units="s"))
	float MinInterval = 0.3f;

	/** 발에서 이 거리 안에 바닥이 없으면(공중) 내지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust", meta=(ClampMin=1, Units="cm"))
	float MaxGroundDistance = 400.f;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 발먼지를 낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 MinEffectsQuality = 1;

	/** 중간(1) 품질일 때 발먼지 스케일에 곱하는 배율. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Foot Dust|Scalability", meta=(ClampMin=0.1))
	float MediumScaleMultiplier = 0.65f;
};

/**
 * 다운 래그돌 관절 설정 하나. Bones의 뼈를 자식으로 하는(그 뼈 바디가 매달린) 관절과 그 뼈 바디에 적용한다.
 * 당기는 힘은 애니메이션 자세 쪽으로 거는 가속도 드라이브라 몬스터 크기·질량과 상관없이 같은 세기다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterDownRagdollJoint
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll")
	TArray<FName> Bones;

	/** 꺾이는 각도 한계(도). 0이면 피직스 에셋 값 그대로. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll", meta=(ClampMin=0, ClampMax=179, Units="Degrees"))
	float SwingLimitDegrees = 0.f;

	/** 비틀리는 각도 한계(도). 0이면 피직스 에셋 값 그대로. 날개가 뒤집혀 위로 접히지 않게 작게 둔다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll", meta=(ClampMin=0, ClampMax=179, Units="Degrees"))
	float TwistLimitDegrees = 0.f;

	/** 애니메이션 자세로 당기는 세기(가속도 스프링, 1/s²). 클수록 뼈처럼 곧고, 작을수록 중력에 처진다. 0이면 당기지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll", meta=(ClampMin=0))
	float DriveStrength = 0.f;

	/** 당김의 감쇠(1/s). 대략 2 x sqrt(DriveStrength)면 출렁이지 않고 자리를 잡는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll", meta=(ClampMin=0))
	float DriveDamping = 0.f;

	/** 이 뼈 바디의 회전 감쇠. 음수면 피직스 에셋 값 그대로. 펄럭임을 줄일 때 올린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll")
	float AngularDamping = -1.f;
};

/**
 * 탈진(State.Monster.Exhausted) 진입·유지를 플레이어가 바로 알아보게 하는 연출. 탈진 몽타주가 없는 몬스터(잔향)에 쓴다.
 * 진입 순간: EnterEffects(소켓에 붙여 한 번), EnterSound, 화면 충격(ScreenShockwave, 몬스터 위치에서 퍼지는 고리), 카메라 흔들림.
 * 유지: 탈진 동안 LoopEffect를 붙여 두고 탈진이 끝나면 끈다. 비운 항목은 쓰지 않는다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterExhaustFeedback
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	TArray<TObjectPtr<UNiagaraSystem>> EnterEffects;

	/** EnterEffects를 붙일 소켓. 없으면 액터 위치. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	FName EnterSocket;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback", meta=(ClampMin=0.01))
	float EnterEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	TObjectPtr<USoundBase> EnterSound;

	/** 진입 순간 화면 충격 세기(UknightCameraModifier_RoarShockwave 버스트, 1 = 큰 착지 정도). 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback", meta=(ClampMin=0))
	float ScreenShockwave = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	TSubclassOf<UCameraShakeBase> CameraShake;

	/** 카메라 흔들림이 다 들어가는 거리와 사라지는 거리(cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback", meta=(ClampMin=0, Units="cm"))
	float CameraShakeInnerRadius = 1500.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback", meta=(ClampMin=0, Units="cm"))
	float CameraShakeOuterRadius = 6000.f;

	/** 탈진 동안 붙여 두는 효과(가쁜 숨, 흐트러진 기운). 계속 생성하는 시스템을 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	TObjectPtr<UNiagaraSystem> LoopEffect;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	FName LoopSocket;

	/** LoopSocket 공간의 위치·회전. 효과의 로컬 +X가 입 앞을 보게 맞춘다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	FVector LoopOffset = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback")
	FRotator LoopRotation = FRotator::ZeroRotator;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Exhaust Feedback", meta=(ClampMin=0.01))
	float LoopEffectScale = 1.f;
};

/**
 * 다운 동안 날개·꼬리를 래그돌로 늘어뜨린다. 다운 애니메이션의 CurveName 커브(0~1)가 0보다 크면 켜고,
 * RootBones 아래 바디만 물리로 시뮬레이션하며 커브 값을 물리 블렌드 가중치로 쓴다(쓰러지며 서서히 처지고 일어나며 애니로 돌아온다).
 * 몸통·다리·머리는 애니메이션 그대로다. 켜는 동안 메시 피직스 에셋을 PhysicsAsset(관절이 있는 래그돌용)으로 바꾸고 끝나면 되돌린다.
 * PhysicsAsset이 비어 있거나 RootBones가 없으면 쓰지 않는다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterDownRagdoll
{
	GENERATED_BODY()

	/** 래그돌 동안 쓰는 피직스 에셋. 게임용과 같은 피격 바디에 RootBones 아래 관절이 있어야 한다. 몸통 바디는 Kinematic으로 둔다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll")
	TObjectPtr<UPhysicsAsset> PhysicsAsset;

	/** 이 뼈들 아래(자신 포함) 바디를 시뮬레이션한다. 날개 앞팔, 꼬리 둘째 마디 등. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll")
	TArray<FName> RootBones;

	/** 래그돌 세기(0~1)를 주는 애니메이션 커브. 다운 시퀀스에 구워 둔다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll")
	FName CurveName = TEXT("CreatureDownPhysics");

	/** 다운 중(CurveName 커브 비례) 골반과 다리를 바닥 쪽으로 낮추는 거리(cm). 옆으로 쓰러진 몸통이 살짝 바닥에 눌러 앉게 한다. 0이면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll", meta=(ClampMin=0, Units="cm"))
	float DownPelvisSink = 0.f;

	/**
	 * 다운 바닥 맞춤: 누워 있는 동안(CurveName 커브 비례) 이 뼈들의 몸통 바디(피직스 에셋 도형)가 바닥에 닿도록 몸을 내리고 기울인다.
	 * 다운 애니메이션은 평지 기준으로 만들어도 몸통이 바닥에서 떠 있거나(흑관 골반 관절 1.5~1.9m) 경사에서 한쪽이 묻힌다.
	 * 바디 아래면 높이와 그 아래 지면을 매 프레임 재서 (1) 아래면이 이루는 기울기를 지면에 맞추고 (2) 가장 낮은 점이 지면에 닿게 내린다.
	 * 다리는 몸과 같이 움직이되 바닥 아래로 들어가지 않게 IK로 받친다. 머리·꼬리·날개는 애니메이션(래그돌) 그대로 몸에 따라온다.
	 * 비우면 쓰지 않는다. 고정 연출이라 물리 시뮬레이션 없이 매 프레임 같은 결과가 나온다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll|Ground Fit")
	TArray<FName> GroundFitBones;

	/** 바닥 맞춤으로 몸을 내리는 최대 거리(cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll|Ground Fit", meta=(ClampMin=0, Units="cm"))
	float GroundFitMaxSink = 300.f;

	/** 몸통이 지면에 묻혀 있을 때 올리는 최대 거리(cm). 경사 위쪽에 묻힌 몸을 꺼낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll|Ground Fit", meta=(ClampMin=0, Units="cm"))
	float GroundFitMaxRaise = 150.f;

	/** 몸통 아래면 기울기를 지면에 맞추는 최대 각도. 0이면 내리기만 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll|Ground Fit", meta=(ClampMin=0, ClampMax=45, Units="deg"))
	float GroundFitMaxTilt = 12.f;

	/** 바디 아래면이 지면에서 떨어져 있을 높이(cm). 음수면 그만큼 눌러 앉힌다(몸무게로 흙에 파묻힌 느낌). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll|Ground Fit", meta=(Units="cm"))
	float GroundFitClearance = 0.f;

	/**
	 * 뼈 묶음별 관절 설정. 관절의 자식 뼈가 처음으로 들어 있는 항목을 쓴다. 어느 항목에도 없으면 피직스 에셋 값 그대로다.
	 * 날개는 손가락을 곧게(작은 한계, 강한 당김) 두고 팔꿈치만 처지게(넓은 한계, 약한 당김) 해야 막이 천처럼 펄럭이지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Ragdoll")
	TArray<FknightMonsterDownRagdollJoint> Joints;
};

/**
 * 누워 있는 동안 몸이 바닥에 닿은 자리에 낮게 까는 효과(흙먼지·잔불·열기). DownRagdoll.CurveName 커브가 Threshold를 넘는 동안 켠다.
 * 효과는 StartBone→EndBone 선 아래 바닥에 두고 로컬 +X를 그 선(EndBone → StartBone) 방향으로 돌린다. Effects가 비어 있으면 쓰지 않는다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterDownContact
{
	GENERATED_BODY()

	/** 계속 생성하는 시스템을 쓴다. 꺼지면 남은 입자는 제 수명대로 사라진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact")
	TArray<TObjectPtr<UNiagaraSystem>> Effects;

	/** 바닥에 닿은 몸통 선의 양 끝 뼈. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact")
	FName StartBone = TEXT("chest");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact")
	FName EndBone = TEXT("pelvis");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact", meta=(ClampMin=0.01))
	float EffectScale = 1.f;

	/** 바닥에서 띄우는 높이(cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact", meta=(Units="cm"))
	float HeightOffset = 0.f;

	/** 다운 커브가 이 값 이상인 동안 켠다(쓰러지며 바닥에 닿은 뒤부터 일어나기 시작할 때까지). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact", meta=(ClampMin=0, ClampMax=1))
	float Threshold = 0.5f;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 바닥 접촉 효과를 켠다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Down Contact|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 MinEffectsQuality = 1;
};

/**
 * Everything that defines a monster species, separate from its Blueprint (mesh, anim BP, StateTree).
 * Starting attributes (Health, AttackPower, Poise, Rage limits) come from an init effect in an ability set.
 */
UCLASS(BlueprintType, Const)
class KNIGHT_API UknightMonsterDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/** 저장·검사 때 빈 참조와 서로 어긋난 값을 알린다 (#766). */
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Monster")
	FText DisplayName;

	/** Attack moves, reactions and the attribute init effect. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Abilities")
	TArray<TObjectPtr<const UknightAbilitySet>> AbilitySets;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Abilities")
	TObjectPtr<UknightAbilityTagRelationshipMapping> TagRelationshipMapping;

	/**
	 * 어려움 퀘스트의 최대 체력. 0이면 일반 체력 x 어려움 배율(1.5)을 쓴다.
	 * 체력만 따로 맞출 때 쓴다. 공격력과 그로기 배율은 그대로 공통 배율을 따른다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Abilities", meta=(ClampMin=0))
	float HardMaxHealth = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Parts")
	TObjectPtr<const UknightMonsterPartData> PartData;

	/** Applied when Rage fills: grants State.Monster.Enraged for a duration and resets Rage. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	TSubclassOf<UGameplayEffect> EnrageEffect;

	/**
	 * 최대 체력의 이 비율만큼 피해를 받으면 Rage가 가득 차 EnrageEffect가 걸린다(0.2 = 체력 20%마다). 0이면 피해로 Rage가 오르지 않는다.
	 * State.Monster.Enraged 동안 받은 피해는 쌓지 않는다. 분노가 끝나며 Rage가 0이 된 뒤부터 다시 쌓인다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=1))
	float RageFullDamageRatio = 0.f;

	/**
	 * 분노(EnrageEffect)가 끝나기 전 마지막으로 반드시 쓰는 공격(잔향: 공명해방 끝의 강화 물 회오리).
	 * 남은 시간이 EnrageFinaleLeadTime 이하가 되면 다른 공격을 고르지 않고, 지금 공격이 끝나는 대로 쓴다(공중 공격이면 먼저 이륙).
	 * 이 공격이 끝나거나 지쳐 내려앉을 때(State.Monster.Collapsed)까지 분노를 유지한다. 비우면 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	TSubclassOf<UknightGameplayAbility_MonsterAttack> EnrageFinaleAttack;

	/** 켜면 자연 만료 직전의 피날레를 예약하지 않는다. 체력 문턱에서 사용할 공격 지정은 유지한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnrageFinaleAttack != nullptr"))
	bool bOnlyTriggerFinaleFromThreshold = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnrageFinaleAttack != nullptr", ClampMin=0, Units="s"))
	float EnrageFinaleLeadTime = 8.f;

	/**
	 * 체력이 최대 체력의 이 비율 이하일 때만 EnrageFinaleAttack을 쓴다(흑관 결정 거두기: 0.4). 1이면 항상 쓴다.
	 * 분노 중 체력이 이 아래로 떨어지면 그 분노부터 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnrageFinaleAttack != nullptr", ClampMin=0, ClampMax=1))
	float EnrageFinaleMaxHealthRatio = 1.f;

	/**
	 * 앞 마무리 공격이 시작된 뒤 이 시간이 지나야 다시 쓴다. 그 전에 끝나는 분노는 마무리 공격 없이 평소처럼 끝난다.
	 * 분노가 자주 오면 마무리 공격(흑관 결정 거두기)도 그만큼 잦아져 피로해지는 것을 막는다. 0이면 제한 없음.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnrageFinaleAttack != nullptr", ClampMin=0, Units="s"))
	float EnrageFinaleCooldown = 0.f;

	/** 한 몬스터가 마무리 공격을 쓰는 최대 횟수(한 전투). 0이면 제한 없음. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnrageFinaleAttack != nullptr", ClampMin=0))
	int32 EnrageFinaleMaxCount = 0;

	/** 분노에 들어가기 전에 날아오른다(잔향: 공명해방 포효를 공중에서). 공중 턴(AirTurn)이 있는 몬스터만. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	bool bEnrageTakeOffFirst = false;

	/**
	 * 분노가 시작되고 진입 포효가 끝나면 다른 공격보다 먼저 쓰는 공격(흑관: 광역 궁극기). 기다리는 동안 AI는 다른 공격을 고르지 않는다.
	 * 사거리·각도는 보지 않으므로 Selection에서 bOnlyAsFollowUp을 켜 평소에는 고르지 않게 둔다. 비우면 쓰지 않는다.
	 * StateTree 밖에서 발동하므로 공격의 bHoldPosition을 켜 둔다. 꺼져 있으면 StateTree가 공격 도중 타깃을 쫓거나 회전 몽타주로
	 * 몸을 돌려 공격 몽타주를 덮어쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	TSubclassOf<UknightGameplayAbility_MonsterAttack> EnrageOpenerAttack;

	/** 진입 포효가 끝난 뒤 이 시간 안에 EnrageOpenerAttack을 쓰지 못하면 포기한다. 반응(포효·다운) 중에는 시간을 재지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnrageOpenerAttack != nullptr", ClampMin=0, Units="s"))
	float EnrageOpenerGiveUpTime = 10.f;

	/** 분노 중 체력 문턱을 넘으면 예약할 공격. 비우면 문턱을 사용하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold")
	TSubclassOf<UknightGameplayAbility_MonsterAttack> EnrageThresholdAttack;

	/** 마지막 문턱의 궁극기 앞에 한 번 실행할 공격. 비우면 기존 궁극기로 직접 들어간다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold", meta=(EditCondition="EnrageThresholdAttack != nullptr"))
	TSubclassOf<UknightGameplayAbility_MonsterAttack> EnrageLastThresholdLeadAttack;

	/** 최대 체력 대비 비율. 높은 문턱부터 내림차순으로 설정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold", meta=(ClampMin=0, ClampMax=1))
	TArray<float> EnrageThresholdHealthRatios;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold", meta=(ClampMin=0))
	int32 EnrageThresholdMaxCount = 4;

	/** 비분노 중 넘긴 문턱은 분노 진입 포효가 끝난 뒤 이 시간만큼 기다린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold", meta=(ClampMin=0, Units="s"))
	float EnrageThresholdMinEnrageAge = 12.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold", meta=(ClampMin=0.1, Units="s"))
	float EnrageThresholdGiveUpTime = 15.f;

	/** 마지막 문턱 궁극기가 정상 종료되면 EnrageFinaleAttack을 강제 연계한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States|Enrage Threshold")
	bool bChainFinaleAtLastThreshold = false;

	/**
	 * 분노 밖에서 경직도가 깨지면(그로기) 다운이 끝난 뒤 분노한다(흑관). Rage(체력 보험)가 차서 분노하는 것과 같은 흐름을 탄다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	bool bEnrageAfterPoiseBreak = false;

	/**
	 * 분노 중에 경직도가 깨지면 분노를 끝낸다(탈진 없이 다운). 분노가 시작될 때 경직도를 가득 채워 분노 그로기 게이지를 처음부터 쌓게 한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	bool bPoiseBreakEndsEnrage = false;

	/**
	 * 분노 중에 부위가 파괴되면 분노를 끝내고 탈진시킨다(결정 폭발로 분노를 깰 때와 같은 흐름).
	 * 그로기까지 버티지 않아도 부위를 노려 분노를 풀 수 있게 하는 공략 수단이다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	bool bPartBreakEndsEnrage = false;

	/**
	 * 분노 중 퍼펙트 가드에 깎이는 경직도(최대 경직도 비율). 0이면 ParriedPoiseDamageRatio를 쓴다.
	 * 0보다 크면 '패링은 그로기 없음' 팀 규칙(knight.Combat.ParryBuildsPoise 0)과 상관없이 분노 중에는 깎인다(분노 그로기 게이지).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=1))
	float EnragedParriedPoiseDamageRatio = 0.f;

	/**
	 * 분노 중 패링 뒤 EnragedCounterWindow 안에 그 플레이어의 패링 반격(EnragedCounterTag가 붙은 공격)이 처음 맞으면
	 * 더 깎는 경직도(최대 경직도 비율). 흑관: 패링 0.1 + 반격 0.2 = 0.3, 반격 세 번 정도면 분노 그로기.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=1))
	float EnragedCounterPoiseDamageRatio = 0.f;

	/** 패링 반격 중인 공격자에게 붙는 태그(나이트: Combo.Greatsword.Counter, GA_Knight_ParryCounter가 갖는다). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnragedCounterPoiseDamageRatio > 0"))
	FGameplayTag EnragedCounterTag;

	/** 패링한 뒤 반격 보너스를 기다리는 시간(실제 시간). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, Units="s", EditCondition="EnragedCounterPoiseDamageRatio > 0"))
	float EnragedCounterWindow = 3.f;

	/**
	 * 분노(State.Monster.Enraged) 동안의 몬스터 시간 배율(CustomTimeDilation). 이동·회전, 애니메이션, 공격 판정 시각(몬스터 시간)이
	 * 함께 빨라져 판정이 동작과 어긋나지 않는다. 반응(포효·다운·경직, State.Monster.Reacting) 중에는 1로 둔다(반응 유지 시간이
	 * 실제 시간이라 몽타주와 맞춘다). 1이면 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0.5, ClampMax=2))
	float EnragedTimeScale = 1.f;

	/** 분노 동안 공격을 일반 가드로 막을 수 없다(State.Unguardable). 퍼펙트 가드는 그대로 되어 분노 그로기를 쌓을 수 있다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	bool bEnragedUnguardable = false;

	/**
	 * 분노 동안 EnragedAuraRadius 안에 EnragedAuraFillTime 넘게 머문 플레이어에게 EnragedAuraInterval마다 거는 효과(흑관 가루 오라).
	 * 피격 반응이 나가지 않게 지속 효과(knightGameplayEffect_Burn 하위 등)를 쓰고, 효과 지속 시간을 주기보다 조금 길게 잡아
	 * 범위 안에 있는 동안 끊기지 않게 한다. 비워 두면 끈다. 몬스터가 죽으면 Burn 계열 효과는 지워진다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	TSubclassOf<UGameplayEffect> EnragedAuraEffect;

	/** 가루 범위에 닿은 정상 바위를 오염시킨다. 이미 오염된 바위의 만료 시간은 유지한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnragedAuraEffect != nullptr"))
	bool bEnragedAuraContaminatesCrystals = false;

	/** 가루 오라 반경. 오라 중심(EnragedAuraOffset)에서 수평 거리로 재고, 높이 차이도 이 안이어야 한다. 판정과 이펙트가 함께 읽는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, Units="Centimeters", EditCondition="EnragedAuraEffect != nullptr"))
	float EnragedAuraRadius = 1100.f;

	/** 가루 오라 범위를 확인하는 간격(실제 시간). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0.1, Units="s", EditCondition="EnragedAuraEffect != nullptr"))
	float EnragedAuraInterval = 0.5f;

	/**
	 * 오라 안에 이만큼(실제 시간) 머물러 플레이어의 오염 게이지가 가득 차야 EnragedAuraEffect를 건다. 오라 밖에서는 같은 속도로 줄고,
	 * 밖에 있는 동안은 게이지가 남아 있어도 피해가 없다(걸려 있던 효과도 바로 지운다). 게이지는 HUD 오염 링으로 보인다.
	 * 들어온 판정에서 세기 시작하므로 피해는 들어온 뒤 이 시간에서 EnragedAuraInterval 안에 시작된다. 0이면 들어오자마자 건다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, Units="s", EditCondition="EnragedAuraEffect != nullptr"))
	float EnragedAuraFillTime = 5.f;

	/** 플레이어의 오염 게이지가 처음 차기 시작할 때 한 번 띄우는 [AI] 자막(음성 없음). 비워 두면 띄우지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(MultiLine=true, EditCondition="EnragedAuraEffect != nullptr"))
	FText EnragedAuraContaminationHint;

	/**
	 * 가루 오라 중심(액터 로컬, cm). 캡슐이 몸 뒤쪽에 있는 몬스터는 몸 가운데로 옮긴다(흑관 X 470).
	 * 0이면 캡슐 중심이라 머리 쪽은 좁게, 꼬리 쪽은 넓게 덮인다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(Units="cm", EditCondition="EnragedAuraEffect != nullptr"))
	FVector EnragedAuraOffset = FVector::ZeroVector;

	/**
	 * 오라를 확인할 때마다(EnragedAuraInterval) 오라 중심 바닥에 놓는 일회성 이펙트(몸에서 흘러내려 주변에 깔리는 가루).
	 * 한 번이 간격만큼만 생성하면 이어 놓았을 때 끊기지 않는다. 몬스터에 붙이지 않고 그 자리에 남긴다: 붙이면 몬스터가 걷거나 돌 때
	 * 가루 전체가 한 덩어리로 끌려다닌다. 방향은 놓는 순간의 몬스터 방향이다.
	 * EnragedAuraVisualRadius 기준으로 만든 것을 EnragedAuraRadius / EnragedAuraVisualRadius배로 키워 놓으므로 반경을 바꾸면 따라 바뀐다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnragedAuraEffect != nullptr"))
	TObjectPtr<UNiagaraSystem> EnragedAuraVisual;

	/** 위 이펙트를 만들 때 잡은 반경. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=1, Units="cm", EditCondition="EnragedAuraEffect != nullptr"))
	float EnragedAuraVisualRadius = 1100.f;

	/** 오라 안에 있는 플레이어 화면 가장자리에 끼는 얼룩의 세기(UknightCameraModifier_Veil). 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=1, EditCondition="EnragedAuraEffect != nullptr"))
	float EnragedAuraVeilStrength = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(EditCondition="EnragedAuraVeilStrength > 0"))
	FLinearColor EnragedAuraVeilTint = FLinearColor(0.09f, 0.04f, 0.16f);

	/**
	 * 죽은 뒤 다리 IK(knightLegPlacement)가 발을 땅에 붙이는 범위(다리 길이 비율). 노드의 GroundSnapRatio보다 클 때만 쓴다.
	 * 사망 애니메이션의 마지막 자세가 발을 들고 있어 쓰러진 몸에서 발이 떠 보일 때 켠다(흑관 앞발 약 1m). 0이면 평소와 같다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=0.5))
	float DeadGroundSnapRatio = 0.f;

	/** Applied when Stamina runs out: grants State.Monster.Exhausted for a duration and restores Stamina. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	TSubclassOf<UGameplayEffect> ExhaustEffect;

	/** 탈진 진입·유지 연출(이펙트, 소리, 화면 충격, 카메라 흔들림). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States")
	FknightMonsterExhaustFeedback ExhaustFeedback;

	/**
	 * 퍼펙트 가드를 당할 때마다 깎이는 경직도. 최대 경직도에 대한 비율(0.25 = 4번에 다운). 0이면 깎지 않는다.
	 * 일반 타격의 경직도 피해와 같은 게이지를 쓰므로 섞어서 쌓인다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=1))
	float ParriedPoiseDamageRatio = 0.f;

	/**
	 * 몬스터에 이 태그 중 하나라도 있으면 퍼펙트 가드를 당해도 경직도가 깎이지 않는다(잔향은 공명해방 중 그로기 없음).
	 * 태그가 붙는 순간 경직도를 가득 채우므로, 태그가 떨어진 뒤에는 게이지가 처음부터 다시 쌓인다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(Categories="State"))
	FGameplayTagContainer ParriedPoiseBlockedTags;

	/**
	 * 체력이 이 비율 밑으로 내려가면 State.Monster.Phase2를 붙인다(한 생에 한 번, 떼지 않는다). 0이면 2페이즈가 없다.
	 * 다운·경직·포효 중에 넘으면 그 반응이 끝난 뒤에 붙인다. 전환 포효는 이 태그를 트리거로 쓰는 반응 어빌리티로 만든다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="States", meta=(ClampMin=0, ClampMax=1))
	float Phase2HealthRatio = 0.f;

	/**
	 * HUD 센서 판독 문구를 이 몬스터에 맞게 바꾼다(잔열 분노 = HEAT CRITICAL 등). 없는 종류나 비운 줄은 HUD 기본 문구를 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="UI")
	TMap<EknightMonsterReadout, FknightMonsterReadoutText> ReadoutTexts;

	UPROPERTY(EditDefaultsOnly, Category="UI")
	TSoftObjectPtr<USoundBase> EncounterVoice;

	/** Rough radius for lock-on camera framing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Targeting", meta=(ClampMin=0, Units="cm"))
	float TargetRadius = 600.f;

	/** Lock-on point when PartData defines none. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Targeting")
	FName FallbackLockOnSocket = TEXT("spine_03");

	/**
	 * 락온 카메라가 바라보는 몸 중심을 캡슐 중심에서 이만큼 옮긴다(액터 기준, X = 앞).
	 * 몸통이 캡슐 중심에서 벗어난 몬스터용(흑관은 캡슐이 뒷다리 쪽에 있고 몸통은 4.7 m 앞). 0이면 캡슐 중심.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Targeting", meta=(Units="cm"))
	FVector LockOnCameraOffset = FVector::ZeroVector;

	/**
	 * 몸통(FallbackLockOnSocket)이 몸 중심보다 이 높이 넘게 올라가면, 넘은 만큼 락온 카메라가 따라 올라간다. 0이면 따라가지 않는다.
	 * 캡슐은 땅에 둔 채 애니메이션으로만 날아오르는 공격용(흑관 궁극기·공중 브레스는 몸이 10 m 올라간다).
	 * 일어서는 동작에는 반응하지 않게 그 동작보다 높게 둔다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Targeting", meta=(ClampMin=0, Units="cm"))
	float LockOnCameraRiseThreshold = 0.f;

	/** 플레이어의 락온 거리·해제 거리에 곱한다. 멀리 떨어져 싸우는 큰 몬스터는 키운다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Targeting", meta=(ClampMin=1, ClampMax=3))
	float LockOnRangeScale = 1.f;

	/**
	 * 시야가 가려져도 이 시간(초) 동안은 락온이 풀리지 않는다. 0이면 플레이어 기본값(락온 컴포넌트의 LoseSightGraceTime).
	 * 엄폐물 뒤에 숨어야 하는 패턴이 있는 몬스터는 그 패턴보다 길게 둔다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Targeting", meta=(ClampMin=0, Units="s"))
	float LockOnLoseSightGraceTime = 0.f;

	/**
	 * 공격을 고를 때 바로 전에 쓴 공격은 후보에서 뺀다. 그 공격밖에 쓸 수 없을 때(거리·각도·쿨다운)만 다시 쓴다.
	 * Knight Activate Ability 태스크가 본다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI")
	bool bAvoidRepeatingLastAttack = false;

	/**
	 * 원거리 견제 공격(Ability.Attack.Ranged이면서 Ability.Attack.Approach가 아닌 공격: 브레스, 바위 던지기)을 이 횟수만큼 잇달아 쓰면,
	 * 근접 공격이나 접근 공격(Ability.Attack.Approach)을 쓸 때까지 원거리 견제를 고르지 않는다. 그동안 StateTree는 쓸 수 있는
	 * 접근 공격을 쓰거나, 없으면 쫓아가서 근접 공격을 한다. 멀리서 견제만 되풀이하지 않게 한다. 0이면 제한하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0))
	int32 MaxRangedAttackStreak = 0;

	/**
	 * 원거리 견제 공격(UknightGameplayAbility_MonsterAttack::UsesRangedHarassCooldown)을 하나 쓰면, 이 시간(초) 동안
	 * 다른 원거리 견제 공격을 고르지 않는다. 연계(FollowUpAttacks)에도 적용한다. 공격별 Cooldown과 따로 돈다.
	 * 몬스터가 직접 발동하는 경로(분노 마무리 등)는 막지 않는다. 0이면 제한하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="s"))
	float RangedHarassCooldown = 0.f;

	/**
	 * 몬스터 공격이 끝난 뒤 다음 공격을 고르기 전까지의 틈(StateTree Recover 상태의 Knight Rest가 본다). 이 동안 타깃 쪽으로 천천히 몸을 돌린다.
	 * 0이면 바로 다음 행동으로 넘어간다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="s"))
	float AttackRestTime = 0.f;

	/**
	 * AttackRestTime보다 크면 쉬는 시간을 AttackRestTime~이 값 사이에서 매번 새로 고른다. 공격 박자가 일정하게 반복되지 않게 한다.
	 * 이보다 작으면(기본 0) AttackRestTime으로 고정이다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="s"))
	float AttackRestTimeMax = 0.f;

	/** 2페이즈(State.Monster.Phase2) 동안 AttackRestTime 대신 쓴다. 2페이즈 공격은 몽타주가 빨라 공격 사이 틈이 없어지기 쉽다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="s"))
	float Phase2AttackRestTime = 0.f;

	/** 2페이즈의 AttackRestTimeMax. Phase2AttackRestTime보다 작으면 고정이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="s"))
	float Phase2AttackRestTimeMax = 0.f;

	/** 이번 휴식 시간. 최소~최대 사이에서 무작위로 고른다. */
	float PickAttackRestTime(const bool bPhase2) const
	{
		const float Min = bPhase2 ? Phase2AttackRestTime : AttackRestTime;
		const float Max = bPhase2 ? Phase2AttackRestTimeMax : AttackRestTimeMax;
		return Max > Min ? FMath::FRandRange(Min, Max) : Min;
	}

	/**
	 * 쉬기 시작할 때(Knight Rest) 뒤로 뛰어(BackHop 어빌리티) 거리를 벌릴 확률. 타깃이 RestBackHopMaxDistance 안에 있고
	 * 측면 응시 백홉과 같은 쿨다운(SideGlareBackHopCooldown)·뒤쪽 여유(SideGlareMinHopClearance)를 통과할 때만 뛴다. 0이면 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Rest", meta=(ClampMin=0, ClampMax=1))
	float RestBackHopChance = 0.f;

	/** 쉬기 시작할 때 뒤로 뛰는 최대 수평 거리(cm). 이보다 멀면 이미 떨어져 있으므로 뛰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Rest", meta=(ClampMin=0, Units="cm", EditCondition="RestBackHopChance > 0"))
	float RestBackHopMaxDistance = 400.f;

	/**
	 * 쉬기 시작할 때 RestMoveTags 이동 행동(예: 타깃 둘레 걷기)을 쓸 확률. 뒤로 뛰기를 고르지 않았을 때 본다. 0이면 쓰지 않는다.
	 * 이동 행동은 몬스터 공격 어빌리티의 Selection(거리·각도·쿨다운)을 통과해야 한다. 이동 행동이 끝날 때까지 휴식이 이어진다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Rest", meta=(ClampMin=0, ClampMax=1))
	float RestMoveChance = 0.f;

	/** 쉬는 동안 쓸 이동 행동의 어빌리티 태그(모두 가진 것). 보통 Ability.Move.Strafe. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Rest", meta=(EditCondition="RestMoveChance > 0"))
	FGameplayTagContainer RestMoveTags;

	/**
	 * 공격이 끝난 뒤(Recover 상태) 쉬는 대신 물러날 확률. 물러나기 행동(Ability.Move.Retreat 태그 어빌리티)을 지금 쓸 수 있을 때만 본다.
	 * 물러나기의 조건(예: 공격하는 동안 맞지 않음 MinTimeSinceHit)은 그 어빌리티의 Selection이 정한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, ClampMax=1))
	float RecoverRetreatChance = 0.4f;

	/** 공용 StateTree(ST_Monster_Default)의 추격이 멈추는 거리. 몸 크기에 맞춘다. Knight Monster Target 평가기가 내보낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="cm"))
	float ChaseStopDistance = 900.f;

	/** 0보다 크면 공중 턴(State.Monster.Airborne) 동안 ChaseStopDistance 대신 쓴다. 공중 공격(다이브)이 쓸 거리를 남긴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="cm"))
	float AirChaseStopDistance = 0.f;

	/**
	 * 공용 StateTree의 간 보기(Spacing) 상태가 들어가는 최대 거리 = 추격 멈춤 거리 + 이 값.
	 * 이보다 멀면 쓸 공격이 없어도 둘레를 돌지 않고 추격한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="cm"))
	float SpacingDistanceSlack = 400.f;

	/**
	 * 공용 StateTree의 플레이어 상태 반응(Punish). 조건이 맞고 해당 태그(Ability.Punish.*)의 공격을 지금 쓸 수 있으면
	 * 쉬기·간 보기·추격을 끊고 그 공격을 쓴다. 공격 쿨다운은 그대로 지킨다.
	 * 긴 가드: 타깃이 가드를 이 시간(초) 이상 계속 올리고 있다. 0이면 반응하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Punish", meta=(ClampMin=0, Units="s"))
	float PunishGuardTime = 2.f;

	/** 도망 추격: 타깃이 이 시간(초) 이상 계속 멀어지고 있다. 0이면 반응하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Punish", meta=(ClampMin=0, Units="s"))
	float PunishFleeTime = 1.5f;

	/** 도망 추격: 타깃이 이 거리 이상 떨어져 있다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Punish", meta=(ClampMin=0, Units="cm"))
	float PunishFleeDistance = 1500.f;

	/** 공용 StateTree가 원거리 공격(Ability.Attack.Ranged)으로 넘어가는 거리 구간. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="cm"))
	float RangedMinDistance = 533.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI", meta=(ClampMin=0, Units="cm"))
	float RangedMaxDistance = 2000.f;

	/**
	 * 제자리 회전 몽타주(루트 모션으로 90° 도는 애니메이션). Knight Face Target이 타깃이 TurnMontageMinAngle 이상 벗어났을 때
	 * 재생하고, MotionWarping으로 TurnWarpStartTime~TurnWarpEndTime 구간의 회전량을 실제 각도에 맞춘다. 비어 있으면 코드 회전만 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn")
	TObjectPtr<UAnimMontage> TurnLeftMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn")
	TObjectPtr<UAnimMontage> TurnRightMontage;

	/**
	 * 이 각도보다 작게 벗어나면 몽타주 없이 코드로 돈다(bTurnInPlaceWithMontageOnly면 돌지 않는다). 회전 몽타주는 보통 최소 30°를 돌지만,
	 * 이 값이 30°보다 작으면 이 각도까지 워프로 줄여 돈다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float TurnMontageMinAngle = 45.f;

	/**
	 * 제자리에서 몸을 돌릴 때(Knight Face Target, 휴식 중 노려보기) 코드 회전을 쓰지 않는다. TurnMontageMinAngle 이상이면 회전 몽타주로
	 * 돌고, 그보다 작으면 몸은 그대로 두고 고개 추적(Look At)만 따라간다. 앞발이 몸 중심에서 먼 큰 몬스터는 작은 코드 회전에도 발이
	 * 크게 끌려, 자동 발 딛기가 들었다 놓기를 반복하며 든 발이 떨린다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn")
	bool bTurnInPlaceWithMontageOnly = false;

	/**
	 * bTurnInPlaceWithMontageOnly가 켜져 있고 제자리 회전 몽타주가 없을 때, 타깃이 고개 추적 한계(SideGlareAngle) 밖으로
	 * 벗어나 짧게 노려본(SideGlareHoldTime) 뒤 제자리 회전 대신 뒤로 뛰기(UknightGameplayAbility_MonsterBackHop)로 거리를 벌린다.
	 * AI 측 선택 조건으로만 쓰며, 튜토리얼 게임모드의 분노 첫 돌진용 백홉 호출과는 별개다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(EditCondition="bTurnInPlaceWithMontageOnly"))
	bool bBackHopOnSideGlare = false;

	/** 고개를 끝까지 돌린 채 노려보기 시작하는 각도(도). 정면 좌우 이 각도를 넘어서면 측면 응시로 본다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(EditCondition="bTurnInPlaceWithMontageOnly", ClampMin=10, ClampMax=180, Units="deg"))
	float SideGlareAngle = 60.f;

	/** 측면 응시 상태에서 고개를 고정한 채 기다리는 시간(초). 이 시간이 지나면 백홉으로 거리를 벌린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(EditCondition="bBackHopOnSideGlare", ClampMin=0, Units="s"))
	float SideGlareHoldTime = 0.3f;

	/** 측면 응시 백홉을 쓰는 최대 수평 거리(cm). 이보다 멀면 호 걷기로 돌아선다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(EditCondition="bBackHopOnSideGlare", ClampMin=0, Units="cm"))
	float SideGlareMaxDistance = 550.f;

	/** 측면 응시 백홉 사이의 최소 간격(초). 쿨다운 중에는 전진 호 걷기로 돌아선다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(EditCondition="bBackHopOnSideGlare", ClampMin=0, Units="s"))
	float SideGlareBackHopCooldown = 3.5f;

	/** 백홉을 시도할 뒤쪽 여유 거리 하한(cm). 이보다 좁게 막혀 있으면 백홉 대신 전진 호 걷기로 돌아선다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(EditCondition="bBackHopOnSideGlare", ClampMin=0, Units="cm"))
	float SideGlareMinHopClearance = 120.f;

	/** 몽타주 한 번에 도는 최대 각도. 더 남으면 몽타주를 한 번 더 재생한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float TurnMontageMaxAngle = 135.f;

	/** 회전 몽타주에서 몸이 실제로 도는 구간(초). 이 구간의 회전량을 늘리거나 줄인다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, Units="s"))
	float TurnWarpStartTime = 0.45f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, Units="s"))
	float TurnWarpEndTime = 1.45f;

	/**
	 * 회전 몽타주로 도는 최대 속도(도/초). 회전 구간 길이는 같으므로 큰 각도일수록 빨리 돌게 되는데, 이 속도를 넘으면 몽타주를
	 * 느리게 재생해 발 디딤이 회전을 따라가게 한다(빨리 재생하지는 않는다). 0이면 제한하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, Units="DegreesPerSecond"))
	float TurnMontageMaxSpeed = 0.f;

	/**
	 * 작은 각도를 돌 때 회전 몽타주를 빠르게 재생하는 최대 배율. 몽타주 원래 회전(90°)보다 적게 돌수록 빨라지고(90° / 돌 각도),
	 * 이 배율을 넘지 않는다. 1이면 각도와 상관없이 같은 속도로 재생한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=1, ClampMax=3))
	float TurnMontageMaxRate = 1.f;

	/**
	 * 회전 몽타주의 처음과 끝 이 시간(애니메이션 초) 동안 재생 속도를 TurnEaseMinRate까지 부드럽게 줄인다. 회전 애니메이션이 일정한
	 * 속도로 돌다가 그대로 끝나면, 끝나는 순간 몸의 이동·회전 속도가 걷기나 대기로 한 번에 바뀌어 몸과 걷던 발이 튄다. 0이면 끈다.
	 * 끝 쪽을 쓸 때는 몽타주의 Blend Out Trigger Time을 0으로 두어 애니메이션 끝까지 재생한 뒤 섞이게 한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, Units="s"))
	float TurnEaseInTime = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, Units="s"))
	float TurnEaseOutTime = 0.f;

	/** TurnEaseInTime·TurnEaseOutTime 구간의 가장 느린 재생 속도 비율(몽타주 맨 처음과 맨 끝). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0.05, ClampMax=1))
	float TurnEaseMinRate = 0.3f;

	/**
	 * 걸어서 출발할 때(추적 시작 등) 가려는 방향이 TurnMontageMinAngle 이상 벗어나 있으면 먼저 회전 몽타주로 돌고 걷는다.
	 * 꺼져 있으면 걸으면서 이동 방향 회전(Rotation Rate)으로 돈다. 앞발이 몸 중심에서 먼 큰 몬스터에서 제자리 코드 회전으로
	 * 앞발이 끌리거나 튀는 것을 막는다. 회전 몽타주가 있어야 한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn")
	bool bTurnMontageBeforeMove = false;

	/**
	 * StateTree(Knight Activate Ability)가 공격이나 연계를 쓸 때, 그 공격이 시작하며 이 각도(도) 이상 몸을 돌려야 하면 먼저 회전 몽타주로
	 * 돌고 나서 공격을 발동한다. 공격 시작의 코드 회전은 발을 딛지 않아서, 앞발이 몸 중심에서 먼 큰 몬스터는 디딘 앞발이 크게 끌린다.
	 * TurnMontageMinAngle보다 작아도 되지만 회전 몽타주는 최소 WarpMinAngle(30°)은 돈다. 0이면 끈다(공격이 스스로 돈다).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float AttackTurnMontageMinAngle = 0.f;

	/**
	 * 회전 몽타주가 끝나기 이 시간(애니메이션 초) 전부터는 남은 정지 동작을 기다리지 않고 공격으로 넘긴다. 공격 전 회전은 바로 공격을
	 * 발동하고, Knight Face Target은 bSkipTurnWhenAttackUsable 조건(각도와 고를 수 있는 공격)을 통과할 때만 끝낸다.
	 * 남은 정지 동작은 공격 몽타주의 블렌드 인이 덮고, 덜 돈 각도는 공격 시작 회전이 맞춘다. 보통 TurnEaseOutTime과 같게 둔다.
	 * 0이면 몽타주 끝까지 기다린다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn", meta=(ClampMin=0, Units="s"))
	float TurnMontageAttackExitTime = 0.f;

	/**
	 * 타깃이 공격이 스스로 도는 각도(AttackTurnMontageMinAngle 미만) 안에 있고 지금 각도로 고를 수 있는 공격이 있으면, Knight Face Target이
	 * 회전 몽타주를 돌지 않고(한 번 돈 뒤에는 더 돌지 않고) 끝낸다. 도는 동안 타깃이 옆으로 움직여 남은 작은 각도를 몽타주로 다시
	 * 도느라 공격 사이가 길어지는 것을 막는다. AttackTurnMontageMinAngle이 0이면 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Turn")
	bool bSkipTurnWhenAttackUsable = false;

	/**
	 * 등장할 때 셰이더 파이프라인(PSO)을 미리 준비해 둘 이펙트(브레스, 땅울림 먼지). 처음 쓰일 때 셰이더를 즉석에서 만드느라
	 * 한 프레임이 튀는 것을 막는다. 몽타주 노티파이로 처음 등장하는 Niagara를 넣는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	TArray<TObjectPtr<UNiagaraSystem>> PrewarmEffects;

	/** 맞을 때마다 맞은 쪽에서 움찔하는 덧셈 피격. 애님 그래프에 Knight Hit Flinch 노드가 있어야 보인다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	FknightMonsterHitFlinch HitFlinch;

	/**
	 * 플레이어가 기폭한 결정에 맞았는데 경직 반응(Event.Monster.CrystalBlastStagger)이 켜지지 않을 때(공격 중 슈퍼아머 등)
	 * 움찔 동작과 함께 낼 비명. 비우면 움찔도 하지 않는다. 경직 반응의 소리는 그 반응의 몽타주 노티파이가 낸다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	TObjectPtr<USoundBase> CrystalExplosionHitSound;

	/** 분노 동안 몸 색을 바꾸는 머티리얼 전환. 비어 있으면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	FknightMonsterEnrageMaterial EnrageMaterial;

	/** 걸을 때 발을 딛는 순간 발밑에 이는 흙먼지. Effect가 비어 있으면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	FknightMonsterFootDust FootDust;

	/** 다운 동안 날개·꼬리를 래그돌로 늘어뜨린다. 비어 있으면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	FknightMonsterDownRagdoll DownRagdoll;

	/** 누워 있는 동안 몸이 바닥에 닿은 자리에 낮게 까는 효과. 비어 있으면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	FknightMonsterDownContact DownContact;

	/**
	 * 날개 끝이 벽·바위에 닿으면 애님 블루프린트의 WingClearance 노드가 날개를 접거나 들어 비킨다.
	 * 큰 날개가 바위 옆에서 이상한 방향으로 뒤틀려 보이면 끈다(바닥 들기와 꼬리 보정은 그대로).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	bool bWingAvoidObstacles = true;

	/** 살아 있는 동안 몸에 붙여 계속 트는 소리(몸 열기, 그르렁). 죽으면 잦아든다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation")
	TArray<FknightMonsterLoopSound> LoopSounds;

	/**
	 * 공격이 플레이어 바로 옆을 스쳤지만 맞지 않았을 때(회피 무적으로 흘린 공격 포함) 스친 자리에서 트는 묵직한 바람 소리.
	 * 비어 있으면 내지 않는다. 몬스터 공격 어빌리티의 구체 판정과 타격 결과에서 정한다(UknightMonsterNearMissSubsystem).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation|Near Miss")
	TObjectPtr<USoundBase> NearMissSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation|Near Miss", meta=(ClampMin=0))
	float NearMissVolume = 1.f;

	/** 1보다 낮으면 같은 바람 소리도 무겁게 들린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation|Near Miss", meta=(ClampMin=0.1))
	float NearMissPitch = 1.f;

	/** 소리를 이 위치(초, 음원 기준)부터 튼다. 서서히 커지는 바람 소리는 앞부분을 건너뛰어야 스친 순간과 맞는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation|Near Miss", meta=(ClampMin=0, Units="s"))
	float NearMissStartTime = 0.f;

	/** 판정 겉면이 플레이어 몸에서 이 거리(cm) 안으로 지나가면 스친 것으로 본다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation|Near Miss", meta=(ClampMin=0, Units="cm"))
	float NearMissMargin = 250.f;

	/** 같은 플레이어에게 다시 내기까지 최소 간격. 연속 공격마다 나면 시끄럽다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Presentation|Near Miss", meta=(ClampMin=0, Units="s"))
	float NearMissInterval = 1.5f;
};
