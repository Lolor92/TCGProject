#include "GameState/TCG_DebugScenarioRunner.h"
#include "GameState/TCG_GameState.h"
#include "Cards/TCG_CardDefinition.h"
#include "Math/RandomStream.h"

namespace
{
	enum class ETCGDebugRunnerScenario : uint8
	{
		NormalRoundFlow,
		WraparoundBattle,
		EmptyZoneOnlyPlacement,
		HandDetachResponse,
		MachineMaterialRecovery,
		GraveyardMachineProtection,
		SelectedGraveyardPlay,
		FilteredMaterialDefense,
		GraveyardPilotMachineAttach,
		MatchingMaterialDestroy,
		MatchingMaterialDestroyNoTargets,
		CardEffectMaterialGraveyardPlay,
		CardEffectMaterialGraveyardPlayBattleNoTrigger,

		CardEffectMaterialGraveyardPlayWrongMaterialCount,

		OverdrivePilotKaia
	};

	constexpr ETCGDebugRunnerScenario DebugRunnerScenario = ETCGDebugRunnerScenario::NormalRoundFlow;
	constexpr bool bDebugRunnerLogDebugSetup = false;
	constexpr bool bDebugRunnerLogRoundFlow = true;
	constexpr bool bDebugRunnerLogPlacementFlow = true;

	static const TCHAR* GetTCGDebugRunnerMatchResultDebugName(ETCGMatchResult Result)
	{
		switch (Result)
		{
		case ETCGMatchResult::Player0Wins: return TEXT("Player 0 wins");
		case ETCGMatchResult::Player1Wins: return TEXT("Player 1 wins");
		case ETCGMatchResult::Draw: return TEXT("Draw");
		default: return TEXT("None");
		}
	}

	static bool ShuffleSeededDeck(ATCG_GameState* GameState, const int32 PlayerIndex)
	{
		if (!GameState || !GameState->HasAuthority())
		{
			return false;
		}

		// Use a private stream with a fresh nonce for every deck in every match.
		// FMath::RandRange uses process-global state, which can make PIE shuffle
		// behavior depend on unrelated random calls and editor lifetime. NewGuid is
		// generated on the authority for each call, so restarting Play or reseeding a
		// match cannot intentionally replay a previous deck order.
		const FGuid ShuffleNonce = FGuid::NewGuid();
		uint32 ShuffleSeedBits = HashCombine(GetTypeHash(ShuffleNonce), GetTypeHash(PlayerIndex));
		if (ShuffleSeedBits == 0u)
		{
			ShuffleSeedBits = 0x6D2B79F5u;
		}
		FRandomStream ShuffleRandom(static_cast<int32>(ShuffleSeedBits));

		TArray<int32> DeckCardIndices;
		for (int32 CardIndex = 0; CardIndex < GameState->MatchCards.Num(); ++CardIndex)
		{
			const FTCGCardInstance& Card = GameState->MatchCards[CardIndex];
			if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == ETCGCardLocation::Deck)
			{
				DeckCardIndices.Add(CardIndex);
			}
		}

		// Shuffle only on the authority. Card identity and the MatchCards array stay
		// untouched; the random permutation is represented by the deck's persistent
		// LocationIndex values, where the highest index remains the top card.
		for (int32 Index = DeckCardIndices.Num() - 1; Index > 0; --Index)
		{
			DeckCardIndices.Swap(Index, ShuffleRandom.RandRange(0, Index));
		}

		TSet<int32> AssignedLocationIndices;
		for (int32 LocationIndex = 0; LocationIndex < DeckCardIndices.Num(); ++LocationIndex)
		{
			FTCGCardInstance& Card = GameState->MatchCards[DeckCardIndices[LocationIndex]];
			Card.LocationIndex = LocationIndex;
			AssignedLocationIndices.Add(Card.LocationIndex);
		}

		const bool bValidPermutation = AssignedLocationIndices.Num() == DeckCardIndices.Num()
			&& (DeckCardIndices.IsEmpty()
				|| (AssignedLocationIndices.Contains(0)
					&& AssignedLocationIndices.Contains(DeckCardIndices.Num() - 1)));
		if (bValidPermutation)
		{
			UE_LOG(LogTemp, Display,
				TEXT("TCG Deck: Shuffled authoritative startup deck Player=%d Cards=%d TopLocationIndex=%d"),
				PlayerIndex,
				DeckCardIndices.Num(),
				DeckCardIndices.Num() - 1);
		}
		return bValidPermutation;
	}
}

void UTCG_DebugScenarioRunner::CreateDebugTestCards(ATCG_GameState* GameState)
{
	SetupDebugMatch(GameState);
}

