#include "Combat/knightParryTellSubsystem.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Components/CapsuleComponent.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Sound/SoundBase.h"
#include "knight.h"

namespace knightParryTell
{
	static const FName IntensityParam(TEXT("Intensity"));
	static const FName ColorParam(TEXT("Color"));
	static const FName PushParam(TEXT("Push"));
	static const FName RadiusParam(TEXT("Radius"));
	static const FName HeatPosParams[] = {TEXT("HeatPos0"), TEXT("HeatPos1"), TEXT("HeatPos2")};
	/** 발열 오버레이에서 쓰지 않는 자리는 아주 먼 곳에 둬서 어느 피부에도 닿지 않게 한다. */
	static const FLinearColor UnusedHeatPos(0.f, 0.f, -1.0e7f, 0.f);
}

void UknightParryTellSubsystem::Start(UknightGameplayAbility_MonsterAttack& Ability)
{
	for (FEntry& Entry : Entries)
	{
		if (Entry.Ability.Get() == &Ability)
		{
			Entry.bStopping = false;
			return;
		}
	}
	AActor* const Owner = Ability.GetAvatarActorFromActorInfo();
	if (!Owner)
	{
		return;
	}
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Owner); Monster && !Monster->ShouldShowParryTell())
	{
		return;
	}
	const UknightParryTellConfig* const Config = GetDefault<UknightParryTellConfig>();
	FEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.Ability = &Ability;
	Entry.Owner = Owner;
	// 큰 몬스터일수록 부위도 커서, 캡슐 반지름 비율로 빛 반경과 빛 무리를 키운다.
	const ACharacter* const Character = Cast<ACharacter>(Owner);
	const float Radius = Character && Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleRadius() : Config->ReferenceCapsuleRadius;
	Entry.Scale = FMath::Clamp(Radius / FMath::Max(Config->ReferenceCapsuleRadius, 1.f), 0.5f, 3.f);
}

void UknightParryTellSubsystem::Stop(const UknightGameplayAbility_MonsterAttack& Ability)
{
	for (FEntry& Entry : Entries)
	{
		if (Entry.Ability.Get() == &Ability)
		{
			Entry.bStopping = true;
		}
	}
}

int32 UknightParryTellSubsystem::GetLitPartCount() const
{
	int32 Count = 0;
	for (const FEntry& Entry : Entries)
	{
		if (Entry.Level > 0.f)
		{
			Count += Entry.Parts.Num();
		}
	}
	return Count;
}

float UknightParryTellSubsystem::GetLevel(const UknightParryTellConfig& Config, float SecondsToHit, float Time)
{
	const float Lead = FMath::Max(Config.LeadTime, Config.WindowTime + KINDA_SMALL_NUMBER);
	if (SecondsToHit <= 0.f || SecondsToHit > Lead)
	{
		return 0.f;
	}
	if (SecondsToHit > Config.WindowTime)
	{
		// 처음엔 희미하게, 판정 시간에 가까울수록 빨리 달아오른다.
		const float Ramp = (Lead - SecondsToHit) / (Lead - Config.WindowTime);
		return Config.RampPeak * FMath::Pow(Ramp, 1.5f);
	}
	// 판정 시간에 들어서는 순간 한 번 번쩍이고, 타격까지 빠르게 깜빡인다.
	const float SinceWindow = Config.WindowTime - SecondsToHit;
	const float Flash = 1.f + Config.FlashBoost * FMath::Exp(-SinceWindow * 18.f);
	const float Flicker = 1.f - Config.FlickerDepth * 0.5f * (1.f - FMath::Cos(UE_TWO_PI * Config.FlickerRate * Time));
	return Flash * Flicker;
}

