#include "Deck/TCG_DeckSaveGame.h"

#include "GameState/TCG_GameState.h"
#include "Kismet/GameplayStatics.h"

const FString UTCG_DeckSaveGame::SaveSlotName(TEXT("TCG_PlayerDeck"));

namespace
{
	bool ValidateDeckData(
		const FString& InDeckName,
		const TArray<FName>& MainDeckCardIds,
		const TArray<FName>& ExtraDeckCardIds,
		FString& OutFailureReason)
	{
		auto Fail = [&OutFailureReason](const FString& Reason)
		{
			OutFailureReason = Reason;
			return false;
		};

		const FString TrimmedDeckName = InDeckName.TrimStartAndEnd();
		if (TrimmedDeckName.IsEmpty())
		{
			return Fail(TEXT("Deck name cannot be empty."));
		}
		if (InDeckName != TrimmedDeckName)
		{
			return Fail(TEXT("Deck name cannot begin or end with whitespace."));
		}
		if (TrimmedDeckName.Len() > 32)
		{
			return Fail(TEXT("Deck name cannot be longer than 32 characters."));
		}
		if (MainDeckCardIds.Num() != ATCG_GameState::MaximumDeckSize)
		{
			return Fail(FString::Printf(
				TEXT("Main Deck must contain exactly %d cards; found %d."),
				ATCG_GameState::MaximumDeckSize,
				MainDeckCardIds.Num()));
		}
		if (ExtraDeckCardIds.Num() != ATCG_GameState::ExtraDeckSize)
		{
			return Fail(FString::Printf(
				TEXT("Extra Deck must contain exactly %d cards; found %d."),
				ATCG_GameState::ExtraDeckSize,
				ExtraDeckCardIds.Num()));
		}

		TMap<FName, int32> CombinedCopiesById;
		auto ValidateIds = [&Fail, &CombinedCopiesById](
			const TArray<FName>& CardIds,
			const TCHAR* DeckLabel)
		{
			for (int32 CardIndex = 0; CardIndex < CardIds.Num(); ++CardIndex)
			{
				const FName CardId = CardIds[CardIndex];
				if (CardId.IsNone())
				{
					return Fail(FString::Printf(
						TEXT("%s card %d has no CardDefinitionId."),
						DeckLabel,
						CardIndex + 1));
				}

				int32& CombinedCopies = CombinedCopiesById.FindOrAdd(CardId);
				++CombinedCopies;
				if (CombinedCopies > ATCG_GameState::MaxCopiesPerCard)
				{
					return Fail(FString::Printf(
						TEXT("Main and Extra Deck contain %d copies of %s combined; maximum is %d."),
						CombinedCopies,
						*CardId.ToString(),
						ATCG_GameState::MaxCopiesPerCard));
				}
			}
			return true;
		};

		if (!ValidateIds(MainDeckCardIds, TEXT("Main Deck"))
			|| !ValidateIds(ExtraDeckCardIds, TEXT("Extra Deck")))
		{
			return false;
		}

		OutFailureReason.Reset();
		return true;
	}
}

bool FTCGSavedDeckEntry::Validate(FString& OutFailureReason) const
{
	return ValidateDeckData(DeckName, MainDeckCardIds, ExtraDeckCardIds, OutFailureReason);
}

bool UTCG_DeckSaveGame::ValidateLocalShape(FString& OutFailureReason) const
{
	return ValidateDeckData(DeckName, MainDeckCardIds, ExtraDeckCardIds, OutFailureReason);
}