bool UTCG_DebugScenarioRunner::SetupDebugMatch(ATCG_GameState* GameState)
{
	if (!GameState)
	{
		return false;
	}
	if (!GameState->HasAuthority())
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Deck: Match seeding and startup shuffle must run on the authority."));
		return false;
	}

	GameState->MatchCards.Empty();
	GameState->LoadCardDefinitionsFromDataFolder();

	// Legacy deterministic package retained as unreachable historical debug
	// scaffolding. Standard matches always build from the authoritative recipe.
	if constexpr (false)
	{
		static const FName CinderlinkFamiliarId(TEXT("CinderlinkFamiliar"));
		static const FName AshenRekindlerId(TEXT("AshenRekindler"));
		static const FName EmbercrestHeraldId(TEXT("EmbercrestHerald"));
		static const FName CinderwakeRescuerId(TEXT("CinderwakeRescuer"));
		static const FName EmberglassSeerId(TEXT("EmberglassSeer"));
		static const FName CinderpathConduitId(TEXT("CinderpathConduit"));
		static const FName AshcoilCuratorId(TEXT("AshcoilCurator"));
		static const FName CinderwatchKeeperId(TEXT("CinderwatchKeeper"));
		static const FName EmbertradeBrokerId(TEXT("EmbertradeBroker"));
		static const FName PyreboundResponderId(TEXT("PyreboundResponder"));
		static const FName HearthsiftAdeptId(TEXT("HearthsiftAdept"));
		static const FName GraveflameRevenantId(TEXT("GraveflameRevenant"));
		static const FName AshguardInterceptorId(TEXT("AshguardInterceptor"));
		static const FName CinderRallyistId(TEXT("CinderRallyist"));
		static const FName PyreheartChannelerId(TEXT("PyreheartChanneler"));
		static const FName EmberwatchReviverId(TEXT("EmberwatchReviver"));
		static const FName InfernoAscendantId(TEXT("InfernoAscendant"));
		static const FName BlazeboundVanguardId(TEXT("BlazeboundVanguard"));
		static const FName WildfireAvengerId(TEXT("WildfireAvenger"));
		static const FName RusalkaId(TEXT("Rusalka"));
		const TArray<FName> RequiredFireCardIds =
		{
			CinderlinkFamiliarId,
			AshenRekindlerId,
			EmbercrestHeraldId,
			CinderwakeRescuerId,
			EmberglassSeerId,
			CinderpathConduitId,
			AshcoilCuratorId,
			CinderwatchKeeperId,
			EmbertradeBrokerId,
			PyreboundResponderId,
			HearthsiftAdeptId,
			GraveflameRevenantId,
			AshguardInterceptorId,
			CinderRallyistId,
			PyreheartChannelerId,
			EmberwatchReviverId,
			InfernoAscendantId,
			BlazeboundVanguardId,
			WildfireAvengerId,
		};
		const TArray<FName> NewFireDeckIds =
		{
			AshcoilCuratorId,
			CinderwatchKeeperId,
			EmbertradeBrokerId,
			PyreboundResponderId,
			HearthsiftAdeptId,
			GraveflameRevenantId,
			AshguardInterceptorId,
			CinderRallyistId,
			PyreheartChannelerId,
			EmberwatchReviverId,
			InfernoAscendantId,
			BlazeboundVanguardId,
			WildfireAvengerId,
		};

		TMap<FName, const UTCG_CardDefinition*> FireCardDefinitions;
		const UTCG_CardDefinition* RusalkaDefinition = nullptr;
		for (const TObjectPtr<UTCG_CardDefinition>& CardDefinition : GameState->DebugCardDefinitions)
		{
			if (!CardDefinition)
			{
				continue;
			}

			if (CardDefinition->CardDefinitionId == RusalkaId)
			{
				if (RusalkaDefinition || CardDefinition->Element != ETCGCardElement::Water
					|| CardDefinition->Cost != 1)
				{
					UE_LOG(LogTemp, Error,
						TEXT("TCG Fire Test: Rusalka must be one unique Cost 1 Water definition."));
					GameState->MatchCards.Empty();
					return false;
				}
				RusalkaDefinition = CardDefinition.Get();
				continue;
			}

			if (!RequiredFireCardIds.Contains(CardDefinition->CardDefinitionId))
			{
				continue;
			}

			if (FireCardDefinitions.Contains(CardDefinition->CardDefinitionId)
				|| CardDefinition->Element != ETCGCardElement::Fire)
			{
				UE_LOG(LogTemp, Error,
					TEXT("TCG Fire Test: Required definition %s is duplicated or is not a Fire card."),
					*CardDefinition->CardDefinitionId.ToString());
				GameState->MatchCards.Empty();
				return false;
			}

			FireCardDefinitions.Add(CardDefinition->CardDefinitionId, CardDefinition.Get());
		}

		if (FireCardDefinitions.Num() != RequiredFireCardIds.Num() || !RusalkaDefinition)
		{
			TArray<FString> MissingCardNames;
			for (const FName RequiredCardId : RequiredFireCardIds)
			{
				if (!FireCardDefinitions.Contains(RequiredCardId))
				{
					MissingCardNames.Add(RequiredCardId.ToString());
				}
			}
			if (!RusalkaDefinition)
			{
				MissingCardNames.Add(RusalkaId.ToString());
			}

			UE_LOG(LogTemp, Error,
				TEXT("TCG Fire Test: Match seeding requires the authored Fire definitions and Cost 1 Water Rusalka. Missing=[%s]. Run the Fire and Water library scripts."),
				*FString::Join(MissingCardNames, TEXT(", ")));
			GameState->MatchCards.Empty();
			return false;
		}

		for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
		{
			if (!GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[AshenRekindlerId],
					PlayerIndex,
					ETCGCardLocation::Hand)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[CinderlinkFamiliarId],
					PlayerIndex,
					ETCGCardLocation::Hand)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[EmbercrestHeraldId],
					PlayerIndex,
					ETCGCardLocation::Graveyard)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[CinderwakeRescuerId],
					PlayerIndex,
					ETCGCardLocation::Graveyard)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[EmberglassSeerId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[CinderpathConduitId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[AshcoilCuratorId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[CinderwatchKeeperId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[EmbertradeBrokerId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[PyreboundResponderId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[HearthsiftAdeptId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[GraveflameRevenantId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[AshguardInterceptorId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[CinderRallyistId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[PyreheartChannelerId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[EmberwatchReviverId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[InfernoAscendantId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[BlazeboundVanguardId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					FireCardDefinitions[WildfireAvengerId],
					PlayerIndex,
					ETCGCardLocation::Deck)
				|| !GameState->AddCardInstanceFromDefinition(
					RusalkaDefinition,
					PlayerIndex,
					ETCGCardLocation::Deck))
			{
				UE_LOG(LogTemp, Error,
					TEXT("TCG Fire Test: Failed to create the fixed opening package for Player %d."),
					PlayerIndex);
				GameState->MatchCards.Empty();
				return false;
			}
		}

		for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
		{
			TArray<FTCGCardInstance> HandCards;
			TArray<FTCGCardInstance> DeckCards;
			TArray<FTCGCardInstance> GraveyardCards;
			GameState->GetCardsInHand(PlayerIndex, HandCards);
			GameState->GetCardsInDeck(PlayerIndex, DeckCards);
			GameState->GetCardsInLocation(PlayerIndex, ETCGCardLocation::Graveyard, GraveyardCards);
			const bool bHasAshenInHand = HandCards.ContainsByPredicate([&](const FTCGCardInstance& Card)
			{
				return Card.CardDefinitionId == AshenRekindlerId;
			});
			const bool bHasCinderlinkInHand = HandCards.ContainsByPredicate([&](const FTCGCardInstance& Card)
			{
				return Card.CardDefinitionId == CinderlinkFamiliarId;
			});
			const bool bHasWaterCostOneInDeck = DeckCards.ContainsByPredicate([&](const FTCGCardInstance& Card)
			{
				return Card.CardDefinitionId == RusalkaId
					&& Card.Element == ETCGCardElement::Water
					&& Card.Cost == 1;
			});
			const bool bHasRecoverableFireInGraveyard = GraveyardCards.ContainsByPredicate([&](const FTCGCardInstance& Card)
			{
				return Card.CardDefinitionId == EmbercrestHeraldId
					&& Card.Element == ETCGCardElement::Fire
					&& Card.Cost == 0;
			});
			bool bHasAllNewFireCardsInDeck = true;
			for (const FName NewFireCardId : NewFireDeckIds)
			{
				bHasAllNewFireCardsInDeck &= DeckCards.ContainsByPredicate([&](const FTCGCardInstance& Card)
				{
					return Card.CardDefinitionId == NewFireCardId
						&& Card.Element == ETCGCardElement::Fire;
				});
			}
			if (HandCards.Num() != 2
				|| !bHasAshenInHand
				|| !bHasCinderlinkInHand
				|| DeckCards.Num() != 16
				|| !bHasWaterCostOneInDeck
				|| !bHasAllNewFireCardsInDeck
				|| GraveyardCards.Num() != 2
				|| !bHasRecoverableFireInGraveyard)
			{
				UE_LOG(LogTemp, Error,
					TEXT("TCG Fire Test: Fixed Fire package validation failed for Player %d (Hand=%d Deck=%d Graveyard=%d WaterCost1=%s NewFireCards=%s RecoverableFire=%s)."),
					PlayerIndex,
					HandCards.Num(),
					DeckCards.Num(),
					GraveyardCards.Num(),
					bHasWaterCostOneInDeck ? TEXT("true") : TEXT("false"),
					bHasAllNewFireCardsInDeck ? TEXT("true") : TEXT("false"),
					bHasRecoverableFireInGraveyard ? TEXT("true") : TEXT("false"));
				GameState->MatchCards.Empty();
				return false;
			}
		}

		UE_LOG(LogTemp, Display,
			TEXT("TCG Fire Test: Seeded thirteen additional Fire cards in the unshuffled deck alongside the existing fixed Fire test package."));
		return true;
	}

	TArray<const UTCG_CardDefinition*> PlayerDeckDefinitions[2];
	TArray<const UTCG_CardDefinition*> PlayerExtraDeckDefinitions[2];
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		FString FailureReason;
		if (!GameState->BuildDeckLoadoutDefinitionsForPlayer(
			PlayerIndex,
			PlayerDeckDefinitions[PlayerIndex],
			PlayerExtraDeckDefinitions[PlayerIndex],
			&FailureReason))
		{
			UE_LOG(LogTemp, Error,
				TEXT("TCG Deck: Player %d recipe is invalid: %s"),
				PlayerIndex,
				*FailureReason);
			GameState->MatchCards.Empty();
			return false;
		}

		for (const UTCG_CardDefinition* CardDefinition : PlayerDeckDefinitions[PlayerIndex])
		{
			if (!GameState->AddCardInstanceFromDefinition(
				CardDefinition,
				PlayerIndex,
				ETCGCardLocation::Deck))
			{
				UE_LOG(LogTemp, Error,
					TEXT("TCG Deck: Failed to create %s for Player %d."),
					CardDefinition ? *CardDefinition->CardDefinitionId.ToString() : TEXT("None"),
					PlayerIndex);
				GameState->MatchCards.Empty();
				return false;
			}
		}

		for (const UTCG_CardDefinition* CardDefinition : PlayerExtraDeckDefinitions[PlayerIndex])
		{
			if (!GameState->AddCardInstanceFromDefinition(
				CardDefinition,
				PlayerIndex,
				ETCGCardLocation::ExtraDeck))
			{
				UE_LOG(LogTemp, Error,
					TEXT("TCG Extra Deck: Failed to create %s for Player %d."),
					CardDefinition ? *CardDefinition->CardDefinitionId.ToString() : TEXT("None"),
					PlayerIndex);
				GameState->MatchCards.Empty();
				return false;
			}
		}
	}

	TArray<FTCGCardInstance> Player0Deck;
	TArray<FTCGCardInstance> Player1Deck;
	TArray<FTCGCardInstance> Player0ExtraDeck;
	TArray<FTCGCardInstance> Player1ExtraDeck;
	GameState->GetCardsInDeck(0, Player0Deck);
	GameState->GetCardsInDeck(1, Player1Deck);
	GameState->GetCardsInLocation(0, ETCGCardLocation::ExtraDeck, Player0ExtraDeck);
	GameState->GetCardsInLocation(1, ETCGCardLocation::ExtraDeck, Player1ExtraDeck);
	const int32 ExpectedPlayer0DeckSize = PlayerDeckDefinitions[0].Num();
	const int32 ExpectedPlayer1DeckSize = PlayerDeckDefinitions[1].Num();
	if (Player0Deck.Num() != ExpectedPlayer0DeckSize
		|| Player1Deck.Num() != ExpectedPlayer1DeckSize
		|| Player0ExtraDeck.Num() != PlayerExtraDeckDefinitions[0].Num()
		|| Player1ExtraDeck.Num() != PlayerExtraDeckDefinitions[1].Num())
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Deck: Match seeding failed. Main expected P0=%d P1=%d created P0=%d P1=%d; Extra created P0=%d P1=%d."),
			ExpectedPlayer0DeckSize,
			ExpectedPlayer1DeckSize,
			Player0Deck.Num(),
			Player1Deck.Num(),
			Player0ExtraDeck.Num(),
			Player1ExtraDeck.Num());
		GameState->MatchCards.Empty();
		return false;
	}

	// At this point both decks have passed legal-size and three-copy checks.
	// Shuffle each seeded deck exactly once before StartMatch begins the opening draw.
	if (!ShuffleSeededDeck(GameState, 0) || !ShuffleSeededDeck(GameState, 1))
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Deck: Authoritative startup shuffle failed; match startup aborted."));
		GameState->MatchCards.Empty();
		return false;
	}

	if (bDebugRunnerLogDebugSetup)
	{
		UE_LOG(LogTemp, Display,
			TEXT("TCG Deck: Seeded legal element decks (max %d copies) Catalog=%d P0=%d P1=%d"),
			ATCG_GameState::MaxCopiesPerCard,
			GameState->DebugCardDefinitions.Num(),
			Player0Deck.Num(),
			Player1Deck.Num());
	}
	return true;
}

void UTCG_DebugScenarioRunner::RunDebugTurnFlow(ATCG_GameState* GameState)
{
	if (!GameState) return;

	auto AddDebugBoardUnit = [GameState](FName CardDefinitionId, ETCGCardElement Element, int32 Attack, int32 PlayerIndex, int32 FieldIndex)
	{
		FTCGCardInstance& Card = GameState->AddCardInstance(CardDefinitionId, Element, Attack, PlayerIndex, ETCGCardLocation::Board);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card.CardInstanceId;
	};

	auto CountMaterialsUnderUnit = [GameState](const FGuid& TopCardId)
	{
		const FTCGCardInstance* TopCard = GameState->FindCardInstance(TopCardId);
		if (!TopCard || TopCard->Location != ETCGCardLocation::Board || !TopCard->StackId.IsValid()) return 0;

		int32 Count = 0;
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.Location == ETCGCardLocation::Board
				&& Card.StackId == TopCard->StackId
				&& Card.CardInstanceId != TopCard->CardInstanceId
				&& Card.StackIndex < TopCard->StackIndex)
			{
				Count++;
			}
		}
		return Count;
	};

	
    
    if (DebugRunnerScenario == ETCGDebugRunnerScenario::CardEffectMaterialGraveyardPlayWrongMaterialCount)
    {
        UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play wrong material count scenario start"));

        GameState->MatchCards.Empty();
        GameState->SetMatchResult(ETCGMatchResult::None);
        GameState->SetPhase(ETCGMatchPhase::Battle);
        GameState->RoundNumber = 1;
        GameState->TurnNumber = 1;
        GameState->PlacementStepIndex = 0;
        GameState->SetCurrentTurnPlayer(INDEX_NONE);
        GameState->ClearPendingDiscardChoice();
        GameState->ClearPendingGraveyardToDeckChoice();

        GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
        {
            return Definition
                && (Definition->CardDefinitionId == "Debug_WrongMaterialCount_Destroyer"
                    || Definition->CardDefinitionId == "Debug_WrongMaterialCount_TargetTop"
                    || Definition->CardDefinitionId == "Debug_WrongMaterialCount_SourceMachine"
                    || Definition->CardDefinitionId == "Debug_WrongMaterialCount_Machine"
                    || Definition->CardDefinitionId == "Debug_WrongMaterialCount_Pilot");
        });

        auto MakeDefinition = [GameState](
            FName CardDefinitionId,
            const TCHAR* DisplayName,
            ETCGCardElement Element,
            int32 BaseAttack)
        {
            UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
            Definition->CardDefinitionId = CardDefinitionId;
            Definition->DisplayName = FText::FromString(DisplayName);
            Definition->Element = Element;
            Definition->BaseAttack = BaseAttack;
            return Definition;
        };

        UTCG_CardDefinition* DestroyerDefinition = MakeDefinition(
            "Debug_WrongMaterialCount_Destroyer",
            TEXT("Debug Wrong Material Count Destroyer"),
            ETCGCardElement::Dark,
            9);

        FTCGCardEffectRef DestroyEffect;
        DestroyEffect.Trigger = ETCGEffectTrigger::OnAttack;
        DestroyEffect.bOptional = false;

        FTCGEffectStep DestroyStep;
        DestroyStep.StepType = ETCGEffectStepType::DestroyUnit;
        DestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
        DestroyEffect.Steps.Add(DestroyStep);

        DestroyerDefinition->Effects.Add(DestroyEffect);

        UTCG_CardDefinition* SourceMaterialDefinition = MakeDefinition(
            "Debug_WrongMaterialCount_SourceMachine",
            TEXT("Debug Wrong Count Source Machine"),
            ETCGCardElement::Light,
            1);

        FTCGCardEffectRef RecoveryEffect;
        RecoveryEffect.Trigger = ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect;
        RecoveryEffect.bOptional = true;
        RecoveryEffect.TriggerFilter.bRequireMaterialCount = true;
        RecoveryEffect.TriggerFilter.RequiredMaterialCount = 2;

        FTCGEffectStep PlayMachineStep;
        PlayMachineStep.StepType = ETCGEffectStepType::PlayGraveyardCardToEmptyZone;
        PlayMachineStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
        PlayMachineStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
        PlayMachineStep.TargetFilter.bRequireTopCard = false;
        PlayMachineStep.TargetFilter.NameContains = "Machine";
        RecoveryEffect.Steps.Add(PlayMachineStep);

        FTCGEffectStep PlayPilotStep;
        PlayPilotStep.StepType = ETCGEffectStepType::PlayGraveyardCardToEmptyZone;
        PlayPilotStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
        PlayPilotStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
        PlayPilotStep.TargetFilter.bRequireTopCard = false;
        PlayPilotStep.TargetFilter.NameContains = "Pilot";
        PlayPilotStep.bRequiresPreviousStepSuccess = true;
        RecoveryEffect.Steps.Add(PlayPilotStep);

        SourceMaterialDefinition->Effects.Add(RecoveryEffect);

        UTCG_CardDefinition* TargetTopDefinition = MakeDefinition(
            "Debug_WrongMaterialCount_TargetTop",
            TEXT("Debug Wrong Material Count Target Top"),
            ETCGCardElement::Light,
            1);

        UTCG_CardDefinition* MachineDefinition = MakeDefinition(
            "Debug_WrongMaterialCount_Machine",
            TEXT("Debug Wrong Count Graveyard Machine"),
            ETCGCardElement::Earth,
            3);

        UTCG_CardDefinition* PilotDefinition = MakeDefinition(
            "Debug_WrongMaterialCount_Pilot",
            TEXT("Debug Wrong Count Graveyard Pilot"),
            ETCGCardElement::Wind,
            2);

        GameState->DebugCardDefinitions.Add(DestroyerDefinition);
        GameState->DebugCardDefinitions.Add(SourceMaterialDefinition);
        GameState->DebugCardDefinitions.Add(TargetTopDefinition);
        GameState->DebugCardDefinitions.Add(MachineDefinition);
        GameState->DebugCardDefinitions.Add(PilotDefinition);

        auto AddCardFromDefinitionAndReturnId = [GameState](
            const UTCG_CardDefinition* Definition,
            int32 OwnerPlayerIndex,
            ETCGCardLocation StartingLocation)
        {
            FTCGCardInstance* Card = GameState->AddCardInstanceFromDefinition(
                Definition,
                OwnerPlayerIndex,
                StartingLocation);

            return Card ? Card->CardInstanceId : FGuid();
        };

        const FGuid DestroyerId = AddCardFromDefinitionAndReturnId(
            DestroyerDefinition,
            0,
            ETCGCardLocation::Board);

        const FGuid TargetTopId = AddCardFromDefinitionAndReturnId(
            TargetTopDefinition,
            0,
            ETCGCardLocation::Board);

        const FGuid SourceMaterialId = AddCardFromDefinitionAndReturnId(
            SourceMaterialDefinition,
            0,
            ETCGCardLocation::Board);

        const FGuid MachineId = AddCardFromDefinitionAndReturnId(
            MachineDefinition,
            0,
            ETCGCardLocation::Graveyard);

        const FGuid PilotId = AddCardFromDefinitionAndReturnId(
            PilotDefinition,
            0,
            ETCGCardLocation::Graveyard);

        FTCGCardInstance* Destroyer = GameState->FindCardInstance(DestroyerId);
        FTCGCardInstance* TargetTop = GameState->FindCardInstance(TargetTopId);
        FTCGCardInstance* SourceMaterial = GameState->FindCardInstance(SourceMaterialId);

        if (!Destroyer || !TargetTop || !SourceMaterial || !MachineId.IsValid() || !PilotId.IsValid())
        {
            UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play wrong material count setup failed"));
            GameState->EndMatch(ETCGMatchResult::Draw);
            return;
        }

        Destroyer->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
        Destroyer->StackId = FGuid::NewGuid();
        Destroyer->StackIndex = 0;

        const FGuid DestroyedStackId = FGuid::NewGuid();
        const FName DestroyedZoneId = ATCG_GameState::GetFieldZoneId(0, 1);

        TargetTop->ZoneId = DestroyedZoneId;
        TargetTop->StackId = DestroyedStackId;
        TargetTop->StackIndex = 3;

        auto AddMaterialUnderTarget = [GameState, DestroyedStackId, DestroyedZoneId](FName CardDefinitionId, int32 StackIndex)
        {
            FTCGCardInstance& Material = GameState->AddCardInstance(
                CardDefinitionId,
                ETCGCardElement::Earth,
                1,
                0,
                ETCGCardLocation::Board);

            Material.ZoneId = DestroyedZoneId;
            Material.StackId = DestroyedStackId;
            Material.StackIndex = StackIndex;
            return Material.CardInstanceId;
        };

        const FGuid UnderMatAId = AddMaterialUnderTarget("Debug_WrongMaterialCount_UnderA", 0);
        const FGuid OverMatBId = AddMaterialUnderTarget("Debug_WrongMaterialCount_OverB", 2);

        SourceMaterial = GameState->FindCardInstance(SourceMaterialId);
        if (!SourceMaterial)
        {
            UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play wrong material count setup failed SourceMissingAfterMaterials"));
            GameState->EndMatch(ETCGMatchResult::Draw);
            return;
        }

        SourceMaterial->ZoneId = DestroyedZoneId;
        SourceMaterial->StackId = DestroyedStackId;
        SourceMaterial->StackIndex = 1;

        Destroyer = GameState->FindCardInstance(DestroyerId);

        TArray<FTCGEffectChainEntry> DestroyChain;
        TArray<FTCGCardEffectRef> DestroyEffectRefs;
        if (Destroyer)
        {
            GameState->GetPrintedEffectRefsForCard(*Destroyer, DestroyEffectRefs);
        }

        for (const FTCGCardEffectRef& EffectRef : DestroyEffectRefs)
        {
            if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnAttack))
            {
                GameState->AddCardEffectRefToChain(DestroyChain, DestroyerId, TargetTopId, EffectRef);
            }
        }

        const bool bResolvedDestroyChain = GameState->ResolveEffectChain(DestroyChain);

        const FTCGCardInstance* TargetTopAfter = GameState->FindCardInstance(TargetTopId);
        const FTCGCardInstance* SourceMaterialAfter = GameState->FindCardInstance(SourceMaterialId);
        const FTCGCardInstance* MachineAfter = GameState->FindCardInstance(MachineId);
        const FTCGCardInstance* PilotAfter = GameState->FindCardInstance(PilotId);
        const FTCGCardInstance* UnderMatAAfter = GameState->FindCardInstance(UnderMatAId);
        const FTCGCardInstance* OverMatBAfter = GameState->FindCardInstance(OverMatBId);

        const bool bTargetDestroyed =
            TargetTopAfter
            && TargetTopAfter->Location == ETCGCardLocation::Graveyard;

        const bool bSourceMaterialInGraveyard =
            SourceMaterialAfter
            && SourceMaterialAfter->Location == ETCGCardLocation::Graveyard;

        const bool bOtherMaterialsInGraveyard =
            UnderMatAAfter
            && OverMatBAfter
            && UnderMatAAfter->Location == ETCGCardLocation::Graveyard
            && OverMatBAfter->Location == ETCGCardLocation::Graveyard;

        const bool bMachineStayedGraveyard =
            MachineAfter
            && MachineAfter->Location == ETCGCardLocation::Graveyard;

        const bool bPilotStayedGraveyard =
            PilotAfter
            && PilotAfter->Location == ETCGCardLocation::Graveyard;

        const bool bExpectedAll =
            DestroyChain.Num() == 1
            && bResolvedDestroyChain
            && bTargetDestroyed
            && bSourceMaterialInGraveyard
            && bOtherMaterialsInGraveyard
            && bMachineStayedGraveyard
            && bPilotStayedGraveyard;

        UE_LOG(LogTemp, Warning,
            TEXT("TCG Debug: CardEffectMaterialGraveyardPlayWrongMaterialCount summary ChainCount=%d DestroyResolved=%s TargetDestroyed=%s SourceMaterialInGraveyard=%s OtherMaterialsInGraveyard=%s MachineStayedGraveyard=%s PilotStayedGraveyard=%s ExpectedAll=%s"),
            DestroyChain.Num(),
            bResolvedDestroyChain ? TEXT("true") : TEXT("false"),
            bTargetDestroyed ? TEXT("true") : TEXT("false"),
            bSourceMaterialInGraveyard ? TEXT("true") : TEXT("false"),
            bOtherMaterialsInGraveyard ? TEXT("true") : TEXT("false"),
            bMachineStayedGraveyard ? TEXT("true") : TEXT("false"),
            bPilotStayedGraveyard ? TEXT("true") : TEXT("false"),
            bExpectedAll ? TEXT("true") : TEXT("false"));

        GameState->EndMatch(ETCGMatchResult::Draw);
        return;
    }

    if (DebugRunnerScenario == ETCGDebugRunnerScenario::CardEffectMaterialGraveyardPlayBattleNoTrigger)
    {
        UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play battle no trigger scenario start"));

        GameState->MatchCards.Empty();
        GameState->SetMatchResult(ETCGMatchResult::None);
        GameState->SetPhase(ETCGMatchPhase::Battle);
        GameState->RoundNumber = 1;
        GameState->TurnNumber = 1;
        GameState->PlacementStepIndex = 0;
        GameState->SetCurrentTurnPlayer(INDEX_NONE);
        GameState->ClearPendingDiscardChoice();
        GameState->ClearPendingGraveyardToDeckChoice();

        GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
        {
            return Definition
                && (Definition->CardDefinitionId == "Debug_BattleNoTrigger_Attacker"
                    || Definition->CardDefinitionId == "Debug_BattleNoTrigger_TargetTop"
                    || Definition->CardDefinitionId == "Debug_BattleNoTrigger_SourceMachine"
                    || Definition->CardDefinitionId == "Debug_BattleNoTrigger_Machine"
                    || Definition->CardDefinitionId == "Debug_BattleNoTrigger_Pilot");
        });

        auto MakeDefinition = [GameState](
            FName CardDefinitionId,
            const TCHAR* DisplayName,
            ETCGCardElement Element,
            int32 BaseAttack)
        {
            UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
            Definition->CardDefinitionId = CardDefinitionId;
            Definition->DisplayName = FText::FromString(DisplayName);
            Definition->Element = Element;
            Definition->BaseAttack = BaseAttack;
            return Definition;
        };

        UTCG_CardDefinition* AttackerDefinition = MakeDefinition(
            "Debug_BattleNoTrigger_Attacker",
            TEXT("Debug Battle No Trigger Attacker"),
            ETCGCardElement::Dark,
            10);

        UTCG_CardDefinition* TargetTopDefinition = MakeDefinition(
            "Debug_BattleNoTrigger_TargetTop",
            TEXT("Debug Battle No Trigger Target Top"),
            ETCGCardElement::Light,
            1);

        UTCG_CardDefinition* SourceMaterialDefinition = MakeDefinition(
            "Debug_BattleNoTrigger_SourceMachine",
            TEXT("Debug Battle No Trigger Source Machine"),
            ETCGCardElement::Light,
            1);

        FTCGCardEffectRef RecoveryEffect;
        RecoveryEffect.Trigger = ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect;
        RecoveryEffect.bOptional = true;
        RecoveryEffect.TriggerFilter.bRequireMaterialCount = true;
        RecoveryEffect.TriggerFilter.RequiredMaterialCount = 2;

        FTCGEffectStep PlayMachineStep;
        PlayMachineStep.StepType = ETCGEffectStepType::PlayGraveyardCardToEmptyZone;
        PlayMachineStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
        PlayMachineStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
        PlayMachineStep.TargetFilter.bRequireTopCard = false;
        PlayMachineStep.TargetFilter.NameContains = "Machine";
        RecoveryEffect.Steps.Add(PlayMachineStep);

        FTCGEffectStep PlayPilotStep;
        PlayPilotStep.StepType = ETCGEffectStepType::PlayGraveyardCardToEmptyZone;
        PlayPilotStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
        PlayPilotStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
        PlayPilotStep.TargetFilter.bRequireTopCard = false;
        PlayPilotStep.TargetFilter.NameContains = "Pilot";
        PlayPilotStep.bRequiresPreviousStepSuccess = true;
        RecoveryEffect.Steps.Add(PlayPilotStep);

        SourceMaterialDefinition->Effects.Add(RecoveryEffect);

        UTCG_CardDefinition* MachineDefinition = MakeDefinition(
            "Debug_BattleNoTrigger_Machine",
            TEXT("Debug Battle No Trigger Graveyard Machine"),
            ETCGCardElement::Earth,
            3);

        UTCG_CardDefinition* PilotDefinition = MakeDefinition(
            "Debug_BattleNoTrigger_Pilot",
            TEXT("Debug Battle No Trigger Graveyard Pilot"),
            ETCGCardElement::Wind,
            2);

        GameState->DebugCardDefinitions.Add(AttackerDefinition);
        GameState->DebugCardDefinitions.Add(TargetTopDefinition);
        GameState->DebugCardDefinitions.Add(SourceMaterialDefinition);
        GameState->DebugCardDefinitions.Add(MachineDefinition);
        GameState->DebugCardDefinitions.Add(PilotDefinition);

        auto AddCardFromDefinitionAndReturnId = [GameState](
            const UTCG_CardDefinition* Definition,
            int32 OwnerPlayerIndex,
            ETCGCardLocation StartingLocation)
        {
            FTCGCardInstance* Card = GameState->AddCardInstanceFromDefinition(
                Definition,
                OwnerPlayerIndex,
                StartingLocation);

            return Card ? Card->CardInstanceId : FGuid();
        };

        const FGuid AttackerId = AddCardFromDefinitionAndReturnId(
            AttackerDefinition,
            0,
            ETCGCardLocation::Board);

        const FGuid TargetTopId = AddCardFromDefinitionAndReturnId(
            TargetTopDefinition,
            1,
            ETCGCardLocation::Board);

        const FGuid SourceMaterialId = AddCardFromDefinitionAndReturnId(
            SourceMaterialDefinition,
            1,
            ETCGCardLocation::Board);

        const FGuid MachineId = AddCardFromDefinitionAndReturnId(
            MachineDefinition,
            1,
            ETCGCardLocation::Graveyard);

        const FGuid PilotId = AddCardFromDefinitionAndReturnId(
            PilotDefinition,
            1,
            ETCGCardLocation::Graveyard);

        FTCGCardInstance* Attacker = GameState->FindCardInstance(AttackerId);
        FTCGCardInstance* TargetTop = GameState->FindCardInstance(TargetTopId);
        FTCGCardInstance* SourceMaterial = GameState->FindCardInstance(SourceMaterialId);

        if (!Attacker || !TargetTop || !SourceMaterial || !MachineId.IsValid() || !PilotId.IsValid())
        {
            UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play battle no trigger setup failed"));
            GameState->EndMatch(ETCGMatchResult::Draw);
            return;
        }

        const FName AttackerZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
        const FName TargetZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
        const FGuid TargetStackId = FGuid::NewGuid();

        Attacker->ZoneId = AttackerZoneId;
        Attacker->StackId = FGuid::NewGuid();
        Attacker->StackIndex = 0;

        TargetTop->ZoneId = TargetZoneId;
        TargetTop->StackId = TargetStackId;
        TargetTop->StackIndex = 3;

        auto AddMaterialUnderTarget = [GameState, TargetStackId, TargetZoneId](FName CardDefinitionId, int32 StackIndex)
        {
            FTCGCardInstance& Material = GameState->AddCardInstance(
                CardDefinitionId,
                ETCGCardElement::Earth,
                1,
                1,
                ETCGCardLocation::Board);

            Material.ZoneId = TargetZoneId;
            Material.StackId = TargetStackId;
            Material.StackIndex = StackIndex;
            return Material.CardInstanceId;
        };

        const FGuid UnderMatAId = AddMaterialUnderTarget("Debug_BattleNoTrigger_UnderA", 0);
        const FGuid UnderMatBId = AddMaterialUnderTarget("Debug_BattleNoTrigger_UnderB", 1);

        SourceMaterial = GameState->FindCardInstance(SourceMaterialId);
        if (!SourceMaterial)
        {
            UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play battle no trigger setup failed SourceMissingAfterMaterials"));
            GameState->EndMatch(ETCGMatchResult::Draw);
            return;
        }

        SourceMaterial->ZoneId = TargetZoneId;
        SourceMaterial->StackId = TargetStackId;
        SourceMaterial->StackIndex = 2;

        const bool bBattleResolved = GameState->ResolveBattleBetweenZones(
            AttackerZoneId,
            TargetZoneId);

        const FTCGCardInstance* TargetTopAfter = GameState->FindCardInstance(TargetTopId);
        const FTCGCardInstance* SourceMaterialAfter = GameState->FindCardInstance(SourceMaterialId);
        const FTCGCardInstance* MachineAfter = GameState->FindCardInstance(MachineId);
        const FTCGCardInstance* PilotAfter = GameState->FindCardInstance(PilotId);
        const FTCGCardInstance* UnderMatAAfter = GameState->FindCardInstance(UnderMatAId);
        const FTCGCardInstance* UnderMatBAfter = GameState->FindCardInstance(UnderMatBId);

        const bool bTargetDestroyed =
            TargetTopAfter
            && TargetTopAfter->Location == ETCGCardLocation::Graveyard;

        const bool bSourceMaterialInGraveyard =
            SourceMaterialAfter
            && SourceMaterialAfter->Location == ETCGCardLocation::Graveyard;

        const bool bUnderMaterialsInGraveyard =
            UnderMatAAfter
            && UnderMatBAfter
            && UnderMatAAfter->Location == ETCGCardLocation::Graveyard
            && UnderMatBAfter->Location == ETCGCardLocation::Graveyard;

        const bool bMachineStayedGraveyard =
            MachineAfter
            && MachineAfter->Location == ETCGCardLocation::Graveyard;

        const bool bPilotStayedGraveyard =
            PilotAfter
            && PilotAfter->Location == ETCGCardLocation::Graveyard;

        const bool bExpectedAll =
            bBattleResolved
            && bTargetDestroyed
            && bSourceMaterialInGraveyard
            && bUnderMaterialsInGraveyard
            && bMachineStayedGraveyard
            && bPilotStayedGraveyard;

        UE_LOG(LogTemp, Warning,
            TEXT("TCG Debug: CardEffectMaterialGraveyardPlayBattleNoTrigger summary BattleResolved=%s TargetDestroyed=%s SourceMaterialInGraveyard=%s UnderMaterialsInGraveyard=%s MachineStayedGraveyard=%s PilotStayedGraveyard=%s ExpectedAll=%s"),
            bBattleResolved ? TEXT("true") : TEXT("false"),
            bTargetDestroyed ? TEXT("true") : TEXT("false"),
            bSourceMaterialInGraveyard ? TEXT("true") : TEXT("false"),
            bUnderMaterialsInGraveyard ? TEXT("true") : TEXT("false"),
            bMachineStayedGraveyard ? TEXT("true") : TEXT("false"),
            bPilotStayedGraveyard ? TEXT("true") : TEXT("false"),
            bExpectedAll ? TEXT("true") : TEXT("false"));

        GameState->EndMatch(ETCGMatchResult::Draw);
        return;
    }

    if (DebugRunnerScenario == ETCGDebugRunnerScenario::CardEffectMaterialGraveyardPlay)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Battle);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->SetCurrentTurnPlayer(INDEX_NONE);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& (Definition->CardDefinitionId == "Debug_CardEffectMaterial_Destroyer"
					|| Definition->CardDefinitionId == "Debug_CardEffectMaterial_TargetTop"
					|| Definition->CardDefinitionId == "Debug_CardEffectMaterial_RecoveryMaterial"
					|| Definition->CardDefinitionId == "Debug_CardEffectMaterial_Machine"
					|| Definition->CardDefinitionId == "Debug_CardEffectMaterial_Pilot"
					|| Definition->CardDefinitionId == "Debug_CardEffectMaterial_SourceMachine");
		});

		auto MakeDefinition = [GameState](
			FName CardDefinitionId,
			const TCHAR* DisplayName,
			ETCGCardElement Element,
			int32 BaseAttack)
		{
			UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
			Definition->CardDefinitionId = CardDefinitionId;
			Definition->DisplayName = FText::FromString(DisplayName);
			Definition->Element = Element;
			Definition->BaseAttack = BaseAttack;
			return Definition;
		};

		UTCG_CardDefinition* DestroyerDefinition = MakeDefinition(
			"Debug_CardEffectMaterial_Destroyer",
			TEXT("Debug Card Effect Material Destroyer"),
			ETCGCardElement::Dark,
			9);

		FTCGCardEffectRef DestroyEffect;
		DestroyEffect.Trigger = ETCGEffectTrigger::OnAttack;
		DestroyEffect.bOptional = false;

		FTCGEffectStep DestroyStep;
		DestroyStep.StepType = ETCGEffectStepType::DestroyUnit;
		DestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		DestroyEffect.Steps.Add(DestroyStep);

		DestroyerDefinition->Effects.Add(DestroyEffect);

		UTCG_CardDefinition* RecoveryMaterialDefinition = MakeDefinition(
			"Debug_CardEffectMaterial_SourceMachine",
			TEXT("Debug Source Machine Material"),
			ETCGCardElement::Light,
			1);

		FTCGCardEffectRef RecoveryEffect;
		RecoveryEffect.Trigger = ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect;
		RecoveryEffect.bOptional = true;
		RecoveryEffect.TriggerFilter.bRequireMaterialCount = true;
		RecoveryEffect.TriggerFilter.RequiredMaterialCount = 2;

		FTCGEffectStep PlayMachineStep;
		PlayMachineStep.StepType = ETCGEffectStepType::PlayGraveyardCardToEmptyZone;
		PlayMachineStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		PlayMachineStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		PlayMachineStep.TargetFilter.bRequireTopCard = false;
		PlayMachineStep.TargetFilter.NameContains = "Machine";
		PlayMachineStep.TargetFilter.bExcludeSourceCard = true;
		RecoveryEffect.Steps.Add(PlayMachineStep);

		FTCGEffectStep PlayPilotStep;
		PlayPilotStep.StepType = ETCGEffectStepType::PlayGraveyardCardToEmptyZone;
		PlayPilotStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		PlayPilotStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		PlayPilotStep.TargetFilter.bRequireTopCard = false;
		PlayPilotStep.TargetFilter.NameContains = "Pilot";
		PlayPilotStep.bRequiresPreviousStepSuccess = true;
		RecoveryEffect.Steps.Add(PlayPilotStep);

		RecoveryMaterialDefinition->Effects.Add(RecoveryEffect);

		UTCG_CardDefinition* TargetTopDefinition = MakeDefinition(
			"Debug_CardEffectMaterial_TargetTop",
			TEXT("Debug Card Effect Material Target Top"),
			ETCGCardElement::Light,
			1);

		UTCG_CardDefinition* MachineDefinition = MakeDefinition(
			"Debug_CardEffectMaterial_Machine",
			TEXT("Debug Graveyard Machine"),
			ETCGCardElement::Earth,
			3);

		UTCG_CardDefinition* PilotDefinition = MakeDefinition(
			"Debug_CardEffectMaterial_Pilot",
			TEXT("Debug Graveyard Pilot"),
			ETCGCardElement::Wind,
			2);

		GameState->DebugCardDefinitions.Add(DestroyerDefinition);
		GameState->DebugCardDefinitions.Add(RecoveryMaterialDefinition);
		GameState->DebugCardDefinitions.Add(TargetTopDefinition);
		GameState->DebugCardDefinitions.Add(MachineDefinition);
		GameState->DebugCardDefinitions.Add(PilotDefinition);

		auto AddCardFromDefinitionAndReturnId = [GameState](
			const UTCG_CardDefinition* Definition,
			int32 OwnerPlayerIndex,
			ETCGCardLocation StartingLocation)
		{
			FTCGCardInstance* Card = GameState->AddCardInstanceFromDefinition(
				Definition,
				OwnerPlayerIndex,
				StartingLocation);

			return Card ? Card->CardInstanceId : FGuid();
		};

		const FGuid DestroyerId = AddCardFromDefinitionAndReturnId(
			DestroyerDefinition,
			0,
			ETCGCardLocation::Board);

		const FGuid TargetTopId = AddCardFromDefinitionAndReturnId(
			TargetTopDefinition,
			0,
			ETCGCardLocation::Board);

		const FGuid RecoveryMaterialId = AddCardFromDefinitionAndReturnId(
			RecoveryMaterialDefinition,
			0,
			ETCGCardLocation::Board);

		const FGuid MachineId = AddCardFromDefinitionAndReturnId(
			MachineDefinition,
			0,
			ETCGCardLocation::Graveyard);

		const FGuid PilotId = AddCardFromDefinitionAndReturnId(
			PilotDefinition,
			0,
			ETCGCardLocation::Graveyard);

		FTCGCardInstance* Destroyer = GameState->FindCardInstance(DestroyerId);
		FTCGCardInstance* TargetTop = GameState->FindCardInstance(TargetTopId);
		FTCGCardInstance* RecoveryMaterial = GameState->FindCardInstance(RecoveryMaterialId);

		if (!Destroyer || !TargetTop || !RecoveryMaterial || !MachineId.IsValid() || !PilotId.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		Destroyer->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		Destroyer->StackId = FGuid::NewGuid();
		Destroyer->StackIndex = 0;

		const FGuid DestroyedStackId = FGuid::NewGuid();
		const FName DestroyedZoneId = ATCG_GameState::GetFieldZoneId(0, 1);

		TargetTop->ZoneId = DestroyedZoneId;
		TargetTop->StackId = DestroyedStackId;
		TargetTop->StackIndex = 3;

		auto AddMaterialUnderTarget = [GameState, DestroyedStackId, DestroyedZoneId](FName CardDefinitionId, int32 StackIndex)
		{
			FTCGCardInstance& Material = GameState->AddCardInstance(
				CardDefinitionId,
				ETCGCardElement::Earth,
				1,
				0,
				ETCGCardLocation::Board);

			Material.ZoneId = DestroyedZoneId;
			Material.StackId = DestroyedStackId;
			Material.StackIndex = StackIndex;
			return Material.CardInstanceId;
		};

		const FGuid UnderMatAId = AddMaterialUnderTarget("Debug_CardEffectMaterial_UnderA", 0);
		const FGuid UnderMatBId = AddMaterialUnderTarget("Debug_CardEffectMaterial_UnderB", 1);

		RecoveryMaterial = GameState->FindCardInstance(RecoveryMaterialId);
		if (!RecoveryMaterial)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Card effect material graveyard play setup failed RecoveryMissingAfterMaterials"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		RecoveryMaterial->ZoneId = DestroyedZoneId;
		RecoveryMaterial->StackId = DestroyedStackId;
		RecoveryMaterial->StackIndex = 2;

		Destroyer = GameState->FindCardInstance(DestroyerId);

		TArray<FTCGEffectChainEntry> DestroyChain;
		TArray<FTCGCardEffectRef> DestroyEffectRefs;
		if (Destroyer)
		{
			GameState->GetPrintedEffectRefsForCard(*Destroyer, DestroyEffectRefs);
		}

		for (const FTCGCardEffectRef& EffectRef : DestroyEffectRefs)
		{
			if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnAttack))
			{
				GameState->AddCardEffectRefToChain(DestroyChain, DestroyerId, TargetTopId, EffectRef);
			}
		}

		const bool bResolvedDestroyChain = GameState->ResolveEffectChain(DestroyChain);

		const FTCGCardInstance* TargetTopAfter = GameState->FindCardInstance(TargetTopId);
		const FTCGCardInstance* RecoveryAfter = GameState->FindCardInstance(RecoveryMaterialId);
		const FTCGCardInstance* MachineAfter = GameState->FindCardInstance(MachineId);
		const FTCGCardInstance* PilotAfter = GameState->FindCardInstance(PilotId);
		const FTCGCardInstance* UnderMatAAfter = GameState->FindCardInstance(UnderMatAId);
		const FTCGCardInstance* UnderMatBAfter = GameState->FindCardInstance(UnderMatBId);

		const bool bTargetDestroyed =
			TargetTopAfter
			&& TargetTopAfter->Location == ETCGCardLocation::Graveyard;

		const bool bRecoveryInGraveyard =
			RecoveryAfter
			&& RecoveryAfter->Location == ETCGCardLocation::Graveyard;

		const bool bUnderMaterialsInGraveyard =
			UnderMatAAfter
			&& UnderMatBAfter
			&& UnderMatAAfter->Location == ETCGCardLocation::Graveyard
			&& UnderMatBAfter->Location == ETCGCardLocation::Graveyard;

		const bool bMachinePlayed =
			MachineAfter
			&& MachineAfter->Location == ETCGCardLocation::Board
			&& MachineAfter->ZoneId == ATCG_GameState::GetFieldZoneId(0, 1);

		const bool bPilotPlayed =
			PilotAfter
			&& PilotAfter->Location == ETCGCardLocation::Board
			&& PilotAfter->ZoneId == ATCG_GameState::GetFieldZoneId(0, 2);

		const bool bExpectedAll =
			DestroyChain.Num() == 1
			&& bResolvedDestroyChain
			&& bTargetDestroyed
			&& bRecoveryInGraveyard
			&& bUnderMaterialsInGraveyard
			&& bMachinePlayed
			&& bPilotPlayed;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: CardEffectMaterialGraveyardPlay summary ChainCount=%d DestroyResolved=%s TargetDestroyed=%s RecoveryInGraveyard=%s UnderMaterialsInGraveyard=%s MachinePlayed=%s PilotPlayed=%s ExpectedAll=%s"),
			DestroyChain.Num(),
			bResolvedDestroyChain ? TEXT("true") : TEXT("false"),
			bTargetDestroyed ? TEXT("true") : TEXT("false"),
			bRecoveryInGraveyard ? TEXT("true") : TEXT("false"),
			bUnderMaterialsInGraveyard ? TEXT("true") : TEXT("false"),
			bMachinePlayed ? TEXT("true") : TEXT("false"),
			bPilotPlayed ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::MatchingMaterialDestroyNoTargets)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Matching material destroy no targets scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Battle);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->SetCurrentTurnPlayer(INDEX_NONE);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& (Definition->CardDefinitionId == "Debug_MatchingMaterialDestroy_NoTargets_Attacker"
					|| Definition->CardDefinitionId == "Debug_MatchingMaterialDestroy_NoTargets_OwnUnit");
		});

		auto MakeDefinition = [GameState](
			FName CardDefinitionId,
			const TCHAR* DisplayName,
			ETCGCardElement Element,
			int32 BaseAttack)
		{
			UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
			Definition->CardDefinitionId = CardDefinitionId;
			Definition->DisplayName = FText::FromString(DisplayName);
			Definition->Element = Element;
			Definition->BaseAttack = BaseAttack;
			return Definition;
		};

		UTCG_CardDefinition* AttackerDefinition = MakeDefinition(
			"Debug_MatchingMaterialDestroy_NoTargets_Attacker",
			TEXT("Debug Matching Material Destroy No Targets Attacker"),
			ETCGCardElement::Dark,
			10);

		FTCGCardEffectRef AttackEffect;
		AttackEffect.Trigger = ETCGEffectTrigger::OnAttack;
		AttackEffect.bOptional = true;
		AttackEffect.TriggerFilter.bRequireTopCard = true;

		FTCGEffectStep SelectOwnUnitStep;
		SelectOwnUnitStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectOwnUnitStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		SelectOwnUnitStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
		SelectOwnUnitStep.TargetFilter.bRequireTopCard = true;
		SelectOwnUnitStep.TargetFilter.NameContains = "NoTargets_OwnUnit";
		AttackEffect.Steps.Add(SelectOwnUnitStep);

		FTCGEffectStep SelectOpponentUnitStep;
		SelectOpponentUnitStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectOpponentUnitStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
		SelectOpponentUnitStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
		SelectOpponentUnitStep.TargetFilter.bRequireTopCard = true;
		SelectOpponentUnitStep.TargetFilter.bRequireSameMaterialCountAsFirstSelectedTarget = true;
		SelectOpponentUnitStep.TargetFilter.NameContains = "NoTargets_OpponentUnit";
		SelectOpponentUnitStep.bRequiresPreviousStepSuccess = true;
		AttackEffect.Steps.Add(SelectOpponentUnitStep);

		FTCGEffectStep DestroyMatchingStep;
		DestroyMatchingStep.StepType = ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount;
		DestroyMatchingStep.bRequiresPreviousStepSuccess = true;
		AttackEffect.Steps.Add(DestroyMatchingStep);

		AttackerDefinition->Effects.Add(AttackEffect);

		UTCG_CardDefinition* OwnUnitDefinition = MakeDefinition(
			"Debug_MatchingMaterialDestroy_NoTargets_OwnUnit",
			TEXT("Debug No Targets Own Unit"),
			ETCGCardElement::Light,
			1);

		GameState->DebugCardDefinitions.Add(AttackerDefinition);
		GameState->DebugCardDefinitions.Add(OwnUnitDefinition);

		FTCGCardInstance* AttackerCard = GameState->AddCardInstanceFromDefinition(
			AttackerDefinition,
			0,
			ETCGCardLocation::Board);
		const FGuid AttackerId = AttackerCard ? AttackerCard->CardInstanceId : FGuid();

		FTCGCardInstance* OwnUnit = GameState->AddCardInstanceFromDefinition(
			OwnUnitDefinition,
			0,
			ETCGCardLocation::Board);
		const FGuid OwnUnitId = OwnUnit ? OwnUnit->CardInstanceId : FGuid();

		if (!AttackerCard || !OwnUnit || !AttackerId.IsValid() || !OwnUnitId.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Matching material destroy no targets setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		AttackerCard->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		AttackerCard->StackId = FGuid::NewGuid();
		AttackerCard->StackIndex = 0;

		OwnUnit->ZoneId = ATCG_GameState::GetFieldZoneId(0, 1);
		OwnUnit->StackId = FGuid::NewGuid();
		OwnUnit->StackIndex = 2;

		auto AddMaterialUnderUnit = [GameState](const FGuid& TopUnitId, FName MaterialName, int32 OwnerPlayerIndex, int32 StackIndex)
		{
			FTCGCardInstance* TopUnit = GameState->FindCardInstance(TopUnitId);
			if (!TopUnit)
			{
				return FGuid();
			}

			FTCGCardInstance& Material = GameState->AddCardInstance(
				MaterialName,
				ETCGCardElement::Earth,
				1,
				OwnerPlayerIndex,
				ETCGCardLocation::Board);

			Material.ZoneId = TopUnit->ZoneId;
			Material.StackId = TopUnit->StackId;
			Material.StackIndex = StackIndex;
			return Material.CardInstanceId;
		};

		AddMaterialUnderUnit(OwnUnitId, "Debug_MatchingMaterialDestroy_NoTargets_OwnMatA", 0, 0);
		AddMaterialUnderUnit(OwnUnitId, "Debug_MatchingMaterialDestroy_NoTargets_OwnMatB", 0, 1);

		const FGuid OpponentUnitId = AddDebugBoardUnit(
			"Debug_MatchingMaterialDestroy_NoTargets_OpponentUnit",
			ETCGCardElement::Water,
			1,
			1,
			0);

		FTCGCardInstance* OpponentUnit = GameState->FindCardInstance(OpponentUnitId);
		if (OpponentUnit)
		{
			OpponentUnit->StackIndex = 1;
		}

		AddMaterialUnderUnit(OpponentUnitId, "Debug_MatchingMaterialDestroy_NoTargets_OppMatA", 1, 0);

		TArray<FTCGEffectChainEntry> AttackChain;
		TArray<FTCGCardEffectRef> AttackEffectRefs;
		GameState->GetPrintedEffectRefsForCard(*AttackerCard, AttackEffectRefs);

		for (const FTCGCardEffectRef& EffectRef : AttackEffectRefs)
		{
			if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnAttack))
			{
				GameState->AddCardEffectRefToChain(AttackChain, AttackerId, OpponentUnitId, EffectRef);
			}
		}

		const int32 OwnMaterials = CountMaterialsUnderUnit(OwnUnitId);
		const int32 OpponentMaterials = CountMaterialsUnderUnit(OpponentUnitId);
		const bool bChainEmpty = AttackChain.Num() == 0;

		const FTCGCardInstance* OwnAfter = GameState->FindCardInstance(OwnUnitId);
		const FTCGCardInstance* OpponentAfter = GameState->FindCardInstance(OpponentUnitId);

		const bool bOwnStayedBoard =
			OwnAfter
			&& OwnAfter->Location == ETCGCardLocation::Board;

		const bool bOpponentStayedBoard =
			OpponentAfter
			&& OpponentAfter->Location == ETCGCardLocation::Board;

		const bool bExpectedAll =
			bChainEmpty
			&& OwnMaterials == 2
			&& OpponentMaterials == 1
			&& bOwnStayedBoard
			&& bOpponentStayedBoard;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: MatchingMaterialDestroyNoTargets summary ChainCount=%d OwnMaterials=%d OpponentMaterials=%d OwnStayed=%s OpponentStayed=%s ExpectedAll=%s"),
			AttackChain.Num(),
			OwnMaterials,
			OpponentMaterials,
			bOwnStayedBoard ? TEXT("true") : TEXT("false"),
			bOpponentStayedBoard ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::MatchingMaterialDestroy)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Matching material destroy scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Battle);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->SetCurrentTurnPlayer(INDEX_NONE);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& (Definition->CardDefinitionId == "Debug_MatchingMaterialDestroy_Attacker"
					|| Definition->CardDefinitionId == "Debug_MatchingMaterialDestroy_ProtectedOwnUnit");
		});

		auto MakeDefinition = [GameState](
			FName CardDefinitionId,
			const TCHAR* DisplayName,
			ETCGCardElement Element,
			int32 BaseAttack)
		{
			UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
			Definition->CardDefinitionId = CardDefinitionId;
			Definition->DisplayName = FText::FromString(DisplayName);
			Definition->Element = Element;
			Definition->BaseAttack = BaseAttack;
			return Definition;
		};

		UTCG_CardDefinition* AttackerDefinition = MakeDefinition(
			"Debug_MatchingMaterialDestroy_Attacker",
			TEXT("Debug Matching Material Destroy Attacker"),
			ETCGCardElement::Dark,
			10);

		FTCGCardEffectRef AttackEffect;
		AttackEffect.Trigger = ETCGEffectTrigger::OnAttack;
		AttackEffect.bOptional = true;
		AttackEffect.TriggerFilter.bRequireTopCard = true;

		FTCGEffectStep SelectOwnUnitStep;
		SelectOwnUnitStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectOwnUnitStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		SelectOwnUnitStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
		SelectOwnUnitStep.TargetFilter.bRequireTopCard = true;
		SelectOwnUnitStep.TargetFilter.NameContains = "ProtectedOwnUnit";
		AttackEffect.Steps.Add(SelectOwnUnitStep);

		FTCGEffectStep SelectOpponentUnitStep;
		SelectOpponentUnitStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectOpponentUnitStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
		SelectOpponentUnitStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
		SelectOpponentUnitStep.TargetFilter.bRequireTopCard = true;
		SelectOpponentUnitStep.TargetFilter.bRequireSameMaterialCountAsFirstSelectedTarget = true;
		SelectOpponentUnitStep.TargetFilter.NameContains = "TargetOpponentUnit";
		SelectOpponentUnitStep.bRequiresPreviousStepSuccess = true;
		AttackEffect.Steps.Add(SelectOpponentUnitStep);

		FTCGEffectStep DestroyMatchingStep;
		DestroyMatchingStep.StepType = ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount;
		DestroyMatchingStep.bRequiresPreviousStepSuccess = true;
		AttackEffect.Steps.Add(DestroyMatchingStep);

		AttackerDefinition->Effects.Add(AttackEffect);

		UTCG_CardDefinition* ProtectedOwnDefinition = MakeDefinition(
			"Debug_MatchingMaterialDestroy_ProtectedOwnUnit",
			TEXT("Debug Protected Own Unit"),
			ETCGCardElement::Light,
			1);

		FTCGCardEffectRef CannotDestroyEffect;
		CannotDestroyEffect.Trigger = ETCGEffectTrigger::None;

		FTCGEffectStep CannotDestroyStep;
		CannotDestroyStep.StepType = ETCGEffectStepType::CannotBeDestroyedByCardEffects;
		CannotDestroyEffect.Steps.Add(CannotDestroyStep);

		ProtectedOwnDefinition->Effects.Add(CannotDestroyEffect);

		GameState->DebugCardDefinitions.Add(AttackerDefinition);
		GameState->DebugCardDefinitions.Add(ProtectedOwnDefinition);

		FTCGCardInstance* AttackerCard = GameState->AddCardInstanceFromDefinition(
			AttackerDefinition,
			0,
			ETCGCardLocation::Board);
		const FGuid AttackerId = AttackerCard ? AttackerCard->CardInstanceId : FGuid();

		FTCGCardInstance* ProtectedOwnUnit = GameState->AddCardInstanceFromDefinition(
			ProtectedOwnDefinition,
			0,
			ETCGCardLocation::Board);
		const FGuid ProtectedOwnUnitId = ProtectedOwnUnit ? ProtectedOwnUnit->CardInstanceId : FGuid();

		if (!AttackerCard || !ProtectedOwnUnit || !AttackerId.IsValid() || !ProtectedOwnUnitId.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Matching material destroy setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		AttackerCard->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		AttackerCard->StackId = FGuid::NewGuid();
		AttackerCard->StackIndex = 0;

		ProtectedOwnUnit->ZoneId = ATCG_GameState::GetFieldZoneId(0, 1);
		ProtectedOwnUnit->StackId = FGuid::NewGuid();
		ProtectedOwnUnit->StackIndex = 2;

		auto AddMaterialUnderUnit = [GameState](const FGuid& TopUnitId, FName MaterialName, int32 OwnerPlayerIndex, int32 StackIndex)
		{
			FTCGCardInstance* TopUnit = GameState->FindCardInstance(TopUnitId);
			if (!TopUnit)
			{
				return FGuid();
			}

			FTCGCardInstance& Material = GameState->AddCardInstance(
				MaterialName,
				ETCGCardElement::Earth,
				1,
				OwnerPlayerIndex,
				ETCGCardLocation::Board);

			Material.ZoneId = TopUnit->ZoneId;
			Material.StackId = TopUnit->StackId;
			Material.StackIndex = StackIndex;
			return Material.CardInstanceId;
		};

		AddMaterialUnderUnit(ProtectedOwnUnitId, "Debug_MatchingMaterialDestroy_OwnMatA", 0, 0);
		AddMaterialUnderUnit(ProtectedOwnUnitId, "Debug_MatchingMaterialDestroy_OwnMatB", 0, 1);

		const FGuid TargetOpponentUnitId = AddDebugBoardUnit(
			"Debug_MatchingMaterialDestroy_TargetOpponentUnit",
			ETCGCardElement::Water,
			1,
			1,
			0);

		FTCGCardInstance* TargetOpponentUnit = GameState->FindCardInstance(TargetOpponentUnitId);
		if (TargetOpponentUnit)
		{
			TargetOpponentUnit->StackIndex = 2;
		}

		AddMaterialUnderUnit(TargetOpponentUnitId, "Debug_MatchingMaterialDestroy_OppMatA", 1, 0);
		AddMaterialUnderUnit(TargetOpponentUnitId, "Debug_MatchingMaterialDestroy_OppMatB", 1, 1);

		const FGuid WrongOpponentUnitId = AddDebugBoardUnit(
			"Debug_MatchingMaterialDestroy_WrongOpponentUnit",
			ETCGCardElement::Water,
			1,
			1,
			2);

		FTCGCardInstance* WrongOpponentUnit = GameState->FindCardInstance(WrongOpponentUnitId);
		if (WrongOpponentUnit)
		{
			WrongOpponentUnit->StackIndex = 1;
		}

		AddMaterialUnderUnit(WrongOpponentUnitId, "Debug_MatchingMaterialDestroy_WrongOppMatA", 1, 0);

		const int32 OwnMaterialsBefore = CountMaterialsUnderUnit(ProtectedOwnUnitId);
		const int32 TargetOpponentMaterialsBefore = CountMaterialsUnderUnit(TargetOpponentUnitId);
		const int32 WrongOpponentMaterialsBefore = CountMaterialsUnderUnit(WrongOpponentUnitId);

		const bool bResolvedBattle = GameState->ResolveBattlePhase();

		const FTCGCardInstance* AttackerAfter = GameState->FindCardInstance(AttackerId);
		const FTCGCardInstance* ProtectedOwnAfter = GameState->FindCardInstance(ProtectedOwnUnitId);
		const FTCGCardInstance* TargetOpponentAfter = GameState->FindCardInstance(TargetOpponentUnitId);
		const FTCGCardInstance* WrongOpponentAfter = GameState->FindCardInstance(WrongOpponentUnitId);

		const bool bAttackerStayedBoard =
			AttackerAfter
			&& AttackerAfter->Location == ETCGCardLocation::Board;

		const bool bProtectedOwnStayedBoard =
			ProtectedOwnAfter
			&& ProtectedOwnAfter->Location == ETCGCardLocation::Board;

		const bool bTargetOpponentDestroyed =
			TargetOpponentAfter
			&& TargetOpponentAfter->Location == ETCGCardLocation::Graveyard;

		const bool bWrongOpponentStayedBoard =
			WrongOpponentAfter
			&& WrongOpponentAfter->Location == ETCGCardLocation::Board;

		const bool bExpectedAll =
			bResolvedBattle
			&& OwnMaterialsBefore == 2
			&& TargetOpponentMaterialsBefore == 2
			&& WrongOpponentMaterialsBefore == 1
			&& bAttackerStayedBoard
			&& bProtectedOwnStayedBoard
			&& bTargetOpponentDestroyed
			&& bWrongOpponentStayedBoard;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: MatchingMaterialDestroy summary BattleResolved=%s OwnMaterials=%d TargetOpponentMaterials=%d WrongOpponentMaterials=%d AttackerStayed=%s ProtectedOwnStayed=%s TargetOpponentDestroyed=%s WrongOpponentStayed=%s ExpectedAll=%s"),
			bResolvedBattle ? TEXT("true") : TEXT("false"),
			OwnMaterialsBefore,
			TargetOpponentMaterialsBefore,
			WrongOpponentMaterialsBefore,
			bAttackerStayedBoard ? TEXT("true") : TEXT("false"),
			bProtectedOwnStayedBoard ? TEXT("true") : TEXT("false"),
			bTargetOpponentDestroyed ? TEXT("true") : TEXT("false"),
			bWrongOpponentStayedBoard ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::GraveyardPilotMachineAttach)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Graveyard pilot machine attach scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Placement);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
		GameState->Player1PlacementFieldZonesUsedThisRound.Reset();
		GameState->SetCurrentTurnPlayer(0);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& (Definition->CardDefinitionId == "Debug_GraveyardPilotMachineAttach_Source"
					|| Definition->CardDefinitionId == "Debug_GraveyardPilotMachineAttach_Pilot"
					|| Definition->CardDefinitionId == "Debug_GraveyardPilotMachineAttach_Junk");
		});

		auto MakeDefinition = [GameState](
			FName CardDefinitionId,
			const TCHAR* DisplayName,
			ETCGCardElement Element,
			int32 BaseAttack)
		{
			UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
			Definition->CardDefinitionId = CardDefinitionId;
			Definition->DisplayName = FText::FromString(DisplayName);
			Definition->Element = Element;
			Definition->BaseAttack = BaseAttack;
			return Definition;
		};

		UTCG_CardDefinition* SourceDefinition = MakeDefinition(
			"Debug_GraveyardPilotMachineAttach_Source",
			TEXT("Debug Graveyard Pilot Machine Attach Source"),
			ETCGCardElement::Light,
			1);

		FTCGCardEffectRef AttachEffect;
		AttachEffect.Trigger = ETCGEffectTrigger::OnPlay;
		AttachEffect.bOptional = true;
		AttachEffect.TriggerFilter.bRequireTopCard = true;

		FTCGEffectStep AttachStep;
		AttachStep.StepType = ETCGEffectStepType::AttachGraveyardCardToSourceMaterial;
		AttachStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		AttachStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		AttachStep.TargetFilter.bRequireTopCard = false;
		AttachStep.TargetFilter.NameContainsAny.Add(TEXT("Pilot"));
		AttachStep.TargetFilter.NameContainsAny.Add(TEXT("Machine"));
		AttachEffect.Steps.Add(AttachStep);

		SourceDefinition->Effects.Add(AttachEffect);

		UTCG_CardDefinition* PilotDefinition = MakeDefinition(
			"Debug_GraveyardPilotMachineAttach_Pilot",
			TEXT("Debug Graveyard Pilot Unit"),
			ETCGCardElement::Wind,
			2);

		UTCG_CardDefinition* JunkDefinition = MakeDefinition(
			"Debug_GraveyardPilotMachineAttach_Junk",
			TEXT("Debug Graveyard Junk Unit"),
			ETCGCardElement::Earth,
			2);

		GameState->DebugCardDefinitions.Add(SourceDefinition);
		GameState->DebugCardDefinitions.Add(PilotDefinition);
		GameState->DebugCardDefinitions.Add(JunkDefinition);

		FTCGCardInstance* SourceCard = GameState->AddCardInstanceFromDefinition(
			SourceDefinition,
			0,
			ETCGCardLocation::Hand);
		const FGuid SourceId = SourceCard ? SourceCard->CardInstanceId : FGuid();

		FTCGCardInstance* PilotCard = GameState->AddCardInstanceFromDefinition(
			PilotDefinition,
			0,
			ETCGCardLocation::Graveyard);
		const FGuid PilotId = PilotCard ? PilotCard->CardInstanceId : FGuid();

		FTCGCardInstance* JunkCard = GameState->AddCardInstanceFromDefinition(
			JunkDefinition,
			0,
			ETCGCardLocation::Graveyard);
		const FGuid JunkId = JunkCard ? JunkCard->CardInstanceId : FGuid();

		if (!SourceId.IsValid() || !PilotId.IsValid() || !JunkId.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Graveyard pilot machine attach setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		const bool bPlayedSource = GameState->PlayCardToZone(
			SourceId,
			ATCG_GameState::GetFieldZoneId(0, 0));

		const FTCGCardInstance* SourceAfter = GameState->FindCardInstance(SourceId);
		const FTCGCardInstance* PilotAfter = GameState->FindCardInstance(PilotId);
		const FTCGCardInstance* JunkAfter = GameState->FindCardInstance(JunkId);

		const int32 MaterialsAfter = CountMaterialsUnderUnit(SourceId);

		const bool bPilotAttached =
			SourceAfter
			&& PilotAfter
			&& SourceAfter->Location == ETCGCardLocation::Board
			&& PilotAfter->Location == ETCGCardLocation::Board
			&& SourceAfter->StackId.IsValid()
			&& PilotAfter->StackId == SourceAfter->StackId
			&& PilotAfter->StackIndex < SourceAfter->StackIndex;

		const bool bJunkStayedGraveyard =
			JunkAfter
			&& JunkAfter->Location == ETCGCardLocation::Graveyard;

		const bool bExpectedAll =
			bPlayedSource
			&& bPilotAttached
			&& bJunkStayedGraveyard
			&& MaterialsAfter == 1;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: GraveyardPilotMachineAttach summary PlayedSource=%s PilotAttached=%s JunkStayedGraveyard=%s MaterialsAfter=%d ExpectedAll=%s"),
			bPlayedSource ? TEXT("true") : TEXT("false"),
			bPilotAttached ? TEXT("true") : TEXT("false"),
			bJunkStayedGraveyard ? TEXT("true") : TEXT("false"),
			MaterialsAfter,
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::FilteredMaterialDefense)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Filtered material defense scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Battle);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->SetCurrentTurnPlayer(INDEX_NONE);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& Definition->CardDefinitionId == "Debug_FilteredMaterialDefense_Defender";
		});

		UTCG_CardDefinition* DefenderDefinition = NewObject<UTCG_CardDefinition>(GameState);
		DefenderDefinition->CardDefinitionId = "Debug_FilteredMaterialDefense_Defender";
		DefenderDefinition->DisplayName = FText::FromString(TEXT("Debug Filtered Material Defense"));
		DefenderDefinition->Element = ETCGCardElement::Light;
		DefenderDefinition->BaseAttack = 1;

		FTCGCardEffectRef DefenseEffect;
		DefenseEffect.Trigger = ETCGEffectTrigger::OnOpponentAttack;
		DefenseEffect.bOptional = true;
		DefenseEffect.TriggerFilter.bRequireTopCard = true;

		FTCGEffectStep DetachCostStep;
		DetachCostStep.StepType = ETCGEffectStepType::DetachFilteredMaterials;
		DetachCostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		DetachCostStep.Value = 2;
		DetachCostStep.TargetFilter.NameContains = "Pilot";
		DetachCostStep.SecondaryTargetFilter.NameContains = "Machine";
		DefenseEffect.Steps.Add(DetachCostStep);

		FTCGEffectStep DestroyAttackerStep;
		DestroyAttackerStep.StepType = ETCGEffectStepType::DestroyUnit;
		DestroyAttackerStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		DestroyAttackerStep.bRequiresPreviousStepSuccess = true;
		DefenseEffect.Steps.Add(DestroyAttackerStep);

		DefenderDefinition->Effects.Add(DefenseEffect);
		GameState->DebugCardDefinitions.Add(DefenderDefinition);

		const FGuid AttackerId = AddDebugBoardUnit(
			"Debug_FilteredMaterialDefense_Attacker",
			ETCGCardElement::Dark,
			10,
			0,
			0);

		FTCGCardInstance* DefenderCard = GameState->AddCardInstanceFromDefinition(
			DefenderDefinition,
			1,
			ETCGCardLocation::Board);
		const FGuid DefenderId = DefenderCard ? DefenderCard->CardInstanceId : FGuid();

		if (!AttackerId.IsValid() || !DefenderId.IsValid() || !DefenderCard)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Filtered material defense setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		DefenderCard->ZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
		DefenderCard->StackId = FGuid::NewGuid();
		DefenderCard->StackIndex = 2;

		FTCGCardInstance& PilotMaterial = GameState->AddCardInstance(
			"Debug_FilteredMaterialDefense_Pilot",
			ETCGCardElement::Wind,
			1,
			1,
			ETCGCardLocation::Board);
		PilotMaterial.ZoneId = DefenderCard->ZoneId;
		PilotMaterial.StackId = DefenderCard->StackId;
		PilotMaterial.StackIndex = 0;

		FTCGCardInstance& MachineMaterial = GameState->AddCardInstance(
			"Debug_FilteredMaterialDefense_Machine",
			ETCGCardElement::Fire,
			1,
			1,
			ETCGCardLocation::Board);
		MachineMaterial.ZoneId = DefenderCard->ZoneId;
		MachineMaterial.StackId = DefenderCard->StackId;
		MachineMaterial.StackIndex = 1;

		const int32 MaterialsBefore = CountMaterialsUnderUnit(DefenderId);
		const bool bResolvedBattle = GameState->ResolveBattlePhase();

		const FTCGCardInstance* AttackerAfter = GameState->FindCardInstance(AttackerId);
		const FTCGCardInstance* DefenderAfter = GameState->FindCardInstance(DefenderId);
		const FTCGCardInstance* PilotAfter = GameState->FindCardInstance(PilotMaterial.CardInstanceId);
		const FTCGCardInstance* MachineAfter = GameState->FindCardInstance(MachineMaterial.CardInstanceId);

		const int32 MaterialsAfter = CountMaterialsUnderUnit(DefenderId);

		const bool bAttackerDestroyed =
			AttackerAfter
			&& AttackerAfter->Location == ETCGCardLocation::Graveyard;

		const bool bDefenderStayedBoard =
			DefenderAfter
			&& DefenderAfter->Location == ETCGCardLocation::Board;

		const bool bPilotDetached =
			PilotAfter
			&& PilotAfter->Location == ETCGCardLocation::Graveyard;

		const bool bMachineDetached =
			MachineAfter
			&& MachineAfter->Location == ETCGCardLocation::Graveyard;

		const bool bExpectedAll =
			bResolvedBattle
			&& MaterialsBefore == 2
			&& MaterialsAfter == 0
			&& bPilotDetached
			&& bMachineDetached
			&& bAttackerDestroyed
			&& bDefenderStayedBoard;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: FilteredMaterialDefense summary BattleResolved=%s MaterialsBefore=%d MaterialsAfter=%d PilotDetached=%s MachineDetached=%s AttackerDestroyed=%s DefenderStayedBoard=%s ExpectedAll=%s"),
			bResolvedBattle ? TEXT("true") : TEXT("false"),
			MaterialsBefore,
			MaterialsAfter,
			bPilotDetached ? TEXT("true") : TEXT("false"),
			bMachineDetached ? TEXT("true") : TEXT("false"),
			bAttackerDestroyed ? TEXT("true") : TEXT("false"),
			bDefenderStayedBoard ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::SelectedGraveyardPlay)
{
UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Selected graveyard play scenario start"));

GameState->MatchCards.Empty();
GameState->SetMatchResult(ETCGMatchResult::None);
GameState->SetPhase(ETCGMatchPhase::Placement);
GameState->RoundNumber = 1;
GameState->TurnNumber = 1;
GameState->PlacementStepIndex = 0;
GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
GameState->Player1PlacementFieldZonesUsedThisRound.Reset();
GameState->SetCurrentTurnPlayer(0);
GameState->ClearPendingDiscardChoice();
GameState->ClearPendingGraveyardToDeckChoice();

GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
{
return Definition
&& (Definition->CardDefinitionId == "Debug_SelectedGraveyardPlay_Source"
|| Definition->CardDefinitionId == "Debug_SelectedGraveyardPlay_Cargo");
});

