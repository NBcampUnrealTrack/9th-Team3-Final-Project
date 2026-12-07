#include "Animation/knightAnimNotifyState_MonsterNiagara.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSequenceBase.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "System/knightGameplayTags.h"

bool UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(const AActor* Owner)
{
	const UAbilitySystemComponent* const ASC = Owner ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner) : nullptr;
	return ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
}

UFXSystemComponent* UknightAnimNotifyState_MonsterNiagara::SpawnEffect(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation) const
{
	if (UknightCombatLibrary::GetEffectsQualityLevel() < MinEffectsQuality)
	{
		return nullptr;
	}
	UNiagaraSystem* const System = EnragedTemplate && IsOwnerEnraged(MeshComp ? MeshComp->GetOwner() : nullptr) ? EnragedTemplate.Get() : Template.Get();
	if (!System || !ValidateParameters(MeshComp))
	{
		return nullptr;
	}
	// 엔진 Timed Niagara Effect와 같은 방식으로 붙이되 템플릿만 고른다.
	FFXSystemSpawnParameters SpawnParams;
	SpawnParams.SystemTemplate = System;
	SpawnParams.AttachToComponent = MeshComp;
	SpawnParams.AttachPointName = SocketName;
	SpawnParams.Location = LocationOffset;
	SpawnParams.Rotation = RotationOffset;
	SpawnParams.Scale = Scale;
	SpawnParams.LocationType = EAttachLocation::KeepRelativeOffset;
	SpawnParams.bAutoDestroy = !bDestroyAtEnd;
	UNiagaraComponent* const Component = UNiagaraFunctionLibrary::SpawnSystemAttachedWithParams(SpawnParams);
	if (Component && bApplyRateScaleAsTimeDilation && Animation)
	{
		Component->SetCustomTimeDilation(Animation->RateScale);
	}
	return Component;
}

FString UknightAnimNotifyState_MonsterNiagara::GetNotifyName_Implementation() const
{
	return Template ? FString::Printf(TEXT("Monster Niagara (%s)"), *Template->GetName()) : TEXT("Monster Niagara");
}
