#include "Raid/knightRaidDefinition.h"

#include "knightItemDefinition.h"
#include "Monster/knightMonsterDefinition.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FknightRaidFinishSettings::FknightRaidFinishSettings()
{
	// 앞 아래에서 올려다본 얼굴 → 옆에서 넓게 → 뒤 위에서 내려다본 전체.
	FknightRaidFinishShot Low;
	Low.Yaw = 30.f;
	Low.Pitch = -4.f;
	Low.Distance = 1.1f;
	Low.FieldOfView = 42.f;
	Low.DriftYaw = 12.f;
	Low.FocusHeight = 0.25f;
	FknightRaidFinishShot Side;
	Side.Yaw = 100.f;
	Side.Pitch = 12.f;
	Side.Distance = 1.6f;
	Side.FieldOfView = 55.f;
	Side.DriftYaw = -14.f;
	FknightRaidFinishShot High;
	High.Yaw = 205.f;
	High.Pitch = 32.f;
	High.Distance = 1.9f;
	High.FieldOfView = 50.f;
	High.DriftYaw = 16.f;
	High.DriftIn = 0.12f;
	Shots = { Low, Side, High };

	SlowPostProcess.bOverride_ColorSaturation = true;
	SlowPostProcess.ColorSaturation = FVector4(0.55f, 0.55f, 0.55f, 1.f);
	SlowPostProcess.bOverride_ColorContrast = true;
	SlowPostProcess.ColorContrast = FVector4(1.12f, 1.12f, 1.12f, 1.f);
	SlowPostProcess.bOverride_VignetteIntensity = true;
	SlowPostProcess.VignetteIntensity = 0.75f;
	SlowPostProcess.bOverride_SceneFringeIntensity = true;
	SlowPostProcess.SceneFringeIntensity = 2.5f;
	SlowPostProcess.bOverride_FilmGrainIntensity = true;
	SlowPostProcess.FilmGrainIntensity = 0.2f;
}

void UknightRaidDefinition::RollRewards(const FGameplayTagContainer& BrokenParts, TArray<FknightItemStack>& OutRewards) const
{
	OutRewards.Reset();
	for (const FknightRaidReward& Reward : Rewards)
	{
		if (!Reward.Item)
		{
			continue;
		}
		if (Reward.RequiredBrokenPart.IsValid() && !BrokenParts.HasTagExact(Reward.RequiredBrokenPart))
		{
			continue;
		}
		if (FMath::FRand() > Reward.Chance)
		{
			continue;
		}
		const int32 Count = FMath::RandRange(Reward.MinCount, FMath::Max(Reward.MinCount, Reward.MaxCount));
		if (FknightItemStack* const Existing = OutRewards.FindByPredicate([&Reward](const FknightItemStack& Stack) { return Stack.Item == Reward.Item; }))
		{
			Existing->Count += Count;
		}
		else
		{
			OutRewards.Emplace(Reward.Item, Count);
		}
	}
}

#if WITH_EDITOR
#define LOCTEXT_NAMESPACE "knightRaidDefinition"

bool ValidateknightRaidReward(const FknightRaidReward& Reward, const FString& Where, FDataValidationContext& Context)
{
	bool bValid = true;
	if (!Reward.Item)
	{
		Context.AddError(FText::Format(LOCTEXT("RewardNoItem", "{0}: 보상 아이템이 비어 있습니다."), FText::FromString(Where)));
		bValid = false;
	}
	if (Reward.MinCount > Reward.MaxCount)
	{
		Context.AddError(FText::Format(LOCTEXT("RewardCount", "{0}: MinCount({1})가 MaxCount({2})보다 큽니다."),
			FText::FromString(Where), Reward.MinCount, Reward.MaxCount));
		bValid = false;
	}
	return bValid;
}

EDataValidationResult UknightRaidDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);
	for (int32 Index = 0; Index < Rewards.Num(); ++Index)
	{
		if (!ValidateknightRaidReward(Rewards[Index], FString::Printf(TEXT("Rewards[%d]"), Index), Context))
		{
			Result = EDataValidationResult::Invalid;
		}
	}
	// 대상 몬스터를 요구하는데 비어 있으면 맵 시험 모드로만 열린다. 일부러 둔 미완성 맵일 수 있어 경고로만 알린다.
	if (IsWaitingForTargetMonster())
	{
		Context.AddWarning(LOCTEXT("WaitingTarget", "bRequireTargetMonster가 켜져 있지만 TargetMonster가 비어 있어 맵 시험 모드로만 열립니다."));
	}
	if (FinishPresentation.bEnabled && FinishPresentation.MinSlowDilation > FinishPresentation.MaxSlowDilation)
	{
		Context.AddError(LOCTEXT("FinishDilation", "FinishPresentation: MinSlowDilation이 MaxSlowDilation보다 큽니다."));
		Result = EDataValidationResult::Invalid;
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE
#endif
