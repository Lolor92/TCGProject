#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "TCG_DeckSaveGame.generated.h"

/** One named constructed deck in the local deck library. */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGSavedDeckEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	FString DeckName;

	/** Exactly 30 physical cards in the deck builder's saved display order. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	TArray<FName> MainDeckCardIds;

	/** Exactly three physical cards in the deck builder's saved display order. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	TArray<FName> ExtraDeckCardIds;

	/** Validates the trimmed non-empty name, sizes, IDs, and combined copy cap. */
	bool Validate(FString& OutFailureReason) const;
};

/**
 * The local player's named constructed-deck library.
 *
 * Deck order is stable and card IDs are stored once per physical card in
 * display order. Deck names are unique under case-insensitive comparison.
 */
UCLASS(BlueprintType)
class TCGPROJECT_API UTCG_DeckSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LegacySingleDeckSaveVersion = 1;
	static constexpr int32 CurrentSaveVersion = 2;
	static constexpr int32 SaveUserIndex = 0;
	static const FString SaveSlotName;

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	int32 SaveVersion = CurrentSaveVersion;

	/** All locally saved decks, in the order shown by the deck selector. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	TArray<FTCGSavedDeckEntry> SavedDecks;

	/** Display name of the currently selected deck (matched case-insensitively). */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	FString SelectedDeckName;

	/**
	 * Compatibility mirror of the selected deck. Kept serialized so version-one
	 * saves can be migrated in place and older call sites continue to read the
	 * selected deck while they transition to the library API.
	 */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	FString DeckName = TEXT("My Deck");

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	TArray<FName> MainDeckCardIds;

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "TCG|Deck")
	TArray<FName> ExtraDeckCardIds;

	/** Validates the compatibility/selected deck fields only. */
	bool ValidateLocalShape(FString& OutFailureReason) const;

	/** Validates every library entry, unique names, and the selected deck. */
	bool ValidateLibrary(FString& OutFailureReason) const;

	/** Migrates a version-one single-deck object to the named library format. */
	bool MigrateToCurrentVersion(FString& OutFailureReason);

	/** Returns deck names in their stable saved/display order. */
	TArray<FString> GetDeckNames() const;

	/** Finds a deck by trimmed case-insensitive name. */
	const FTCGSavedDeckEntry* FindDeckByName(const FString& InDeckName) const;
	FTCGSavedDeckEntry* FindDeckByName(const FString& InDeckName);

	/** Copies the selected deck out of the library. */
	bool GetSelectedDeck(FTCGSavedDeckEntry& OutDeck, FString& OutFailureReason) const;

	/**
	 * Creates a deck or replaces the case-insensitive name match in place.
	 * The supplied display casing is retained and the deck may be selected.
	 */
	bool CreateOrUpdateDeck(
		const FString& InDeckName,
		const TArray<FName>& InMainDeckCardIds,
		const TArray<FName>& InExtraDeckCardIds,
		bool bSelectDeck,
		FString& OutFailureReason);

	/** Selects an existing deck using trimmed case-insensitive name matching. */
	bool SelectDeck(const FString& InDeckName, FString& OutFailureReason);

	/** Removes an existing deck. The first remaining deck becomes selected. */
	bool RemoveDeck(const FString& InDeckName, FString& OutFailureReason);

	/** Loads, migrates, and validates the named deck library. */
	static UTCG_DeckSaveGame* LoadDeckLibrary(FString& OutFailureReason);

	/** Backward-compatible alias that returns a library with selected mirrors. */
	static UTCG_DeckSaveGame* LoadSavedDeck(FString& OutFailureReason);

	/** Loads/migrates the slot, otherwise returns a new empty editable library. */
	static UTCG_DeckSaveGame* LoadOrCreate(UObject* WorldContextObject);

	/** Validates and writes this complete library to TCG_PlayerDeck for user 0. */
	bool Save(UObject* WorldContextObject) const;

	/** Creates or updates and selects one named deck without replacing others. */
	static bool SaveDeck(
		const FString& InDeckName,
		const TArray<FName>& InMainDeckCardIds,
		const TArray<FName>& InExtraDeckCardIds,
		FString& OutFailureReason);

	/** Loads, selects, and persists an existing named deck. */
	static bool SelectSavedDeck(const FString& InDeckName, FString& OutFailureReason);

	/** Loads and deletes one named deck, deleting the slot if it was the last. */
	static bool DeleteNamedDeck(const FString& InDeckName, FString& OutFailureReason);

	/** Idempotently deletes the complete TCG_PlayerDeck library for user 0. */
	static bool DeleteSavedDeck(FString& OutFailureReason);

	static bool DoesSavedDeckExist();

private:
	int32 FindDeckIndexByName(const FString& InDeckName) const;
	void SyncCompatibilityMirrorFromSelected();
};