auto MakeDefinition = [GameState](
FName CardDefinitionId,
const TCHAR* DisplayName,
ETCGCardElement Element,
int32 BaseAttack)
{
UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
Definition->CardDefinitionId = CardDefinitionId;
Definition->DisplayName = FText::FromString(DisplayName);
Definition->Element = Element;
Definition->BaseAttack = BaseAttack;
return Definition;
};

UTCG_CardDefinition* SourceDefinition = MakeDefinition(
"Debug_SelectedGraveyardPlay_Source",
TEXT("Debug Selected Graveyard Play Source"),
ETCGCardElement::Light,
1);

FTCGCardEffectRef SelectAndPlayEffect;
SelectAndPlayEffect.Trigger = ETCGEffectTrigger::OnPlay;
SelectAndPlayEffect.bOptional = true;
SelectAndPlayEffect.TriggerFilter.bRequireTopCard = true;

FTCGEffectStep SelectChosenHostStep;
SelectChosenHostStep.StepType = ETCGEffectStepType::SelectTarget;
SelectChosenHostStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
SelectChosenHostStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
SelectChosenHostStep.TargetFilter.bRequireTopCard = true;
SelectChosenHostStep.TargetFilter.NameContains = "ChosenHost";
SelectAndPlayEffect.Steps.Add(SelectChosenHostStep);

