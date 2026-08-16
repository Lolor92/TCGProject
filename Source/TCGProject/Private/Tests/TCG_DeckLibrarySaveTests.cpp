#if WITH_DEV_AUTOMATION_TESTS

#include "Deck/TCG_DeckSaveGame.h"

#include "Misc/AutomationTest.h"

namespace TCGDeckLibrarySaveTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::EngineFilter;

	TArray<FName> MakeUniqueIds(const TCHAR* Prefix, const int32 Count)
	{
		TArray<FName> Result;
		Result.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Result.Add(FName(*FString::Printf(TEXT("%s_%02d"), Prefix, Index)));
		}
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGNamedDeckLibraryOperationsTest,
	"TCG.Decks.SaveGame.NamedLibraryOperations",
	TCGDeckLibrarySaveTests::TestFlags)

bool FTCGNamedDeckLibraryOperationsTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckLibrarySaveTests;
	(void)Parameters;

	UTCG_DeckSaveGame* Library = NewObject<UTCG_DeckSaveGame>();
	const TArray<FName> MainA = MakeUniqueIds(TEXT("MainA"), 30);
	const TArray<FName> ExtraA = MakeUniqueIds(TEXT("ExtraA"), 3);
	const TArray<FName> MainB = MakeUniqueIds(TEXT("MainB"), 30);
	const TArray<FName> ExtraB = MakeUniqueIds(TEXT("ExtraB"), 3);
	FString FailureReason;

	TestFalse(TEXT("A blank deck name is rejected"),
		Library->CreateOrUpdateDeck(TEXT("   "), MainA, ExtraA, true, FailureReason));
	TestTrue(TEXT("The blank-name failure is clear"), FailureReason.Contains(TEXT("name")));
	TestFalse(TEXT("A deck name longer than 32 characters is rejected"),
		Library->CreateOrUpdateDeck(
			TEXT("This deck name is definitely much too long"),
			MainA,
			ExtraA,
			true,
			FailureReason));

	TestTrue(TEXT("The first named deck can be created and selected"),
		Library->CreateOrUpdateDeck(TEXT("  Shadow Pact  "), MainA, ExtraA, true, FailureReason));
	TestEqual(TEXT("Whitespace is trimmed from the saved name"),
		Library->SelectedDeckName, FString(TEXT("Shadow Pact")));
	TestEqual(TEXT("The selected compatibility mirror is synchronized"),
		Library->DeckName, FString(TEXT("Shadow Pact")));

	TestTrue(TEXT("A second named deck can be created without changing selection"),
		Library->CreateOrUpdateDeck(TEXT("Nightfall"), MainB, ExtraB, false, FailureReason));
	TestEqual(TEXT("The library contains two decks"), Library->SavedDecks.Num(), 2);
	TestEqual(TEXT("Creating an unselected deck retains current selection"),
		Library->SelectedDeckName, FString(TEXT("Shadow Pact")));

	TestTrue(TEXT("A case-insensitive name match updates in place"),
		Library->CreateOrUpdateDeck(TEXT("shadow pact"), MainB, ExtraB, false, FailureReason));
	TestEqual(TEXT("Case-insensitive update does not duplicate a deck"),
		Library->SavedDecks.Num(), 2);
	TestEqual(TEXT("Updated display casing is retained"),
		Library->SavedDecks[0].DeckName, FString(TEXT("shadow pact")));
	TestEqual(TEXT("Selected name follows a case-only update"),
		Library->SelectedDeckName, FString(TEXT("shadow pact")));

	TestTrue(TEXT("Selection uses case-insensitive lookup"),
		Library->SelectDeck(TEXT("NIGHTFALL"), FailureReason));
	TestEqual(TEXT("Selection stores canonical display name"),
		Library->SelectedDeckName, FString(TEXT("Nightfall")));
	TestTrue(TEXT("A complete two-deck library validates"),
		Library->ValidateLibrary(FailureReason));

	TestTrue(TEXT("The selected deck can be removed case-insensitively"),
		Library->RemoveDeck(TEXT("nightfall"), FailureReason));
	TestEqual(TEXT("One deck remains"), Library->SavedDecks.Num(), 1);
	TestEqual(TEXT("The first remaining deck becomes selected"),
		Library->SelectedDeckName, FString(TEXT("shadow pact")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSingleDeckSaveMigrationTest,
	"TCG.Decks.SaveGame.MigratesVersionOneDeck",
	TCGDeckLibrarySaveTests::TestFlags)

bool FTCGSingleDeckSaveMigrationTest::RunTest(const FString& Parameters)
{
	using namespace TCGDeckLibrarySaveTests;
	(void)Parameters;

	UTCG_DeckSaveGame* LegacySave = NewObject<UTCG_DeckSaveGame>();
	LegacySave->SaveVersion = UTCG_DeckSaveGame::LegacySingleDeckSaveVersion;
	LegacySave->DeckName = TEXT("  Original Deck  ");
	LegacySave->MainDeckCardIds = MakeUniqueIds(TEXT("LegacyMain"), 30);
	LegacySave->ExtraDeckCardIds = MakeUniqueIds(TEXT("LegacyExtra"), 3);
	FString FailureReason;

	TestTrue(TEXT("A valid version-one deck migrates"),
		LegacySave->MigrateToCurrentVersion(FailureReason));
	TestEqual(TEXT("Migration advances the save version"),
		LegacySave->SaveVersion, UTCG_DeckSaveGame::CurrentSaveVersion);
	TestEqual(TEXT("Migration creates exactly one library entry"),
		LegacySave->SavedDecks.Num(), 1);
	TestEqual(TEXT("Migration trims and selects the legacy name"),
		LegacySave->SelectedDeckName, FString(TEXT("Original Deck")));
	TestTrue(TEXT("The migrated library validates"),
		LegacySave->ValidateLibrary(FailureReason));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
