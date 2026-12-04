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