FTCGEffectStep PlayCargoOnSelectedStep;
PlayCargoOnSelectedStep.StepType = ETCGEffectStepType::PlayGraveyardCardOnUnit;
PlayCargoOnSelectedStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
PlayCargoOnSelectedStep.bRequiresPreviousStepSuccess = true;
PlayCargoOnSelectedStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
PlayCargoOnSelectedStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
PlayCargoOnSelectedStep.TargetFilter.bRequireTopCard = false;
PlayCargoOnSelectedStep.TargetFilter.NameContains = "Cargo";
SelectAndPlayEffect.Steps.Add(PlayCargoOnSelectedStep);

SourceDefinition->Effects.Add(SelectAndPlayEffect);

UTCG_CardDefinition* CargoDefinition = MakeDefinition(
"Debug_SelectedGraveyardPlay_Cargo",
TEXT("Debug Selected Graveyard Cargo"),
ETCGCardElement::Earth,
2);

GameState->DebugCardDefinitions.Add(SourceDefinition);
GameState->DebugCardDefinitions.Add(CargoDefinition);

const FGuid WrongHostId = AddDebugBoardUnit(
"Debug_SelectedGraveyardPlay_WrongHost",
ETCGCardElement::Water,
1,
0,
0);

const FGuid ChosenHostId = AddDebugBoardUnit(
"Debug_SelectedGraveyardPlay_ChosenHost",
ETCGCardElement::Water,
1,
0,
1);

