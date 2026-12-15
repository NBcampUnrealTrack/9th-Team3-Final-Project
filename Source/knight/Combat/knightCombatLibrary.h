#pragma once

#include "CoreMinimal.h"
#include "CollisionShape.h"
#include "Combat/knightCombatTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
class UAnimMontage;
class UFXSystemComponent;
class UGameplayAbility;

#include "knightCombatLibrary.generated.h"

/** 공용 전투 규칙. 모든 공격(플레이어, 몬스터, 투사체)이 같은 방식으로 타격을 처리한다. */
UCLASS()
class KNIGHT_API UknightCombatLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Attacker가 Hit.GetActor()에 가한 무기 타격 하나를 처리한다.
	 *   무적         -> Evaded, 아무것도 적용하지 않는다
	 *   패리 중      -> Parried: 공격자에게 Event.Parried, 패리 큐, 긴 히트 스톱, 피해 없음
	 *                   (Params.bCanBeParried가 false이거나 공격이 가드 범위(정면) 밖에서 들어오면 패리 대신 아래 경로로 처리.
	 *                    범위 밖이면 피해 계산에서 가드 감소도 없다)
	 *   그 외        -> 컨텍스트에 타격 결과를 담은 피해 이펙트(부위 배율 계산에 필요),
	 *                   타격 또는 약점 큐, 히트 스톱. 가드 중인 타깃에는 Event.Guarded
	 *                   (가드 범위 안에서 막았을 때만. 범위 밖에서 들어오면 가드 중이어도 일반 피격.
	 *                    방향은 Hit.TraceStart(공격이 들어온 지점)에서 재고, 없으면 공격자 위치)
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Combat")
	static EknightHitOutcome ApplyMeleeHit(AActor* Attacker, const FHitResult& Hit, const FknightMeleeHitParams& Params);
	/** C++ attack path carries its active ability so a pre-hit prediction only resolves for that same attack. */
	static EknightHitOutcome ApplyMeleeHit(AActor* Attacker, const FHitResult& Hit, const FknightMeleeHitParams& Params,
		const UGameplayAbility* SourceAbility);

	/**
	 * Shape(중심 Center) 안의 적대 ICombatInterface 액터마다 ApplyMeleeHit을 한 번씩 적용한다(몬스터 범위·몸통·투사체 판정).
	 * HitActors에 있는 액터와 Filter가 false인 액터는 건너뛰고, 새로 맞은 액터는 HitActors에 넣는다. 히트 결과는 Center에서
	 * 가장 가까운 표면 지점으로 만들며, 법선은 FixedNormal이 0이 아니면 그것, 아니면 표면에서 Center 쪽이다.
	 * OnHit은 적용 직후 결과와 함께 불린다. 새로 맞은 수를 반환한다.
	 */
	static int32 ApplyAreaMeleeHits(AActor* Attacker, const FVector& Center, const FCollisionShape& Shape, const FknightMeleeHitParams& Params,
		TSet<TWeakObjectPtr<AActor>>& HitActors, TFunctionRef<bool(const AActor&)> Filter = [](const AActor&) { return true; },
		TFunctionRef<void(AActor&, EknightHitOutcome)> OnHit = [](AActor&, EknightHitOutcome) {}, const FVector& FixedNormal = FVector::ZeroVector);

	/**
	 * 스윕 타격을 액터당 하나로 줄인다. 순서는 액터가 처음 나온 순서를 따른다. 액터마다 부위로
	 * 판정되는(ICombatInterface) 첫 타격을 남기고, 없으면 첫 타격을 남긴다. 이 처리가 없으면 부위 바디와
	 * 겹쳐 있는 몬스터의 이동 캡슐이 먼저 걸리는 경우가 많아 타격이 부위 정보를 잃는다.
	 * 메시가 떠올라 비어 있는 캡슐(날아오른 몬스터)에 맞은 타격은 버린다.
	 * 본 없는 히트(이동 캡슐)를 가까운 바디로 판정한 부위보다 실제로 맞은 바디(본)의 부위를 먼저 남긴다.
	 */
	static void SelectBestHitPerActor(TArrayView<const FHitResult> Hits, TArray<FHitResult>& OutHits);

	/** 모션 워프 타깃을 공격자가 락온한 타깃 쪽으로, MaxDistance 이내로 맞춘다. 락온이 없으면 false를 반환한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Combat")
	static bool SetWarpTargetToLockedTarget(AActor* Attacker, FName WarpTargetName, float MaxDistance);

	/**
	 * 공격 시작 시 모션 워프 타깃을 정한다. 락온 타깃이 있으면 그 지점, 없고 bUseSoftTarget이면 공격 방향
	 * (이동 입력, 없으면 정면) SoftTargetAngle 안, SoftTargetRange 안의 가장 가까운 적.
	 * 워프 위치는 타깃 표면(부위 지점이면 지점)에서 StopDistance 앞이며, 이동량은 MaxDistance로 제한한다.
	 * 이미 그보다 가까우면 앞으로 끌지 않고 방향만 돌린다. 타깃이 없으면 워프 타깃을 지우고 false.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Combat")
	static bool SetAttackWarpTarget(AActor* Attacker, FName WarpTargetName, float MaxDistance, float StopDistance,
		bool bUseSoftTarget, float SoftTargetRange, float SoftTargetAngle);

	/** SetAttackWarpTarget과 같은 규칙으로 워프 위치·방향·이동량만 계산한다 (워프 타깃은 바꾸지 않는다). */
	static bool ComputeAttackWarp(AActor* Attacker, float MaxDistance, float StopDistance, bool bUseSoftTarget,
		float SoftTargetRange, float SoftTargetAngle, FVector& OutLocation, FRotator& OutRotation, float& OutTravel);

	/**
	 * ComputeAttackWarp와 같은 계산을 락온 대신 정해 준 대상으로 한다(대상 중심에서 반지름만큼 표면까지).
	 * 패링 반격이 락온 없이 패링한 적에게 돌진할 때 쓴다.
	 */
	static bool ComputeAttackWarpToActor(AActor* Attacker, AActor* Target, float MaxDistance, float StopDistance,
		FVector& OutLocation, FRotator& OutRotation, float& OutTravel);

	/** ComputeAttackWarpToActor로 모션 워프 타깃을 맞춘다. 못 하면 워프 타깃을 지우고 false. */
	static bool SetAttackWarpTargetToActor(AActor* Attacker, FName WarpTargetName, AActor* Target, float MaxDistance,
		float StopDistance, FVector& OutLocation, FRotator& OutRotation, float& OutTravel);

	/**
	 * 공격자 캡슐로 Direction 쪽 Travel만큼 Target의 메시 바디(피직스 에셋)를 쓸어, 처음 닿는 곳까지로 줄인 이동량.
	 * 큰 몬스터의 메시 바디는 Pawn을 막지 않아서(바닥 뚫림 방지) 채널 스윕·캐릭터 이동으로는 머리·꼬리·뒷다리를 뚫고 지나간다.
	 * 이미 몸에 닿아 있으면 0, 메시가 없거나 닿지 않으면 Travel 그대로.
	 * bSkipShallowPushBones면 대상 밀어내기 컴포넌트의 ShallowPushBones 바디(잔열 머리·목)는 보지 않는다(패링 반격 돌진).
	 */
	static float ClampTravelToBodySurface(const AActor* Attacker, const AActor* Target, const FVector& Direction, float Travel,
		bool bSkipShallowPushBones = false);

	/** ClampTravelToBodySurface를 가는 길 근처의 모든 캐릭터(공격자 제외)에 한다. 대상을 정하지 않은 앞으로 돌진(대쉬공격)용. */
	static float ClampTravelToNearbyBodies(const AActor* Attacker, const FVector& Direction, float Travel);

	/**
	 * Start에서 End로 WorldStatic을 쏴 땅을 찾되, 물 바디(AWaterBody, 수면 충돌)에 맞은 것은 건너뛰고 그 아래 땅을 찾는다.
	 * 내려찍기·차지 해방의 균열 이펙트가 얕은 물 바닥이 아니라 수면 위에 생기던 문제 때문에 만들었다.
	 * 땅을 찾으면 true와 OutGround. 그 땅 위에 물이 있으면 bOutUnderWater = true, OutSurfaceZ = 수면 높이.
	 */
	static bool TraceGroundBelowWater(const UWorld* World, const FVector& Start, const FVector& End, const FCollisionQueryParams& Params,
		FVector& OutGround, bool& bOutUnderWater, float& OutSurfaceZ);

	/**
	 * 보이지 않는 막이(투명 외곽벽, 레이드 게이트 벽, 블로킹 볼륨)에 맞은 결과인지. 액터가 숨었거나 컴포넌트가 게임에서 숨었거나 안 보이면 true.
	 * 오브젝트 타입 트레이스는 채널 응답과 상관없이 이런 막이도 맞히므로, 보이는 지형만 찾을 때 이것으로 거른다.
	 */
	static bool IsInvisibleBlocker(const FHitResult& Hit);

	/** Start에서 End로 WorldStatic을 쏴 보이지 않는 막이를 건너뛴 첫 보이는 지형을 찾는다. */
	static bool TraceVisibleWorldStatic(const UWorld* World, const FVector& Start, const FVector& End, const FCollisionQueryParams& Params,
		FHitResult& OutHit);

	/**
	 * 물속 땅을 세게 찍었을 때 수면 연출: Location(수면 높이) 둘레에 큰 물보라를 고리로 내고 물결을 퍼뜨린다.
	 * Strength 0~1(약하게 ~ 세게)로 크기를 바꾼다. 흙먼지 대신 쓴다. 이펙트는 물결 설정의 무거운·가벼운 물보라.
	 */
	static void SpawnWaterImpact(UWorld* World, const FVector& Location, float Strength);

	/**
	 * 대검 공격 애니메이션은 거의 제자리(루트 모션 수 cm)라 Skew Warp가 거리를 만들지 못한다. 그래서 몽타주의
	 * Motion Warping 구간이 끝날 때 Location에 도착하도록, 구간 끝 MaxLungeTime 동안 루트 모션 힘으로 이동시킨다.
	 * 회전은 몽타주의 워프 구간이 맡는다. Travel이 MinTravel보다 짧으면 아무것도 하지 않는다.
	 * TrackTarget을 주면 돌진하는 동안 매 프레임 불러 목표 지점을 대상의 지금 위치로 바꾼다(false면 이전 목표 유지).
	 * BodyStopDistance가 0 이상이면 매 프레임 가는 길의 캐릭터 메시 바디를 쓸어(ClampTravelToNearbyBodies),
	 * 바디 표면에서 이 거리 앞에 닿으면 돌진을 거기서 끝낸다. 음수면 보지 않는다(예전 동작).
	 */
	static void StartAttackLunge(UGameplayAbility* Ability, const UAnimMontage* Montage, float PlayRate, const FVector& Location,
		float Travel, float MaxLungeTime = 0.35f, float MinTravel = 20.f, TFunction<bool(FVector&)> TrackTarget = nullptr,
		float BodyStopDistance = -1.f);

	/** 몽타주의 첫 Motion Warping 구간이 끝나는 시간(초). 없으면 -1. */
	static float GetWarpWindowEnd(const UAnimMontage* Montage);

	/**
	 * (2026-10-27 팀 결정) 퍼펙트 가드(패링)가 공격한 쪽에 그로기 피해를 주는지. 기본 끔(0).
	 * 끄면 나이트 가드의 그로기 피해(PerfectGuardPoise*)와 몬스터의 패링 자기 감소(ParriedPoiseDamageRatio)가 모두 빠진다.
	 * 그로기는 패링 뒤 후속 공격으로만 터져서, 그로기 슬로가 항상 반격의 예측 슬로로 같게 나온다.
	 * (패링 순간 그로기가 터지면 반격 슬로가 가끔 끝부분만 짧게 나왔다.) 예전 규칙으로 시험: PIE 콘솔 knight.Combat.ParryBuildsPoise 1
	 */
	static bool DoesParryBuildPoise();

	/**
	 * 모션 전시 맵(개발용) 표시. 전시 감독(AknightMotionGalleryDirector)이 전시 나이트와 그 나이트가 때리는 허수아비에
	 * 액터 태그로 붙인다. 게임 맵에서는 아무도 붙이지 않아 항상 false다.
	 *   IsShowcaseActor: 'Showcase' 태그. 화면 흔들림·충격파·히트 스톱·그로기 연출을 내지 않는다(이펙트는 그대로).
	 *   IsShowcaseMuted: 'ShowcaseMuted' 태그. 소리도 내지 않는다. 감독의 '고른 동작만 재생' 때만 떼어 소리를 들려준다.
	 * Source는 액터, 컴포넌트(주인 액터), 어빌리티(아바타 액터) 중 무엇이든 된다. 없으면 false.
	 */
	static const FName ShowcaseTag;
	static const FName ShowcaseMutedTag;
	static bool IsShowcaseActor(const UObject* Source);
	static bool IsShowcaseMuted(const UObject* Source);
	/**
	 * Source에 소리 끔 표시가 있으면 Effect(나이아가라)의 자체 소리를 끈다(사용자 변수 AudioOn = false).
	 * 타격·균열 이펙트 팩(SlashHitVFX 등)은 이펙트 안에서 소리를 내고 AudioOn으로 켜고 끈다. 변수가 없는 이펙트는 그대로다.
	 * 표시가 없거나 Effect가 없으면 아무것도 하지 않는다. 스폰 직후(첫 갱신 전)에 불러야 첫 소리부터 막는다.
	 */
	static void MuteShowcaseEffectAudio(const UObject* Source, UFXSystemComponent* Effect);

	/** 그래픽 > 이펙트 설정(sg.EffectsQuality)을 0(낮음)~3(매우 높음) 범위로 돌려준다(시네마틱 4 이상은 3으로 묶음). */
	UFUNCTION(BlueprintPure, Category="Knight|VFX")
	static int32 GetEffectsQualityLevel();

private:
	static void ApplyHitStopPair(AActor* Attacker, AActor* Target, float Duration);
};
