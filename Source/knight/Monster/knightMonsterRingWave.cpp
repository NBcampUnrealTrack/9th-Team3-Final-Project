#include "Monster/knightMonsterRingWave.h"

#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace knightRingWave
{
	constexpr int32 Segments = 96;
	// 앞선 벽 뒤로 낮고 옅은 잔물결 두 겹이 따라온다(공명 음파 벽과 같은 모양).
	constexpr float RippleOffsets[] = {0.f, 140.f, 280.f};
	constexpr float RippleHeights[] = {1.f, .62f, .38f};
	constexpr float RippleAlphas[] = {1.f, .42f, .2f};
}

AknightMonsterRingWave::AknightMonsterRingWave()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	RootComponent = Mesh;
}

AknightMonsterRingWave* AknightMonsterRingWave::Spawn(UWorld& World, const FVector& Ground, const FknightRingWaveSettings& InSettings, float Radius)
{
	if (!InSettings.IsSet() || Radius <= 0.f || World.GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AknightMonsterRingWave* const Wave = World.SpawnActor<AknightMonsterRingWave>(Ground + FVector(0.f, 0.f, 5.f), FRotator::ZeroRotator, Params);
	if (Wave)
	{
		Wave->Settings = InSettings;
		Wave->TargetRadius = Radius;
		Wave->Mesh->SetMaterial(0, InSettings.Material.LoadSynchronous());
		Wave->UpdateMesh(true);
	}
	return Wave;
}

void AknightMonsterRingWave::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (Age >= Settings.ExpandTime + Settings.FadeTime)
	{
		Destroy();
		return;
	}
	UpdateMesh(false);
}

void AknightMonsterRingWave::UpdateMesh(bool bCreate)
{
	using namespace knightRingWave;
	// 빠르게 나가다 판정 반경에서 멈추고, 그 자리에서 낮아지며 사라진다.
	const float Expand = FMath::Clamp(Age / Settings.ExpandTime, 0.f, 1.f);
	const float Front = TargetRadius * (1.f - FMath::Square(1.f - Expand));
	const float Fade = 1.f - FMath::Clamp((Age - Settings.ExpandTime) / Settings.FadeTime, 0.f, 1.f);
	const float FadeIn = FMath::Clamp(Front / 150.f, 0.f, 1.f);
	const FLinearColor Trail = Settings.Color * .75f;

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UV;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	const int32 Count = UE_ARRAY_COUNT(RippleOffsets) * (Segments + 1) * 2;
	Vertices.Reserve(Count);
	Normals.Reserve(Count);
	UV.Reserve(Count);
	Colors.Reserve(Count);
	Tangents.Reserve(Count);
	for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(RippleOffsets); ++Layer)
	{
		const float Radius = FMath::Max(Front - RippleOffsets[Layer], 1.f);
		const float Alpha = Front > RippleOffsets[Layer] ? RippleAlphas[Layer] * Fade * FadeIn : 0.f;
		const float Top = Settings.Height * RippleHeights[Layer] * FMath::Lerp(.4f, 1.f, Fade);
		const FLinearColor Color = Layer == 0 ? Settings.Color : Trail;
		const int32 First = Vertices.Num();
		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const float Angle = 2.f * PI * Segment / Segments;
			const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			for (int32 Row = 0; Row < 2; ++Row)
			{
				Vertices.Add(Out * Radius + FVector(0.f, 0.f, Row * Top));
				Normals.Add(Out);
				UV.Add(FVector2D(float(Segment) / Segments, Row));
				Colors.Add(FLinearColor(Color.R, Color.G, Color.B, Alpha));
				Tangents.Add(FProcMeshTangent(FVector(-Out.Y, Out.X, 0.f), false));
			}
			if (bCreate && Segment < Segments)
			{
				const int32 A = First + Segment * 2;
				Triangles.Append({A, A + 1, A + 2, A + 1, A + 3, A + 2});
			}
		}
	}
	if (bCreate)
	{
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UV, Colors, Tangents, false);
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(0, Vertices, Normals, UV, Colors, Tangents);
	}
}