FTCGCardInstance* SourceCard = GameState->AddCardInstanceFromDefinition(
SourceDefinition,
0,
ETCGCardLocation::Hand);
const FGuid SourceId = SourceCard ? SourceCard->CardInstanceId : FGuid();

FTCGCardInstance* CargoCard = GameState->AddCardInstanceFromDefinition(
CargoDefinition,
0,
ETCGCardLocation::Graveyard);
const FGuid CargoId = CargoCard ? CargoCard->CardInstanceId : FGuid();

if (!WrongHostId.IsValid() || !ChosenHostId.IsValid() || !SourceId.IsValid() || !CargoId.IsValid())
{
UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Selected graveyard play setup failed"));
GameState->EndMatch(ETCGMatchResult::Draw);
return;
}

const bool bPlayedSource = GameState->PlayCardToZone(
SourceId,
ATCG_GameState::GetFieldZoneId(0, 2));

const FTCGCardInstance* WrongHostAfter = GameState->FindCardInstance(WrongHostId);
const FTCGCardInstance* ChosenHostAfter = GameState->FindCardInstance(ChosenHostId);
const FTCGCardInstance* SourceAfter = GameState->FindCardInstance(SourceId);
const FTCGCardInstance* CargoAfter = GameState->FindCardInstance(CargoId);

