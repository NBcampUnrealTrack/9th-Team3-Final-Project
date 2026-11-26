#pragma once

#include "CoreMinimal.h"
#include "BoneContainer.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "knightAnimNode_HandGripFix.generated.h"

/** 손가락 마디 사슬(01 → 02 → 03). */
struct FknightHandGripFingerChain
{
	TArray<FBoneReference> Joints;
};

/** 무기 메시별 손잡이 구간. 메시 기준 Z(칼끝 방향) 좌표(cm). */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightWeaponHilt
{
	GENERATED_BODY()

	/** 무기 메시(스태틱 또는 스켈레탈). */
	UPROPERTY(EditAnywhere, Category="Hilt", meta=(AllowedClasses="/Script/Engine.StaticMesh,/Script/Engine.SkeletalMesh"))
	TObjectPtr<UObject> Mesh;

	/** 손잡이 위 끝(날밑 바로 아래) Z. */
	UPROPERTY(EditAnywhere, Category="Hilt")
	float Top = 2.f;

	/** 손잡이 아래 끝(폼멜 바로 위) Z. */
	UPROPERTY(EditAnywhere, Category="Hilt")
	float Bottom = -15.f;

	/** 칼날 두께의 절반(cm, 메시 Y = 칼날 면 방향). 가드에서 왼쪽 아래팔을 칼날 면에 붙일 때 쓴다.
	 *  음수면 무기 메시 경계 상자의 Y 절반(폼멜·날밑까지 들어가 실제 칼날보다 1~2cm 두껍다)을 쓴다. */
	UPROPERTY(EditAnywhere, Category="Hilt")
	float BladeHalfThickness = -1.f;
};

