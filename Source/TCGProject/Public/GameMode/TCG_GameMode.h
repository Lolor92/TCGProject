#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "TCG_GameMode.generated.h"

class APlayerController;
class AController;
class ATCG_GameState;
class ATCG_PlayerController;

/**
 * GameMode exists only on the server.
 * It decides rules: player joining, starting match, assigning player indexes.
 */
UCLASS()
class TCGPROJECT_API ATCG_GameMode : public AGameMode
{
	GENERATED_BODY()

public:
	ATCG_GameMode();

	// Called on the server when a player joins.
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;

	/**
	 * Starts a match using the caller's saved deck for both players. The request is
	 * accepted only from an assigned human controller while the match is waiting.
	 */
	bool RequestStartMatchWithSavedDeck(
		ATCG_PlayerController* RequestingController,
		const TArray<FName>& MainDeckCardIds,
		const TArray<FName>& ExtraDeckCardIds,
		FString& OutFailureReason);

private:
	/** Starts both human-v-human and human-v-AI through one authoritative path. */
	bool SetupAndStartMatch(bool bEnableTestAI);
	bool IsRegisteredHumanController(const ATCG_PlayerController* Controller) const;
	int32 FindAvailableHumanPlayerIndex() const;
	int32 CountAssignedHumanPlayers() const;
	void ReassignOnlyWaitingHumanToPlayerZero();
	void MakeLateJoinerSpectator(APlayerController* NewPlayer) const;

	bool bMatchStartupCommitted = false;
};
