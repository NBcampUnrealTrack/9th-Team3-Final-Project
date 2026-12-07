#include "Animation/knightAnimNotifyState_BreathSpray.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "knight.h"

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
	UpdateBlock(MeshComp);
	UpdateNearFade(MeshComp);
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
	UpdateBlock(MeshComp);
	UpdateNearFade(MeshComp);
}

FTransform UknightAnimNotifyState_BreathSpray::GetSprayTransform(const USkeletalMeshComponent* MeshComp) const
{
	const FTransform Socket = SocketName.IsNone() || !MeshComp->DoesSocketExist(SocketName) ? MeshComp->GetComponentTransform()
		: MeshComp->GetSocketTransform(SocketName);
	return FTransform(RotationOffset, LocationOffset) * Socket;
}

FTransform UknightAnimNotifyState_BreathSpray::GetDamageTransform(const USkeletalMeshComponent* MeshComp) const
{
	if (!bUseDamageOriginOffset)
	{
		return GetSprayTransform(MeshComp);
	}
	const FTransform Socket = SocketName.IsNone() || !MeshComp->DoesSocketExist(SocketName) ? MeshComp->GetComponentTransform()
		: MeshComp->GetSocketTransform(SocketName);
	return FTransform(RotationOffset, DamageOriginOffset) * Socket;
}

float UknightAnimNotifyState_BreathSpray::GetReachExtension(const USkeletalMeshComponent* MeshComp) const
{
	if (!bUseDamageOriginOffset)
	{
		return 0.f;
	}
	const FTransform Spray = GetSprayTransform(MeshComp);
	return FMath::Max(0.f, static_cast<float>(FVector::DotProduct(GetDamageTransform(MeshComp).GetLocation() - Spray.GetLocation(), Spray.GetUnitAxis(EAxis::X))));
}