/**
 * 리타겟으로 생긴 손 회전 어긋남을 바로잡고, 손이 대검 손잡이를 제대로 쥐게 한다.
 *
 * 원인: 마네킹(UE5 Manny)에서 기사(Knight_v2)로 리타겟한 모든 애니메이션에서, 기사 손(hand_r/l)이 원본보다
 * 손 기준으로 늘 같은 만큼(약 29도) 돌아가 있다. 손가락이 가리키는 방향이 아래팔에서 더 꺾여(예: 양손 대기 18도 → 42도)
 * 손목이 꺾여 보인다. 이 어긋남은 대기·공격, Demo·EA5v2 애니 모두 같아서(편차 0도) 손 기준 고정 회전 하나로 되돌린다.
 *
 * 쥔 자리 유지(bKeepGripOnHandle): 손만 돌리고 칼을 그대로 두면 손잡이가 손바닥에서 빠져 손가락이 손잡이에서 떠 보인다
 * (양손 대기에서 손가락과 손잡이 축 거리 평균 4.7cm → 6.6cm). 손가락들 가운데에서 가장 가까운 손잡이 축 위의 점(쥔 자리)이
 * 손과 함께 움직이도록 칼 뼈를 옮긴다(칼 방향은 애니메이션 그대로). 손가락이 다시 손잡이를 감싼다(평균 4.3cm).
 * 무기를 들었으면(손잡이 구간을 안다면) 손가락 가운데 대신 손바닥 안쪽 고정점(RightGripPoint)을 쓴다.
 * 애니메이션마다 손가락을 편 정도가 달라 손가락 가운데가 손끝 쪽으로 밀려도 손잡이는 항상 손바닥에 온다.
 *
 * 손잡이 가운데 쥐기(bSlideGripToHiltMiddle): 오른손 쥔 자리가 손잡이 가운데에 오도록 칼을 손잡이 축을 따라 옮긴다.
 * 양손 자세에서는 오른손(위)과 왼손(아래, LeftGripSpacing) 한 쌍의 가운데가 손잡이 가운데에 오게 하고,
 * 손잡이가 짧으면 두 손이 손잡이 안에 들도록 맞춘다. 원본 공격 애니가 오른손 위·왼손 아래로 만들어져 있어 순서는 그대로 둔다.
 * 손잡이 구간은 손 소켓(WeaponSocket)에 붙은 무기 메시(WeaponComponentTag)를 찾아 WeaponHilts에서 고르고
 * (없으면 DefaultHilt), 무기의 소켓 기준 위치·회전(워크벤치 값)을 더해 칼 뼈 기준으로 바꾼다. 무기가 손에 없으면 하지 않는다.
 * 손에 대해 칼이 칼끝 쪽으로 나가므로 공격 판정 자리도 그만큼 나간다.
 *
 * 손가락 마디 정리(FingerHingeCleanup): 리타겟 애니의 손가락 회전은 기사 기본 자세 기준으로 굽힘(마디 X축) 말고도
 * 옆으로 꺾이고 비틀린 성분이 마디마다 12~32도 섞여 있다(예: 양손 대기 검지 가운데 마디 굽힘 26도 + 그 밖 31도).
 * 손과 마찬가지로 마네킹과 기사의 손가락 축이 어긋난 탓이고, 장갑 손가락이 마디마다 옆으로 꺾여 기괴하게 보였다.
 * 검지~새끼 01·02·03 마디의 회전(기본 자세 기준)을 크기는 그대로 X축 하나로 모아 경첩처럼 굽게 한다
 * (회전축이 X에서 60도 넘게 벗어난 만큼은 줄이고, 뒤로 젖혀지는 쪽은 없앤다). 손가락 끝과 손잡이 거리는 거의 그대로다(검지 끝 3.4cm → 3.6cm).
 * 마디마다 네 손가락 굽힘을 평균 쪽으로 FingerCurlEvenness만큼 맞춰, 빈 손에서 한 손가락(가운데)만 앞으로 튀어나오지 않게 한다.
 *
 * 아래팔 비틀림: 기사 리타겟 애니는 lowerarm_twist_01이 항상 기본 자세(회전 0)다. 원본은 손이 돌 때 비틀림 뼈가 함께 돌아
 * (예: 양손 대기 -62도) 손목 장갑이 손을 따라가는데, 기사는 손만 돌고 손목 쪽 아래팔은 그대로라 손목이 비틀려 꺾여 보였다.
 * 손이 아래팔 축으로 돈 각도(기본 자세 기준)의 ForearmTwistRatio만큼 비틀림 뼈를 돌린다.
 *
 * 손목 펴기: 기사 메시는 아래팔 장갑이 길고 굵어서, 원본만큼만 꺾여도 손목이 부자연스럽게 꺾여 보인다.
 * 손 회전(칼을 쥔 방향)은 그대로 두고, 아래팔을 팔꿈치 기준으로 WristStraightenRatio만큼 손 쪽으로 돌려 손목 꺾임을 줄인다.
 * 최대 MaxForearmSwing까지만 돌리고, 손목이 아주 크게 꺾인 순간(WristFadeStartAngle~EndAngle)은 줄여 없앤다.
 * 손목 펴기 목표는 팔꿈치가 MinElbowBend ~ MinElbowBend + ElbowSoftRange 사이로 펴질수록 부드럽게 줄여 0으로 보낸다.
 * 팔꿈치 펴짐 한계: 굽힘 각(아래팔 ElbowHingeAxis 축, 음수 = 뒤로 꺾임)이 MinElbowBend + ElbowSoftRange보다 작으면
 * 지수 곡선으로 MinElbowBend 쪽에 붙여, 리타겟 한손 공격 마무리에서 팔이 거의 펴진 채 뒤로 꺾였다 굽혔다 하던 팔꿈치 떨림을 줄인다.
 * 거의 펴진 구간에서는 굽힘 각을 ElbowSmoothingSpeed로 따라가고, 굽힘 각은 MaxElbowSpeed보다 빨리 바뀌지 않는다(휘두를 때 한 프레임 튐).
 * 돌리는 회전은 아래팔 기준으로 SwingSmoothingSpeed만큼 천천히 따라가, 빠른 공격 중에 손·칼이 꿈틀대지 않게 한다.
 * 아래팔 비틀림은 ±180도 근처에서 0으로 줄여, 손이 반 바퀴를 넘나들 때 비틀림 뼈가 튀지 않게 하고, 시간에 따라 부드럽게 따라간다.
 * 콘솔 knight.Anim.HandGripFix.Log 1 이면 팔꿈치·손목 각과 손목 펴기·비틀림 값을 매 프레임 로그로 남긴다(떨림 추적용).
 *
 * IK 뒤(bAfterHandIK): 왼손 IK 뒤에 bFixRightHand를 끈 두 번째 노드를 둔다.
 * - 왼손 손목 펴기: 손 자리는 그대로 두고 손만 아래팔 방향 쪽으로 WristStraightenRatio만큼 돌린다.
 * - 양손 자세(bTwoHanded): 왼손 쥔 자리(LeftGripPoint)를 오른손 쥔 자리보다 LeftGripSpacing만큼 아래(폼멜 쪽) 손잡이 축 위에 둔다
 *   (손잡이 아래 끝에서 HandHalfWidth 위를 넘지 않게). 손목 펴기로 기운 왼손은 손잡이가 손바닥을 지나는 방향(LeftGripAxis)을
 *   손잡이 쪽으로 LeftGripAxisKeep만큼 되돌린다(손잡이 축을 도는 회전은 그대로). LeftGripPoint·LeftGripAxis는 양손 대기 애니메이션에서 잰 값.
 * - 쥔 자리에 팔이 닿지 않을 때: 리타겟 기사는 어깨가 넓어 양손 공격 1~3타에서 왼손 쥔 자리가 팔 길이보다 13~19cm(한 손으로
 *   휘두르는 구간은 30~45cm) 멀었다. 왼손 IK가 닿지 못해 왼팔이 쭉 펴진 채 손이 손잡이에서 떨어져 보였다. 팔은 MaxArmReach까지만
 *   펴고, 모자라면 왼손 쥔 자리를 폼멜 쪽(손잡이 아래 끝에서 HandHalfWidth 위)으로 내리고, 그래도 모자라면 오른손·칼을
 *   왼쪽 어깨 쪽으로 MaxWeaponPull까지 끌어당긴다(오른팔도 MaxArmReach까지만 편다).
 * - 한 손으로 휘두르는 구간: 첫 노드가 왼손 IK 앞의 왼팔(쇄골 기준 손목·팔꿈치 자리)을 커브로 넘기고, 이 노드가 왼팔을 그 자리로
 *   되돌린 뒤 쥔 자리로 옮긴다. 애니 커브 GripOffCurveName(1 = 손잡이를 놓음)만큼 쥔 자리 대신 애니메이션의 왼팔이 남는다.
 *   원본이 왼손을 떼고 한 손으로 휘두르는 구간에만 커브를 넣는다(예: 양손 공격 2·3타).
 * - 가드: 애님 인스턴스의 GuardBlendVariableName(Shield_Blend) 값만큼 왼팔은 손잡이를 쥐지 않는다
 *   (양손 자세에서는 손잡이를 쥐려다 왼팔이 폼멜까지 뻗어 있었다).
 * - 가드 아래팔 받치기(bGuardForearmBrace): 가드용 왼손 IK는 왼손만 칼날(날밑에서 26cm)에 두어, 팔꿈치가 칼날 면을 뚫고
 *   아래팔이 칼날을 가로질렀다. 같은 GuardBlend만큼 왼쪽 아래팔 전체를 칼날 면(어깨 쪽)에 나란히 붙인다.
 *   아래팔 뼈 축은 칼날 가운데 줄에서 칼날 면 방향으로 팔꿈치는 칼날 두께 절반 + ForearmRadius, 손목은 + WristRadius 떨어지게 두어
 *   (장갑이 팔꿈치 쪽이 굵어 축만 나란히 두면 손목 쪽이 칼날에서 4~5cm 떠 보였다) 장갑 겉면이 칼날 면에 닿게 한다. 팔꿈치는 칼끝 쪽,
 *   손목은 날밑 쪽이다(위팔 길이로 팔꿈치 자리가 정해진다). 손목이 날밑에 BraceMinWristAlong보다 가까우면 아래팔을 몸 쪽으로 기울인다.
 *   위팔·아래팔은 팔꿈치 굽힘 축(ElbowHingeAxis)이 두 뼈가 이루는 면에 수직이 되게 돌리고(팔꿈치가 비틀리지 않음),
 *   손은 아래팔과 곧은 자세에서 칼날과 나란하게 조금 젖힌다(손날·아래팔 바깥쪽이 칼날 면에 닿고 손바닥은 몸 가운데 쪽).
 * - 손가락 감기(꽉 쥐기): 오른손(무기를 들었을 때)과 왼손(양손 자세)의 검지~새끼 손가락을 세 마디 FingerCurlWeights 비율로
 *   함께 굽히되, 손가락 어느 부분(마디·손끝·그 사이)도 손잡이 축에 MinFingerDistance보다 가까워지기 직전까지 굽힌다.
 *   손가락마다 손잡이에 닿을 때까지 말아 쥐므로 꽉 잡은 모양이 되고, 한 손가락만 더 굽혀 손잡이에 파묻히지 않는다.
 *   (굽히는 축 = 마디 X, 굽히기만 하고 펴지는 않는다. 애니메이션에서 이미 닿은 손가락은 그대로.)
 *   원본 왼손은 검지 끝이 손잡이 축에서 8cm, 일부 한손 애니는 손가락이 펴져 있어 손잡이를 다 감지 못했다.
 *
 * 애님 그래프: 첫 노드는 상태 머신·슬롯 출력 바로 뒤(Mass Lag, 왼손 IK보다 앞), 두 번째 노드(IK 뒤)는 Component To Local 바로 앞.
 * 두 노드 모두 bTwoHanded에 bTwoHandedStance를 연결한다. 콘솔: knight.Anim.HandGripFix 0 으로 끄고 비교한다.
 */
