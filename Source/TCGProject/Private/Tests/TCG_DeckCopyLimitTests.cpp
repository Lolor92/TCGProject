#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Deck/TCG_DeckSaveGame.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGDeckCopyLimitTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	struct FScopedTestGameState
	{
		~FScopedTestGameState()
		{
			TestWorld.DestroyTestWorld(true);
		}

		ATCG_GameState* Create(FAutomationTestBase& Test)
		{
			if (!TestWorld.CreateTestWorld(EWorldType::Game))
			{
				Test.AddError(TEXT("Unable to create the temporary TCG test world."));
				TestWorld.ForwardErrorMessages(&Test);
				return nullptr;
			}

			ATCG_GameState* GameState =
				TestWorld.GetTestWorld()->SpawnActor<ATCG_GameState>();
			if (!GameState)
			{
				Test.AddError(TEXT("Unable to spawn ATCG_GameState in the temporary test world."));
			}
			return GameState;
		}

		FTestWorldWrapper TestWorld;
	};

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const FName DefinitionId,
		const ETCGCardElement Element = ETCGCardElement::Fire)
	{
		UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = DefinitionId;
		Definition->Element = Element;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = 2;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	void AddCatalog(ATCG_GameState& GameState, const int32 Count = 30)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			AddDefinition(
				GameState,
				FName(*FString::Printf(TEXT("DeckCopyCard_%02d"), Index)));
		}
	}

	FTCGDeckRecipeEntry Entry(const FName DefinitionId, const int32 Copies)
	{
		FTCGDeckRecipeEntry Result;
		Result.CardDefinitionId = DefinitionId;
		Result.Copies = Copies;
		return Result;
	}

	int32 CountDefinition(
		const TArray<const UTCG_CardDefinition*>& Definitions,
		const FName DefinitionId)
	{
		int32 Count = 0;
		for (const UTCG_CardDefinition* Definition : Definitions)
		{
			if (Definition && Definition->CardDefinitionId == DefinitionId)
			{
				++Count;
			}
		}
		return Count;
	}

	TArray<FName> MakePhysicalIds(const int32 FirstDefinitionIndex, const int32 DefinitionCount)
	{
		TArray<FName> CardIds;
		CardIds.Reserve(DefinitionCount * ATCG_GameState::MaxCopiesPerCard);
		for (int32 DefinitionOffset = 0; DefinitionOffset < DefinitionCount; ++DefinitionOffset)
		{
			const FName DefinitionId(*FString::Printf(
				TEXT("DeckCopyCard_%02d"),
				FirstDefinitionIndex + DefinitionOffset));
			for (int32 CopyIndex = 0; CopyIndex < ATCG_GameState::MaxCopiesPerCard; ++CopyIndex)
			{
				CardIds.Add(DefinitionId);
			}
		}
		return CardIds;
	}

	void SetValidThreeCopyRecipe(ATCG_GameState& GameState)
	{
		GameState.Player0DeckRecipe.Reset();
		for (int32 Index = 0; Index < 10; ++Index)
		{
			GameState.Player0DeckRecipe.Add(Entry(
				FName(*FString::Printf(TEXT("DeckCopyCard_%02d"), Index)),
				3));
		}
	}

	void SetThirtyCardRecipeWithSplitCandidate(ATCG_GameState& GameState)
	{
		SetValidThreeCopyRecipe(GameState);
		GameState.Player0DeckRecipe.Last().Copies = 2;
		GameState.Player0DeckRecipe.Add(Entry(TEXT("DeckCopyCard_10"), 1));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGThreeCopyDeckRecipeTest,
	"TCG.Decks.CopyLimit.ValidThreeCopies",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGThreeCopyDeckRecipeTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState);
	SetValidThreeCopyRecipe(*GameState);

	TArray<const UTCG_CardDefinition*> DeckDefinitions;
	FString FailureReason;
	TestTrue(TEXT("A 30-card recipe may contain three copies"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));
	TestEqual(TEXT("The expanded deck contains exactly 30 cards"),
		DeckDefinitions.Num(),
		ATCG_GameState::MinimumDeckSize);

	int32 FirstCardCopies = 0;
	TSet<FGuid> InstanceIds;
	for (const UTCG_CardDefinition* Definition : DeckDefinitions)
	{
		if (Definition && Definition->CardDefinitionId == TEXT("DeckCopyCard_00"))
		{
			++FirstCardCopies;
		}
		FTCGCardInstance* Card = GameState->AddCardInstanceFromDefinition(
			Definition,
			0,
			ETCGCardLocation::Deck);
		TestNotNull(TEXT("Every recipe entry creates a card instance"), Card);
		if (Card)
		{
			InstanceIds.Add(Card->CardInstanceId);
		}
	}
	TestEqual(TEXT("The first definition is present three times"), FirstCardCopies, 3);
	TestEqual(TEXT("All copies have distinct physical instance IDs"),
		InstanceIds.Num(),
		ATCG_GameState::MinimumDeckSize);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFourthDeckCopyRejectedTest,
	"TCG.Decks.CopyLimit.RejectsFourthCopy",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGFourthDeckCopyRejectedTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState);
	SetValidThreeCopyRecipe(*GameState);
	// A repeated recipe row must aggregate with the existing three copies.
	GameState->Player0DeckRecipe.Add(Entry(TEXT("DeckCopyCard_00"), 1));

	TArray<const UTCG_CardDefinition*> DeckDefinitions;
	FString FailureReason;
	TestFalse(TEXT("A fourth copy is rejected"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));
	TestTrue(TEXT("The rejection explains the maximum"),
		FailureReason.Contains(TEXT("maximum is 3")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeckRecipeSizeTest,
	"TCG.Decks.Size.RequiresExactlyThirty",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGDeckRecipeSizeTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState);
	SetValidThreeCopyRecipe(*GameState);

	TArray<const UTCG_CardDefinition*> DeckDefinitions;
	FString FailureReason;
	GameState->Player0DeckRecipe.Last().Copies = 2;
	TestFalse(TEXT("A 29-card recipe is rejected"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));

	SetValidThreeCopyRecipe(*GameState);
	TestTrue(TEXT("A 30-card recipe is legal"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));
	TestEqual(TEXT("The expanded deck contains 30 cards"),
		DeckDefinitions.Num(),
		ATCG_GameState::MaximumDeckSize);

	GameState->Player0DeckRecipe.Add(Entry(TEXT("DeckCopyCard_10"), 1));
	TestFalse(TEXT("A 31-card recipe is rejected"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGEmptyDeckRecipeRejectedTest,
	"TCG.Decks.Size.EmptyRecipeRequiresSavedDeck",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGEmptyDeckRecipeRejectedTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState);
	TestTrue(TEXT("No built-in starter recipe remains"), GameState->Player0DeckRecipe.IsEmpty());

	TArray<const UTCG_CardDefinition*> DeckDefinitions;
	FString FailureReason;
	TestFalse(TEXT("An empty recipe cannot silently construct a starter deck"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));
	TestTrue(TEXT("The error tells the player to build and save a deck"),
		FailureReason.Contains(TEXT("Build and save")));
	TestTrue(TEXT("No card definitions are returned for an empty recipe"),
		DeckDefinitions.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeckRecipeReferenceValidationTest,
	"TCG.Decks.CopyLimit.ValidatesReferences",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGDeckRecipeReferenceValidationTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState);
	AddDefinition(*GameState, TEXT("WaterOnlyCard"), ETCGCardElement::Water);

	TArray<const UTCG_CardDefinition*> DeckDefinitions;
	FString FailureReason;
	SetValidThreeCopyRecipe(*GameState);
	GameState->Player0DeckRecipe[0].CardDefinitionId = NAME_None;
	TestFalse(TEXT("A None card ID is rejected"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));

	SetValidThreeCopyRecipe(*GameState);
	GameState->Player0DeckRecipe[0].CardDefinitionId = TEXT("UnknownCard");
	TestFalse(TEXT("An unknown card ID is rejected"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));

	SetValidThreeCopyRecipe(*GameState);
	GameState->Player0DeckRecipe[0].CardDefinitionId = TEXT("WaterOnlyCard");
	TestTrue(TEXT("An explicit recipe may mix card elements"),
		GameState->BuildDeckDefinitionsForPlayer(0, DeckDefinitions, &FailureReason));
	TestTrue(TEXT("The mixed-element definition is included"),
		DeckDefinitions.ContainsByPredicate([](const UTCG_CardDefinition* Definition)
		{
			return Definition
				&& Definition->CardDefinitionId == TEXT("WaterOnlyCard")
				&& Definition->Element == ETCGCardElement::Water;
		}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExtraDeckCombinedCopyLimitTest,
	"TCG.Decks.ExtraDeck.EnforcesCombinedCopyLimit",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGExtraDeckCombinedCopyLimitTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState, 15);
	SetThirtyCardRecipeWithSplitCandidate(*GameState);
	// Keep the Main Deck at 30 while splitting exactly three copies of card 09
	// across both decks: two Main Deck copies and one Extra Deck copy.
	GameState->Player0ExtraDeckRecipe =
	{
		Entry(TEXT("DeckCopyCard_09"), 1),
		Entry(TEXT("DeckCopyCard_11"), 2),
	};

	TArray<const UTCG_CardDefinition*> MainDefinitions;
	TArray<const UTCG_CardDefinition*> ExtraDefinitions;
	FString FailureReason;
	TestTrue(TEXT("A 30-card Main Deck plus three-card Extra Deck is legal"),
		GameState->BuildDeckLoadoutDefinitionsForPlayer(
			0, MainDefinitions, ExtraDefinitions, &FailureReason));
	TestEqual(TEXT("Main Deck has 30 cards"), MainDefinitions.Num(), 30);
	TestEqual(TEXT("Extra Deck has three cards"), ExtraDefinitions.Num(), 3);
	TestEqual(TEXT("Exactly three copies may be split across Main and Extra Deck"),
		CountDefinition(MainDefinitions, TEXT("DeckCopyCard_09"))
			+ CountDefinition(ExtraDefinitions, TEXT("DeckCopyCard_09")),
		ATCG_GameState::MaxCopiesPerCard);

	GameState->Player0ExtraDeckRecipe =
	{
		Entry(TEXT("DeckCopyCard_09"), 2),
		Entry(TEXT("DeckCopyCard_11"), 1),
	};
	TestFalse(TEXT("A fourth combined copy is rejected"),
		GameState->BuildDeckLoadoutDefinitionsForPlayer(
			0, MainDefinitions, ExtraDefinitions, &FailureReason));
	TestTrue(TEXT("The error identifies the combined copy limit"),
		FailureReason.Contains(TEXT("combined")));

	GameState->Player0DeckRecipe.RemoveAt(GameState->Player0DeckRecipe.Num() - 1);
	GameState->Player0ExtraDeckRecipe = { Entry(TEXT("DeckCopyCard_11"), 3) };
	TestFalse(TEXT("A 29-card Main Deck is rejected even with three Extra Deck cards"),
		GameState->BuildDeckLoadoutDefinitionsForPlayer(
			0, MainDefinitions, ExtraDefinitions, &FailureReason));
	TestTrue(TEXT("The error identifies the exact 30-card Main Deck size"),
		FailureReason.Contains(TEXT("30")));

	GameState->Player0DeckRecipe.Add(Entry(TEXT("DeckCopyCard_10"), 1));
	GameState->Player0ExtraDeckRecipe = { Entry(TEXT("DeckCopyCard_11"), 2) };
	TestFalse(TEXT("A two-card Extra Deck is rejected with a legal Main Deck"),
		GameState->BuildDeckLoadoutDefinitionsForPlayer(
			0, MainDefinitions, ExtraDefinitions, &FailureReason));
	TestTrue(TEXT("The error identifies the exact three-card Extra Deck size"),
		FailureReason.Contains(TEXT("exactly 3")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSavedDeckLocalShapeTest,
	"TCG.Decks.SaveGame.ValidatesLocalShape",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGSavedDeckLocalShapeTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	UTCG_DeckSaveGame* SavedDeck = NewObject<UTCG_DeckSaveGame>();
	SavedDeck->DeckName = TEXT("Test Deck");
	SavedDeck->MainDeckCardIds = MakePhysicalIds(0, 10);
	SavedDeck->ExtraDeckCardIds =
	{
		TEXT("DeckCopyCard_10"),
		TEXT("DeckCopyCard_10"),
		TEXT("DeckCopyCard_11"),
	};
	FString FailureReason;
	TestTrue(TEXT("A physical 30+3 save has a valid local shape"),
		SavedDeck->ValidateLocalShape(FailureReason));

	SavedDeck->MainDeckCardIds.Pop();
	TestFalse(TEXT("A 29-card saved Main Deck is rejected"),
		SavedDeck->ValidateLocalShape(FailureReason));
	TestTrue(TEXT("The size failure is clear"), FailureReason.Contains(TEXT("exactly 30")));
	SavedDeck->MainDeckCardIds.Add(TEXT("DeckCopyCard_09"));

	SavedDeck->ExtraDeckCardIds[0] = TEXT("DeckCopyCard_00");
	TestFalse(TEXT("A fourth combined physical copy is rejected"),
		SavedDeck->ValidateLocalShape(FailureReason));
	TestTrue(TEXT("The copy failure identifies the shared cap"),
		FailureReason.Contains(TEXT("combined")));

	SavedDeck->ExtraDeckCardIds[0] = NAME_None;
	TestFalse(TEXT("A None physical card ID is rejected"),
		SavedDeck->ValidateLocalShape(FailureReason));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGApplySavedDeckForBothPlayersTest,
	"TCG.Decks.SaveGame.AppliesValidatedDeckToBothPlayers",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGApplySavedDeckForBothPlayersTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState, 12);
	UTCG_CardDefinition* ExtraCostFour =
		GameState->FindDebugCardDefinitionById(TEXT("DeckCopyCard_10"))
			? const_cast<UTCG_CardDefinition*>(GameState->FindDebugCardDefinitionById(TEXT("DeckCopyCard_10")))
			: nullptr;
	if (ExtraCostFour)
	{
		ExtraCostFour->Cost = 4;
	}

	const TArray<FName> MainIds = MakePhysicalIds(0, 10);
	const TArray<FName> ExtraIds =
	{
		TEXT("DeckCopyCard_10"),
		TEXT("DeckCopyCard_10"),
		TEXT("DeckCopyCard_11"),
	};
	FString FailureReason;
	TestTrue(TEXT("A valid saved deck is accepted"),
		GameState->ApplySavedDeckForBothPlayers(MainIds, ExtraIds, FailureReason));
	TestTrue(TEXT("Successful application clears the failure text"), FailureReason.IsEmpty());
	TestEqual(TEXT("Player 0 receives ten aggregated Main Deck rows"),
		GameState->Player0DeckRecipe.Num(), 10);
	TestEqual(TEXT("Player 1 receives the same Main Deck row count"),
		GameState->Player1DeckRecipe.Num(), GameState->Player0DeckRecipe.Num());
	TestEqual(TEXT("Player 0 receives two aggregated Extra Deck rows"),
		GameState->Player0ExtraDeckRecipe.Num(), 2);
	TestEqual(TEXT("Player 1 receives the same Extra Deck row count"),
		GameState->Player1ExtraDeckRecipe.Num(), GameState->Player0ExtraDeckRecipe.Num());
	for (int32 EntryIndex = 0; EntryIndex < GameState->Player0DeckRecipe.Num(); ++EntryIndex)
	{
		TestEqual(TEXT("Both players receive the same Main Deck IDs"),
			GameState->Player1DeckRecipe[EntryIndex].CardDefinitionId,
			GameState->Player0DeckRecipe[EntryIndex].CardDefinitionId);
		TestEqual(TEXT("Both players receive the same Main Deck copy counts"),
			GameState->Player1DeckRecipe[EntryIndex].Copies,
			GameState->Player0DeckRecipe[EntryIndex].Copies);
	}

	TArray<const UTCG_CardDefinition*> MainDefinitions;
	TArray<const UTCG_CardDefinition*> ExtraDefinitions;
	TestTrue(TEXT("The applied Player 0 loadout resolves"),
		GameState->BuildDeckLoadoutDefinitionsForPlayer(
			0, MainDefinitions, ExtraDefinitions, &FailureReason));
	TestEqual(TEXT("The resolved Main Deck contains 30 cards"), MainDefinitions.Num(), 30);
	TestEqual(TEXT("The resolved Extra Deck contains three cards"), ExtraDefinitions.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGApplySavedDeckValidationTest,
	"TCG.Decks.SaveGame.RejectsInvalidAuthoritativeDecks",
	TCGDeckCopyLimitTests::TestFlags)

bool FTCGApplySavedDeckValidationTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckCopyLimitTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}
	AddCatalog(*GameState, 13);
	UTCG_CardDefinition* CostFourMain = const_cast<UTCG_CardDefinition*>(
		GameState->FindDebugCardDefinitionById(TEXT("DeckCopyCard_12")));
	if (CostFourMain)
	{
		CostFourMain->Cost = 4;
	}

	const TArray<FName> ValidMainIds = MakePhysicalIds(0, 10);
	const TArray<FName> ValidExtraIds =
	{
		TEXT("DeckCopyCard_12"),
		TEXT("DeckCopyCard_12"),
		TEXT("DeckCopyCard_11"),
	};
	FString FailureReason;

	TArray<FName> InvalidMainIds = ValidMainIds;
	InvalidMainIds.Pop();
	TestFalse(TEXT("A 29-card physical Main Deck is rejected"),
		GameState->ApplySavedDeckForBothPlayers(InvalidMainIds, ValidExtraIds, FailureReason));
	TestTrue(TEXT("Main size failure is clear"), FailureReason.Contains(TEXT("exactly 30")));

	InvalidMainIds = ValidMainIds;
	InvalidMainIds.Last() = TEXT("UnknownSavedCard");
	TestFalse(TEXT("An unknown saved card ID is rejected"),
		GameState->ApplySavedDeckForBothPlayers(InvalidMainIds, ValidExtraIds, FailureReason));
	TestTrue(TEXT("Unknown-ID failure names the card"),
		FailureReason.Contains(TEXT("UnknownSavedCard")));

	InvalidMainIds = ValidMainIds;
	InvalidMainIds.Last() = NAME_None;
	TestFalse(TEXT("A None saved card ID is rejected"),
		GameState->ApplySavedDeckForBothPlayers(InvalidMainIds, ValidExtraIds, FailureReason));

	InvalidMainIds = ValidMainIds;
	InvalidMainIds.Last() = TEXT("DeckCopyCard_12");
	TestFalse(TEXT("A Cost 4 card in the Main Deck is rejected"),
		GameState->ApplySavedDeckForBothPlayers(InvalidMainIds, ValidExtraIds, FailureReason));
	TestTrue(TEXT("Cost failure directs the card to the Extra Deck"),
		FailureReason.Contains(TEXT("Extra Deck")));

	const TArray<FName> FourthCombinedCopyExtra =
	{
		TEXT("DeckCopyCard_00"),
		TEXT("DeckCopyCard_10"),
		TEXT("DeckCopyCard_11"),
	};
	TestFalse(TEXT("A fourth copy split across Main and Extra is rejected"),
		GameState->ApplySavedDeckForBothPlayers(
			ValidMainIds, FourthCombinedCopyExtra, FailureReason));
	TestTrue(TEXT("Combined-copy failure is clear"), FailureReason.Contains(TEXT("combined")));

	TestTrue(TEXT("A Cost 4 card remains legal in the Extra Deck"),
		GameState->ApplySavedDeckForBothPlayers(ValidMainIds, ValidExtraIds, FailureReason));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