void UknightParryTellSubsystem::Tick(float DeltaTime)
{
	const UknightParryTellConfig* const Config = GetDefault<UknightParryTellConfig>();
	const UWorld* const World = GetWorld();
	const float Time = World ? World->GetTimeSeconds() : 0.f;
	for (int32 Index = Entries.Num() - 1; Index >= 0; --Index)
	{
		FEntry& Entry = Entries[Index];
		UknightGameplayAbility_MonsterAttack* const Ability = Entry.Ability.Get();
		FknightParryTellTarget Target;
		const bool bLive = Config->bEnabled && !Entry.bStopping && Ability && Entry.Owner.IsValid()
			&& Ability->IsParryTellAllowed() && Ability->GetParryTell(Target)
			&& Target.SecondsToHit > 0.f && Target.SecondsToHit <= FMath::Max(Config->LeadTime, Config->WindowTime);
		Entry.Flare = FMath::Max(0.f, Entry.Flare - DeltaTime / Config->FlareTime);
		if (bLive)
		{
			SyncParts(Entry, Target, *Config);
			Entry.Level = GetLevel(*Config, Target.SecondsToHit, Time);
			if (Target.SecondsToHit > Config->WindowTime)
			{
				Entry.bWindowEntered = false;
			}
			else if (!Entry.bWindowEntered)
			{
				// 판정 시간에 들어서는 순간 가로 줄기를 한 번 번쩍이고 "칭" 소리를 낸다. 타격마다 한 번.
				Entry.bWindowEntered = true;
				Entry.Flare = 1.f;
				const USceneComponent* const Mesh = Entry.Parts.Num() > 0 ? Entry.Parts[0].Mesh.Get() : nullptr;
				USoundBase* const Sound = Config->WindowSound.LoadSynchronous();
				if (Sound && Mesh)
				{
					UGameplayStatics::PlaySoundAtLocation(this, Sound, Mesh->GetSocketLocation(Entry.Parts[0].Socket));
				}
			}
		}
		else
		{
			Entry.Level = FMath::Max(0.f, Entry.Level - DeltaTime * (1.f + Config->FlashBoost) / Config->FadeOutTime);
		}
		ApplyLevel(Entry, *Config);

		if (!Entry.Owner.IsValid() || (Entry.Level <= 0.f && (Entry.bStopping || !Ability)))
		{
			ReleaseEntry(Entry);
			Entries.RemoveAt(Index);
		}
	}
}