USTRUCT(BlueprintInternalUseOnly)
struct KNIGHT_API FAnimNode_knightHandGripFix : public FAnimNode_SkeletalControlBase
{
	GENERATED_BODY()

	FAnimNode_knightHandGripFix();

	/** 왼손 IK 뒤에 두는 노드면 켠다. 왼손 손목 펴기와 양손 자세 왼손 자리 잡기를 한다. */
	UPROPERTY(EditAnywhere, Category="Hand Grip")
	bool bAfterHandIK = false;

	UPROPERTY(EditAnywhere, Category="Hand Grip")
	bool bFixRightHand = true;

	UPROPERTY(EditAnywhere, Category="Hand Grip")
	bool bFixLeftHand = true;

	UPROPERTY(EditAnywhere, Category="Hand Grip")
	FBoneReference RightHand;

	/** 오른손에 손 기준으로 더할 회전. 마네킹 → 기사 리타겟의 손 어긋남을 측정한 값. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Hand Grip", meta=(PinHiddenByDefault))
	FRotator RightHandOffset = FRotator(16.94f, 10.58f, 23.1f);

	UPROPERTY(EditAnywhere, Category="Hand Grip")
	FBoneReference LeftHand;

	/** 왼손에 손 기준으로 더할 회전(오른손의 거울). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Hand Grip", meta=(PinHiddenByDefault))
	FRotator LeftHandOffset = FRotator(-16.94f, -10.58f, 23.1f);

	/** 손을 돌려도 방향을 그대로 둘 손의 자식 뼈(칼 뼈). 비우면 손과 함께 돈다. */
	UPROPERTY(EditAnywhere, Category="Hand Grip")
	TArray<FBoneReference> KeepComponentSpaceBones;

