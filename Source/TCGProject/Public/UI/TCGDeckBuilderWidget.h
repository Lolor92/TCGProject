#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/SlateEnums.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGDeckBuilderWidget.generated.h"

class UButton;
class UComboBoxString;
class UDragDropOperation;
class UEditableTextBox;
class UScrollBox;
class UTextBlock;
class UUniformGridPanel;
class UTCG_CardDefinition;
class UTCGCardDetailWidgetBase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTCGDeckBuilderActionSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FTCGDeckBuilderDeckNameSignature,
	FString,
	DeckName);

/**
 * Controller-agnostic native deck editor.
 *
 * The controller supplies the available definitions and saved card IDs. The
 * widget owns local editing and validation, then broadcasts Save or Back intent.
 */
UCLASS(Blueprintable)
class TCGPROJECT_API UTCGDeckBuilderWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Deck Builder")
	void SetCatalog(const TArray<UTCG_CardDefinition*>& InCatalog);

	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Deck Builder")
	void SetDeck(const TArray<FName>& InMainDeckCardIds, const TArray<FName>& InExtraDeckCardIds);

	/** Refreshes the saved-deck selector without changing the cards being edited. */
	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Deck Builder")
	void SetDeckLibrary(const TArray<FString>& InDeckNames, const FString& InSelectedDeckName);

	/** Loads either a persisted deck or an unsaved named draft into the editor. */
	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Deck Builder")
	void SetEditingDeck(
		const FString& InDeckName,
		const TArray<FName>& InMainDeckCardIds,
		const TArray<FName>& InExtraDeckCardIds,
		bool bInIsSavedDeck);

	/** Starts an empty draft using a unique name based on the current library. */
	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Deck Builder")
	void BeginNewDeckDraft();

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Deck Builder")
	FString GetDeckName() const;

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Deck Builder")
	FString GetActiveSavedDeckName() const { return ActiveSavedDeckName; }

	const TArray<FName>& GetMainDeckCardIds() const { return MainDeckCardIds; }
	const TArray<FName>& GetExtraDeckCardIds() const { return ExtraDeckCardIds; }

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Deck Builder")
	TArray<FName> GetMainDeckCardIdsCopy() const { return MainDeckCardIds; }

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Deck Builder")
	TArray<FName> GetExtraDeckCardIdsCopy() const { return ExtraDeckCardIds; }

	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Deck Builder")
	void SetStatusMessage(FText InStatusMessage);

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Deck Builder")
	bool IsDeckComplete() const;

	UPROPERTY(BlueprintAssignable, Category = "TCG|UI|Deck Builder")
	FTCGDeckBuilderActionSignature OnBackRequested;

	UPROPERTY(BlueprintAssignable, Category = "TCG|UI|Deck Builder")
	FTCGDeckBuilderActionSignature OnSaveRequested;

	UPROPERTY(BlueprintAssignable, Category = "TCG|UI|Deck Builder")
	FTCGDeckBuilderDeckNameSignature OnDeckSelectionRequested;

	UPROPERTY(BlueprintAssignable, Category = "TCG|UI|Deck Builder")
	FTCGDeckBuilderDeckNameSignature OnDeleteDeckRequested;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual bool NativeOnDrop(
		const FGeometry& InGeometry,
		const FDragDropEvent& InDragDropEvent,
		UDragDropOperation* InOperation) override;

private:
	static constexpr int32 MainDeckCapacity = 30;
	static constexpr int32 ExtraDeckCapacity = 3;
	static constexpr int32 MaximumCopiesPerCard = 3;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTCG_CardDefinition>> Catalog;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTCG_CardDefinition>> FilteredCatalog;

	UPROPERTY(Transient)
	TObjectPtr<UTCGCardDetailWidgetBase> NativeCardPreview = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UUniformGridPanel> NativeMainDeckGrid = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UUniformGridPanel> NativeExtraDeckGrid = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UUniformGridPanel> NativeCatalogGrid = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> NativeCatalogScroll = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NativeSearchBox = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> NativeElementFilter = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> NativeCostFilter = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> NativeTypeFilter = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> NativeDeckNameBox = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> NativeDeckSelector = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeMainCountText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeExtraCountText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeCatalogCountText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeDeckLibraryCountText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeSaveButtonText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeSelectedCardText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeStatusText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeAddMainButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeAddExtraButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeSaveButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeBackButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeClearButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeDeleteDeckButton = nullptr;

	UPROPERTY(Transient)
	TArray<FName> MainDeckCardIds;

	UPROPERTY(Transient)
	TArray<FName> ExtraDeckCardIds;

	FName SelectedCardDefinitionId = NAME_None;
	FString SearchFilter;
	FString SelectedElementFilter = TEXT("All Elements");
	FString SelectedCostFilter = TEXT("All Costs");
	FString SelectedTypeFilter = TEXT("All Types");
	TArray<FString> DeckLibraryNames;
	FString EditingDeckName = TEXT("New Deck");
	FString ActiveSavedDeckName;
	FText StatusMessage;
	bool bUsingNativeLayout = false;
	bool bUpdatingDeckLibraryControls = false;

	FTCGCardWidgetData BuildCardDataFromDefinition(const UTCG_CardDefinition* Definition, int32 PresentationIndex) const;
	UTCG_CardDefinition* FindDefinitionById(FName CardDefinitionId) const;
	int32 GetCombinedCopyCount(FName CardDefinitionId) const;
	bool ValidateDeck(FText* OutReason = nullptr) const;
	void ApplyCatalogFilters();
	void RebuildCatalogGrid();
	void RebuildDeckGrids();
	void RefreshCountsAndActions();
	void RefreshSelectedPreview();
	void RestorePreviewAfterHover();
	void UpdateDefaultStatusFromDeck();
	void SelectCard(FName CardDefinitionId);
	bool TryAddCardToDeck(FName CardDefinitionId, bool bToExtraDeck, FText& OutMessage);
	bool TryRemoveCardFromDeck(
		int32 DeckIndex,
		bool bFromExtraDeck,
		FName& OutRemovedCardId,
		FText& OutMessage);
	void FinishDeckMutation();
	void RefreshDeckLibraryControls();
	FString MakeUniqueDraftName() const;
	bool ValidateDeckName(FText* OutReason = nullptr) const;

	UFUNCTION()
	void HandleSearchTextChanged(const FText& NewText);

	UFUNCTION()
	void HandleElementFilterChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void HandleCostFilterChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void HandleTypeFilterChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void HandleDeckNameChanged(const FText& NewText);

	UFUNCTION()
	void HandleDeckSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void HandleNewDeckClicked();

	UFUNCTION()
	void HandleDeleteDeckClicked();

	UFUNCTION()
	void HandleCatalogCardClicked(int32 CatalogIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleCatalogCardRightClicked(int32 CatalogIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleCatalogCardHoverChanged(int32 CatalogIndex, bool bIsHovered);

	UFUNCTION()
	void HandleMainDeckCardClicked(int32 DeckIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleMainDeckCardRightClicked(int32 DeckIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleMainDeckCardHoverChanged(int32 DeckIndex, bool bIsHovered);

	UFUNCTION()
	void HandleExtraDeckCardClicked(int32 DeckIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleExtraDeckCardRightClicked(int32 DeckIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleExtraDeckCardHoverChanged(int32 DeckIndex, bool bIsHovered);

	UFUNCTION()
	void HandleAddMainClicked();

	UFUNCTION()
	void HandleAddExtraClicked();

	UFUNCTION()
	void HandleSaveClicked();

	UFUNCTION()
	void HandleBackClicked();

	UFUNCTION()
	void HandleClearClicked();
};