void UknightAnimNotifyState_BreathSpray::UpdateBlock(USkeletalMeshComponent* MeshComp) const
{
	const TWeakObjectPtr<UNiagaraComponent>* const Found = bSustain && BlockRange > 0.f ? Sustained.Find(MeshComp) : nullptr;
	UNiagaraComponent* const Effect = Found ? Found->Get() : nullptr;
	const UWorld* const World = MeshComp->GetWorld();
	const UknightMonsterCrystalSubsystem* const Crystals = World ? World->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	if (!Effect || !Crystals)
	{
		return;
	}
	// 머리를 돌리며 뿜으므로 매 프레임 다시 잰다. 불이 결정을 뚫고 지나가면 결정 뒤가 안전한지 눈으로 알 수 없다.
	static const FName IsBlockName(TEXT("isBlock"));
	static const FName BlockDistanceName(TEXT("BlockDistance"));
	static const FName InstantBlockDistanceName(TEXT("InstantBlockDistance"));
	static const FName BlockNormalName(TEXT("BlockNormal"));
	static const FName FlowOnName(TEXT("FlowOn"));
	float Distance = 0.f;
	FVector Normal = FVector::ZeroVector;
	const FVector Forward = Effect->GetForwardVector();
	const AknightMonsterCrystal* const Crystal = Crystals->FindFirstCrystalAlong(Effect->GetComponentLocation(), Forward, BlockRange + GetReachExtension(MeshComp),
		UknightMonsterCrystalSubsystem::FlameHeightMargin, Distance, Normal);
	const bool bBlocked = Crystal != nullptr;
	// 이펙트가 흐름 파라미터를 가지면 불을 끊지 않고 결정 양옆으로 갈라 보낸다. 없으면 결정 앞에서 멈추는 기존 막힘을 쓴다.
	const UNiagaraSystem* const System = Effect->GetAsset();
	const bool bFlow = bFlowAroundCover && System
		&& System->GetExposedParameters().FindParameterOffset(FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), FlowOnName)) != nullptr;
	if (bFlow)
	{
		static const FName FlowBaseName(TEXT("FlowBase"));
		static const FName FlowRadiusName(TEXT("FlowRadius"));
		static const FName FlowHeightName(TEXT("FlowHeight"));
		static const FName FlowDirName(TEXT("FlowDir"));
		static const FName FlowSpreadName(TEXT("FlowSpread"));
		static const FName FlowThinName(TEXT("FlowThin"));
		static const FName FlowSkimName(TEXT("FlowSkim"));
		Effect->SetVariableBool(IsBlockName, false);
		Effect->SetVariableFloat(FlowOnName, bBlocked ? 1.f : 0.f);
		if (bBlocked)
		{
			FVector Origin, Extent;
			Crystal->GetActorBounds(true, Origin, Extent);
			const FVector Center = Crystal->GetActorLocation();
			Effect->SetVariableVec3(FlowBaseName, FVector(Center.X, Center.Y, Origin.Z - Extent.Z));
			Effect->SetVariableFloat(FlowRadiusName, Crystal->GetCoverRadius() + FlowMargin);
			// 불이 결정 위로 넘어가면 결정 뒤가 불에 덮여 안전해 보이지 않는다. 옆으로만 돌아가게 높이를 넉넉히 준다.
			Effect->SetVariableFloat(FlowHeightName, 5000.f);
			Effect->SetVariableVec3(FlowDirName, Forward);
			Effect->SetVariableFloat(FlowSpreadName, FlowSpread);
			Effect->SetVariableFloat(FlowThinName, FlowThin);
			Effect->SetVariableFloat(FlowSkimName, bFlowAlongGround ? 1.f : 0.f);
			UE_LOG(LogknightAI, VeryVerbose, TEXT("%s: breath splits around a crystal %.0f cm ahead."), *GetNameSafe(MeshComp->GetOwner()), Distance);
		}
		return;
	}
	Effect->SetVariableBool(IsBlockName, bBlocked);
	if (bBlocked)
	{
		Effect->SetVariableFloat(BlockDistanceName, Distance);
		Effect->SetVariableFloat(InstantBlockDistanceName, Distance);
		Effect->SetVariableVec3(BlockNormalName, Normal);
		UE_LOG(LogknightAI, VeryVerbose, TEXT("%s: breath stops at a crystal %.0f cm ahead."), *GetNameSafe(MeshComp->GetOwner()), Distance);
	}
}

void UknightAnimNotifyState_BreathSpray::UpdateNearFade(USkeletalMeshComponent* MeshComp) const
{
	const TWeakObjectPtr<UNiagaraComponent>* const Found = bSustain && NearFadeStart > 0.f ? Sustained.Find(MeshComp) : nullptr;
	UNiagaraComponent* const Effect = Found ? Found->Get() : nullptr;
	const APlayerCameraManager* const Camera = Effect ? UGameplayStatics::GetPlayerCameraManager(MeshComp, 0) : nullptr;
	const UNiagaraSystem* const System = Effect ? Effect->GetAsset() : nullptr;
	static const FName NearStartName(TEXT("NearStart"));
	if (!Camera || !System
		|| System->GetExposedParameters().FindParameterOffset(FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), NearStartName)) == nullptr)
	{
		return;
	}
	// 카메라가 움직이므로 매 프레임 다시 넘긴다. 브레스가 끝난 뒤 남은 불은 마지막 위치 기준으로 걷힌 채 사라진다.
	static const FName ViewPosName(TEXT("ViewPos"));
	static const FName NearLengthName(TEXT("NearLength"));
	Effect->SetVariableVec3(ViewPosName, Camera->GetCameraLocation());
	Effect->SetVariableFloat(NearStartName, NearFadeStart);
	Effect->SetVariableFloat(NearLengthName, NearFadeLength);
}