void UknightParryTellSubsystem::SyncParts(FEntry& Entry, const FknightParryTellTarget& Target, const UknightParryTellConfig& Config)
{
	bool bSame = Entry.SourceParts.Num() == Target.Parts.Num();
	for (int32 Index = 0; bSame && Index < Target.Parts.Num(); ++Index)
	{
		bSame = Entry.SourceParts[Index].Key.Get() == Target.Parts[Index].Mesh && Entry.SourceParts[Index].Value == Target.Parts[Index].Socket;
	}
	if (bSame)
	{
		return;
	}
	for (FPart& Part : Entry.Parts)
	{
		DestroyPart(Part);
	}
	Entry.Parts.Reset();
	Entry.SourceParts.Reset();
	for (const FknightParryTellPart& Source : Target.Parts)
	{
		Entry.SourceParts.Emplace(Source.Mesh, Source.Socket);
	}

	AActor* const Owner = Entry.Owner.Get();
	UMaterialInterface* const GlowMaterial = Config.GlowMaterial.LoadSynchronous();
	UMaterialInterface* const FlareMaterial = Config.FlareMaterial.LoadSynchronous();
	const float MergeDistance = Config.MergeDistance * Entry.Scale;
	TArray<FVector, TInlineAllocator<4>> Kept;
	FString Sockets;
	for (const FknightParryTellPart& Source : Target.Parts)
	{
		if (!Owner || !Source.Mesh)
		{
			continue;
		}
		// 머리·목·가슴처럼 붙어 있는 부위는 앞의 것 하나만 남긴다.
		const FVector Location = Source.Mesh->GetSocketLocation(Source.Socket);
		if (Kept.ContainsByPredicate([&](const FVector& Other) { return FVector::Dist(Other, Location) < MergeDistance; }))
		{
			continue;
		}
		Kept.Add(Location);
		Sockets += (Sockets.IsEmpty() ? TEXT("") : TEXT(", ")) + Source.Socket.ToString();

		FPart& Part = Entry.Parts.AddDefaulted_GetRef();
		Part.Mesh = Source.Mesh;
		Part.Socket = Source.Socket;

		UPointLightComponent* const Light = NewObject<UPointLightComponent>(Owner, NAME_None, RF_Transient);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(false);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetLightColor(Config.Color);
		Light->SetAttenuationRadius(Config.LightRadius * Entry.Scale);
		Light->SetIntensity(0.f);
		Light->SetupAttachment(Source.Mesh, Source.Socket);
		// 몸 스케일(철산 2.2배 등)을 받지 않고 cm 그대로 쓴다.
		Light->SetUsingAbsoluteScale(true);
		Light->RegisterComponent();
		Part.Light = Light;

		if (GlowMaterial || FlareMaterial)
		{
			UMaterialBillboardComponent* const Glow = NewObject<UMaterialBillboardComponent>(Owner, NAME_None, RF_Transient);
			const float Size = Config.GlowSize * Entry.Scale;
			auto MakeMaterial = [&](UMaterialInterface* Base)
			{
				UMaterialInstanceDynamic* const Material = UMaterialInstanceDynamic::Create(Base, Glow);
				Material->SetVectorParameterValue(knightParryTell::ColorParam, Config.Color);
				Material->SetScalarParameterValue(knightParryTell::IntensityParam, 0.f);
				Material->SetScalarParameterValue(knightParryTell::PushParam, Size * Config.PushRatio);
				return Material;
			};
			if (GlowMaterial)
			{
				UMaterialInstanceDynamic* const Material = MakeMaterial(GlowMaterial);
				Glow->AddElement(Material, nullptr, false, Size, Size, nullptr);
				Part.GlowMaterial = Material;
			}
			if (FlareMaterial)
			{
				UMaterialInstanceDynamic* const Material = MakeMaterial(FlareMaterial);
				// 빌보드의 X 크기가 화면 세로로 놓여서, 가로 줄기는 X에 두께를, Y에 길이를 준다.
				Glow->AddElement(Material, nullptr, false, Config.FlareThickness * Entry.Scale, Config.FlareLength * Entry.Scale, nullptr);
				Part.FlareMaterial = Material;
			}
			Glow->SetupAttachment(Source.Mesh, Source.Socket);
			Glow->SetUsingAbsoluteScale(true);
			Glow->SetCastShadow(false);
			Glow->RegisterComponent();
			Part.Glow = Glow;
		}
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s parry tell on %s (%d of %d parts, scale %.2f), %.2f s before the hit."), *GetNameSafe(Owner),
		*GetNameSafe(Entry.Ability.Get()), *Sockets, Entry.Parts.Num(), Target.Parts.Num(), Entry.Scale, Target.SecondsToHit);
}

void UknightParryTellSubsystem::ApplyLevel(FEntry& Entry, const UknightParryTellConfig& Config) const
{
	const bool bVisible = Entry.Level > 0.f;
	for (FPart& Part : Entry.Parts)
	{
		if (UPointLightComponent* const Light = Part.Light.Get())
		{
			Light->SetIntensity(Config.LightIntensity * Entry.Level * Entry.Scale * Entry.Scale);
			Light->SetVisibility(bVisible);
		}
		if (UMaterialInstanceDynamic* const Material = Part.GlowMaterial.Get())
		{
			Material->SetScalarParameterValue(knightParryTell::IntensityParam, Config.GlowIntensity * Entry.Level);
		}
		if (UMaterialInstanceDynamic* const Material = Part.FlareMaterial.Get())
		{
			const float Flare = FMath::Max(Entry.Flare, Entry.bWindowEntered ? Config.FlareHold : 0.f);
			Material->SetScalarParameterValue(knightParryTell::IntensityParam, Config.FlareIntensity * Flare * FMath::Min(Entry.Level, 1.f));
		}
		if (UMaterialBillboardComponent* const Glow = Part.Glow.Get())
		{
			Glow->SetVisibility(bVisible);
		}
	}
	ApplyHeat(Entry, Config);
}

