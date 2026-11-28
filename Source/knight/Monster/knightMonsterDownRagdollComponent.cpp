#include "Monster/knightMonsterDownRagdollComponent.h"

#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "knight.h"

namespace
{
	// 부위 파괴로 숨긴 뼈(잘린 꼬리)의 물리 바디를 없앤다. 피직스 에셋을 바꾸면 바디가 전부 다시 만들어져,
	// HideBoneByName(PBO_Term)으로 없앴던 꼬리 바디가 되살아난다. 보이지 않는 꼬리가 래그돌로 바닥에 끼어
	// 남은 몸을 이리저리 흔들고, 일어난 뒤에도 안 보이는 꼬리에 칼이 맞았다.
	void TermHiddenBoneBodies(USkeletalMeshComponent& Mesh)
	{
		TArray<FName, TInlineAllocator<4>> HiddenBones;
		for (const FBodyInstance* const Body : Mesh.Bodies)
		{
			const UBodySetup* const Setup = Body ? Body->GetBodySetup() : nullptr;
			if (Setup && Mesh.IsBoneHiddenByName(Setup->BoneName))
			{
				HiddenBones.Add(Setup->BoneName);
			}
		}
		for (const FName Bone : HiddenBones)
		{
			Mesh.TermBodiesBelow(Bone);
		}
	}
}

UknightMonsterDownRagdollComponent::UknightMonsterDownRagdollComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// 애니메이션이 이번 프레임 커브를 만든 뒤에 읽는다.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UknightMonsterDownRagdollComponent::Initialize()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition || !Definition->DownRagdoll.PhysicsAsset || Definition->DownRagdoll.RootBones.IsEmpty() || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Settings = Definition->DownRagdoll;
	SetComponentTickEnabled(true);
}

void UknightMonsterDownRagdollComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	const UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const float Alpha = Anim ? FMath::Clamp(Anim->GetCurveValue(Settings.CurveName), 0.f, 1.f) : 0.f;
	if (!bActive)
	{
		if (Alpha > KINDA_SMALL_NUMBER)
		{
			StartRagdoll(*Mesh);
		}
		else
		{
			return;
		}
	}
	else if (Alpha <= KINDA_SMALL_NUMBER)
	{
		StopRagdoll(*Mesh);
		return;
	}
	for (const FName Root : Settings.RootBones)
	{
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(Root, Alpha, false, true);
	}
}

