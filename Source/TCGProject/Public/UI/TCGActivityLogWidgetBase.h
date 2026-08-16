#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGActivityLogWidgetBase.generated.h"

class UBorder;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UTCGActivityLogEntryWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FTCGActivityLogCardSelectedSignature,
	int32,
	EntryId);

/** Always-visible, privacy-safe client activity history anchored to the right rail. */
UCLASS()
class TCGPROJECT_API UTCGActivityLogWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Appends in visual order, assigns EntryId, and returns the assigned id. */
	int32 AddActivityEntry(const FTCGActivityLogEntryData& InEntryData);

	void SetEntryActive(int32 EntryId, bool bActive);
	void SetChainActive(int32 ChainSerial, bool bActive);
	void ClearAllActiveEntries();
	bool GetActivityEntry(int32 EntryId, FTCGActivityLogEntryData& OutEntryData) const;

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Activity Log")
	void ClearActivityLog();

	UPROPERTY(BlueprintAssignable, Category="TCG|UI|Activity Log")
	FTCGActivityLogCardSelectedSignature OnCardSelected;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativePanelOuter_Border = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativePanelInner_Border = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeCount_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> NativeScrollBox = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> NativeEntryList = nullptr;

	UFUNCTION()
	void HandleEntryClicked(int32 EntryId);

private:
	void RefreshActivityEntries(bool bScrollToNewest);
	bool IsDuplicateEvent(const FTCGActivityLogEntryData& Candidate) const;

	UPROPERTY(Transient)
	TArray<FTCGActivityLogEntryData> ActivityEntries;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTCGActivityLogEntryWidget>> NativeEntryWidgets;

	int32 NextEntryId = 1;
	int32 MaximumEntryCount = 50;
};
