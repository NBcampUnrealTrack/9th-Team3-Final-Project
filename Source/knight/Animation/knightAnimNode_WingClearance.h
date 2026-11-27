#pragma once

#include "CoreMinimal.h"
#include "BoneContainer.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "knightAnimNode_WingClearance.generated.h"

class ACharacter;
class USkeletalMeshComponent;
class UknightMonsterHoverComponent;

/** 날개 하나. 어깨 뼈를 돌려 날개 전체를 들어 올린다. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightWingClearanceWing
{
	GENERATED_BODY()

	/** 돌리는 뼈(날개 어깨). 날개 끝 뼈들의 조상이어야 한다. */
	UPROPERTY(EditAnywhere, Category="Wing")
	FBoneReference RootBone;

	/** 바닥 위에 있어야 하는 뼈(날개 끝들). 가장 낮은 뼈를 기준으로 든다. */
	UPROPERTY(EditAnywhere, Category="Wing")
	TArray<FBoneReference> TipBones;

	/** 지금 어깨에 더한 회전(컴포넌트 공간). 런타임 상태. */
	FQuat LiftRotation = FQuat::Identity;

	/** 벽·바위를 피하려고 바닥 들기 위에 더한 회전(컴포넌트 공간). 런타임 상태. */
	FQuat AvoidRotation = FQuat::Identity;

	/** 지난 평가의 보정 전 어깨·날개 끝 위치(컴포넌트 공간). 게임 스레드가 이 자세로 벽을 찾는다. 런타임 상태. */
	FVector RawRootCS = FVector::ZeroVector;
	TArray<FVector, TInlineAllocator<8>> RawTipsCS;

	/** 날개 앞에서 찾은 벽·바위 면(월드). 못 찾아도 ObstacleHoldTime 동안은 기억한다. 런타임 상태. */
	TArray<FPlane, TInlineAllocator<4>> ObstaclesWorld;
	float ObstacleAge = 0.f;
	/** ObstaclesWorld를 이번 프레임 컴포넌트 공간으로 옮긴 것(평가 스레드가 쓴다). 런타임 상태. */
	TArray<FPlane, TInlineAllocator<4>> ObstaclesCS;
};

/**
 * 바닥 가까이 떠 있는 날짐승의 날개 끝이 바닥을 뚫지 않게 한다. 날개 끝이 바닥(캡슐 바닥) + Clearance보다 내려가는 프레임에는
 * 어깨 뼈를 돌려 날개를 그만큼 들어 올린다. 든 각도는 바로 올라가고 ReleaseSpeed로 천천히 돌아오므로, 바닥 가까이에서는
 * 날갯짓이 작아지고 높이 날 때는 원래 날갯짓 그대로다.
 *
 * 먼저 몸의 앞뒤 축으로 날개를 들어 올린다(날갯짓 방향). 날개 끝이 몸 앞뒤로 뻗어 이 축으로는 안 올라가면(물기처럼 날개를 앞으로 뻗음)
 * 가장 낮은 끝을 바로 위로 드는 축으로 돌린다.
 *
 * 꼬리(TailRootBone~TailTipBone 사슬)는 뿌리부터 뼈마다 다음 뼈가 바닥 + TailClearance 위에 오는 만큼만 들어 올린다.
 * 늘어뜨린 꼬리가 바닥을 뚫지 않고 바닥을 따라 깔린다. 바닥에 닿지 않는 프레임에는 애니메이션 그대로다.
 *
 * 벽·바위(bAvoidObstacles): 이동 충돌은 캡슐 하나뿐이라 몸 밖으로 뻗은 날개는 맵 외곽 암벽이나 바위를 그대로 뚫는다.
 * 게임 스레드에서 지난 프레임의 보정 전 날개 자세로 어깨에서 날개 끝까지 쓸어 막는 면(WorldStatic, 몬스터를 막는 바위)을 찾고,
 * 평가에서 모든 날개 끝이 그 면에서 ObstacleClearance만큼 떨어지는 가장 작은 각도로 날개를 몸 뒤쪽으로 접거나 위로 든다.
 * 피할 때는 ObstacleAvoidSpeed로 옮기고(바위는 갑자기 잡혀 바로 쓰면 날개가 튄다) ReleaseSpeed로 천천히 돌아온다.
 * 비켜 가는 방법(들기·접기)은 지금 자세에 가장 가까운 것을 써서, 날개가 움직이는 동안 방법이 번갈아 바뀌지 않게 한다. 날개에 물리 충돌을 주지 않으므로 몸의 이동·회전은 막지 않는다.
 *
 * 정중선: 들기·벽 피하기가 남긴 회전은 날개 끝이 몸 가운데를 넘어 반대쪽 날개로 가지 않을 만큼만 남긴다(MidlineClearance).
 * 지금 필요한 최소 회전(바닥·벽)은 그대로 두고, 천천히 풀리는 나머지만 줄인다.
 *
 * 콘솔: knight.Anim.WingClearance 0 으로 끈다. knight.Anim.DrawWingClearance 1 로 벽 찾기 선과 찾은 면을 그린다.
 */
