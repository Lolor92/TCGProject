#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TimerManager.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGHandWidgetBase.generated.h"

class UPanelWidget;
class UBorder;
class USizeBox;
class UTextBlock;
class UTCGCardWidgetBase;
class UWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGHandCardSelectedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGHandCardPressedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGHandCardReleasedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FTCGHandCardHoverChangedSignature,
	int32,
	HandIndex,
	UObject*,
	SourceObject,
	bool,
	bIsHovered);

struct FTCGHandChainLinkPresentationState
{
	int32 ChainSerial = INDEX_NONE;
	int32 ChainIndex = INDEX_NONE;
	bool bIsLatestChainLink = false;
};

UCLASS(Blueprintable)
class TCGPROJECT_API UTCGHandWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SetHandData(const FTCGHandWidgetData& InHandData);

	/** Uses the tighter local-hand layout without changing browser or field card sizing. */
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SetCompactPresentation(bool bInCompactPresentation);

	/** Enables the turn-player lift, bounce, and playable glow without disabling hover inspection. */
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SetPlayablePresentationActive(bool bInActive);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SetTrayLabels(FText Title, FText Hint);

	/**
	 * Removes the native tray paper while preserving its header, scrolling, cards,
	 * and input. Intended for hand-style card strips embedded in another panel.
	 */
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SetTransparentTrayPresentation(bool bInTransparentTrayPresentation);

	UFUNCTION(BlueprintPure, Category="TCG|UI|Hand")
	const FTCGHandWidgetData& GetHandData() const { return HandData; }

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SetCardWidgetClass(TSubclassOf<UTCGCardWidgetBase> InCardWidgetClass);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void RebuildHandCards();

	/**
	 * Keeps incoming draw cards in the fan layout as invisible placeholders. The
	 * stationary cards therefore move to their final fan positions once per draw
	 * batch instead of rebuilding and recentring after every arriving proxy.
	 */
	void SetPresentationSuppressedCardIds(const TSet<FGuid>& InCardInstanceIds);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void SelectHandCard(int32 HandIndex);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand")
	void ClearHandSelection();

	UFUNCTION(BlueprintPure, Category="TCG|UI|Hand")
	bool GetCardDataByHandIndex(int32 HandIndex, FTCGCardWidgetData& OutCardData) const;

	/**
	 * Resolves the painted centre and size of a card in DPI-adjusted viewport units.
	 * Instance identity is preferred; FallbackHandIndex keeps pre-move presentation
	 * snapshots usable after replication has already removed or reordered the card.
	 */
	bool GetCardPresentationAnchor(
		const FGuid& CardInstanceId,
		int32 FallbackHandIndex,
		FVector2D& OutViewportCenter,
		FVector2D& OutViewportSize) const;

	/** Plays the public effect-activation cue on one card already rendered in this hand. */
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand|Presentation")
	bool PlayEffectActivationPresentation(
		FGuid CardInstanceId,
		float DurationSeconds = 1.0f);

	/** Adds or updates the persistent chain badge on one rendered hand card. */
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand|Presentation")
	bool SetChainLinkPresentation(
		FGuid CardInstanceId,
		int32 ChainSerial,
		int32 ChainIndex,
		bool bIsLatestChainLink);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Hand|Presentation")
	void ClearChainLinkPresentations();

	UPROPERTY(BlueprintAssignable, Category="TCG|UI|Hand")
	FTCGHandCardSelectedSignature OnHandCardSelected;

	UPROPERTY(BlueprintAssignable, Category="TCG|UI|Hand")
	FTCGHandCardPressedSignature OnHandCardPressed;

	UPROPERTY(BlueprintAssignable, Category="TCG|UI|Hand")
	FTCGHandCardReleasedSignature OnHandCardReleased;

	/**
	 * Pointer-only inspection signal. It is intentionally independent from card
	 * selection so previews never alter click, choice, or drag/drop state.
	 */
	UPROPERTY(BlueprintAssignable, Category="TCG|UI|Hand")
	FTCGHandCardHoverChangedSignature OnHandCardHoverChanged;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Hand")
	FTCGHandWidgetData HandData;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Hand")
	TSubclassOf<UTCGCardWidgetBase> CardWidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Hand")
	bool bAutoRebuildCardWidgets = true;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Hand")
	TObjectPtr<UPanelWidget> CardContainer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Hand")
	TArray<TObjectPtr<UTCGCardWidgetBase>> SpawnedCardWidgets;

	/** Outer layout cells used to fan and layer only the native local hand. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> SpawnedCardLayoutWidgets;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeHandCount_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeHandTray_Border = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeTitle_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeHint_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> NativeRoot_SizeBox = nullptr;

	UPROPERTY(Transient)
	FText TrayTitle;

	UPROPERTY(Transient)
	FText TrayHint;

	bool bUsingNativeLayout = false;
	bool bHasCustomTrayLabels = false;
	bool bCompactPresentation = false;
	bool bTransparentTrayPresentation = false;
	bool bPlayablePresentationActive = false;
	// UButton emits Pressed and Clicked for one mouse action. The pressed path owns
	// selection so drag can start immediately; this marker suppresses the duplicate
	// clicked broadcast (which would otherwise toggle a rules-choice card back off).
	int32 PressSelectedHandIndex = INDEX_NONE;
	FGuid ActiveEffectPresentationCardInstanceId;
	/** Survives a replicated hand rebuild while a chain remains active. */
	TMap<FGuid, FTCGHandChainLinkPresentationState> ActiveChainLinkPresentations;
	/** Draw-flight placeholders retain their layout cells but cannot paint or receive input. */
	TSet<FGuid> PresentationSuppressedCardInstanceIds;
	/** Last painted anchors keep mulligan departures stable if replication wins the RPC race. */
	TMap<FGuid, FVector2D> CachedCardPresentationCenters;
	TMap<FGuid, FVector2D> CachedCardPresentationSizes;
	/** Starting offsets for a short, layout-only fan reflow of stationary cards. */
	TMap<FGuid, FVector2D> PendingFanReflowOffsets;
	float FanReflowElapsedSeconds = -1.0f;
	float FanReflowDurationSeconds = 0.20f;
	FTimerHandle EffectPresentationLayerTimerHandle;

	UFUNCTION()
	void HandleCardWidgetClicked(int32 HandIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleCardWidgetPressed(int32 HandIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleCardWidgetReleased(int32 HandIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleCardWidgetHoverChanged(int32 HandIndex, bool bIsHovered);

	void RefreshCompactFanSelectionOrder();
	void RefreshPresentationSuppression();
	void CacheCurrentCardPresentationAnchors();
	bool GetCardPresentationAnchorAtWidgetIndex(
		int32 WidgetIndex,
		FVector2D& OutViewportCenter,
		FVector2D& OutViewportSize) const;

	UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Hand")
	void BP_OnHandDataChanged();

	UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Hand")
	void BP_OnHandSelectionChanged(int32 SelectedHandIndex);
};