void UknightAnimNotifyState_BreathSpray::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	Countdown.Remove(MeshComp);
	EnragedAtStart.Remove(MeshComp);
	TWeakObjectPtr<UNiagaraComponent> Effect;
	if (Sustained.RemoveAndCopyValue(MeshComp, Effect) && Effect.IsValid())
	{
		// 끄기만 하면 새 불은 멈추고 이미 뿜은 불은 끝까지 날아간 뒤 컴포넌트가 스스로 지워진다.
		Effect->Deactivate();
	}
	for (auto It = Sustained.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	// 정리: 사라진 메시 항목도 지운다.
	for (auto It = Countdown.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UknightAnimNotifyState_BreathSpray::SpawnBurst(USkeletalMeshComponent* MeshComp)
{
	const bool* const bEnraged = EnragedAtStart.Find(MeshComp);
	UNiagaraSystem* const System = EnragedTemplate && bEnraged && *bEnraged ? EnragedTemplate.Get() : Template.Get();
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!System || !World)
	{
		return;
	}
	// 피해·조준은 따로 둔 원점에서 잰다. 불 시작점을 입 안으로 옮겨도 사거리는 그대로다.
	FTransform World_ = GetDamageTransform(MeshComp);
	if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(MeshComp->GetOwner()))
	{
		if (auto* Attack = Cast<UknightGameplayAbility_MonsterAreaAttack>(ASC->GetAnimatingAbility()))
		{
			Attack->OnBreathBurst(MeshComp, World_);
		}
	}
	if (bSustain)
	{
		// 불은 피해 조준(위에서 바뀐 World_)을 따르지 않고 입 소켓에 붙어 머리 방향 그대로 뿜는다.
		// 조준을 따르면 플레이어 위치에 따라 불의 시작점과 각도가 입과 어긋난다.
		TWeakObjectPtr<UNiagaraComponent>& Effect = Sustained.FindOrAdd(MeshComp);
		if (!Effect.IsValid())
		{
			const FName Socket = SocketName.IsNone() || !MeshComp->DoesSocketExist(SocketName) ? NAME_None : SocketName;
			// 풀을 쓰지 않는다: 끈 뒤 불이 다 사라질 때까지 남아 있어야 하고, 다 사라지면 스스로 지워진다.
			Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(System, MeshComp, Socket, LocationOffset, RotationOffset,
				EAttachLocation::KeepRelativeOffset, true, true, ENCPoolMethod::None);
			UknightCombatLibrary::MuteShowcaseEffectAudio(MeshComp->GetOwner(), Effect.Get());
			// 불 시작점이 피해 원점보다 뒤에 있으면 그만큼 불을 늘려 피해와 같은 곳에서 끝나게 한다.
			// 실측: 이 이펙트는 Distance를 1 cm 늘리면 불 끝이 약 0.5 cm 나간다. 그래서 차이의 두 배를 더한다.
			constexpr float DistancePerReach = 2.f;
			const float Extension = GetReachExtension(MeshComp) * DistancePerReach;
			if (Effect.IsValid() && Extension > 0.f)
			{
				static const FName DistanceName(TEXT("Distance"));
				const FNiagaraVariable DistanceVar(FNiagaraTypeDefinition::GetFloatDef(), DistanceName);
				if (System->GetExposedParameters().FindParameterOffset(DistanceVar))
				{
					Effect->SetVariableFloat(DistanceName, System->GetExposedParameters().GetParameterValue<float>(DistanceVar) + Extension);
				}
			}
		}
		return;
	}
	UknightCombatLibrary::MuteShowcaseEffectAudio(MeshComp->GetOwner(), UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, World_.GetLocation(),
		World_.Rotator(), MeshComp->GetComponentScale(), true, true, ENCPoolMethod::AutoRelease));
}

FString UknightAnimNotifyState_BreathSpray::GetNotifyName_Implementation() const
{
	return Template ? FString::Printf(TEXT("Breath Spray (%s)"), *Template->GetName()) : TEXT("Breath Spray");
}