USTRUCT(BlueprintInternalUseOnly)
struct KNIGHT_API FAnimNode_knightWingClearance : public FAnimNode_SkeletalControlBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Wings")
	TArray<FknightWingClearanceWing> Wings;

	/** 날개 끝 뼈를 바닥에서 이만큼 위에 둔다(월드 cm). 뼈는 날개 막 속에 있으니 막 두께만큼 띄운다. */
	UPROPERTY(EditAnywhere, Category="Wings", meta=(ClampMin=0, Units="cm"))
	float Clearance = 30.f;

	/** 들어 올린 각도가 돌아오는 속도(도/초). 작을수록 바닥 가까이에서 날갯짓이 오래 작게 유지된다. */
	UPROPERTY(EditAnywhere, Category="Wings", meta=(ClampMin=1, Units="deg"))
	float ReleaseSpeed = 60.f;

	/** 들어 올리는 최대 각도. 날갯짓 맨 아래에서 날개가 거의 수직으로 내려가는 몬스터(잔향)는 80도 넘게 든다. */
	UPROPERTY(EditAnywhere, Category="Wings", meta=(ClampMin=0, ClampMax=90, Units="deg"))
	float MaxLiftAngle = 90.f;

	/**
	 * 보정한 날개 끝(과 그 부모 뼈)을 몸 정중선에서 이만큼 바깥에 둔다(월드 cm). 바닥에서 든 각도가 천천히 풀리는 동안 날개가
	 * 위로 퍼덕이면 두 회전이 더해져 날개가 등 너머로 넘어가 반대쪽 날개와 겹친다(잔향 지상 대기). 들기·벽 피하기가 남긴 회전은
	 * 이 선을 넘지 않는 만큼만 남긴다. 애니메이션이 이미 이보다 안쪽이면 그보다 더 넘기지만 않는다. 음수면 검사하지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Wings", meta=(Units="cm"))
	float MidlineClearance = 20.f;

	/** 꼬리 뿌리 뼈. 비우면 꼬리는 보지 않는다. */
	UPROPERTY(EditAnywhere, Category="Tail")
	FBoneReference TailRootBone;

	/** 꼬리 끝 뼈. TailRootBone의 자손이어야 한다. 그 사이 뼈를 모두 쓴다. */
	UPROPERTY(EditAnywhere, Category="Tail")
	FBoneReference TailTipBone;

	/** 마지막 뼈에서 메시 끝까지의 뼈 로컬 좌표. 0이면 마지막 뼈까지만 보정한다. */
	UPROPERTY(EditAnywhere, Category="Tail")
	FVector TailTipOffset = FVector::ZeroVector;

	/** 메시 끝점 둘레에 확보할 여유(월드 cm). */
	UPROPERTY(EditAnywhere, Category="Tail", meta=(ClampMin=0, Units="cm"))
	float TailTipClearance = 0.f;

	/** 꼬리 뼈를 바닥에서 이만큼 위에 둔다(월드 cm). 꼬리는 가늘어서 날개보다 작게 둔다. */
	UPROPERTY(EditAnywhere, Category="Tail", meta=(ClampMin=0, Units="cm"))
	float TailClearance = 20.f;

	/** 날개 끝이 벽·바위를 뚫지 않게 날개를 접거나 든다. */
	UPROPERTY(EditAnywhere, Category="Obstacles")
	bool bAvoidObstacles = true;

	/** 날개 끝 뼈를 벽·바위 면에서 이만큼 띄운다(월드 cm). 날개 막이 뼈보다 바깥으로 나오는 만큼. */
	UPROPERTY(EditAnywhere, Category="Obstacles", meta=(ClampMin=0, Units="cm", EditCondition="bAvoidObstacles"))
	float ObstacleClearance = 60.f;

	/** 몸 뒤쪽으로 접는 최대 각도. 크면 날개가 몸통 속으로 들어간다. */
	UPROPERTY(EditAnywhere, Category="Obstacles", meta=(ClampMin=0, ClampMax=120, Units="deg", EditCondition="bAvoidObstacles"))
	float MaxFoldAngle = 70.f;

	/** 벽을 찾는 구의 반경(월드 cm). 날개 막 두께 정도. */
	UPROPERTY(EditAnywhere, Category="Obstacles", meta=(ClampMin=1, Units="cm", EditCondition="bAvoidObstacles"))
	float ObstacleProbeRadius = 30.f;

	/** 벽을 못 찾은 뒤에도 이만큼 그 면을 기억한다. 접혀 벽에서 떨어진 날개가 바로 펴졌다 다시 접히는 떨림을 막는다. */
	UPROPERTY(EditAnywhere, Category="Obstacles", meta=(ClampMin=0, Units="s", EditCondition="bAvoidObstacles"))
	float ObstacleHoldTime = 0.3f;

	/**
	 * 벽·바위를 피해 날개를 들거나 접는 최대 속도(도/초). 바닥과 달리 바위는 갑자기 잡히고(쓸기에 걸린 순간) 면 방향도 프레임마다 달라져서,
	 * 필요한 각도를 바로 쓰면 날개가 한 프레임에 수십 도씩 튄다(흑관, 바위 옆 회전: 최대 84도/프레임). 잠깐 겹치더라도 이 속도로 옮긴다.
	 */
	UPROPERTY(EditAnywhere, Category="Obstacles", meta=(ClampMin=1, Units="deg", EditCondition="bAvoidObstacles"))
	float ObstacleAvoidSpeed = 240.f;

	virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;
	virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones) override;
	virtual void PreUpdate(const UAnimInstance* InAnimInstance) override;
	virtual void UpdateInternal(const FAnimationUpdateContext& Context) override;
	virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) override;
	virtual bool HasPreUpdate() const override { return true; }