void UknightMonsterDownRagdollComponent::StartRagdoll(USkeletalMeshComponent& Mesh)
{
	bActive = true;
	OriginalPhysicsAsset = Mesh.GetPhysicsAsset();
	OriginalCollision = Mesh.GetCollisionEnabled();
	if (Settings.PhysicsAsset != OriginalPhysicsAsset)
	{
		Mesh.SetPhysicsAsset(Settings.PhysicsAsset);
	}
	// 무기 판정용으로 쿼리만 켜 둔 메시에 물리 충돌을 켜야 바디가 시뮬레이션되고 바닥에 닿는다(Pawn은 계속 무시).
	Mesh.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// 자기 몸(PhysicsBody)과는 부딪히지 않게 한다. 쓰러지는 몸통 바디가 날개 바디를 밀어 올려 날개가 위로 솟았다.
	// 오브젝트 타입으로 찾는 무기 판정은 응답과 상관없어 그대로 맞는다.
	OriginalPhysicsBodyResponse = Mesh.GetCollisionResponseToChannel(ECC_PhysicsBody);
	Mesh.SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
	// 피직스 에셋·충돌을 바꾸면 잘린 꼬리 바디가 되살아나므로 다시 없앤다.
	TermHiddenBoneBodies(Mesh);
	ApplyJointSettings(Mesh);
	for (const FName Root : Settings.RootBones)
	{
		Mesh.SetAllBodiesBelowSimulatePhysics(Root, true, true);
		Mesh.SetAllBodiesBelowPhysicsBlendWeight(Root, 0.f, false, true);
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: down ragdoll on (%s)."), *GetNameSafe(GetOwner()), *GetNameSafe(Settings.PhysicsAsset));
}

void UknightMonsterDownRagdollComponent::ApplyJointSettings(USkeletalMeshComponent& Mesh)
{
	// 이 인스턴스 값만 바꾼다. 끌 때 원래 피직스 에셋으로 되돌리면 관절·바디가 다시 만들어져 원래대로 돌아간다.
	bool bAnyDrive = false;
	for (FConstraintInstance* const Constraint : Mesh.Constraints)
	{
		const FName Child = Constraint ? Constraint->ConstraintBone1 : NAME_None;
		const FknightMonsterDownRagdollJoint* const Joint = Child.IsNone() ? nullptr
			: Settings.Joints.FindByPredicate([Child](const FknightMonsterDownRagdollJoint& Entry) { return Entry.Bones.Contains(Child); });
		if (!Joint)
		{
			continue;
		}
		if (Joint->SwingLimitDegrees > 0.f)
		{
			Constraint->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Limited, Joint->SwingLimitDegrees);
			Constraint->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Limited, Joint->SwingLimitDegrees);
		}
		if (Joint->TwistLimitDegrees > 0.f)
		{
			Constraint->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Limited, Joint->TwistLimitDegrees);
		}
		if (Joint->DriveStrength > 0.f)
		{
			// 애니메이션 자세(bUpdateJointsFromAnimation이 매 프레임 넣는 목표) 쪽으로 당긴다. 가속도 기준이라 크기·질량과 무관하다.
			Constraint->SetAngularDriveMode(EAngularDriveMode::SLERP);
			Constraint->SetOrientationDriveSLERP(true);
			Constraint->SetAngularVelocityDriveSLERP(false);
			Constraint->SetAngularDriveParams(Joint->DriveStrength, Joint->DriveDamping, 0.f);
			Constraint->SetAngularDriveAccelerationMode(true);
			bAnyDrive = true;
		}
		if (Joint->AngularDamping >= 0.f)
		{
			if (FBodyInstance* const Body = Mesh.GetBodyInstance(Child))
			{
				Body->AngularDamping = Joint->AngularDamping;
				Body->UpdateDampingProperties();
			}
		}
	}
	OriginalUpdateJointsFromAnimation = Mesh.bUpdateJointsFromAnimation;
	if (bAnyDrive)
	{
		Mesh.bUpdateJointsFromAnimation = true;
	}
}

void UknightMonsterDownRagdollComponent::StopRagdoll(USkeletalMeshComponent& Mesh)
{
	bActive = false;
	Mesh.bUpdateJointsFromAnimation = OriginalUpdateJointsFromAnimation;
	for (const FName Root : Settings.RootBones)
	{
		Mesh.SetAllBodiesBelowSimulatePhysics(Root, false, true);
		Mesh.SetAllBodiesBelowPhysicsBlendWeight(Root, 0.f, false, true);
	}
	Mesh.SetCollisionEnabled(OriginalCollision);
	Mesh.SetCollisionResponseToChannel(ECC_PhysicsBody, OriginalPhysicsBodyResponse);
	if (OriginalPhysicsAsset && Mesh.GetPhysicsAsset() != OriginalPhysicsAsset)
	{
		Mesh.SetPhysicsAsset(OriginalPhysicsAsset);
	}
	TermHiddenBoneBodies(Mesh);
	OriginalPhysicsAsset = nullptr;
	UE_LOG(LogknightAI, Verbose, TEXT("%s: down ragdoll off."), *GetNameSafe(GetOwner()));
}

void UknightMonsterDownRagdollComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	if (bActive && Character && Character->GetMesh())
	{
		StopRagdoll(*Character->GetMesh());
	}
	Super::EndPlay(EndPlayReason);
}