void UknightParryTellSubsystem::ApplyHeat(FEntry& Entry, const UknightParryTellConfig& Config)
{
	UMeshComponent* Mesh = Entry.HeatMesh.Get();
	if (!Mesh && Entry.Parts.Num() > 0)
	{
		Mesh = Cast<UMeshComponent>(Entry.Parts[0].Mesh.Get());
	}
	if (!Mesh)
	{
		return;
	}
	UMaterialInstanceDynamic* Material = Entry.HeatMaterial.Get();
	if (Entry.Level <= 0.f)
	{
		// 꺼져 있을 때는 오버레이를 떼어 몸을 한 번 더 그리는 비용을 없앤다.
		if (Material && Mesh->GetOverlayMaterial() == Material)
		{
			Mesh->SetOverlayMaterial(nullptr);
		}
		return;
	}
	if (!Material)
	{
		UMaterialInterface* const Base = Config.HeatMaterial.LoadSynchronous();
		if (!Base)
		{
			return;
		}
		Material = UMaterialInstanceDynamic::Create(Base, Mesh);
		Material->SetVectorParameterValue(knightParryTell::ColorParam, Config.Color);
		Material->SetScalarParameterValue(knightParryTell::RadiusParam, Config.HeatRadius * Entry.Scale);
		Entry.HeatMaterial = Material;
		Entry.HeatMesh = Mesh;
	}
	if (Mesh->GetOverlayMaterial() != Material)
	{
		// 다른 연출(흑관 결정 핏줄 등)이 이미 오버레이를 쓰고 있으면 덮지 않는다.
		if (Mesh->GetOverlayMaterial())
		{
			return;
		}
		Mesh->SetOverlayMaterial(Material);
	}
	for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(knightParryTell::HeatPosParams); ++Slot)
	{
		const FPart* const Part = Entry.Parts.IsValidIndex(Slot) ? &Entry.Parts[Slot] : nullptr;
		const USceneComponent* const PartMesh = Part ? Part->Mesh.Get() : nullptr;
		Material->SetVectorParameterValue(knightParryTell::HeatPosParams[Slot],
			PartMesh ? FLinearColor(PartMesh->GetSocketLocation(Part->Socket)) : knightParryTell::UnusedHeatPos);
	}
	Material->SetScalarParameterValue(knightParryTell::IntensityParam, Config.HeatIntensity * Entry.Level);
}

void UknightParryTellSubsystem::DestroyPart(FPart& Part)
{
	if (UPointLightComponent* const Light = Part.Light.Get())
	{
		Light->DestroyComponent();
	}
	if (UMaterialBillboardComponent* const Glow = Part.Glow.Get())
	{
		Glow->DestroyComponent();
	}
	Part = FPart();
}

void UknightParryTellSubsystem::ReleaseEntry(FEntry& Entry)
{
	for (FPart& Part : Entry.Parts)
	{
		DestroyPart(Part);
	}
	Entry.Parts.Reset();
	UMeshComponent* const Mesh = Entry.HeatMesh.Get();
	if (Mesh && Entry.HeatMaterial.IsValid() && Mesh->GetOverlayMaterial() == Entry.HeatMaterial.Get())
	{
		Mesh->SetOverlayMaterial(nullptr);
	}
	Entry.HeatMaterial.Reset();
	Entry.HeatMesh.Reset();
}

TStatId UknightParryTellSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UknightParryTellSubsystem, STATGROUP_Tickables);
}

bool UknightParryTellSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UknightParryTellSubsystem::Deinitialize()
{
	for (FEntry& Entry : Entries)
	{
		ReleaseEntry(Entry);
	}
	Entries.Reset();
	Super::Deinitialize();
}
