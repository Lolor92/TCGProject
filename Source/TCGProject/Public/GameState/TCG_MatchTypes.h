#pragma once

#include "CoreMinimal.h"
#include "TCG_MatchTypes.generated.h"

UENUM(BlueprintType)
enum class ETCGMatchPhase : uint8
{
	WaitingForPlayers UMETA(DisplayName = "Waiting For Players"),
	RoundStart UMETA(DisplayName = "Draw Phase"),
	Placement UMETA(DisplayName = "Placement"),
	Battle UMETA(DisplayName = "Battle"),
	RoundEnd UMETA(DisplayName = "Round End"),
	GameOver UMETA(DisplayName = "Game Over")
};

UENUM(BlueprintType)
enum class ETCGMatchResult : uint8
{
	None UMETA(DisplayName = "None"),
	Player0Wins UMETA(DisplayName = "Player 0 Wins"),
	Player1Wins UMETA(DisplayName = "Player 1 Wins"),
	Draw UMETA(DisplayName = "Draw")
};

/**
 * One player's public card-play resource. At the start of that player's action
 * turn, they gain Aether equal to Maximum without losing any Current Aether.
 * The ordinary Maximum grows from 1 to 3 across the first three turns, while
 * every broken Ward permanently raises Maximum by one. Current may remain above
 * Maximum because unspent Aether and effect grants both carry forward.
 */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGPlayerAetherState
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Aether", meta = (ClampMin = "0"))
	int32 Current = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Aether", meta = (ClampMin = "0"))
	int32 Maximum = 0;

	/** Authority-owned progression count; replicated so reconnecting UI/debug tools remain deterministic. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Aether", meta = (ClampMin = "0"))
	int32 PlacementTurnsStarted = 0;

	/** Permanent maximum gained by losing Ward. This is added after the ordinary 1/2/3 progression. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Aether", meta = (ClampMin = "0"))
	int32 WardBreakMaximumBonus = 0;

	/** Completed personal action turns. Ward cannot be challenged before this reaches one. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Aether", meta = (ClampMin = "0"))
	int32 ActionTurnsCompleted = 0;

	void Reset()
	{
		Current = 0;
		Maximum = 0;
		PlacementTurnsStarted = 0;
		WardBreakMaximumBonus = 0;
		ActionTurnsCompleted = 0;
	}
};

/** Semantic source for a draw animation. Only PlacementTurn changes the phase strip. */
UENUM(BlueprintType)
enum class ETCGDrawPresentationReason : uint8
{
	Effect UMETA(DisplayName = "Effect Draw"),
	OpeningHand UMETA(DisplayName = "Opening Hand"),
	PlacementTurn UMETA(DisplayName = "Placement Turn Draw"),

	// Append-only: existing presentation reasons may be serialized by ordinal.
	Mulligan UMETA(DisplayName = "Mulligan Replacement Draw"),
	WardBreak UMETA(DisplayName = "Ward Break Draw")
};

USTRUCT(BlueprintType)
struct FTCGTemporaryAttackBoost
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FGuid TargetCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	int32 Amount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	int32 RoundApplied = 0;

	/** Battle-only records are removed as soon as the match leaves Battle. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	bool bExpiresAtEndOfBattlePhase = false;
};