private:
	void LiftTail(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) const;
	/** 게임 스레드: 날개마다 지난 프레임 보정 전 자세로 벽·바위 면을 찾아 컴포넌트 공간으로 옮긴다. */
	void FindObstacles(const USkeletalMeshComponent& Mesh, const ACharacter& Character, float WorldDeltaTime);
	/** 평가: 들어 올린 날개 끝(Offsets, 어깨 기준)이 벽·바위 면에서 떨어지게 하는 회전. */
	/** 날개를 면에서 비켜 놓는 회전. 비켜 가는 방법(들기·접기·둘 다) 중 Current(지금 회전)에 가장 가까운 것을 고른다. */
	FQuat FindAvoidRotation(const FknightWingClearanceWing& Wing, const FVector& Pivot, const FVector& LiftAxis, TConstArrayView<FVector> Offsets,
		const FQuat& Current) const;
	double ObstacleMargin(const FknightWingClearanceWing& Wing, const FVector& Pivot, const FQuat& Rotation, TConstArrayView<FVector> Offsets) const;

	/** 바닥 높이(컴포넌트 공간, 메시 원점 기준). 게임 스레드(PreUpdate)에서 잰다. */
	double GroundCS = 0.0;
	double TailGroundCS = 0.0;
	TOptional<double> PreviousMeshHeight;
	double PreviousMeshDelta = 0.0;
	double TailMeshDelta = 0.0;
	uint64 TailSampleFrame = MAX_uint64;
	/** 끝점 근처에서 찾은 바닥 면(컴포넌트 공간). 긴 꼬리는 몸과 다른 높이의 지면 위에 놓일 수 있다. */
	FPlane TailTipFloorCS = FPlane(FVector::ZeroVector, FVector::UpVector);
	/** 월드 cm를 컴포넌트 공간 단위로 바꾸는 배율(1 / 메시 배율). */
	double WorldToComponent = 1.0;
	bool bGroundValid = false;
	/** 몸 정면(컴포넌트 공간). 날개를 접는 방향(몸 뒤쪽)을 정한다. */
	FVector ForwardCS = FVector::ForwardVector;
	float DeltaTime = 0.f;
	TWeakObjectPtr<const UknightMonsterHoverComponent> Hover;
};