	/** 칼 뼈(HandleBone)를 옮길 때 손 안의 쥔 자리가 손잡이 축 위에 남도록 옮긴다. 끄면 손이 옮겨간 만큼만 옮긴다. */
	UPROPERTY(EditAnywhere, Category="Hand Grip")
	bool bKeepGripOnHandle = true;

	/** 손과 같은 부모(아래팔)를 가진 비틀림 뼈. 비우면 비틀림을 나누지 않는다. */
	UPROPERTY(EditAnywhere, Category="Forearm Twist")
	FBoneReference RightForearmTwist;

	UPROPERTY(EditAnywhere, Category="Forearm Twist")
	FBoneReference LeftForearmTwist;

	/** 손이 아래팔 축으로 돈 각도 중 비틀림 뼈가 따라 돌 비율(0 = 안 돎, 1 = 손만큼). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Forearm Twist", meta=(PinHiddenByDefault, ClampMin=0, ClampMax=1))
	float ForearmTwistRatio = 0.5f;

	/** 손목 꺾임 중 아래팔이 나눠 가질 비율(0 = 그대로, 1 = 손목을 기본 자세처럼 편다). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(PinHiddenByDefault, ClampMin=0, ClampMax=1))
	float WristStraightenRatio = 0.6f;

	/** 손목 펴기로 아래팔(왼손 IK 뒤에서는 손)을 돌리는 최대 각도(도). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(PinHiddenByDefault, ClampMin=0, ClampMax=90))
	float MaxForearmSwing = 30.f;

	/** 손목 꺾임(손이 원하는 아래팔 방향과 실제 방향 사이 각)이 이 각도(도)를 넘으면 손목 펴기를 줄여
	 *  WristFadeEndAngle에서 0으로 만든다. 빠른 공격에서 손목이 크게 꺾일 때 펴는 방향이 프레임마다 크게 바뀌어 팔이 튀던 것을 막는다. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0, ClampMax=180))
	float WristFadeStartAngle = 70.f;

	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0, ClampMax=180))
	float WristFadeEndAngle = 120.f;

	/** 팔꿈치 펴짐 한계(도, 굽힘 축에 수직인 면에서 위팔과 아래팔 방향 사이 각). 팔꿈치는 이보다 펴지거나 뒤로 꺾이지 않는다.
	 *  MinElbowBend + ElbowSoftRange보다 작은 굽힘 각을 지수 곡선으로 이 값 쪽에 붙인다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0, ClampMax=90))
	float MinElbowBend = 5.f;

	/** 팔꿈치 펴짐 한계가 걸리기 시작하는 폭(도). 굽힘 각이 MinElbowBend + 이 값보다 작으면 줄이기 시작한다(0이면 끈다).
	 *  손목 펴기 목표도 이 구간에서 0으로 줄인다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0, ClampMax=90))
	float ElbowSoftRange = 12.f;

	/** 아래팔 뼈 기준 팔꿈치 굽힘 축. 이 축으로 양의 방향으로 돌면 팔꿈치가 굽는다. 기사 팔 애니메이션에서 잰 값(양팔 -X). */
	UPROPERTY(EditAnywhere, Category="Wrist")
	FVector ElbowHingeAxis = FVector(-1.f, 0.f, 0.f);

