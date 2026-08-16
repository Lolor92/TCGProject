#include "GameMode/TCG_GameMode.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameState/TCG_DebugScenarioRunner.h"
#include "GameState/TCG_GameState.h"
#include "Pawn/TCG_BoardCameraPawn.h"
#include "PlayerController/TCG_PlayerController.h"
#include "PlayerState/TCG_PlayerState.h"

ATCG_GameMode::ATCG_GameMode()
{
	DefaultPawnClass = ATCG_BoardCameraPawn::StaticClass();
	GameStateClass = ATCG_GameState::StaticClass();
	PlayerStateClass = ATCG_PlayerState::StaticClass();
}

void ATCG_GameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);

	if (!NewPlayer)
	{
		return;
	}

	ATCG_PlayerState* TCGPlayerState = NewPlayer->GetPlayerState<ATCG_PlayerState>();
	ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(NewPlayer);
	ATCG_GameState* TCGGameState = GetGameState<ATCG_GameState>();
	if (!TCGPlayerState || !TCGPlayerController || !TCGGameState)
	{
		MakeLateJoinerSpectator(NewPlayer);
		return;
	}

	// Once the AI has claimed Player 1 (or a match has otherwise begun), a late
	// connection must not inherit hidden information or displace an active seat.
	if (bMatchStartupCommitted
		|| TCGGameState->CurrentPhase != ETCGMatchPhase::WaitingForPlayers
		|| TCGGameState->IsTestAIOpponentEnabled()
		|| TCGGameState->MatchCards.Num() > 0)
	{
		MakeLateJoinerSpectator(NewPlayer);
		return;
	}

	const int32 AssignedPlayerIndex = FindAvailableHumanPlayerIndex();
	if (AssignedPlayerIndex == INDEX_NONE)
	{
		MakeLateJoinerSpectator(NewPlayer);
		return;
	}

	TCGPlayerState->SetPlayerIndex(AssignedPlayerIndex);
	TCGPlayerController->ClientSetAssignedPlayerIndex(AssignedPlayerIndex);

	UE_LOG(LogTemp, Display,
		TEXT("TCG Match: Human Player %d registered; waiting for an explicit Play request."),
		AssignedPlayerIndex);
}

void ATCG_GameMode::Logout(AController* Exiting)
{
	ATCG_PlayerState* DepartingPlayerState = Exiting
		? Exiting->GetPlayerState<ATCG_PlayerState>()
		: nullptr;
	const int32 DepartingPlayerIndex = DepartingPlayerState
		? DepartingPlayerState->PlayerIndex
		: INDEX_NONE;
	// Logout can run while the departing controller is still present in the world's
	// controller iterator. Vacate its seat first so the post-Super rescan cannot
	// mistake it for a connected human.
	if (DepartingPlayerState)
	{
		DepartingPlayerState->SetPlayerIndex(INDEX_NONE);
	}

	Super::Logout(Exiting);

	if (bMatchStartupCommitted)
	{
		UE_LOG(LogTemp, Display,
			TEXT("TCG Match: Human Player %d disconnected after startup; no seat ownership was changed."),
			DepartingPlayerIndex);
		return;
	}

	if (ATCG_GameState* TCGGameState = GetGameState<ATCG_GameState>())
	{
		TCGGameState->DisableTestAIOpponent();
	}

	ReassignOnlyWaitingHumanToPlayerZero();
}

bool ATCG_GameMode::RequestStartMatchWithSavedDeck(
	ATCG_PlayerController* RequestingController,
	const TArray<FName>& MainDeckCardIds,
	const TArray<FName>& ExtraDeckCardIds,
	FString& OutFailureReason)
{
	OutFailureReason.Reset();

	if (!HasAuthority())
	{
		OutFailureReason = TEXT("Only the authoritative server can start a match.");
		return false;
	}

	if (!IsRegisteredHumanController(RequestingController))
	{
		OutFailureReason = TEXT("The Play request did not come from a registered human player.");
		return false;
	}

	ATCG_GameState* TCGGameState = GetGameState<ATCG_GameState>();
	if (!TCGGameState)
	{
		OutFailureReason = TEXT("The authoritative GameState is unavailable.");
		return false;
	}

	if (bMatchStartupCommitted
		|| TCGGameState->CurrentPhase != ETCGMatchPhase::WaitingForPlayers
		|| TCGGameState->MatchCards.Num() > 0)
	{
		OutFailureReason = TEXT("The match has already started.");
		return false;
	}

	// Normalize ordinary rules against stale serialized BP_GameState defaults,
	// then immediately replace the deliberately empty recipes with the save.
	TCGGameState->ConfigureStandardFireMatch();
	if (!TCGGameState->ApplySavedDeckForBothPlayers(
		MainDeckCardIds,
		ExtraDeckCardIds,
		OutFailureReason))
	{
		if (OutFailureReason.IsEmpty())
		{
			OutFailureReason = TEXT("The saved deck could not be applied.");
		}
		return false;
	}

	const int32 HumanPlayerCount = CountAssignedHumanPlayers();
	if (HumanPlayerCount == 1)
	{
		ReassignOnlyWaitingHumanToPlayerZero();
	}
	else if (HumanPlayerCount != 2)
	{
		OutFailureReason = TEXT("A match requires one or two registered human players.");
		return false;
	}

	// Reveal every seated human's HUD before StartMatch emits reliable opening
	// draw presentations. This keeps the second client's visual queue aligned
	// with the server's opening-phase timer.
	if (GetWorld())
	{
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get());
			const ATCG_PlayerState* PlayerState = Controller
				? Controller->GetPlayerState<ATCG_PlayerState>()
				: nullptr;
			if (Controller && PlayerState
				&& (PlayerState->PlayerIndex == 0 || PlayerState->PlayerIndex == 1))
			{
				Controller->ClientEnterMatchFromSavedDeck();
			}
		}
	}

	if (!SetupAndStartMatch(HumanPlayerCount == 1))
	{
		OutFailureReason = TEXT("The match could not be initialized from the saved deck.");
		if (GetWorld())
		{
			for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get());
				const ATCG_PlayerState* PlayerState = Controller
					? Controller->GetPlayerState<ATCG_PlayerState>()
					: nullptr;
				if (Controller && PlayerState
					&& (PlayerState->PlayerIndex == 0 || PlayerState->PlayerIndex == 1))
				{
					Controller->ClientRejectSavedDeckStart(OutFailureReason);
				}
			}
		}
		return false;
	}

	return true;
}