const bool bCargoPlayedOnChosenHost =
CargoAfter
&& ChosenHostAfter
&& CargoAfter->Location == ETCGCardLocation::Board
&& ChosenHostAfter->Location == ETCGCardLocation::Board
&& CargoAfter->StackId.IsValid()
&& CargoAfter->StackId == ChosenHostAfter->StackId
&& ChosenHostAfter->StackIndex < CargoAfter->StackIndex;

const bool bCargoNotPlayedOnWrongHost =
!CargoAfter
|| !WrongHostAfter
|| CargoAfter->StackId != WrongHostAfter->StackId;

const bool bSourceStillOwnUnit =
SourceAfter
&& SourceAfter->Location == ETCGCardLocation::Board
&& SourceAfter->ZoneId == ATCG_GameState::GetFieldZoneId(0, 2)
&& SourceAfter->StackId.IsValid();

const bool bExpectedAll =
bPlayedSource
&& bCargoPlayedOnChosenHost
&& bCargoNotPlayedOnWrongHost
&& bSourceStillOwnUnit;

UE_LOG(LogTemp, Warning,
TEXT("TCG Debug: SelectedGraveyardPlay summary PlayedSource=%s CargoOnChosen=%s CargoNotOnWrong=%s SourceStillOwnUnit=%s ExpectedAll=%s"),
bPlayedSource ? TEXT("true") : TEXT("false"),
bCargoPlayedOnChosenHost ? TEXT("true") : TEXT("false"),
bCargoNotPlayedOnWrongHost ? TEXT("true") : TEXT("false"),
bSourceStillOwnUnit ? TEXT("true") : TEXT("false"),
bExpectedAll ? TEXT("true") : TEXT("false"));

