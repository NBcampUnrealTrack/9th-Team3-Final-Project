#include "Combat/knightGameplayCueNotify_Hit.h"

#include "Combat/knightCombatLibrary.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "UObject/UnrealType.h"

namespace
{
	/**
	 * Effects의 효과 항목 하나(이름)를 기본값으로 비운다. 엔진 구조체의 효과 항목이 protected라 리플렉션(속성 이름)으로 지운다.
	 * 엔진이 항목 이름을 바꾸면 못 찾고 그대로 둔다(경고 로그).
	 */
	void ClearBurstEntry(FGameplayCueNotify_BurstEffects& Effects, const TCHAR* EntryName)
	{
		static const UScriptStruct* const Struct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/GameplayAbilities.GameplayCueNotify_BurstEffects"));
		const FProperty* const Property = Struct ? Struct->FindPropertyByName(EntryName) : nullptr;
		if (!Property)
		{
			UE_LOG(LogTemp, Warning, TEXT("knightGameplayCueNotify_Hit: burst entry %s not found."), EntryName);
			return;
		}
		Property->ClearValue_InContainer(&Effects);
	}
}

bool UknightGameplayCueNotify_Hit::OnExecute_Implementation(AActor* Target, const FGameplayCueParameters& Parameters) const
{
	const APawn* const TargetPawn = Cast<APawn>(Target);
	const bool bPlayerHit = bUsePlayerHitEffects && TargetPawn && TargetPawn->IsPlayerControlled();
	const UObject* const Instigator = Parameters.Instigator.Get();
	const UObject* const Causer = Parameters.EffectCauser.Get();
	const bool bShowcase = UknightCombatLibrary::IsShowcaseActor(Target) || UknightCombatLibrary::IsShowcaseActor(Instigator)
		|| UknightCombatLibrary::IsShowcaseActor(Causer);
	if (!bPlayerHit && !bShowcase)
	{
		return Super::OnExecute_Implementation(Target, Parameters);
	}

	// 기본 Burst 큐와 같은 순서로 낸다. 플레이어가 맞으면 플레이어용 이펙트, 전시 맵이면 흔들림(과 소리)을 뺀 이펙트.
	FGameplayCueNotify_BurstEffects Effects = bPlayerHit ? PlayerHitEffects : BurstEffects;
	// 소리 끔 표시가 붙은 쪽(맞은 쪽·때린 쪽 중 하나). 이펙트 자체 소리(나이아가라 AudioOn)도 이 액터 기준으로 끈다.
	const UObject* MutedSource = nullptr;
	for (const UObject* const Candidate : { static_cast<const UObject*>(Target), Instigator, Causer })
	{
		if (!MutedSource && UknightCombatLibrary::IsShowcaseMuted(Candidate))
		{
			MutedSource = Candidate;
		}
	}
	if (bShowcase)
	{
		ClearBurstEntry(Effects, TEXT("BurstCameraShake"));
		ClearBurstEntry(Effects, TEXT("BurstCameraLensEffect"));
		ClearBurstEntry(Effects, TEXT("BurstForceFeedback"));
		if (MutedSource)
		{
			ClearBurstEntry(Effects, TEXT("BurstSounds"));
		}
	}
	UWorld* const World = Target ? Target->GetWorld() : GetWorld();
	FGameplayCueNotify_SpawnContext SpawnContext(World, Target, Parameters);
	SpawnContext.SetDefaultSpawnCondition(&DefaultSpawnCondition);
	SpawnContext.SetDefaultPlacementInfo(&DefaultPlacementInfo);
	if (DefaultSpawnCondition.ShouldSpawn(SpawnContext))
	{
		FGameplayCueNotify_SpawnResult SpawnResult;
		Effects.ExecuteEffects(SpawnContext, SpawnResult);
		if (MutedSource)
		{
			for (UFXSystemComponent* const Effect : SpawnResult.FxSystemComponents)
			{
				UknightCombatLibrary::MuteShowcaseEffectAudio(MutedSource, Effect);
			}
		}
		OnBurst(Target, Parameters, SpawnResult);
	}
	return false;
}
