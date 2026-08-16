#pragma once

#include "CoreMinimal.h"
#include "GameState/TCG_BattlePresentationTypes.h"
#include "UObject/Object.h"
#include "TCG_BattleResolver.generated.h"

class ATCG_GameState;

UCLASS()
class TCGPROJECT_API UTCG_BattleResolver : public UObject
{
	GENERATED_BODY()

public:
	static bool BuildBattleDeclaration(const ATCG_GameState* GameState, int32 FieldIndex, FTCGBattlePresentationEvent& OutEvent);
	static bool BuildBattleDeclaration(
		const ATCG_GameState* GameState,
		const FGuid& AttackerCardInstanceId,
		const FGuid& DefenderCardInstanceId,
		FTCGBattlePresentationEvent& OutEvent);
	static bool ResolveBattleDeclaration(ATCG_GameState* GameState, const FTCGBattlePresentationEvent& Event);
	static bool ResolveBattleBetweenZones(ATCG_GameState* GameState, FName Player0ZoneId, FName Player1ZoneId);
	static bool ResolveBattlePhase(ATCG_GameState* GameState);
};