	/** 팔이 거의 펴진 구간(굽힘 각이 MinElbowBend + ElbowSoftRange 아래, MinElbowBend + 2 * ElbowSoftRange까지 줄어듦)에서
	 *  팔꿈치 굽힘 각이 따라가는 빠르기(1/초, 0이면 끔). 리타겟 한손 공격 마무리는 손이 팔 길이 끝(어깨-손 55~56cm, 팔 길이 56.3cm)에 있어
	 *  손 자리가 1cm만 달라도 팔꿈치 각이 10도 넘게 바뀌며 떨린다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0))
	float ElbowSmoothingSpeed = 20.f;

	/** 팔꿈치 굽힘 각이 바뀌는 최대 빠르기(도/초, 0이면 끔). 휘두를 때 한두 프레임만 튀는 팔꿈치(예: 30 → 79 → 30도)를 줄인다.
	 *  공격 애니메이션의 보통 팔꿈치 움직임은 초당 500~600도 안쪽이다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0))
	float MaxElbowSpeed = 700.f;

	/** 손목 펴기 회전(아래팔 기준)이 바뀔 때 따라가는 빠르기(1/초, 클수록 빠름, 0이면 바로). 바뀔 수 있는 값.
	 *  한손 공격은 팔이 한 프레임(1/30초)에 수십 도 돌고, 그때 손목 펴기 목표도 프레임마다 10~20도 바뀌어
	 *  그대로 쓰면 손·칼이 꿈틀대듯 흔들렸다. 느리게 따라가면 공격 중에는 거의 일정한 보정으로 남는다. */
	UPROPERTY(EditAnywhere, Category="Wrist", meta=(ClampMin=0))
	float SwingSmoothingSpeed = 6.f;

	/** 양손 자세인지. 애님 블루프린트의 bTwoHandedStance를 연결한다. 양손 손 자리가 이 값을 따라 TwoHandBlendTime 동안 섞인다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Grip", meta=(PinShownByDefault))
	bool bTwoHanded = false;

	UPROPERTY(EditAnywhere, Category="Grip", meta=(ClampMin=0))
	float TwoHandBlendTime = 0.2f;

	/** 손잡이 뼈(칼 뼈). 무기 손잡이 구간을 못 구하면 이 뼈의 HandleAxis(칼끝 방향) 선을 손잡이 축으로 쓴다. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FBoneReference HandleBone;

	UPROPERTY(EditAnywhere, Category="Grip")
	FVector HandleAxis = FVector(0.f, 1.f, 0.f);

	/** 오른손 쥔 자리를 손잡이 가운데로 옮길지(칼을 손잡이 축을 따라 옮김). 왼손 IK 앞 노드에서만. */
	UPROPERTY(EditAnywhere, Category="Grip")
	bool bSlideGripToHiltMiddle = true;

	/** 무기가 붙는 손 소켓과 무기 컴포넌트 태그. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FName WeaponSocket = TEXT("weapon_r");

	UPROPERTY(EditAnywhere, Category="Grip")
	FName WeaponComponentTag = TEXT("Weapon");

	/** 무기 메시별 손잡이 구간. 목록에 없는 메시는 DefaultHilt. */
	UPROPERTY(EditAnywhere, Category="Grip")
	TArray<FknightWeaponHilt> WeaponHilts;

	UPROPERTY(EditAnywhere, Category="Grip")
	FknightWeaponHilt DefaultHilt;