bool UTCG_DeckSaveGame::ValidateLibrary(FString& OutFailureReason) const
{
	auto Fail = [&OutFailureReason](const FString& Reason)
	{
		OutFailureReason = Reason;
		return false;
	};

	if (SaveVersion != CurrentSaveVersion)
	{
		return Fail(FString::Printf(
			TEXT("Saved deck version %d is not supported; expected version %d."),
			SaveVersion,
			CurrentSaveVersion));
	}
	if (SavedDecks.IsEmpty())
	{
		return Fail(TEXT("The deck library does not contain any decks."));
	}

	TArray<FString> SeenNames;
	SeenNames.Reserve(SavedDecks.Num());
	for (int32 DeckIndex = 0; DeckIndex < SavedDecks.Num(); ++DeckIndex)
	{
		const FTCGSavedDeckEntry& Deck = SavedDecks[DeckIndex];
		FString EntryFailureReason;
		if (!Deck.Validate(EntryFailureReason))
		{
			return Fail(FString::Printf(
				TEXT("Saved deck %d is invalid: %s"),
				DeckIndex + 1,
				*EntryFailureReason));
		}

		const FString TrimmedName = Deck.DeckName.TrimStartAndEnd();
		for (const FString& SeenName : SeenNames)
		{
			if (TrimmedName.Equals(SeenName, ESearchCase::IgnoreCase))
			{
				return Fail(FString::Printf(
					TEXT("Deck name '%s' is duplicated; deck names are case-insensitive."),
					*TrimmedName));
			}
		}
		SeenNames.Add(TrimmedName);
	}

	const FString TrimmedSelectedDeckName = SelectedDeckName.TrimStartAndEnd();
	if (TrimmedSelectedDeckName.IsEmpty())
	{
		return Fail(TEXT("No deck is selected."));
	}
	if (SelectedDeckName != TrimmedSelectedDeckName)
	{
		return Fail(TEXT("The selected deck name cannot begin or end with whitespace."));
	}
	if (!FindDeckByName(SelectedDeckName))
	{
		return Fail(FString::Printf(
			TEXT("Selected deck '%s' does not exist in the deck library."),
			*SelectedDeckName.TrimStartAndEnd()));
	}

	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::MigrateToCurrentVersion(FString& OutFailureReason)
{
	if (SaveVersion == CurrentSaveVersion)
	{
		SyncCompatibilityMirrorFromSelected();
		OutFailureReason.Reset();
		return true;
	}
	if (SaveVersion != LegacySingleDeckSaveVersion)
	{
		OutFailureReason = FString::Printf(
			TEXT("Saved deck version %d is not supported; expected version %d or legacy version %d."),
			SaveVersion,
			CurrentSaveVersion,
			LegacySingleDeckSaveVersion);
		return false;
	}

	FTCGSavedDeckEntry MigratedDeck;
	MigratedDeck.DeckName = DeckName.TrimStartAndEnd();
	if (MigratedDeck.DeckName.IsEmpty())
	{
		MigratedDeck.DeckName = TEXT("My Deck");
	}
	MigratedDeck.MainDeckCardIds = MainDeckCardIds;
	MigratedDeck.ExtraDeckCardIds = ExtraDeckCardIds;
	if (!MigratedDeck.Validate(OutFailureReason))
	{
		OutFailureReason = FString::Printf(
			TEXT("The legacy saved deck could not be migrated: %s"),
			*OutFailureReason);
		return false;
	}

	SavedDecks.Reset(1);
	SavedDecks.Add(MoveTemp(MigratedDeck));
	SelectedDeckName = SavedDecks[0].DeckName;
	SaveVersion = CurrentSaveVersion;
	SyncCompatibilityMirrorFromSelected();
	OutFailureReason.Reset();
	return true;
}

TArray<FString> UTCG_DeckSaveGame::GetDeckNames() const
{
	TArray<FString> Result;
	Result.Reserve(SavedDecks.Num());
	for (const FTCGSavedDeckEntry& Deck : SavedDecks)
	{
		Result.Add(Deck.DeckName);
	}
	return Result;
}

int32 UTCG_DeckSaveGame::FindDeckIndexByName(const FString& InDeckName) const
{
	const FString TrimmedName = InDeckName.TrimStartAndEnd();
	if (TrimmedName.IsEmpty())
	{
		return INDEX_NONE;
	}

	for (int32 DeckIndex = 0; DeckIndex < SavedDecks.Num(); ++DeckIndex)
	{
		if (SavedDecks[DeckIndex].DeckName.TrimStartAndEnd().Equals(
			TrimmedName,
			ESearchCase::IgnoreCase))
		{
			return DeckIndex;
		}
	}
	return INDEX_NONE;
}

const FTCGSavedDeckEntry* UTCG_DeckSaveGame::FindDeckByName(const FString& InDeckName) const
{
	const int32 DeckIndex = FindDeckIndexByName(InDeckName);
	return SavedDecks.IsValidIndex(DeckIndex) ? &SavedDecks[DeckIndex] : nullptr;
}

FTCGSavedDeckEntry* UTCG_DeckSaveGame::FindDeckByName(const FString& InDeckName)
{
	const int32 DeckIndex = FindDeckIndexByName(InDeckName);
	return SavedDecks.IsValidIndex(DeckIndex) ? &SavedDecks[DeckIndex] : nullptr;
}

bool UTCG_DeckSaveGame::GetSelectedDeck(
	FTCGSavedDeckEntry& OutDeck,
	FString& OutFailureReason) const
{
	const FTCGSavedDeckEntry* SelectedDeck = FindDeckByName(SelectedDeckName);
	if (!SelectedDeck)
	{
		OutFailureReason = SelectedDeckName.TrimStartAndEnd().IsEmpty()
			? TEXT("No deck is selected.")
			: FString::Printf(TEXT("Selected deck '%s' does not exist."), *SelectedDeckName);
		return false;
	}
	if (!SelectedDeck->Validate(OutFailureReason))
	{
		return false;
	}

	OutDeck = *SelectedDeck;
	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::CreateOrUpdateDeck(
	const FString& InDeckName,
	const TArray<FName>& InMainDeckCardIds,
	const TArray<FName>& InExtraDeckCardIds,
	const bool bSelectDeck,
	FString& OutFailureReason)
{
	FTCGSavedDeckEntry Candidate;
	Candidate.DeckName = InDeckName.TrimStartAndEnd();
	Candidate.MainDeckCardIds = InMainDeckCardIds;
	Candidate.ExtraDeckCardIds = InExtraDeckCardIds;
	if (!Candidate.Validate(OutFailureReason))
	{
		return false;
	}

	const int32 ExistingIndex = FindDeckIndexByName(Candidate.DeckName);
	const bool bUpdatedSelectedDeck = ExistingIndex != INDEX_NONE
		&& SelectedDeckName.Equals(SavedDecks[ExistingIndex].DeckName, ESearchCase::IgnoreCase);
	if (ExistingIndex != INDEX_NONE)
	{
		SavedDecks[ExistingIndex] = Candidate;
	}
	else
	{
		SavedDecks.Add(Candidate);
	}

	if (bSelectDeck || bUpdatedSelectedDeck || SelectedDeckName.TrimStartAndEnd().IsEmpty())
	{
		SelectedDeckName = Candidate.DeckName;
	}
	SaveVersion = CurrentSaveVersion;
	SyncCompatibilityMirrorFromSelected();
	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::SelectDeck(const FString& InDeckName, FString& OutFailureReason)
{
	const int32 DeckIndex = FindDeckIndexByName(InDeckName);
	if (!SavedDecks.IsValidIndex(DeckIndex))
	{
		OutFailureReason = FString::Printf(
			TEXT("Deck '%s' does not exist."),
			*InDeckName.TrimStartAndEnd());
		return false;
	}

	SelectedDeckName = SavedDecks[DeckIndex].DeckName;
	SyncCompatibilityMirrorFromSelected();
	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::RemoveDeck(const FString& InDeckName, FString& OutFailureReason)
{
	const int32 DeckIndex = FindDeckIndexByName(InDeckName);
	if (!SavedDecks.IsValidIndex(DeckIndex))
	{
		OutFailureReason = FString::Printf(
			TEXT("Deck '%s' does not exist."),
			*InDeckName.TrimStartAndEnd());
		return false;
	}

	const bool bRemovedSelectedDeck = SelectedDeckName.Equals(
		SavedDecks[DeckIndex].DeckName,
		ESearchCase::IgnoreCase);
	SavedDecks.RemoveAt(DeckIndex);
	if (SavedDecks.IsEmpty())
	{
		SelectedDeckName.Reset();
		DeckName = TEXT("My Deck");
		MainDeckCardIds.Reset();
		ExtraDeckCardIds.Reset();
	}
	else if (bRemovedSelectedDeck)
	{
		SelectedDeckName = SavedDecks[0].DeckName;
		SyncCompatibilityMirrorFromSelected();
	}
	else
	{
		SyncCompatibilityMirrorFromSelected();
	}

	OutFailureReason.Reset();
	return true;
}

void UTCG_DeckSaveGame::SyncCompatibilityMirrorFromSelected()
{
	const FTCGSavedDeckEntry* SelectedDeck = FindDeckByName(SelectedDeckName);
	if (!SelectedDeck)
	{
		return;
	}

	SelectedDeckName = SelectedDeck->DeckName;
	DeckName = SelectedDeck->DeckName;
	MainDeckCardIds = SelectedDeck->MainDeckCardIds;
	ExtraDeckCardIds = SelectedDeck->ExtraDeckCardIds;
}

UTCG_DeckSaveGame* UTCG_DeckSaveGame::LoadDeckLibrary(FString& OutFailureReason)
{
	OutFailureReason.Reset();
	if (!DoesSavedDeckExist())
	{
		OutFailureReason = TEXT("No saved deck exists yet.");
		return nullptr;
	}

	USaveGame* LoadedObject = UGameplayStatics::LoadGameFromSlot(SaveSlotName, SaveUserIndex);
	UTCG_DeckSaveGame* LoadedLibrary = Cast<UTCG_DeckSaveGame>(LoadedObject);
	if (!LoadedLibrary)
	{
		OutFailureReason = TEXT("The saved deck could not be read or has an incompatible format.");
		return nullptr;
	}

	const bool bRequiresMigration = LoadedLibrary->SaveVersion != CurrentSaveVersion;
	if (!LoadedLibrary->MigrateToCurrentVersion(OutFailureReason)
		|| !LoadedLibrary->ValidateLibrary(OutFailureReason))
	{
		return nullptr;
	}
	if (bRequiresMigration
		&& !UGameplayStatics::SaveGameToSlot(LoadedLibrary, SaveSlotName, SaveUserIndex))
	{
		OutFailureReason = TEXT("The legacy deck was migrated but the new deck library could not be written.");
		return nullptr;
	}

	OutFailureReason.Reset();
	return LoadedLibrary;
}

UTCG_DeckSaveGame* UTCG_DeckSaveGame::LoadSavedDeck(FString& OutFailureReason)
{
	return LoadDeckLibrary(OutFailureReason);
}

UTCG_DeckSaveGame* UTCG_DeckSaveGame::LoadOrCreate(UObject* WorldContextObject)
{
	(void)WorldContextObject;
	if (DoesSavedDeckExist())
	{
		if (UTCG_DeckSaveGame* LoadedLibrary = Cast<UTCG_DeckSaveGame>(
			UGameplayStatics::LoadGameFromSlot(SaveSlotName, SaveUserIndex)))
		{
			FString MigrationFailureReason;
			const bool bRequiresMigration = LoadedLibrary->SaveVersion != CurrentSaveVersion;
			if (LoadedLibrary->MigrateToCurrentVersion(MigrationFailureReason))
			{
				if (bRequiresMigration)
				{
					UGameplayStatics::SaveGameToSlot(LoadedLibrary, SaveSlotName, SaveUserIndex);
				}
				return LoadedLibrary;
			}
		}
	}

	return Cast<UTCG_DeckSaveGame>(
		UGameplayStatics::CreateSaveGameObject(StaticClass()));
}

bool UTCG_DeckSaveGame::Save(UObject* WorldContextObject) const
{
	(void)WorldContextObject;
	UTCG_DeckSaveGame* MutableThis = const_cast<UTCG_DeckSaveGame*>(this);
	MutableThis->SyncCompatibilityMirrorFromSelected();

	FString FailureReason;
	return ValidateLibrary(FailureReason)
		&& UGameplayStatics::SaveGameToSlot(MutableThis, SaveSlotName, SaveUserIndex);
}

bool UTCG_DeckSaveGame::SaveDeck(
	const FString& InDeckName,
	const TArray<FName>& InMainDeckCardIds,
	const TArray<FName>& InExtraDeckCardIds,
	FString& OutFailureReason)
{
	UTCG_DeckSaveGame* DeckLibrary = LoadOrCreate(nullptr);
	if (!DeckLibrary)
	{
		OutFailureReason = TEXT("Could not create the deck save object.");
		return false;
	}
	if (!DeckLibrary->CreateOrUpdateDeck(
		InDeckName,
		InMainDeckCardIds,
		InExtraDeckCardIds,
		true,
		OutFailureReason))
	{
		return false;
	}
	if (!DeckLibrary->ValidateLibrary(OutFailureReason))
	{
		return false;
	}
	if (!UGameplayStatics::SaveGameToSlot(DeckLibrary, SaveSlotName, SaveUserIndex))
	{
		OutFailureReason = TEXT("The deck library could not be written to the local save slot.");
		return false;
	}

	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::SelectSavedDeck(
	const FString& InDeckName,
	FString& OutFailureReason)
{
	UTCG_DeckSaveGame* DeckLibrary = LoadDeckLibrary(OutFailureReason);
	if (!DeckLibrary || !DeckLibrary->SelectDeck(InDeckName, OutFailureReason))
	{
		return false;
	}
	if (!UGameplayStatics::SaveGameToSlot(DeckLibrary, SaveSlotName, SaveUserIndex))
	{
		OutFailureReason = TEXT("The selected deck could not be written to the local save slot.");
		return false;
	}

	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::DeleteNamedDeck(
	const FString& InDeckName,
	FString& OutFailureReason)
{
	UTCG_DeckSaveGame* DeckLibrary = LoadDeckLibrary(OutFailureReason);
	if (!DeckLibrary || !DeckLibrary->RemoveDeck(InDeckName, OutFailureReason))
	{
		return false;
	}
	if (DeckLibrary->SavedDecks.IsEmpty())
	{
		return DeleteSavedDeck(OutFailureReason);
	}
	if (!DeckLibrary->ValidateLibrary(OutFailureReason))
	{
		return false;
	}
	if (!UGameplayStatics::SaveGameToSlot(DeckLibrary, SaveSlotName, SaveUserIndex))
	{
		OutFailureReason = TEXT("The deck library could not be written after deleting the deck.");
		return false;
	}

	OutFailureReason.Reset();
	return true;
}

bool UTCG_DeckSaveGame::DeleteSavedDeck(FString& OutFailureReason)
{
	OutFailureReason.Reset();
	if (!DoesSavedDeckExist())
	{
		return true;
	}
	if (!UGameplayStatics::DeleteGameInSlot(SaveSlotName, SaveUserIndex))
	{
		OutFailureReason = TEXT("The saved deck library could not be deleted.");
		return false;
	}
	return true;
}

bool UTCG_DeckSaveGame::DoesSavedDeckExist()
{
	return UGameplayStatics::DoesSaveGameExist(SaveSlotName, SaveUserIndex);
}
