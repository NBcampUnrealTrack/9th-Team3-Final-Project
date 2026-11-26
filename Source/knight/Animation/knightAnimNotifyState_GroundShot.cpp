#include "Animation/knightAnimNotifyState_GroundShot.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotify_SpawnGroundFX.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

void UknightAnimNotifyState_GroundShot::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UNiagaraSystem* const System = EnragedTemplate && UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(Owner) ? EnragedTemplate.Get() : Template.Get();
	if (!World || !System)
	{
		return;
	}
	// 같은 메시에서 앞 불덩이가 아직 남아 있으면(몽타주를 다시 튼 경우) 먼저 끈다.
	Stop(MeshComp);

	FFlight& Flight = Flights.Add(MeshComp);
	Flight.Start = MeshComp->DoesSocketExist(LaunchSocket) ? MeshComp->GetSocketLocation(LaunchSocket) : MeshComp->GetComponentLocation();
	Flight.Target = Flight.Start + Owner->GetActorForwardVector() * 2000.f;
	// 풀을 쓰지 않는다: 끌 때 남은 꼬리 입자가 마저 사라지고 스스로 없어진다.
	UNiagaraComponent* const FX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Flight.Start, FRotator::ZeroRotator, FVector(Scale),
		false, true, ENCPoolMethod::None);
	UknightCombatLibrary::MuteShowcaseEffectAudio(Owner, FX);
	Flight.Component = FX;
	Place(MeshComp, Animation, EventReference);
}

void UknightAnimNotifyState_GroundShot::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	Place(MeshComp, Animation, EventReference);
}

void UknightAnimNotifyState_GroundShot::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	Stop(MeshComp);
}

void UknightAnimNotifyState_GroundShot::Stop(USkeletalMeshComponent* MeshComp)
{
	FFlight Flight;
	if (!Flights.RemoveAndCopyValue(MeshComp, Flight))
	{
		return;
	}
	if (UNiagaraComponent* const FX = Flight.Component.Get())
	{
		// 착탄 순간 불덩이는 착탄 폭발(Knight Spawn Ground FX)로 바뀐다. 새 입자만 멈추고 꼬리는 마저 사라진다.
		FX->SetWorldLocation(Flight.Target);
		FX->SetAutoDestroy(true);
		FX->Deactivate();
	}
	// 죽은 메시 키가 쌓이지 않게 정리한다.
	for (auto It = Flights.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

FString UknightAnimNotifyState_GroundShot::GetNotifyName_Implementation() const
{
	return Template ? FString::Printf(TEXT("Ground Shot (%s)"), *Template->GetName()) : TEXT("Ground Shot");
}

const UknightAnimNotify_SpawnGroundFX* UknightAnimNotifyState_GroundShot::FindLandingNotify(const UAnimSequenceBase* Animation, float EndTime) const
{
	const UknightAnimNotify_SpawnGroundFX* Best = nullptr;
	float BestTime = TNumericLimits<float>::Max();
	for (const FAnimNotifyEvent& Event : Animation ? Animation->Notifies : TArray<FAnimNotifyEvent>())
	{
		const UknightAnimNotify_SpawnGroundFX* const Ground = Cast<UknightAnimNotify_SpawnGroundFX>(Event.Notify);
		const float Time = Event.GetTriggerTime();
		// 끝 시각과 같은 프레임에 놓인 착탄 노티파이도 잡도록 조금 여유를 둔다.
		if (Ground && Time >= EndTime - 0.05f && Time < BestTime)
		{
			Best = Ground;
			BestTime = Time;
		}
	}
	return Best;
}

float UknightAnimNotifyState_GroundShot::GetProgress(const USkeletalMeshComponent* MeshComp, const UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference) const
{
	const FAnimNotifyEvent* const Event = EventReference.GetNotify();
	const UAnimInstance* const AnimInstance = MeshComp->GetAnimInstance();
	const UAnimMontage* const Montage = Cast<UAnimMontage>(Animation);
	if (!Event || !AnimInstance || !Montage || Event->GetDuration() <= KINDA_SMALL_NUMBER || !AnimInstance->Montage_IsPlaying(Montage))
	{
		return 0.f;
	}
	return FMath::Clamp((AnimInstance->Montage_GetPosition(Montage) - Event->GetTriggerTime()) / Event->GetDuration(), 0.f, 1.f);
}

void UknightAnimNotifyState_GroundShot::Place(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	FFlight* const Flight = Flights.Find(MeshComp);
	UNiagaraComponent* const FX = Flight ? Flight->Component.Get() : nullptr;
	if (!FX)
	{
		return;
	}
	// 착탄점은 매 프레임 다시 구한다. 고개가 돌아가도 마지막 프레임에는 착탄 노티파이가 놓일 자리와 같다.
	const FAnimNotifyEvent* const Event = EventReference.GetNotify();
	if (const UknightAnimNotify_SpawnGroundFX* const Landing = Event ? FindLandingNotify(Animation, Event->GetEndTriggerTime()) : nullptr)
	{
		FVector Point;
		FRotator Facing;
		if (Landing->FindGroundPoint(MeshComp, Point, Facing))
		{
			Flight->Target = Point;
		}
	}
	const float Alpha = GetProgress(MeshComp, Animation, EventReference);
	const FVector Location = FMath::Lerp(Flight->Start, Flight->Target, Alpha) + FVector(0.f, 0.f, ArcHeight * 4.f * Alpha * (1.f - Alpha));
	// 꼬리는 -X로 흐른다. 지금 나는 방향(포물선 접선)을 +X로 맞춘다.
	const FVector Velocity = (Flight->Target - Flight->Start) + FVector(0.f, 0.f, ArcHeight * 4.f * (1.f - 2.f * Alpha));
	FX->SetWorldLocationAndRotation(Location, Velocity.Rotation());
}
