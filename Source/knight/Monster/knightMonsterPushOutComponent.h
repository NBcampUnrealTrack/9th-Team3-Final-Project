#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "knightMonsterPushOutComponent.generated.h"

class UCapsuleComponent;
class UPrimitiveComponent;

/**
 * 몬스터 몸(메시 바디, 몸 아래 차단 상자)과 겹친 플레이어를 몸 바깥으로 밀어낸다.
 *
 * 캐릭터 이동은 캡슐만 쓸어서 검사하므로, 몬스터의 메시나 차단 상자가 움직이며 플레이어를 덮치면(앞발 내려찍기, 꼬리, 회전)
 * 플레이어가 몸 안에 끼고, 플레이어가 움직이기 전까지 빠져나오지 못한다. 이 컴포넌트가 매 프레임 겹침을 찾아
 * 메시 바디에서 빠져나오는 수평 방향으로 필요한 거리만 옮긴다(속도 상한 PushSpeed). 겹침이 해소되면 멈춘다.
 * 엎드린 동안(ShallowMeshPushOutTags)에는 허용 깊이를 넘은 만큼만 옮긴다. 벽에 막히면 벽을 따라 미끄러진다.
 * 차단 영역 내부·윗면과 수평 탈출 방향을 구하기 어려운 접촉은 기존 몸 중심선(액터 앞뒤 축) 기준으로 밀어낸다.
 *
 * 대상: 플레이어가 조종하는 캐릭터만. 검사 대상 몸: 몸 아래 차단 상자(UknightMonsterBodyBlockerComponent), bPushOutOfMesh면 메시 바디도.
 * 검사할 몸이 없는 몬스터(작은 몬스터)에서는 틱을 끈다. 몬스터가 죽은 뒤에도 쓰러지는 시체 속에 파묻히지 않게 바깥으로 밀어낸다.
 *
 * 메시 바디는 Pawn을 막게(Block) 두지 않는다: 내려찍는 앞발처럼 위에서 덮치면 캐릭터 이동의 겹침 해소가 플레이어를 아래로 밀어
 * 바닥을 뚫고 떨어진다(2026-10-09 테스트). 대신 이 컴포넌트가 수평으로만 밀어낸다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterPushOutComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterPushOutComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	/** 밀어내는 속도(cm/s). 플레이어 달리기보다 빨라야 몸 안으로 계속 파고들지 못한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float PushSpeed = 1500.f;

	/**
	 * 엎드려 있는 동안(다운·탈진 착지) 캡슐을 통과시켰다가 일어난 뒤, 캡슐 안에 남은 플레이어를 밖으로 미는 속도(cm/s).
	 * PushSpeed로 밀면 남은 거리(잔향은 최대 약 1.7m)를 0.1초 만에 밀어 훅 밀쳐지는 느낌이 났다.
	 * 구르기·몸통박치기 통과 뒤에는 그대로 PushSpeed를 쓴다. 바뀔 수 있는 값(기본 400이면 1.7m를 약 0.4초에 민다).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LyingCapsuleExitPushSpeed = 400.f;

	/**
	 * 플레이어에게 이 태그 중 하나가 있으면 누워 있는 것으로 보고(기본: 다운 State.HitReact.Knockdown) 따로 민다.
	 * 누운 플레이어는 스스로 빠져나가지 못해서, 걸어가는 발이 "가장 빨리 빠져나가는 방향"(= 발이 나가는 앞쪽)으로 계속 밀면
	 * 발에 붙어 같이 끌려갔다(흑관 앞발: 0.4초에 2.3m). 그래서 누운 동안은 발이 움직이는 방향 성분을 빼고 옆으로만,
	 * 천천히(LyingPlayerPushSpeed) 비켜 낸다. 발이 몸 위를 잠깐 지나가는 대신 끌려가지 않는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Lying Player")
	FGameplayTagContainer LyingPlayerTags;

	/** 누운 플레이어를 옆으로 비켜 내는 속도(cm/s). 겹쳐 있는 동안 매 프레임 이 속도로 옮긴다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Lying Player", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LyingPlayerPushSpeed = 400.f;

	/**
	 * 닿은 몸(발 등)이 이 속도(cm/s)보다 빠르게 움직이면 그 움직이는 방향 성분을 빼고 옆으로 민다.
	 * 그보다 느리면(제자리에 선 발) 원래 빠져나가는 방향으로 천천히 민다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Lying Player", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LyingDragMinSpeed = 50.f;

	/** 움직이는 메시 표면의 잔여 겹침 보정 시간. 0이면 1차 밀어내기만 사용한다. 다운·차단 영역·윗면에는 적용하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(ClampMin=0, Units="s"))
	float SurfaceRecoveryTime = 0.1f;

	/** 이 깊이 이상 겹치면 속도를 완화하지 않고 기존 빠른 탈출 처리를 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(ClampMin=0, Units="Centimeters"))
	float MaxSurfacePenetration = 20.f;

	/**
	 * 머리처럼 메시만 있는 부위(이동 캡슐·차단 상자가 막지 않는 곳)에 붙었을 때 떨리지 않게 한다.
	 * 그런 부위는 플레이어를 막지 않아 매 프레임 다시 파고들고, 울퉁불퉁한 면이라 빠져나가는 방향이 프레임마다 좌우로 바뀌어 옆으로 튄다.
	 * 켜면: 밀어내는 방향을 직전 방향에 조금씩만 섞고(PushDirectionBlend), 몸 쪽으로 파고드는 속도를 없애고,
	 * 밀려나는 동안 이동 입력을 줄인다(PushInputHoldTime, PushInputScale). 루트 모션 중에는 방향만 섞는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Smooth")
	bool bSmoothMeshPushOut = true;

	/** 새로 구한 밀어내는 방향을 직전 방향에 섞는 비율. 0 = 직전 방향 유지, 1 = 새 방향 그대로(섞지 않음). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Smooth", meta=(EditCondition="bSmoothMeshPushOut", ClampMin=0, ClampMax=1))
	float PushDirectionBlend = 0.2f;

	/** 이 시간 안에 다시 밀리면 직전 방향에 섞는다. 그보다 오래 떨어져 있었으면 새 방향을 그대로 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Smooth", meta=(EditCondition="bSmoothMeshPushOut", ClampMin=0, Units="s"))
	float PushDirectionMemory = 0.25f;

	/**
	 * 메시 바디에 이 깊이(cm) 이상 파묻히거나 몸 아래 차단 상자·통과 중인 캡슐 안에 들어가면 '깊이 파묻힘'으로 보고,
	 * 몸 밖으로 나올 때까지(PushDirectionMemory 동안 안 밀릴 때까지) 처음 정한 방향으로만 민다.
	 * 깊이 파묻히면 차단 상자(몸 중심선 바깥쪽)와 메시 바디(가장 깊은 부위에서 빠져나가는 쪽)가 서로 다른 방향을 골라
	 * 프레임마다 번갈아 밀려 몸 안에서 왔다 갔다 했다. 정한 방향이 몸 중심선 쪽을 향하면 중심선 바깥 방향으로 바꾼다.
	 * 0이면 메시 바디는 깊이와 상관없이 섞기만 한다(차단 상자 안은 그대로 고정). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Smooth", meta=(EditCondition="bSmoothMeshPushOut", ClampMin=0, Units="Centimeters"))
	float DeepPushOutDepth = 20.f;

	/** 밀려난 뒤 이동 입력을 줄여 두는 시간. 0이면 입력을 줄이지 않는다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Smooth", meta=(EditCondition="bSmoothMeshPushOut", ClampMin=0, Units="s"))
	float PushInputHoldTime = 0.15f;

	/** 그동안 남기는 이동 입력 비율(0 = 못 움직임, 1 = 그대로). 몸 쪽으로 가는 입력은 항상 버린다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out|Smooth", meta=(EditCondition="bSmoothMeshPushOut", ClampMin=0, ClampMax=1))
	float PushInputScale = 0.3f;

	/**
	 * 몸 중심선의 앞뒤 반 길이(cm). 액터 위치에서 앞뒤로 이만큼이 중심선이고, 플레이어는 중심선의 가장 가까운 점에서 멀어지는 쪽으로 밀린다.
	 * 0이면 액터 위치 한 점에서 바깥으로 민다. 긴 몸(잔열)은 몸통 길이의 절반쯤으로 둔다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(ClampMin=0, Units="Centimeters"))
	float BodyAxisHalfLength = 0.f;

	/** 메시 바디(피직스 에셋)와 겹친 플레이어도 밀어낸다. 몸이 이동 캡슐보다 훨씬 큰 몬스터(머리·꼬리가 캡슐 밖으로 나옴)에서 켠다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out")
	bool bPushOutOfMesh = false;

	/**
	 * 몬스터에 이 태그 중 하나가 있으면 메시 바디는 ShallowMeshPenetration만큼 파고들 때까지 밀지 않는다(차단 상자는 그대로).
	 * 기본값은 엎드린 상태: 다운(State.HitReact.Knockdown), 그로기(State.HitReact.Groggy), 탈진 착지(State.Monster.Collapsed).
	 * 탈진(State.Monster.Exhausted)은 서서 느리게 움직이는 몬스터(잔열)도 있어 넣지 않는다.
	 * 엎드린 자세는 바디가 땅에 넓게 깔려, 다 밀어내면 머리·몸통에 닿기 전에 밀려나고 붙어 서려 할수록 몸을 따라 미끄러진다.
	 * 아예 안 밀면 플레이어가 누운 몸 속에 서 있게 되니, 몸에 붙어 때릴 만큼만 들어오게 한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	FGameplayTagContainer ShallowMeshPushOutTags;

	/** ShallowMeshPushOutTags 중에 메시 바디에 파고들어도 되는 깊이(cm). 플레이어 캡슐 반지름보다 깊게는 못 준다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh", ClampMin=0, Units="Centimeters"))
	float ShallowMeshPenetration = 30.f;

	/**
	 * ShallowMeshPushOutTags 중에는 몸 아래 차단 상자가 플레이어를 막지 않게 한다. 엎드리면 배 밑 틈이 없어 상자가 필요 없고,
	 * 선 자세 기준인 상자 윗면에 플레이어가 올라타 미끄러져 내려온다. 일어난 뒤에는 상자 자리에 남은 플레이어를 밀어 낸 다음 다시 막는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	bool bLowerBlockersWhileLying = true;

	/**
	 * 몬스터에 이 태그 중 하나가 있으면 이동 캡슐이 플레이어(Pawn)를 막지 않는다. 기본값 State.Monster.PassThroughPawns:
	 * 구르기·몸통박치기 어빌리티가 ActivationOwnedTags로 붙인다. 막으면 몸이 플레이어 앞에서 멈춰 끝까지 덮치지 못한다.
	 * 그동안 캡슐 안에 들어온 플레이어는 몸 밖으로 밀어내고, 태그가 빠져도 플레이어가 캡슐 밖으로 나간 뒤에 다시 막는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out")
	FGameplayTagContainer PassThroughPawnTags;

	/**
	 * PassThroughPawnTags 중에는 몸 아래 차단 상자도 플레이어를 막지 않게 한다. 상자는 캡슐을 따라 sweep 없이 옮겨져
	 * 덮친 자리의 플레이어와 겹치고, 캐릭터 이동이 겹침을 윗면 쪽으로 풀어 몬스터 위에 올라탔다(잔열 BodyDrop 착지 중 구르기).
	 * 겹친 플레이어는 상자 내부 밀어내기로 옆으로 빼내고, 태그가 빠진 뒤 모두 빠지면 다시 막는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out")
	bool bLowerBlockersWhilePassingThrough = true;

	/**
	 * 이 뼈와 그 아래 뼈의 메시 바디는 PassThroughBoneTags 중이나 지상(bPassThroughBonesOnGround)에서 밀어내지 않는다(잔향 날개 어깨).
	 * 쓰러지거나 탈진해 엎드린 날짐승은 날갯짓이 땅을 쓸어, 다 밀어내면 몸에 붙어 때리지 못하고 계속 튕겨 나간다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	TArray<FName> PassThroughBones;

	/** 기본값: 다운(State.HitReact.Knockdown), 그로기(State.HitReact.Groggy), 탈진(State.Monster.Exhausted), 탈진 착지(State.Monster.Collapsed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	FGameplayTagContainer PassThroughBoneTags;

	/**
	 * 날고 있지 않으면(State.Monster.Airborne 없음) 태그와 상관없이 PassThroughBones를 밀어내지 않는다.
	 * 지상에서 날개를 펴거나 접기만 해도 바로 옆에서 때리던 플레이어가 밀려나 공격이 빗나갔다(잔향 PIE).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	bool bPassThroughBonesOnGround = true;

	/**
	 * 이 뼈와 그 아래 뼈의 메시 바디는 얕게, 천천히만 민다(잔열: neck_02 = 목 위쪽·머리·턱).
	 * 머리는 이동 캡슐 밖이라 메시 바디만 플레이어를 미는데, 고개를 돌리거나 휘두르면 머리가 플레이어를 쓸고 지나가며
	 * 그 속도 그대로 끌고 가 위치가 크게 바뀌었다(잔열 PIE: 한 번에 1.5~4m, 초속 15m 넘게).
	 * 이 바디는 ShallowBonePenetration까지 파고들어도 밀지 않고, 밀 때도 ShallowBonePushSpeed로만 밀며 머리가 움직이는 속도는 더하지 않는다.
	 * 미는 방향은 머리 표면 방향과 몸 중심선 바깥 방향을 ShallowBoneOutwardBlend만큼 섞은 것이다.
	 * 패링 반격 돌진도 이 바디에서 멈추지 않는다(UknightCombatLibrary::ComputeAttackWarpToActor): 머리 아래로 들어가 몸통을 친다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	TArray<FName> ShallowPushBones;

	/** ShallowPushBones 바디에 파고들어도 되는 깊이(cm). 플레이어 캡슐 반지름보다 깊게는 못 준다. 바뀔 수 있는 값(BP_Janyeol은 10). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh", ClampMin=0, Units="Centimeters"))
	float ShallowBonePenetration = 30.f;

	/** ShallowPushBones 바디가 미는 속도(cm/s). PushSpeed보다 느리게 둔다. 바뀔 수 있는 값(BP_Janyeol은 700). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh", ClampMin=0, Units="CentimetersPerSecond"))
	float ShallowBonePushSpeed = 400.f;

	/**
	 * ShallowPushBones 바디가 미는 방향: 0 = 머리 표면 방향(고개를 휘두르는 쪽으로 옮겨져 앞다리에 닿아 튕김),
	 * 1 = 몸 중심선 바깥 방향(브레스 중 고개를 돌리면 정면 브레스 쪽으로 밀림). 섞은 방향이 몸 안쪽이면 안쪽 성분은 뺀다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh", ClampMin=0, ClampMax=1))
	float ShallowBoneOutwardBlend = 0.5f;

	/**
	 * 이 뼈와 그 아래 메시 바디(머리·목)는 ShallowBoneOutwardBlend 대신 머리가 향한 방향(HeadAxisBaseBone → HeadAxisTipBone, 수평)으로 민다.
	 * 머리 옆에서 밀리면 주둥이 쪽으로 빠져나가고, 몸·앞다리 쪽으로 옮겨지지 않는다.
	 * (머리 표면 방향으로 밀면 옆으로 옮겨지다 앞다리에 연달아 밀려 바깥으로 튕겨 나갔다.) 잔열: neck_01. 비우면 쓰지 않는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	TArray<FName> HeadForwardPushBones;

	/** 머리 방향을 재는 뒤쪽 뼈(잔열: neck_01). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	FName HeadAxisBaseBone;

	/** 머리 방향을 재는 앞쪽 뼈(잔열: head). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	FName HeadAxisTipBone;

	/**
	 * 이 태그(어빌리티 태그)를 가진 공격이 실행 중이면 HeadForwardPushBones도 머리 앞쪽 대신 ShallowBoneOutwardBlend 방향으로 민다.
	 * 브레스 중에는 머리 앞쪽이 곧 브레스가 나가는 쪽이라, 고개를 돌리다 닿은 플레이어를 브레스 안으로 밀어 넣지 않게. 잔열: Ability.Attack.Ranged.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	FGameplayTagContainer HeadSurfacePushAbilityTags;

	/**
	 * 이 뼈와 그 아래 뼈의 메시 바디(가는 꼬리 등)에 닿아 있는 동안은 처음 닿은 쪽으로만 민다. 비우면 쓰지 않는다. 잔향: tail_01.
	 * 가는 바디는 공격 루트 모션으로 몇 걸음 전진하면 플레이어 중심이 바디 가운데를 넘어,
	 * 빠져나가는 방향이 반대편으로 뒤집혀 꼬리 건너편으로 밀려나고 공격이 빗나갔다(잔향 꼬리 PIE).
	 * 밀어내는 방향이 처음 닿은 쪽과 반대(내적 < 0)가 되면 처음 닿은 쪽 방향으로 바꾼다. PushDirectionMemory 동안 안 밀리면 새 접촉으로 본다.
	 * bSmoothMeshPushOut이 켜져 있어야 동작한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Push Out", meta=(EditCondition="bPushOutOfMesh"))
	TArray<FName> SideLockPushBones;

public:
	/** ShallowPushBones에 붙은 메시 바디가 있는지. */
	bool HasShallowPushBodies() const { return !ShallowBodies.IsEmpty(); }
	/** 메시 바디 번호(USkeletalMeshComponent::Bodies)가 ShallowPushBones 아래인지. */
	bool IsShallowPushBody(int32 BodyIndex) const { return ShallowBodies.Contains(BodyIndex); }

