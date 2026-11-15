#include "Animation/knightAnimNotifyState_ChargeGather.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"

void UknightAnimNotifyState_ChargeGather::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	// 애니메이션 편집기 미리보기에서는 띄우지 않는다.
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	// 앞 구간이 끊긴 채 다시 시작하면 남은 것부터 마친다.
	if (FActive* const Previous = Actives.Find(MeshComp))
	{
		if (Previous->Actor.IsValid())
		{
			Previous->Actor->Release();
		}
	}
	const FVector Core = MeshComp->DoesSocketExist(SocketName) ? MeshComp->GetSocketLocation(SocketName) : MeshComp->GetComponentLocation();
	AknightMonsterChargeGather* const Actor = World->SpawnActorDeferred<AknightMonsterChargeGather>(AknightMonsterChargeGather::StaticClass(), FTransform(Core),
		MeshComp->GetOwner(), nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Actor)
	{
		return;
	}
	Actor->Initialize(MeshComp, SocketName, Settings);
	Actor->FinishSpawning(FTransform(Core));
	FActive& Active = Actives.Add(MeshComp);
	Active.Actor = Actor;
	Active.Duration = TotalDuration;
	Active.Elapsed = 0.f;
}

void UknightAnimNotifyState_ChargeGather::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	FActive* const Active = Actives.Find(MeshComp);
	if (!Active || !Active->Actor.IsValid())
	{
		return;
	}
	Active->Elapsed += FrameDeltaTime;
	float Progress = Active->Elapsed / FMath::Max(Active->Duration, 0.01f);
	// 몽타주면 재생 위치로 잰다.
	const FAnimNotifyEvent* const Event = EventReference.GetNotify();
	UAnimMontage* const Montage = Cast<UAnimMontage>(Animation);
	UAnimInstance* const AnimInstance = MeshComp->GetAnimInstance();
	if (Event && Montage && AnimInstance && AnimInstance->Montage_IsPlaying(Montage))
	{
		Progress = (AnimInstance->Montage_GetPosition(Montage) - Event->GetTriggerTime()) / FMath::Max(Event->GetDuration(), 0.01f);
	}
	Active->Actor->SetProgress(Progress);
}

void UknightAnimNotifyState_ChargeGather::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	FActive Active;
	if (Actives.RemoveAndCopyValue(MeshComp, Active) && Active.Actor.IsValid())
	{
		Active.Actor->Release();
	}
	for (auto It = Actives.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

FString UknightAnimNotifyState_ChargeGather::GetNotifyName_Implementation() const
{
	return TEXT("Charge Gather");
}