GameState->EndMatch(ETCGMatchResult::Draw);
return;
}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::GraveyardMachineProtection)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Graveyard machine protection scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Placement);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
		GameState->Player1PlacementFieldZonesUsedThisRound.Reset();
		GameState->SetCurrentTurnPlayer(0);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& (Definition->CardDefinitionId == "Debug_GraveyardMachineProtection_Card"
					|| Definition->CardDefinitionId == "Debug_GraveyardMachineProtection_Machine"
					|| Definition->CardDefinitionId == "Debug_GraveyardMachineProtection_Destroyer");
		});

		auto MakeDefinition = [GameState](
			FName CardDefinitionId,
			const TCHAR* DisplayName,
			ETCGCardElement Element,
			int32 BaseAttack)
		{
			UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
			Definition->CardDefinitionId = CardDefinitionId;
			Definition->DisplayName = FText::FromString(DisplayName);
			Definition->Element = Element;
			Definition->BaseAttack = BaseAttack;
			return Definition;
		};

		UTCG_CardDefinition* ProtectionCardDefinition = MakeDefinition(
			"Debug_GraveyardMachineProtection_Card",
			TEXT("Debug Graveyard Machine Protection Card"),
			ETCGCardElement::Light,
			1);

		FTCGCardEffectRef PlayMachineFromGraveyardEffect;
		PlayMachineFromGraveyardEffect.Trigger = ETCGEffectTrigger::OnPlay;
		PlayMachineFromGraveyardEffect.bOptional = true;
		PlayMachineFromGraveyardEffect.TriggerFilter.bRequireTopCard = true;

		FTCGEffectStep PlayMachineStep;
		PlayMachineStep.StepType = ETCGEffectStepType::PlayGraveyardCardOnUnit;
		PlayMachineStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		PlayMachineStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		PlayMachineStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		PlayMachineStep.TargetFilter.bRequireTopCard = false;
		PlayMachineStep.TargetFilter.NameContains = "Machine";
		PlayMachineFromGraveyardEffect.Steps.Add(PlayMachineStep);

		ProtectionCardDefinition->Effects.Add(PlayMachineFromGraveyardEffect);

		FTCGCardEffectRef CannotBeDestroyedEffect;
		CannotBeDestroyedEffect.Trigger = ETCGEffectTrigger::None;

		FTCGEffectStep CannotBeDestroyedStep;
		CannotBeDestroyedStep.StepType = ETCGEffectStepType::CannotBeDestroyedByCardEffects;
		CannotBeDestroyedEffect.Steps.Add(CannotBeDestroyedStep);

		ProtectionCardDefinition->Effects.Add(CannotBeDestroyedEffect);

		UTCG_CardDefinition* MachineDefinition = MakeDefinition(
			"Debug_GraveyardMachineProtection_Machine",
			TEXT("Debug Graveyard Machine Unit"),
			ETCGCardElement::Fire,
			3);

		UTCG_CardDefinition* DestroyerDefinition = MakeDefinition(
			"Debug_GraveyardMachineProtection_Destroyer",
			TEXT("Debug Card Effect Destroyer"),
			ETCGCardElement::Dark,
			2);

		GameState->DebugCardDefinitions.Add(ProtectionCardDefinition);
		GameState->DebugCardDefinitions.Add(MachineDefinition);
		GameState->DebugCardDefinitions.Add(DestroyerDefinition);

		FTCGCardInstance* ProtectionCard = GameState->AddCardInstanceFromDefinition(
			ProtectionCardDefinition,
			0,
			ETCGCardLocation::Hand);
		const FGuid ProtectionCardId = ProtectionCard ? ProtectionCard->CardInstanceId : FGuid();

		FTCGCardInstance* MachineCard = GameState->AddCardInstanceFromDefinition(
			MachineDefinition,
			0,
			ETCGCardLocation::Graveyard);
		const FGuid MachineCardId = MachineCard ? MachineCard->CardInstanceId : FGuid();

		FTCGCardInstance* DestroyerCard = GameState->AddCardInstanceFromDefinition(
			DestroyerDefinition,
			1,
			ETCGCardLocation::Board);
		const FGuid DestroyerCardId = DestroyerCard ? DestroyerCard->CardInstanceId : FGuid();

		if (!ProtectionCardId.IsValid() || !MachineCardId.IsValid() || !DestroyerCardId.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Graveyard machine protection setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		FTCGCardInstance* DestroyerOnBoard = GameState->FindCardInstance(DestroyerCardId);
		if (DestroyerOnBoard)
		{
			DestroyerOnBoard->ZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
			DestroyerOnBoard->StackId = FGuid::NewGuid();
			DestroyerOnBoard->StackIndex = 0;
		}

		const bool bPlayedProtectionCard = GameState->PlayCardToZone(
			ProtectionCardId,
			ATCG_GameState::GetFieldZoneId(0, 0));

		const FTCGCardInstance* ProtectionAfterPlay = GameState->FindCardInstance(ProtectionCardId);
		const FTCGCardInstance* MachineAfterPlay = GameState->FindCardInstance(MachineCardId);

		const bool bMachinePlayedFromGraveyard =
			ProtectionAfterPlay
			&& MachineAfterPlay
			&& ProtectionAfterPlay->Location == ETCGCardLocation::Board
			&& MachineAfterPlay->Location == ETCGCardLocation::Board
			&& ProtectionAfterPlay->StackId.IsValid()
			&& MachineAfterPlay->StackId == ProtectionAfterPlay->StackId
			&& ProtectionAfterPlay->StackIndex < MachineAfterPlay->StackIndex;

		FTCGCardEffectRef DestroyByCardEffect;
		DestroyByCardEffect.Trigger = ETCGEffectTrigger::OnPlay;

		FTCGEffectStep DestroyStep;
		DestroyStep.StepType = ETCGEffectStepType::DestroyTargetUnitByCardEffect;
		DestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		DestroyByCardEffect.Steps.Add(DestroyStep);

		TArray<FTCGEffectChainEntry> DestroyChain;
		GameState->AddCardEffectRefToChain(
			DestroyChain,
			DestroyerCardId,
			MachineCardId,
			DestroyByCardEffect);

		const bool bDestroyAttemptResolved = GameState->ResolveEffectChain(DestroyChain);

		const FTCGCardInstance* ProtectionAfterDestroyAttempt = GameState->FindCardInstance(ProtectionCardId);
		const FTCGCardInstance* MachineAfterDestroyAttempt = GameState->FindCardInstance(MachineCardId);

		const bool bMachineStillOnBoard =
			MachineAfterDestroyAttempt
			&& MachineAfterDestroyAttempt->Location == ETCGCardLocation::Board;

		const bool bProtectionStillMaterial =
			ProtectionAfterDestroyAttempt
			&& MachineAfterDestroyAttempt
			&& ProtectionAfterDestroyAttempt->Location == ETCGCardLocation::Board
			&& ProtectionAfterDestroyAttempt->StackId == MachineAfterDestroyAttempt->StackId
			&& ProtectionAfterDestroyAttempt->StackIndex < MachineAfterDestroyAttempt->StackIndex;

		const bool bInheritedProtection =
			MachineAfterDestroyAttempt
			&& GameState->DoesUnitHaveInheritedCannotBeDestroyedByCardEffects(MachineAfterDestroyAttempt->CardInstanceId);

		const bool bExpectedAll =
			bPlayedProtectionCard
			&& bMachinePlayedFromGraveyard
			&& bDestroyAttemptResolved
			&& bMachineStillOnBoard
			&& bProtectionStillMaterial
			&& bInheritedProtection;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: GraveyardMachineProtection summary PlayedProtection=%s MachineFromGraveyard=%s DestroyAttemptResolved=%s MachineStillBoard=%s ProtectionStillMaterial=%s InheritedProtection=%s ExpectedAll=%s"),
			bPlayedProtectionCard ? TEXT("true") : TEXT("false"),
			bMachinePlayedFromGraveyard ? TEXT("true") : TEXT("false"),
			bDestroyAttemptResolved ? TEXT("true") : TEXT("false"),
			bMachineStillOnBoard ? TEXT("true") : TEXT("false"),
			bProtectionStillMaterial ? TEXT("true") : TEXT("false"),
			bInheritedProtection ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::MachineMaterialRecovery)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Machine material recovery scenario start"));

		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Placement);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;
		GameState->PlacementStepIndex = 0;
		GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
		GameState->Player1PlacementFieldZonesUsedThisRound.Reset();
		GameState->SetCurrentTurnPlayer(0);
		GameState->ClearPendingDiscardChoice();
		GameState->ClearPendingGraveyardToDeckChoice();

		GameState->DebugCardDefinitions.RemoveAll([](const TObjectPtr<UTCG_CardDefinition>& Definition)
		{
			return Definition
				&& (Definition->CardDefinitionId == "Debug_MaterialRecovery_Card"
					|| Definition->CardDefinitionId == "Debug_MachineMaterialRecovery_Machine"
					|| Definition->CardDefinitionId == "Debug_MaterialRecovery_EarthHand"
					|| Definition->CardDefinitionId == "Debug_MaterialRecovery_EarthGraveyard"
					|| Definition->CardDefinitionId == "Debug_MaterialRecovery_Host");
		});

		auto MakeDefinition = [GameState](
			FName CardDefinitionId,
			const TCHAR* DisplayName,
			ETCGCardElement Element,
			int32 BaseAttack)
		{
			UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(GameState);
			Definition->CardDefinitionId = CardDefinitionId;
			Definition->DisplayName = FText::FromString(DisplayName);
			Definition->Element = Element;
			Definition->BaseAttack = BaseAttack;
			return Definition;
		};

		UTCG_CardDefinition* EffectCardDefinition = MakeDefinition(
			"Debug_MaterialRecovery_Card",
			TEXT("Debug Machine Material Recovery Card"),
			ETCGCardElement::Wind,
			1);

		FTCGCardEffectRef AttachAndPlayEarthEffect;
		AttachAndPlayEarthEffect.Trigger = ETCGEffectTrigger::OnYourUnitPlayed;
		AttachAndPlayEarthEffect.bOptional = true;
		AttachAndPlayEarthEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		AttachAndPlayEarthEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
		AttachAndPlayEarthEffect.TriggerFilter.bRequireTopCard = true;
		AttachAndPlayEarthEffect.TriggerFilter.NameContains = "Machine";
		AttachAndPlayEarthEffect.bUseSourceFilter = true;
		AttachAndPlayEarthEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		AttachAndPlayEarthEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Hand;
		AttachAndPlayEarthEffect.SourceFilter.bRequireTopCard = false;

		FTCGEffectStep AttachStep;
		AttachStep.StepType = ETCGEffectStepType::AttachSourceToUnitMaterial;
		AttachStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		AttachAndPlayEarthEffect.Steps.Add(AttachStep);

		FTCGEffectStep PlayEarthOnUnitStep;
		PlayEarthOnUnitStep.StepType = ETCGEffectStepType::PlayHandCardOnUnit;
		PlayEarthOnUnitStep.bRequiresPreviousStepSuccess = true;
		PlayEarthOnUnitStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		PlayEarthOnUnitStep.TargetFilter.RequiredLocation = ETCGCardLocation::Hand;
		PlayEarthOnUnitStep.TargetFilter.bRequireTopCard = false;
		PlayEarthOnUnitStep.TargetFilter.bRequireElement = true;
		PlayEarthOnUnitStep.TargetFilter.RequiredElement = ETCGCardElement::Earth;
		PlayEarthOnUnitStep.SecondaryTargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		PlayEarthOnUnitStep.SecondaryTargetFilter.RequiredLocation = ETCGCardLocation::Board;
		PlayEarthOnUnitStep.SecondaryTargetFilter.bRequireTopCard = true;
		PlayEarthOnUnitStep.SecondaryTargetFilter.NameContains = "Host";
		AttachAndPlayEarthEffect.Steps.Add(PlayEarthOnUnitStep);

		EffectCardDefinition->Effects.Add(AttachAndPlayEarthEffect);

		FTCGCardEffectRef MaterialRecoveryEffect;
		MaterialRecoveryEffect.Trigger = ETCGEffectTrigger::OnMaterialOfDestroyedUnit;
		MaterialRecoveryEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		MaterialRecoveryEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
		MaterialRecoveryEffect.TriggerFilter.bRequireTopCard = true;
		MaterialRecoveryEffect.TriggerFilter.NameContains = "Machine";
		MaterialRecoveryEffect.bUseSourceFilter = true;
		MaterialRecoveryEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		MaterialRecoveryEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		MaterialRecoveryEffect.SourceFilter.bRequireTopCard = false;

		FTCGEffectStep RecoverEarthStep;
		RecoverEarthStep.StepType = ETCGEffectStepType::MoveGraveyardCardToHand;
		RecoverEarthStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		RecoverEarthStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		RecoverEarthStep.TargetFilter.bRequireTopCard = false;
		RecoverEarthStep.TargetFilter.bRequireElement = true;
		RecoverEarthStep.TargetFilter.RequiredElement = ETCGCardElement::Earth;
		RecoverEarthStep.TargetFilter.bExcludeSourceCard = true;
		MaterialRecoveryEffect.Steps.Add(RecoverEarthStep);

		EffectCardDefinition->Effects.Add(MaterialRecoveryEffect);

		UTCG_CardDefinition* MachineDefinition = MakeDefinition(
			"Debug_MachineMaterialRecovery_Machine",
			TEXT("Debug Machine Unit"),
			ETCGCardElement::Fire,
			3);

		UTCG_CardDefinition* EarthHandDefinition = MakeDefinition(
			"Debug_MaterialRecovery_EarthHand",
			TEXT("Debug Earth Hand Unit"),
			ETCGCardElement::Earth,
			2);

		UTCG_CardDefinition* EarthGraveyardDefinition = MakeDefinition(
			"Debug_MaterialRecovery_EarthGraveyard",
			TEXT("Debug Earth Graveyard Unit"),
			ETCGCardElement::Earth,
			2);

		UTCG_CardDefinition* HostDefinition = MakeDefinition(
			"Debug_MaterialRecovery_Host",
			TEXT("Debug Host Unit"),
			ETCGCardElement::Water,
			1);

		GameState->DebugCardDefinitions.Add(EffectCardDefinition);
		GameState->DebugCardDefinitions.Add(MachineDefinition);
		GameState->DebugCardDefinitions.Add(EarthHandDefinition);
		GameState->DebugCardDefinitions.Add(EarthGraveyardDefinition);
		GameState->DebugCardDefinitions.Add(HostDefinition);

		FTCGCardInstance* HostCard = GameState->AddCardInstanceFromDefinition(
			HostDefinition,
			0,
			ETCGCardLocation::Hand);
		const FGuid HostId = HostCard ? HostCard->CardInstanceId : FGuid();

		FTCGCardInstance* EffectCard = GameState->AddCardInstanceFromDefinition(
			EffectCardDefinition,
			0,
			ETCGCardLocation::Hand);
		const FGuid EffectCardId = EffectCard ? EffectCard->CardInstanceId : FGuid();

		FTCGCardInstance* MachineCard = GameState->AddCardInstanceFromDefinition(
			MachineDefinition,
			0,
			ETCGCardLocation::Hand);
		const FGuid MachineId = MachineCard ? MachineCard->CardInstanceId : FGuid();

		FTCGCardInstance* EarthHandCard = GameState->AddCardInstanceFromDefinition(
			EarthHandDefinition,
			0,
			ETCGCardLocation::Hand);
		const FGuid EarthHandId = EarthHandCard ? EarthHandCard->CardInstanceId : FGuid();

		FTCGCardInstance* EarthGraveyardCard = GameState->AddCardInstanceFromDefinition(
			EarthGraveyardDefinition,
			0,
			ETCGCardLocation::Graveyard);
		const FGuid EarthGraveyardId = EarthGraveyardCard ? EarthGraveyardCard->CardInstanceId : FGuid();

		if (!HostId.IsValid() || !EffectCardId.IsValid() || !MachineId.IsValid() || !EarthHandId.IsValid() || !EarthGraveyardId.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Machine material recovery setup failed"));
			GameState->EndMatch(ETCGMatchResult::Draw);
			return;
		}

		const bool bPlayedHost = GameState->PlayCardToZone(
			HostId,
			ATCG_GameState::GetFieldZoneId(0, 0));

		// Mark the occupied Host lane as already used. The explicit material attachment
		// remains legal, but the legacy play-on-Unit step must now be rejected.
		GameState->Player0PlacementFieldZonesUsedThisRound.AddUnique(0);
		const bool bZoneAlreadyUsedBeforeEffect = GameState->Player0PlacementFieldZonesUsedThisRound.Contains(0);

		const bool bPlayedMachine = GameState->PlayCardToZone(
			MachineId,
			ATCG_GameState::GetFieldZoneId(0, 1));

		const FTCGCardInstance* MachineAfterPlay = GameState->FindCardInstance(MachineId);
		const FTCGCardInstance* EffectAfterMachine = GameState->FindCardInstance(EffectCardId);
		const FTCGCardInstance* EarthHandAfterEffect = GameState->FindCardInstance(EarthHandId);
		const FTCGCardInstance* HostAfterEffect = GameState->FindCardInstance(HostId);

		const bool bEffectAttachedToMachine =
			MachineAfterPlay
			&& EffectAfterMachine
			&& MachineAfterPlay->Location == ETCGCardLocation::Board
			&& EffectAfterMachine->Location == ETCGCardLocation::Board
			&& MachineAfterPlay->StackId.IsValid()
			&& EffectAfterMachine->StackId == MachineAfterPlay->StackId
			&& EffectAfterMachine->StackIndex < MachineAfterPlay->StackIndex;

		const bool bLegacyUnitPlayRejected =
			EarthHandAfterEffect
			&& HostAfterEffect
			&& EarthHandAfterEffect->Location == ETCGCardLocation::Hand
			&& HostAfterEffect->Location == ETCGCardLocation::Board
			&& (!EarthHandAfterEffect->StackId.IsValid()
				|| EarthHandAfterEffect->StackId != HostAfterEffect->StackId);

		bool bDestroyedMachineStack = false;
		if (MachineAfterPlay && MachineAfterPlay->StackId.IsValid())
		{
			bDestroyedMachineStack = GameState->MoveStackToLocation(
				MachineAfterPlay->StackId,
				ETCGCardLocation::Graveyard);
		}

		const FTCGCardInstance* MachineAfterDestroy = GameState->FindCardInstance(MachineId);
		const FTCGCardInstance* EffectAfterDestroy = GameState->FindCardInstance(EffectCardId);
		const FTCGCardInstance* EarthRecoveredAfterDestroy = GameState->FindCardInstance(EarthGraveyardId);

		const bool bMachineDestroyed =
			MachineAfterDestroy
			&& MachineAfterDestroy->Location == ETCGCardLocation::Graveyard;

		const bool bEffectCardInGraveyard =
			EffectAfterDestroy
			&& EffectAfterDestroy->Location == ETCGCardLocation::Graveyard;

		const bool bEarthRecovered =
			EarthRecoveredAfterDestroy
			&& EarthRecoveredAfterDestroy->Location == ETCGCardLocation::Hand;

		const bool bExpectedAll =
			bPlayedHost
			&& bZoneAlreadyUsedBeforeEffect
			&& bPlayedMachine
			&& bEffectAttachedToMachine
			&& bLegacyUnitPlayRejected
			&& bDestroyedMachineStack
			&& bMachineDestroyed
			&& bEffectCardInGraveyard
			&& bEarthRecovered;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: MachineMaterialRecovery summary PlayedHost=%s ZoneAlreadyUsed=%s PlayedMachine=%s Attached=%s LegacyUnitPlayRejected=%s DestroyedStack=%s MachineGraveyard=%s EffectGraveyard=%s EarthRecovered=%s ExpectedAll=%s"),
			bPlayedHost ? TEXT("true") : TEXT("false"),
			bZoneAlreadyUsedBeforeEffect ? TEXT("true") : TEXT("false"),
			bPlayedMachine ? TEXT("true") : TEXT("false"),
			bEffectAttachedToMachine ? TEXT("true") : TEXT("false"),
			bLegacyUnitPlayRejected ? TEXT("true") : TEXT("false"),
			bDestroyedMachineStack ? TEXT("true") : TEXT("false"),
			bMachineDestroyed ? TEXT("true") : TEXT("false"),
			bEffectCardInGraveyard ? TEXT("true") : TEXT("false"),
			bEarthRecovered ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::HandDetachResponse)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Hand detach response scenario start"));
		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Battle);
		GameState->RoundNumber = 1;
		GameState->TurnNumber = 1;

		const FGuid VictimId = AddDebugBoardUnit("HandDetach_P0_Victim", ETCGCardElement::Earth, 1, 0, 0);
		const FGuid DestroyerId = AddDebugBoardUnit("HandDetach_P1_Destroyer", ETCGCardElement::Dark, 10, 1, 0);

		FTCGCardInstance* DestroyerCard = GameState->FindCardInstance(DestroyerId);
		if (DestroyerCard)
		{
			DestroyerCard->StackIndex = 3;
			for (int32 MaterialIndex = 0; MaterialIndex < 3; ++MaterialIndex)
			{
				FTCGCardInstance& MaterialCard = GameState->AddCardInstance(FName(*FString::Printf(TEXT("HandDetach_P1_Material_%d"), MaterialIndex)), ETCGCardElement::Water, 1, 1, ETCGCardLocation::Board);
				MaterialCard.ZoneId = DestroyerCard->ZoneId;
				MaterialCard.StackId = DestroyerCard->StackId;
				MaterialCard.StackIndex = MaterialIndex;
			}
		}

		UTCG_CardDefinition* ResponseCardDefinition = NewObject<UTCG_CardDefinition>(GameState);
		ResponseCardDefinition->CardDefinitionId = "Debug_HandDetach_Response";
		ResponseCardDefinition->DisplayName = FText::FromString(TEXT("Debug Hand Detach Response"));
		ResponseCardDefinition->Element = ETCGCardElement::Wind;
		ResponseCardDefinition->BaseAttack = 1;
		ResponseCardDefinition->Description = FText::FromString(TEXT("If your unit is destroyed, you may discard this card; detach up to 2 materials from the unit that destroyed your unit."));

		FTCGCardEffectRef ResponseEffect;
		ResponseEffect.Trigger = ETCGEffectTrigger::OnYourUnitDestroyedByBattle;
		ResponseEffect.bOptional = true;
		FTCGEffectStep DiscardStep;
		DiscardStep.StepType = ETCGEffectStepType::DiscardSource;
		ResponseEffect.Steps.Add(DiscardStep);

		FTCGEffectStep DetachStep;
		DetachStep.StepType = ETCGEffectStepType::DetachMaterials;
		DetachStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		DetachStep.Value = 2;
		DetachStep.bAllowPartialSuccess = true;
		DetachStep.bRequiresPreviousStepSuccess = true;
		ResponseEffect.Steps.Add(DetachStep);
		ResponseCardDefinition->Effects.Add(ResponseEffect);
		GameState->DebugCardDefinitions.Add(ResponseCardDefinition);

		FTCGCardInstance* ResponseCard = GameState->AddCardInstanceFromDefinition(ResponseCardDefinition, 0, ETCGCardLocation::Hand);
		const int32 MaterialsBefore = CountMaterialsUnderUnit(DestroyerId);

		const bool bResolved = GameState->ResolveBattlePhase();
		const FTCGCardInstance* VictimAfterBattle = GameState->FindCardInstance(VictimId);
		const FTCGCardInstance* ResponseAfterBattle = ResponseCard ? GameState->FindCardInstance(ResponseCard->CardInstanceId) : nullptr;
		const int32 MaterialsAfter = CountMaterialsUnderUnit(DestroyerId);

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: Hand detach response summary Resolved=%s VictimGraveyard=%s ResponseDiscarded=%s MaterialsBefore=%d MaterialsAfter=%d Detached=%d ExpectedDetached=2"),
			bResolved ? TEXT("true") : TEXT("false"),
			(VictimAfterBattle && VictimAfterBattle->Location == ETCGCardLocation::Graveyard) ? TEXT("true") : TEXT("false"),
			(ResponseAfterBattle && ResponseAfterBattle->Location == ETCGCardLocation::Graveyard) ? TEXT("true") : TEXT("false"),
			MaterialsBefore,
			MaterialsAfter,
			MaterialsBefore - MaterialsAfter);

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::WraparoundBattle)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Wraparound battle scenario start"));
		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Battle);
		AddDebugBoardUnit("Wrap_P0_Field0", ETCGCardElement::Fire, 1, 0, 0);
		AddDebugBoardUnit("Wrap_P0_Field2", ETCGCardElement::Earth, 6, 0, 2);
		AddDebugBoardUnit("Wrap_P1_Field1", ETCGCardElement::Dark, 5, 1, 1);
		AddDebugBoardUnit("Wrap_P1_Field3", ETCGCardElement::Light, 2, 1, 3);
		const bool bResolved = GameState->ResolveBattlePhase();
		const ETCGMatchResult ScenarioResult = GameState->CheckLoseConditionAfterBattle();
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Wraparound battle scenario summary Resolved=%s P0Board=%s P1Board=%s Result=%s"),
			bResolved ? TEXT("true") : TEXT("false"),
			GameState->DoesPlayerHaveAnyCardOnBoard(0) ? TEXT("true") : TEXT("false"),
			GameState->DoesPlayerHaveAnyCardOnBoard(1) ? TEXT("true") : TEXT("false"),
			GetTCGDebugRunnerMatchResultDebugName(ScenarioResult));
		// This one-shot debug scenario still closes itself when neither player's
		// Ward is depleted. Never pass None to EndMatch, which would create a
		// GameOver phase without a terminal match result.
		GameState->EndMatch(
			ScenarioResult == ETCGMatchResult::None
				? ETCGMatchResult::Draw
				: ScenarioResult);
		return;
	}

	if (DebugRunnerScenario == ETCGDebugRunnerScenario::EmptyZoneOnlyPlacement)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Empty-zone-only placement scenario start"));
		GameState->MatchCards.Empty();
		GameState->SetMatchResult(ETCGMatchResult::None);
		GameState->SetPhase(ETCGMatchPhase::Placement);
		GameState->RoundNumber = 2;
		GameState->TurnNumber = GameState->RoundNumber;
		GameState->PlacementStepIndex = 0;
		GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
		GameState->Player1PlacementFieldZonesUsedThisRound.Reset();
		GameState->SetCurrentTurnPlayer(0);

		const FName OccupiedZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		const FName EmptyZoneId = ATCG_GameState::GetFieldZoneId(0, 1);
		const FGuid OccupyingCardId = AddDebugBoardUnit(
			"EmptyZoneOnly_P0_OccupyingUnit",
			ETCGCardElement::Fire,
			1,
			0,
			0);
		FTCGCardInstance* OccupyingCard = GameState->FindCardInstance(OccupyingCardId);
		if (OccupyingCard)
		{
			OccupyingCard->Cost = 0;
		}
		const FGuid OriginalStackId = OccupyingCard ? OccupyingCard->StackId : FGuid();

		FTCGCardInstance& NormalPlayCard = GameState->AddCardInstance(
			"EmptyZoneOnly_P0_NormalPlay",
			ETCGCardElement::Fire,
			2,
			0,
			ETCGCardLocation::Hand,
			1);
		const FGuid NormalPlayCardId = NormalPlayCard.CardInstanceId;
		const bool bNormalOccupiedZoneIllegal = !GameState->CanPlayerPlayCardToZone(
			0,
			NormalPlayCardId,
			OccupiedZoneId);
		const bool bNormalOccupiedZoneRejected = !GameState->PlayerPlayCardToZone(
			0,
			NormalPlayCardId,
			OccupiedZoneId);
		const FTCGCardInstance* NormalCardAfterRejection = GameState->FindCardInstance(NormalPlayCardId);
		FGuid OccupiedStackAfterRejection;
		const bool bNormalRejectionPreservedState =
			NormalCardAfterRejection
			&& NormalCardAfterRejection->Location == ETCGCardLocation::Hand
			&& GameState->FindStackIdInZone(OccupiedZoneId, OccupiedStackAfterRejection)
			&& OccupiedStackAfterRejection == OriginalStackId
			&& !GameState->Player0PlacementFieldZonesUsedThisRound.Contains(0);

		FTCGCardInstance& EffectPlayCard = GameState->AddCardInstance(
			"EmptyZoneOnly_P0_EffectPlay",
			ETCGCardElement::Earth,
			3,
			0,
			ETCGCardLocation::Hand,
			2);
		const FGuid EffectPlayCardId = EffectPlayCard.CardInstanceId;
		const bool bEffectOccupiedZoneRejected = !GameState->PlayCardOnUnitByEffect(
			EffectPlayCardId,
			OccupyingCardId,
			true,
			true);
		const FTCGCardInstance* EffectCardAfterRejection = GameState->FindCardInstance(EffectPlayCardId);
		const bool bEffectRejectionPreservedState =
			EffectCardAfterRejection
			&& EffectCardAfterRejection->Location == ETCGCardLocation::Hand
			&& (!EffectCardAfterRejection->StackId.IsValid()
				|| EffectCardAfterRejection->StackId != OriginalStackId);

		const bool bEmptyZoneLegal = GameState->CanPlayerPlayCardToZone(
			0,
			NormalPlayCardId,
			EmptyZoneId);
		const bool bEmptyZonePlaySucceeded = GameState->PlayerPlayCardToZone(
			0,
			NormalPlayCardId,
			EmptyZoneId);
		const FTCGCardInstance* NormalCardAfterEmptyZonePlay = GameState->FindCardInstance(NormalPlayCardId);
		const bool bEmptyZoneCreatedIndependentUnit =
			NormalCardAfterEmptyZonePlay
			&& NormalCardAfterEmptyZonePlay->Location == ETCGCardLocation::Board
			&& NormalCardAfterEmptyZonePlay->ZoneId == EmptyZoneId
			&& NormalCardAfterEmptyZonePlay->StackId.IsValid()
			&& NormalCardAfterEmptyZonePlay->StackId != OriginalStackId
			&& GameState->Player0PlacementFieldZonesUsedThisRound.Contains(1);

		const bool bExpectedAll =
			OccupyingCardId.IsValid()
			&& OriginalStackId.IsValid()
			&& bNormalOccupiedZoneIllegal
			&& bNormalOccupiedZoneRejected
			&& bNormalRejectionPreservedState
			&& bEffectOccupiedZoneRejected
			&& bEffectRejectionPreservedState
			&& bEmptyZoneLegal
			&& bEmptyZonePlaySucceeded
			&& bEmptyZoneCreatedIndependentUnit;
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: Empty-zone-only placement summary NormalOccupiedIllegal=%s NormalOccupiedRejected=%s NormalStatePreserved=%s EffectOccupiedRejected=%s EffectStatePreserved=%s EmptyLegal=%s EmptyPlayed=%s IndependentUnit=%s ExpectedAll=%s"),
			bNormalOccupiedZoneIllegal ? TEXT("true") : TEXT("false"),
			bNormalOccupiedZoneRejected ? TEXT("true") : TEXT("false"),
			bNormalRejectionPreservedState ? TEXT("true") : TEXT("false"),
			bEffectOccupiedZoneRejected ? TEXT("true") : TEXT("false"),
			bEffectRejectionPreservedState ? TEXT("true") : TEXT("false"),
			bEmptyZoneLegal ? TEXT("true") : TEXT("false"),
			bEmptyZonePlaySucceeded ? TEXT("true") : TEXT("false"),
			bEmptyZoneCreatedIndependentUnit ? TEXT("true") : TEXT("false"),
			bExpectedAll ? TEXT("true") : TEXT("false"));

		GameState->EndMatch(ETCGMatchResult::Draw);
		return;
	}

	GameState->StartMatch();

	while (!GameState->IsMatchOver())
	{
		if (GameState->HasPendingDiscardChoice())
		{
			if (bDebugRunnerLogRoundFlow)
			{
				UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Round flow paused PendingDiscard Player=%d Count=%d"), GameState->PendingDiscardChoice.PlayerIndex, GameState->PendingDiscardChoice.RequiredCount);
			}
			return;
		}

		const bool bOpeningRound = GameState->RoundNumber == 1;
		const int32 DrawCountPerPlayer = bOpeningRound
			? FMath::Max(0, GameState->InitialHandSize)
			: 0;

		GameState->SetPhase(ETCGMatchPhase::RoundStart);
		GameState->SetCurrentTurnPlayer(INDEX_NONE);
		const int32 Player0DrawnCount = bOpeningRound
			? GameState->DrawCards(0, DrawCountPerPlayer, ETCGDrawPresentationReason::OpeningHand)
			: 0;
		const int32 Player1DrawnCount = bOpeningRound
			? GameState->DrawCards(1, DrawCountPerPlayer, ETCGDrawPresentationReason::OpeningHand)
			: 0;
		if (bDebugRunnerLogRoundFlow)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Debug: Round %d draw phase P0=%d P1=%d TargetEach=%d Opening=%s"),
				GameState->RoundNumber,
				Player0DrawnCount,
				Player1DrawnCount,
				DrawCountPerPlayer,
				bOpeningRound ? TEXT("true") : TEXT("false"));
		}

		GameState->SetPhase(ETCGMatchPhase::Placement);
		GameState->PlacementStepIndex = 0;
		GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
		GameState->Player1PlacementFieldZonesUsedThisRound.Reset();
		GameState->SetCurrentTurnPlayer(GameState->GetPlacementStepPlayer());

		while (GameState->CurrentPhase == ETCGMatchPhase::Placement && !GameState->IsPlacementPhaseComplete())
		{
			if (GameState->HasPendingDiscardChoice())
			{
				if (bDebugRunnerLogPlacementFlow)
				{
					UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Placement loop paused PendingDiscard Player=%d Count=%d"), GameState->PendingDiscardChoice.PlayerIndex, GameState->PendingDiscardChoice.RequiredCount);
				}
				return;
			}

			const int32 PlayerIndex = GameState->GetPlacementStepPlayer();
			GameState->DrawCards(
				PlayerIndex,
				FMath::Max(0, GameState->CardsDrawnPerPlayerAtRoundStart),
				ETCGDrawPresentationReason::PlacementTurn);

			bool bPlayed = false;
			int32 PlayedFieldIndex = INDEX_NONE;
			FString PlacementType = TEXT("None");

			TArray<FTCGCardInstance> HandCards;
			GameState->GetCardsInHand(PlayerIndex, HandCards);
			for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount && !bPlayed; ++FieldIndex)
			{
				const FName ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
				for (const FTCGCardInstance& HandCard : HandCards)
				{
					if (!GameState->CanPlayerPlayCardToZone(PlayerIndex, HandCard.CardInstanceId, ZoneId)) continue;

					PlacementType = TEXT("EmptyZone");
					bPlayed = GameState->PlayerPlayCardToZone(PlayerIndex, HandCard.CardInstanceId, ZoneId);
					PlayedFieldIndex = FieldIndex;
					break;
				}
			}

			if (!bPlayed)
			{
				if (bDebugRunnerLogPlacementFlow)
				{
					UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Placement R%d Step=%d P%d skipped no legal placement"), GameState->RoundNumber, GameState->PlacementStepIndex + 1, PlayerIndex);
				}
				GameState->AdvancePlacementStep();
				continue;
			}

			if (bDebugRunnerLogPlacementFlow)
			{
				const TArray<int32>& UsedZones = PlayerIndex == 0 ? GameState->Player0PlacementFieldZonesUsedThisRound : GameState->Player1PlacementFieldZonesUsedThisRound;
				UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Placement R%d Step=%d P%d Field=%d Type=%s UsedZones=%d Success=true"),
					GameState->RoundNumber,
					GameState->PlacementStepIndex,
					PlayerIndex,
					PlayedFieldIndex,
					*PlacementType,
					UsedZones.Num());
			}

			if (GameState->HasPendingDiscardChoice())
			{
				if (bDebugRunnerLogPlacementFlow)
				{
					UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Placement loop paused after play PendingDiscard Player=%d Count=%d"), GameState->PendingDiscardChoice.PlayerIndex, GameState->PendingDiscardChoice.RequiredCount);
				}
				return;
			}
		}

		if (GameState->CurrentPhase == ETCGMatchPhase::Battle)
		{
			if (GameState->HasPendingDiscardChoice())
			{
				if (bDebugRunnerLogRoundFlow)
				{
					UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Battle start paused PendingDiscard Player=%d Count=%d"), GameState->PendingDiscardChoice.PlayerIndex, GameState->PendingDiscardChoice.RequiredCount);
				}
				return;
			}

			if (bDebugRunnerLogRoundFlow) UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Battle phase started R%d"), GameState->RoundNumber);
			const bool bResolved = GameState->ResolveBattlePhase();
			ETCGMatchResult ResultAfterBattle = GameState->CheckLoseConditionAfterBattle();

			if (bDebugRunnerLogRoundFlow)
			{
				UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Battle summary R%d Resolved=%s P0Board=%s P1Board=%s Result=%s"),
					GameState->RoundNumber,
					bResolved ? TEXT("true") : TEXT("false"),
					GameState->DoesPlayerHaveAnyCardOnBoard(0) ? TEXT("true") : TEXT("false"),
					GameState->DoesPlayerHaveAnyCardOnBoard(1) ? TEXT("true") : TEXT("false"),
					GetTCGDebugRunnerMatchResultDebugName(ResultAfterBattle));
			}

			if (ResultAfterBattle != ETCGMatchResult::None)
			{
				GameState->EndMatch(ResultAfterBattle);
				if (bDebugRunnerLogRoundFlow) UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Match ended after battle"));
				return;
			}
		}

		GameState->RoundNumber++;
		GameState->TurnNumber = GameState->RoundNumber;
	}
}