private:
	/** 메시가 아닌 몸(차단 상자)과 겹치는지. */
	bool IsOverlappingBlockers(const class ACharacter* Character) const;
	/**
	 * 메시 바디에 Penetration보다 깊이 파고든 바디 중 가장 깊은 것에서 빠져나오는 수평 방향과 거리. 겹친 바디가 없으면 false.
	 * 위에서 눌러 수평으로 빠져나올 길이 거의 없으면(몸 위에 올라선 경우) 중심선 기준 방향을 쓴다.
	 */
	bool FindMeshPushOut(const class ACharacter* Character, float Penetration, FVector& OutDirection, float& OutDistance, int32& OutBodyIndex,
		bool& bOutShallowBody) const;
	/** 플레이어 캡슐을 Penetration만큼 줄였을 때도 Primitive와 겹치는지. */
	bool IsOverlappingPrimitive(const class ACharacter* Character, const UPrimitiveComponent* Primitive, float Penetration) const;
	/** 차단 상자나 이동 캡슐 윗면에 서 있거나 모서리에 걸쳐 있는지. 위에서 떨어지면 몸 위에 올라타거나 공중에 걸린다. */
	bool IsStandingOnBody(const class ACharacter* Character) const;
	bool IsOwnerDead() const;
	/** 플레이어가 LyingPlayerTags 중 하나를 가졌는지(누워 있는지). */
	bool IsPlayerLying(const class ACharacter* Character) const;
	/**
	 * 누운 플레이어를 미는 수평 방향. DragVelocity(닿은 몸이 움직이는 속도, 없으면 몬스터 속도)의 성분을 빼고 옆으로 민다.
	 * 옆 방향은 몬스터 중심에서 플레이어 쪽으로 고르고, 플레이어가 중심선 위에 있으면 직전에 고른 쪽을 유지한다.
	 */
	FVector GetLyingPushDirection(class ACharacter* Character, const FVector& EscapeDirection, const FVector& DragVelocity);
	bool IsShallowMeshPushOut() const;
	bool IsBonePassThrough() const;
	bool WantsPassThroughPawns() const;
	void SetCapsulePassThrough(bool bPassThrough);
	void SetBlockersLowered(bool bLowered);
	/** 엎드려 차단 상자를 내려 둔 동안에는 상자를 몸으로 보지 않는다. */
	bool ShouldSkip(const UPrimitiveComponent* Primitive) const;
	FVector GetPushDirection(const FVector& Location) const;
	/** 머리가 향한 수평 방향(HeadAxisBaseBone → HeadAxisTipBone). 뼈가 없거나 방향이 없으면 false. */
	bool GetHeadForward(FVector& OutForward) const;
	/** HeadSurfacePushAbilityTags 공격이 실행 중인지. */
	bool IsHeadSurfacePushActive() const;
	/**
	 * bSmoothMeshPushOut: 새로 구한 방향을 플레이어별 직전 방향과 이어 붙인다. 깊이 파묻힘(bDeep)이면 처음 정한 방향을 끝까지 쓰고,
	 * 아니면 직전 방향에 PushDirectionBlend만큼 섞는다. PushDirectionMemory보다 오래 안 밀렸으면 새로 시작한다.
	 * bSideLockBody(SideLockPushBones 바디에 닿음)면 처음 닿은 쪽을 기억해 두고, 결과가 그 반대쪽이면 처음 닿은 쪽으로 민다.
	 */
	FVector SmoothPushDirection(class ACharacter* Character, const FVector& NewDirection, bool bDeep, bool bSideLockBody = false);
	void ResetBodyPoseHistory();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> BodyPrimitives;

	/** BodyPrimitives 중 메시. ShallowMeshPushOutTags가 걸리면 얕게만 민다. */
	UPROPERTY(Transient)
	TObjectPtr<UPrimitiveComponent> MeshPrimitive;

	/** 플레이어가 올라설 수 있는 윗면(차단 상자, Pawn을 막는 이동 캡슐). 위에 서 있으면 밀어 내려보낸다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> TopPrimitives;

	UPROPERTY(Transient)
	TObjectPtr<UCapsuleComponent> MovementCapsule;

	/** PassThroughBones 아래의 메시 바디 번호(USkeletalMeshComponent::Bodies). */
	TSet<int32> PassThroughBodies;

	/** ShallowPushBones 아래의 메시 바디 번호. */
	TSet<int32> ShallowBodies;

	/** HeadForwardPushBones 아래의 메시 바디 번호. */
	TSet<int32> HeadForwardBodies;

	/** SideLockPushBones 아래의 메시 바디 번호. */
	TSet<int32> SideLockBodies;

	/** 캡슐이 지금 플레이어를 통과시키는 중인지와, 통과 전의 Pawn 응답(되돌릴 값). */
	bool bCapsulePassingThrough = false;
	TEnumAsByte<ECollisionResponse> SavedCapsulePawnResponse = ECR_Block;

	/** 엎드려 있는 동안 캡슐이 통과 중이었는지. 일어난 뒤 캡슐 밖으로 밀 때 LyingCapsuleExitPushSpeed를 쓴다. 캡슐이 다시 막으면 지운다. */
	bool bPassedThroughWhileLying = false;

	/** 몸 아래 차단 상자(BodyPrimitives 중 메시가 아닌 것). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> Blockers;

	/** 차단 상자가 지금 플레이어를 막지 않는 중인지. */
	bool bBlockersLowered = false;
	/** 이번 틱에 차단 상자를 몸으로 보지 않는다(엎드려 내려 둔 동안). */
	bool bIgnoreBlockers = false;

	struct FBodyPoseSample
	{
		FTransform Transform;
		// 정체성 비교만 한다. 이전 프레임의 Body 포인터는 역참조하지 않는다.
		const struct FBodyInstance* Body = nullptr;
	};
	TArray<FBodyPoseSample> PreviousBodyPoses;

	/** bSmoothMeshPushOut: 플레이어마다 직전에 밀어낸 방향, 그 시각, 깊이 파묻혀 방향을 고정한 중인지. */
	struct FPushMemory
	{
		FVector Direction = FVector::ZeroVector;
		double Time = -1.0;
		bool bDeep = false;
		/** SideLockPushBones 바디에 처음 닿았을 때 밀던 방향. 0이면 아직 안 닿음. */
		FVector SideLockDirection = FVector::ZeroVector;
		/** 누운 플레이어를 비켜 내는 옆 방향(+1/-1, 끌고 가는 방향 기준 왼쪽/오른쪽). 0이면 아직 안 고름. */
		float LyingSide = 0.f;
	};
	TMap<TWeakObjectPtr<class ACharacter>, FPushMemory> PushMemories;
	TWeakObjectPtr<class USkinnedAsset> SampledMesh;
	TWeakObjectPtr<class UPhysicsAsset> SampledPhysicsAsset;
	FDelegateHandle MeshTransformHandle;
	FDelegateHandle PhysicsCreatedHandle;
};