	/** 손 폭의 절반(cm). 쥔 자리가 손잡이 끝에서 이만큼 안쪽에 있어야 손이 손잡이 안에 들어간다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(PinHiddenByDefault, ClampMin=0))
	float HandHalfWidth = 4.5f;

	/** 양손 자세에서 왼손 쥔 자리를 오른손 쥔 자리보다 폼멜 쪽(아래)으로 둘 거리(cm). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(PinHiddenByDefault))
	float LeftGripSpacing = 11.f;

	/** 오른손 기준 손잡이 자리(손잡이 축이 지나는 손바닥 안쪽 점). 무기를 들었을 때 칼을 이 점에 맞춘다.
	 *  양손 대기 애니메이션(손가락이 손잡이를 가장 잘 감은 자세)에서 잰 값. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FVector RightGripPoint = FVector(-4.7f, -9.9f, -3.1f);

	/** 왼손 기준 쥔 자리(손잡이 축이 지나는 손 안쪽 점). 양손 대기 애니메이션에서 잰 값. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FVector LeftGripPoint = FVector(1.1f, -9.8f, -1.3f);

	/** 왼손 기준 손잡이 방향(칼끝 쪽). 양손 대기 애니메이션에서 잰 값. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FVector LeftGripAxis = FVector(0.065f, 0.006f, 0.998f);

	/** 손목 펴기로 기운 왼손을 손잡이 방향으로 되돌릴 비율(0 = 손목 펴기 그대로, 1 = 원본 쥔 방향). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(PinHiddenByDefault, ClampMin=0, ClampMax=1))
	float LeftGripAxisKeep = 0.8f;

	/** 왼손이 손잡이를 놓는 정도(0~1)를 담은 애니 커브. 1이면 왼팔은 왼손 IK 앞(애니메이션) 자리 그대로다. 비우면 쓰지 않는다.
	 *  원본이 왼손을 떼고 한 손으로 휘두르는 구간에만 넣는다. 예: AN_KN5_2H_Attack_L_06_To_03_SlowWindup. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FName GripOffCurveName = TEXT("TwoHandGripOff");

	/** 커브가 바뀔 때 왼손이 쥔 자리와 애니메이션 자리 사이를 옮겨 가는 시간(초). 다시 잡을 때는 아래 GripOnBlendTime·MaxRegripSpeed를 쓴다. */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(ClampMin=0))
	float GripOffBlendTime = 0.15f;

	/**
	 * 왼손이 손잡이를 다시 잡을 때(커브 1 → 0, 예: 양손 3타 끝에 놓은 채 4타가 나갈 때) 걸리는 가장 긴 시간(초).
	 * 0.15초에 85cm를 직선으로 옮기면 손이 칼로 순간이동해 보여, 다시 잡을 때만 따로 둔다.
	 * GripOffBlendTime보다 작거나 같으면 예전처럼 GripOffBlendTime을 쓴다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(ClampMin=0))
	float GripOnBlendTime = 0.65f;

	/**
	 * 다시 잡을 때 손이 움직이는 빠르기(cm/초). 시간 = (애니메이션 손 자리 ~ 쥔 자리 거리) / 이 값을
	 * GripOffBlendTime ~ GripOnBlendTime 사이로 맞춘다(가까우면 빨리, 멀면 천천히). 0이면 늘 GripOnBlendTime. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float MaxRegripSpeed = 155.f;

	/** 쥔 자리와 애니메이션 자리를 섞는 비율에 천천히 출발해 천천히 멈추는 곡선(smoothstep)을 씌운다. 손이 뻗어서 잡는 것처럼 보이게 한다. */
	UPROPERTY(EditAnywhere, Category="Grip")
	bool bEaseGripBlend = true;

	/**
	 * 쥐고 있는데 커브가 '놓기'여도, 지금 몽타주 커브가 이 시간(초, 실제 시간) 안에 다시 '잡기'로 돌아오면 놓지 않는다.
	 * 예: 양손 2타가 양손으로 끝났는데 3타 애니가 시작~0.26초(느린 준비 동작이라 실제 약 0.5초)만 왼손을 떼고 있어, 넘어갈 때 손을 놓았다 다시 잡았다.
	 * 진짜 한 손 휘두르기 구간(2타 약 1초, 3타 1.5초 넘게)보다 짧게 둔다.
	 * 커브는 게임 스레드(PreUpdate)에서 지금 몽타주를 앞질러 읽는다. 0이면 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(ClampMin=0, Units="s"))
	float ShortReleaseIgnoreTime = 0.6f;

	/**
	 * 쥔 자리와 애니메이션 자리 사이를 직선 대신 어깨를 중심으로 돌아서 옮긴다(어깨 → 손 방향은 구면 보간, 거리는 따로 보간).
	 * 직선이면 왼팔이 몸 반대편에 있을 때(양손 3타 끝 → 4타) 손이 몸통을 지나갔다.
	 */
	UPROPERTY(EditAnywhere, Category="Grip")
	bool bArcGripBlend = true;

	/** 양손으로 쥘 때 팔을 팔 길이의 이 비율까지만 편다(팔꿈치가 조금 굽은 채 쥔다). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(PinHiddenByDefault, ClampMin=0.5, ClampMax=1))
	float MaxArmReach = 0.96f;

	/** 왼손이 쥔 자리에 닿지 않을 때 오른손·칼을 왼쪽 어깨 쪽으로 끌어당길 최대 거리(cm). 0이면 끌어당기지 않는다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Grip", meta=(PinHiddenByDefault, ClampMin=0))
	float MaxWeaponPull = 20.f;

	/** 이 값(0~1)만큼 왼팔은 들어온 자세 그대로 두고 손잡이를 쥐지 않는 애님 인스턴스 float 변수. 가드 중 왼손 IK(칼날 받치기)의
	 *  알파와 같은 변수를 쓴다. 비우면 쓰지 않는다. */
	UPROPERTY(EditAnywhere, Category="Grip")
	FName GuardBlendVariableName = TEXT("Shield_Blend");

	/** 가드 중 왼쪽 아래팔을 칼날 면(어깨 쪽)에 나란히 붙인다. GuardBlendVariableName 값만큼 섞는다. */
	UPROPERTY(EditAnywhere, Category="Guard")
	bool bGuardForearmBrace = true;

	/** 아래팔 장갑의 칼날 쪽 두께(cm, 뼈 축에서 겉면까지), 팔꿈치 쪽. 팔꿈치 뼈 축을 칼날 가운데 면에서 칼날 두께 절반 + 이 값만큼 띄운다.
	 *  기사 왼팔 메시에서 잰 값(팔꿈치 쪽 장갑이 가장 굵은 곳 7.2cm, 팔꿈치 뼈 기준으로 옮기면 8). 팔이 칼날을 뚫으면 늘리고, 떠 보이면 줄인다. */
	UPROPERTY(EditAnywhere, Category="Guard", meta=(PinHiddenByDefault, ClampMin=0))
	float ForearmRadius = 8.f;

	/** 아래팔 장갑의 칼날 쪽 두께(cm), 손목 쪽. 손목 뼈 축을 칼날 가운데 면에서 칼날 두께 절반 + 이 값만큼 띄운다.
	 *  기사 왼팔 메시에서 잰 값(손목 쪽 3~3.5cm, 손날 3.7~4.4cm). */
	UPROPERTY(EditAnywhere, Category="Guard", meta=(PinHiddenByDefault, ClampMin=0))
	float WristRadius = 4.f;

	/** 손목을 손잡이 위 끝(날밑 쪽)에서 칼끝 쪽으로 이 거리(cm)보다 가깝게 두지 않는다. 손이 날밑에 박히지 않게 한다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Guard", meta=(PinHiddenByDefault, ClampMin=0))
	float BraceMinWristAlong = 28.f;

	/** 손가락 감기: 손가락 뼈(마디·손끝)가 손잡이 축에 이 거리(cm)보다 가까워지기 직전까지 굽힌다.
	 *  손잡이 반지름 + 장갑 손가락 두께 절반. 줄이면 더 꽉 쥐고, 손가락이 파묻히면 늘린다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(PinHiddenByDefault, ClampMin=0))
	float MinFingerDistance = 2.2f;

	/** 손가락을 더 굽히는 양이 바뀔 때 따라가는 빠르기(1/초, 0이면 바로). 손과 손잡이 사이가 프레임마다 조금씩 바뀌어도
	 *  손가락이 떨리지 않게 한다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(ClampMin=0))
	float FingerSmoothingSpeed = 12.f;

	/** 손가락 마디 정리 때 네 손가락 굽힘을 마디별 평균 쪽으로 맞출 비율(0 = 그대로, 1 = 모두 같게). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(PinHiddenByDefault, ClampMin=0, ClampMax=1))
	float FingerCurlEvenness = 0.5f;

	/** 손가락 마디 정리 비율(0 = 애니 그대로, 1 = 굽힘 축 X 하나로만 굽힘). 왼손 IK 앞 노드에서만. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(PinHiddenByDefault, ClampMin=0, ClampMax=1))
	float FingerHingeCleanup = 1.f;

	/** 손가락 하나를 더 굽힐 수 있는 최대 각도(도, 굽힘 비율 1인 마디 기준). */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(ClampMin=0, ClampMax=90))
	float MaxFingerCurl = 70.f;

	/** 마디(01·02·03)별 굽힘 비율. 세 마디가 이 비율로 함께 굽혀 주먹을 말아쥐는 모양이 된다. */
	UPROPERTY(EditAnywhere, Category="Fingers")
	FVector FingerCurlWeights = FVector(0.6f, 1.f, 0.8f);

	/** 끝 마디(03) 뼈에서 손끝까지 길이(cm). 기사 장갑 손가락은 끝 마디 메시가 뼈보다 길어 마네킹(약 2cm)보다 길게 둔다. */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(ClampMin=0))
	float FingerTipLength = 4.f;

	/** 손가락 뿌리(01)가 손잡이 축에서 이보다 멀면 그 손가락은 감지 않는다(cm). */
	UPROPERTY(EditAnywhere, Category="Fingers", meta=(ClampMin=0))
	float MaxGripDistance = 12.f;

	//~ FAnimNode_SkeletalControlBase
	virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) override;
	virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones) override;
	virtual bool HasPreUpdate() const override { return true; }
	virtual void PreUpdate(const UAnimInstance* InAnimInstance) override;