bool ATCG_GameMode::SetupAndStartMatch(const bool bEnableTestAI)
{
	ATCG_GameState* TCGGameState = GetGameState<ATCG_GameState>();
	if (bMatchStartupCommitted
		|| !TCGGameState
		|| TCGGameState->CurrentPhase != ETCGMatchPhase::WaitingForPlayers
		|| TCGGameState->MatchCards.Num() > 0)
	{
		return false;
	}

	if (!UTCG_DebugScenarioRunner::SetupDebugMatch(TCGGameState))
	{
		TCGGameState->DisableTestAIOpponent();
		UE_LOG(LogTemp, Error,
			TEXT("TCG Match: Startup aborted because the configured test package or legal deck catalog could not be seeded from /Game/Data"));
		return false;
	}

	TCGGameState->StartMatch();
	if (bEnableTestAI)
	{
		TCGGameState->EnableTestAIOpponent(1);
	}
	else
	{
		TCGGameState->DisableTestAIOpponent();
	}

	if (!TCGGameState->BeginLiveRoundPlacement())
	{
		TCGGameState->DisableTestAIOpponent();
		UE_LOG(LogTemp, Error, TEXT("TCG Match: Startup aborted because Round 1 could not begin."));
		return false;
	}

	bMatchStartupCommitted = true;
	TCGGameState->ForceNetUpdate();

	UE_LOG(LogTemp, Display,
		TEXT("TCG Match: Started %s match."),
		bEnableTestAI ? TEXT("single-human versus test-AI") : TEXT("two-human"));
	return true;
}

bool ATCG_GameMode::IsRegisteredHumanController(
	const ATCG_PlayerController* Controller) const
{
	if (!Controller || Controller->GetWorld() != GetWorld())
	{
		return false;
	}

	bool bRegisteredWithWorld = false;
	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (It->Get() == Controller)
			{
				bRegisteredWithWorld = true;
				break;
			}
		}
	}
	if (!bRegisteredWithWorld)
	{
		return false;
	}

	const ATCG_PlayerState* PlayerState = Controller->GetPlayerState<ATCG_PlayerState>();
	return PlayerState
		&& (PlayerState->PlayerIndex == 0 || PlayerState->PlayerIndex == 1);
}

int32 ATCG_GameMode::FindAvailableHumanPlayerIndex() const
{
	bool bSeatOccupied[2] = {false, false};
	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			const ATCG_PlayerState* PlayerState = Controller
				? Controller->GetPlayerState<ATCG_PlayerState>()
				: nullptr;
			if (PlayerState && (PlayerState->PlayerIndex == 0 || PlayerState->PlayerIndex == 1))
			{
				bSeatOccupied[PlayerState->PlayerIndex] = true;
			}
		}
	}

	if (!bSeatOccupied[0])
	{
		return 0;
	}
	return !bSeatOccupied[1] ? 1 : INDEX_NONE;
}

int32 ATCG_GameMode::CountAssignedHumanPlayers() const
{
	int32 HumanPlayerCount = 0;
	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			const ATCG_PlayerState* PlayerState = Controller
				? Controller->GetPlayerState<ATCG_PlayerState>()
				: nullptr;
			if (PlayerState && (PlayerState->PlayerIndex == 0 || PlayerState->PlayerIndex == 1))
			{
				HumanPlayerCount++;
			}
		}
	}
	return HumanPlayerCount;
}

void ATCG_GameMode::ReassignOnlyWaitingHumanToPlayerZero()
{
	if (bMatchStartupCommitted || CountAssignedHumanPlayers() != 1 || !GetWorld())
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get());
		ATCG_PlayerState* PlayerState = Controller
			? Controller->GetPlayerState<ATCG_PlayerState>()
			: nullptr;
		if (!PlayerState || (PlayerState->PlayerIndex != 0 && PlayerState->PlayerIndex != 1))
		{
			continue;
		}

		if (PlayerState->PlayerIndex != 0)
		{
			PlayerState->SetPlayerIndex(0);
			Controller->ClientSetAssignedPlayerIndex(0);
		}
		return;
	}
}

void ATCG_GameMode::MakeLateJoinerSpectator(APlayerController* NewPlayer) const
{
	if (!NewPlayer)
	{
		return;
	}

	if (ATCG_PlayerState* PlayerState = NewPlayer->GetPlayerState<ATCG_PlayerState>())
	{
		PlayerState->SetPlayerIndex(INDEX_NONE);
	}
	if (ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(NewPlayer))
	{
		// Clear the controller's native Player-0 fallback as well, otherwise a
		// spectator could briefly build its HUD as if it owned Player 0's private view.
		TCGPlayerController->ClientSetAssignedPlayerIndex(INDEX_NONE);
	}
	NewPlayer->StartSpectatingOnly();

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Match: A late or excess client joined after both gameplay seats were reserved and was made a spectator."));
}
