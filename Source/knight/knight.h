// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

/**
 * Config/DefaultEngine.ini의 커스텀 오브젝트 채널. 번호를 바꾸면 ini도 같이 바꾼다.
 * MonsterWall: 몬스터 캡슐만 막는 벽(흑관 바위 둘레 구). 기본 반응이 Ignore라 플레이어·카메라·투사체·트레이스는 통과하고,
 * 몬스터 캡슐만 BeginPlay에서 Block으로 바꾼다.
 */
#define ECC_knightMonsterWall ECC_GameTraceChannel1

/** Main log category used across the project */
DECLARE_LOG_CATEGORY_EXTERN(Logknight, Log, All);

/** Domain log categories. Filter one system with `Log LogknightCombat Verbose`. */
DECLARE_LOG_CATEGORY_EXTERN(LogknightAbility, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogknightCombat, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogknightAI, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogknightCamera, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogknightData, Log, All);
