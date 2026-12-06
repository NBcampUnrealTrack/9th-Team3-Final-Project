#include "Monster/knightMonsterCrystalSubsystem.h"

#include "Monster/knightMonsterCrystal.h"
#include "knight.h"

void UknightMonsterCrystalSubsystem::Register(AknightMonsterCrystal* Crystal)
{
	if (Crystal)
	{
		Crystals.AddUnique(Crystal);
	}
}

void UknightMonsterCrystalSubsystem::Unregister(AknightMonsterCrystal* Crystal)
{
	Crystals.RemoveAll([Crystal](const TWeakObjectPtr<AknightMonsterCrystal>& Entry) { return !Entry.IsValid() || Entry.Get() == Crystal; });
}

bool UknightMonsterCrystalSubsystem::FindCoveringCrystals(const FVector& From, const FVector& To, TArray<AknightMonsterCrystal*>& OutCrystals) const
{
	OutCrystals.Reset();
	const FVector2D Start(From);
	const FVector2D Segment = FVector2D(To) - Start;
	const double LengthSquared = Segment.SizeSquared();
	if (LengthSquared < 1.0)
	{
		return false;
	}
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals)
	{
		AknightMonsterCrystal* const Crystal = Entry.Get();
		if (!Crystal || !Crystal->IsCover())
		{
			continue;
		}
		const FVector2D Point(Crystal->GetActorLocation());
		// 결정이 공격 중심 뒤나 대상 너머에 있으면 막지 않는다.
		const double T = FVector2D::DotProduct(Point - Start, Segment) / LengthSquared;
		if (T <= 0.0 || T >= 1.0)
		{
			continue;
		}
		if (FVector2D::DistSquared(Point, Start + Segment * T) <= FMath::Square(Crystal->GetCoverRadius()))
		{
			OutCrystals.Add(Crystal);
		}
	}
	return OutCrystals.Num() > 0;
}

AknightMonsterCrystal* UknightMonsterCrystalSubsystem::FindFirstCrystalAlong(const FVector& From, const FVector& Direction, float MaxDistance,
	float HeightMargin, float& OutDistance, FVector& OutNormal) const
{
	const FVector2D Start(From);
	const FVector2D Flat(Direction);
	// 수평 성분이 거의 없으면(바로 위나 아래로 뿜으면) 위에서 본 선이 점이 되어 가릴 결정을 정할 수 없다.
	const double FlatLength = Flat.Size();
	if (FlatLength < 0.05)
	{
		return nullptr;
	}
	const FVector2D Axis = Flat / FlatLength;
	AknightMonsterCrystal* Nearest = nullptr;
	double NearestDistance = MaxDistance;
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals)
	{
		AknightMonsterCrystal* const Crystal = Entry.Get();
		if (!Crystal || !Crystal->IsCover())
		{
			continue;
		}
		const FVector2D Center(Crystal->GetActorLocation());
		const FVector2D ToCenter = Center - Start;
		const double Along = FVector2D::DotProduct(ToCenter, Axis);
		const double SideSquared = ToCenter.SizeSquared() - FMath::Square(Along);
		const double RadiusSquared = FMath::Square(Crystal->GetCoverRadius());
		if (Along <= 0.0 || SideSquared > RadiusSquared)
		{
			continue;
		}
		// 선이 엄폐 원에 들어서는 지점까지의 수평 거리를 실제(기울어진) 선 위의 거리로 바꾼다.
		const double Distance = (Along - FMath::Sqrt(RadiusSquared - SideSquared)) / FlatLength;
		if (Distance <= 0.0 || Distance >= NearestDistance)
		{
			continue;
		}
		const FVector Contact = From + Direction * Distance;
		FVector Origin, Extent;
		Crystal->GetActorBounds(true, Origin, Extent);
		if (Contact.Z > Origin.Z + Extent.Z + HeightMargin)
		{
			continue;
		}
		Nearest = Crystal;
		NearestDistance = Distance;
		OutNormal = FVector((FVector2D(Contact) - Center).GetSafeNormal(), 0.0);
	}
	if (Nearest)
	{
		OutDistance = float(NearestDistance);
	}
	return Nearest;
}

void UknightMonsterCrystalSubsystem::ShowHintOnce(EknightCrystalHint Hint, const FText& Line, const TSoftObjectPtr<USoundBase>& Voice)
{
	if (Line.IsEmpty())
	{
		return;
	}
	bool bAlreadyShown = false;
	ShownHints.Add(Hint, &bAlreadyShown);
	if (!bAlreadyShown)
	{
		UE_LOG(LogknightAI, Log, TEXT("Crystal hint: %s"), *Line.ToString());
		OnHint.Broadcast(Line, Voice);
	}
}
