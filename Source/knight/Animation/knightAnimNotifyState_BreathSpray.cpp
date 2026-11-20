#include "Animation/knightAnimNotifyState_BreathSpray.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

void UknightAnimNotifyState_BreathSpray::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (!MeshComp)
	{
		return;
	}
	// 분노 여부는 시작할 때 한 번 정해 한 번의 브레스 안에서 색이 바뀌지 않게 한다.
	EnragedAtStart.Add(MeshComp, UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(MeshComp->GetOwner()));
	Countdown.Add(MeshComp, SpawnInterval);
	SpawnBurst(MeshComp);
}

void UknightAnimNotifyState_BreathSpray::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	float* const Left = MeshComp ? Countdown.Find(MeshComp) : nullptr;
	if (!Left)
	{
		return;
	}
	// 재생 속도(몽타주 배속)와 관계없이 실제 시간 간격으로 놓는다.
	const float RealDelta = MeshComp->GetWorld() ? MeshComp->GetWorld()->GetDeltaSeconds() * (MeshComp->GetOwner() ? MeshComp->GetOwner()->CustomTimeDilation : 1.f) : FrameDeltaTime;
	*Left -= RealDelta;
	while (*Left <= 0.f)
	{
		SpawnBurst(MeshComp);
		*Left += SpawnInterval;
	}
}

void UknightAnimNotifyState_BreathSpray::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	Countdown.Remove(MeshComp);
	EnragedAtStart.Remove(MeshComp);
	// 정리: 사라진 메시 항목도 지운다.
	for (auto It = Countdown.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UknightAnimNotifyState_BreathSpray::SpawnBurst(USkeletalMeshComponent* MeshComp) const
{
	const bool* const bEnraged = EnragedAtStart.Find(MeshComp);
	UNiagaraSystem* const System = EnragedTemplate && bEnraged && *bEnraged ? EnragedTemplate.Get() : Template.Get();
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!System || !World)
	{
		return;
	}
	const FTransform Socket = SocketName.IsNone() || !MeshComp->DoesSocketExist(SocketName) ? MeshComp->GetComponentTransform()
		: MeshComp->GetSocketTransform(SocketName);
	const FTransform Local(RotationOffset, LocationOffset);
	FTransform World_ = Local * Socket;
	if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(MeshComp->GetOwner()))
	{
		if (auto* Attack = Cast<UknightGameplayAbility_MonsterAreaAttack>(ASC->GetAnimatingAbility()))
		{
			Attack->OnBreathBurst(MeshComp, World_);
		}
	}
	UknightCombatLibrary::MuteShowcaseEffectAudio(MeshComp->GetOwner(), UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, World_.GetLocation(),
		World_.Rotator(), MeshComp->GetComponentScale(), true, true, ENCPoolMethod::AutoRelease));
}

FString UknightAnimNotifyState_BreathSpray::GetNotifyName_Implementation() const
{
	return Template ? FString::Printf(TEXT("Breath Spray (%s)"), *Template->GetName()) : TEXT("Breath Spray");
}