protected:
	virtual void UpdateInternal(const FAnimationUpdateContext& Context) override;

private:
	virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;

	TArray<FknightHandGripFingerChain> RightFingers;
	TArray<FknightHandGripFingerChain> LeftFingers;

	float TwoHandAlpha = 0.f;

	/** 왼손이 손잡이를 쥔 정도(1 - GripOffCurveName 커브)를 GripOffBlendTime(다시 잡을 때는 GripOnBlendTime까지) 동안 따라간 값. */
	float GripOnAlpha = 1.f;

	/** 지난 프레임 왼손의 애니메이션 자리 ~ 쥔 자리 거리(cm). 다시 잡는 시간을 정한다. 모르면(놓고 있던 중) -1. */
	float RegripDistance = -1.f;

	/** GuardBlendVariableName 변수 값. PreUpdate(게임 스레드)에서 읽는다. */
	float GuardBlend = 0.f;

	/** 지금 몽타주 커브가 '놓기'지만 ShortReleaseIgnoreTime 안에 다시 '잡기'로 돌아온다. PreUpdate(게임 스레드)에서 정한다. */
	bool bHoldShortRelease = false;

	/** 손목 펴기 아래팔 회전(오른손 0, 왼손 1)을 시간에 따라 부드럽게 만든 값과 지난 업데이트 시간. */
	FQuat SmoothedSwing[2] = { FQuat::Identity, FQuat::Identity };

	/** 손가락 더 굽힘(도)을 시간에 따라 부드럽게 만든 값. [오른손 0 / 왼손 1][검지·중지·약지·새끼]. */
	float SmoothedCurl[2][4] = {};

	/** 아래팔 비틀림 각(라디안, 반 바퀴 근처 줄임 후)을 시간에 따라 부드럽게 만든 값. [오른손 0 / 왼손 1]. */
	float SmoothedTwist[2] = {};
	float SmoothedElbowBend[2] = {};
	float SmoothedElbowBendIn[2] = {};
	bool bElbowBendValid[2] = {};
	float CachedDeltaTime = 0.f;

	/** 손에 든 무기의 손잡이 위·아래 끝(칼 뼈 기준). PreUpdate(게임 스레드)에서 채운다. */
	bool bHiltValid = false;
	FVector HiltTop = FVector::ZeroVector;
	FVector HiltBottom = FVector::ZeroVector;

	/** 손에 든 무기의 칼날(칼 뼈 기준): 메시 원점, 칼끝 방향(메시 Z), 칼날 면 방향(메시 Y), 두께 절반. PreUpdate에서 채운다. */
	bool bBladeValid = false;
	FVector BladeOrigin = FVector::ZeroVector;
	FVector BladeAxis = FVector::ZeroVector;
	FVector BladeNormal = FVector::ZeroVector;
	float BladeHalfThickness = 0.f;

	/** 왼쪽 아래팔을 붙인 칼날 면(+1 = BladeNormal 쪽, -1 = 반대쪽, 0 = 아직 없음). 어깨가 칼날 면에 거의 붙으면 그대로 둔다. */
	float BraceSide = 0.f;
};
