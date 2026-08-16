#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameState/TCG_PresentationConstants.h"
#include "TimerManager.h"
#include "UI/TCGCardWidgetBase.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGMatchHUDWidgetBase.generated.h"

class UTCGCardDetailWidgetBase;
class UTCGHandWidgetBase;
class UBorder;
class UButton;
class UCanvasPanel;
class UHorizontalBox;
class UScaleBox;
class USizeBox;
class UTextBlock;
class UWidget;
class UTCGCardWidgetBase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGHUDHandCardSelectedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGHUDHandCardPressedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGHUDHandCardReleasedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTCGHUDChoiceCardToggledSignature, FGuid, CardInstanceId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTCGHUDChoiceActionSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTCGHUDEndTurnRequestedSignature);
DECLARE_MULTICAST_DELEGATE_OneParam(FTCGOnCardTravelPresentationFinished, int32);

/** Native motion language used by the reusable screen-space card travel proxy. */
enum class ETCGCardTravelVisualStyle : uint8
{
	PlayToField,
	Discard,
	Destroyed,
	Mill,
	Banish,
	ReturnToHand,
	Recover,
	Revive,
	Attach,
	Generic
};

/** Fully resolved HUD-canvas request; gameplay/location resolution stays in the controller. */
struct FTCGCardTravelPresentationRequest
{
	int32 PresentationSerial = INDEX_NONE;
	FTCGCardWidgetData CardData;
	/** Per-view face state at departure and arrival; differing states drive a midpoint pinch/flip. */
	bool bStartFaceDown = false;
	bool bEndFaceDown = false;
	FVector2D StartCanvasCenter = FVector2D::ZeroVector;
	FVector2D EndCanvasCenter = FVector2D::ZeroVector;
	FVector2D StartCanvasSize = FVector2D(127.0f, 183.0f);
	FVector2D EndCanvasSize = FVector2D(146.0f, 210.0f);
	/** The endpoint is the elevated start of a separate, purely vertical placement slam. */
	bool bEndsAtPlacementSlamStart = false;
	/** Applies the taller arc and readable apex slowdown shared by all hand arrivals. */
	bool bEndsInHand = false;
	float DurationSeconds = 0.65f;
	ETCGCardTravelVisualStyle VisualStyle = ETCGCardTravelVisualStyle::Generic;
};

struct FTCGActiveCardTravelPresentation
{
	FTCGCardTravelPresentationRequest Request;
	float ElapsedSeconds = 0.0f;
	FVector2D ControlCanvasCenter = FVector2D::ZeroVector;
	FVector2D SecondControlCanvasCenter = FVector2D::ZeroVector;
	TWeakObjectPtr<UTCGCardWidgetBase> CardWidget;
	TWeakObjectPtr<UWidget> ProxyRootWidget;
	bool bShowingEndFaceState = false;
};

struct FTCGQueuedActionPresentation
{
	FText Heading;
	FText Detail;
	float DurationSeconds = 0.7f;
	bool bGold = false;
	bool bWaitForDrawPresentations = false;
	bool bSlideOutRight = false;
};

struct FTCGActiveDrawPresentation
{
	int32 PresentationSerial = 0;
	bool bLocalPlayerDraw = false;
	bool bUseApexSlowdown = false;
	int32 ResultingHandCount = 0;
	/** Current slot in the eventual local fan; refreshed if another draw batch queues. */
	int32 TargetHandIndex = INDEX_NONE;
	FGuid LocalCardInstanceId;
	float StartDelaySeconds = 0.0f;
	float ElapsedSeconds = 0.0f;
	float DurationSeconds = 0.55f;
	FVector2D StartPosition = FVector2D::ZeroVector;
	FVector2D ControlPosition = FVector2D::ZeroVector;
	FVector2D EndPosition = FVector2D::ZeroVector;
	FVector2D EndSize = FVector2D(146.0f, 210.0f);
	float EndRotationDegrees = 0.0f;
	/** A completed proxy remains parked over its placeholder until its whole batch arrives. */
	bool bFlightComplete = false;
	TWeakObjectPtr<UTCGCardWidgetBase> CardWidget;
};

struct FTCGDeferredDrawPresentation
{
	int32 PresentationSerial = 0;
	bool bLocalPlayerDraw = false;
	bool bUseApexSlowdown = false;
	int32 CardsToAnimate = 0;
	int32 ResultingHandCount = 0;
	FVector2D RequestedStartPosition = FVector2D(-1.0f, -1.0f);
	TArray<FTCGCardWidgetData> VisibleCards;
};

UCLASS(Blueprintable)
class TCGPROJECT_API UTCGMatchHUDWidgetBase : public UUserWidget
{
GENERATED_BODY()

public:
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void SetHUDData(const FTCGMatchHUDWidgetData& InHUDData);

UFUNCTION(BlueprintPure, Category="TCG|UI|Match HUD")
const FTCGMatchHUDWidgetData& GetHUDData() const { return HUDData; }

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void SelectHandCard(int32 HandIndex);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void ClearSelection();

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void InspectCard(const FTCGCardWidgetData& InCardData);

/**
 * Updates only the readable card rail. Unlike InspectCard, hover preview does
 * not clear hand selection, placement highlights, or manual-action state.
 */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void PreviewCard(const FTCGCardWidgetData& InCardData);

/**
 * Presents an activating hand card publicly. Local cards animate in the real hand
 * or a non-interactive proxy if replication already removed them; opponent cards
 * temporarily replace only their matching anonymous card back.
 */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Presentation")
void PlayHandEffectActivation(
	const FTCGCardWidgetData& CardData,
	bool bLocalOwner,
	float DurationSeconds = 1.0f,
	int32 ChainSerial = -1,
	int32 ChainIndex = -1,
	bool bIsLatestChainLink = true);

/** Updates any real or public-proxy hand card currently representing this source. */
void SetHandCardChainLinkPresentation(
	const FGuid& CardInstanceId,
	int32 ChainSerial,
	int32 ChainIndex,
	bool bIsLatestChainLink);

/** Keeps badges attached while the HUD travel proxy temporarily owns a moving card. */
void SetTravelCardChainLinkPresentations(
	const FGuid& CardInstanceId,
	const TArray<FTCGChainLinkBadgePresentation>& Presentations);

/** Clears chain badges without ending an in-progress hand activation reveal. */
void ClearChainLinkPresentations();

/** Restores an opponent activation reveal to the normal anonymous card back. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Presentation")
void ClearOpponentHandEffectReveal();

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void OpenCardBrowser(FText Title, const TArray<FTCGCardWidgetData>& Cards);

/** Closes only the temporary read-only pile inspector, restoring any pending choice browser. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void CloseCardBrowser();

UFUNCTION(BlueprintPure, Category="TCG|UI|Match HUD")
bool IsCardBrowserOpen() const { return bInspectionCardBrowserOpen || bChoiceCardBrowserOpen; }

UFUNCTION(BlueprintPure, Category="TCG|UI|Match HUD")
bool IsInspectionCardBrowserOpen() const { return bInspectionCardBrowserOpen; }

UFUNCTION(BlueprintPure, Category="TCG|UI|Match HUD|Choice")
bool IsChoiceCardBrowserOpen() const { return bChoiceCardBrowserOpen; }

/** Opens the centered browser as a required rules choice rather than a pile inspector. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Choice")
void OpenChoiceCardBrowser(
	FText Title,
	const TArray<FTCGCardWidgetData>& Cards,
	const TArray<FGuid>& SelectedCardInstanceIds);

/** Clears only the rules-choice browser, leaving a temporary pile inspector untouched. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Choice")
void ClearChoiceCardBrowser();

/** Updates selected styling in both the local hand and the active choice browser. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Choice")
void UpdateChoiceCardSelection(const TArray<FGuid>& SelectedCardInstanceIds);

/** Immediately applies both eligible glow and selected styling for a rules choice. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Choice")
void UpdateChoiceCardPresentation(
	const TArray<FGuid>& EligibleCardInstanceIds,
	const TArray<FGuid>& SelectedCardInstanceIds,
	bool bShowTargetSelectionReticles = false);

/** Shows a public waiting panel or the choosing player's interactive instructions. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Choice")
void SetPlayerChoicePresentation(
	bool bVisible,
	bool bLocalChooser,
	FText Heading,
	FText SourceCardLabel,
	const FTCGCardWidgetData& SourceCardData,
	bool bHasSourceCardData,
	FText EffectName,
	FText EffectText,
	FText Instruction,
	FText SequenceInstruction,
	FText Progress,
	FText ConfirmLabel,
	FText CancelLabel,
	bool bCanConfirm,
	bool bCanCancel,
	/** Mulligan's KEEP HAND commits on mouse press as a resilient alternative to release/click. */
	bool bConfirmOnPress = false);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Choice")
void ClearPlayerChoicePresentation();

/** Shows the explicit action button for a server-authored legal Main-Phase activation. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Effects")
void SetManualActivationAction(bool bVisible, bool bEnabled);

/** Shows the center-strip action only to the active local player. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD|Turn")
void SetEndTurnAction(bool bVisible, bool bEnabled);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void SetBattlePresentationActive(bool bActive);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void SetBattlePresentationCue(FText CueText, bool bEffectCue);

	/** Fades only the center phase/turn strip so battle cards remain unobstructed. */
	void SetPhaseStripHiddenForBattle(bool bHidden);
	/** Commits the fade endpoint exactly before the presentation queue advances. */
	void CompletePhaseStripBattleFade(bool bHidden);

	bool IsPhaseStripBattleFadeActive() const
	{
		return PhaseStripBattleFadeElapsedSeconds >= 0.0f;
	}

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void QueueActionPresentation(FText Heading, FText Detail, float DurationSeconds = 1.4f, bool bGold = false);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void ClearActionPresentations();

	/** Adds a non-blocking deck-to-hand presentation. Opponent entries must not contain card data. */
	void QueueDrawPresentation(
		int32 PresentationSerial,
		bool bLocalPlayerDraw,
		const TArray<FTCGCardWidgetData>& VisibleCards,
		int32 DrawCount,
		int32 ResultingHandCount,
		ETCGDrawPresentationReason PresentationReason,
		FVector2D StartWidgetPosition);

	bool HasActiveDrawPresentation() const
	{
		return !DeferredDrawPresentations.IsEmpty()
			|| !ActiveDrawPresentations.IsEmpty()
			|| !SuppressedLocalDrawCardIds.IsEmpty()
			|| PendingOpponentDrawArrivals > 0
			|| !PlacementTurnDrawPresentationSerials.IsEmpty();
	}

	/** Starts one non-interactive travel proxy. The controller FIFO owns sequencing. */
	bool StartCardTravelPresentation(const FTCGCardTravelPresentationRequest& Request);

	/** Removes the current proxy. Optional broadcast lets an owning FIFO treat cancellation as completion. */
	void CancelCardTravelPresentation(bool bBroadcastCompletion = false);

	bool HasActiveCardTravelPresentation() const
	{
		return ActiveCardTravelPresentation.IsSet();
	}

	/**
	 * Keeps hand contents visually at the pre-arrival/post-departure point while a
	 * travel proxy owns the moving card. This is independent of whether the
	 * replicated card array arrived before or after the presentation RPC.
	 */
	void BeginCardTravelHandStaging(
		const FGuid& LocalCardInstanceId,
		bool bSuppressLocalCard,
		bool bOverrideOpponentHandCount,
		int32 OpponentStationaryCardCount);

	/**
	 * Keeps a departed local hand card hidden after its travel proxy completes.
	 * The hold is released only once a later authoritative HUD snapshot confirms
	 * that the card is no longer in the local hand.
	 */
	void HoldLocalHandDepartureUntilReplicated(const FGuid& CardInstanceId);

	/** Releases the transient hand staging and reconciles both hands to HUDData. */
	void EndCardTravelHandStaging();

	FTCGOnCardTravelPresentationFinished& OnCardTravelPresentationFinished()
	{
		return CardTravelPresentationFinishedEvent;
	}

	/** Converts a DPI-adjusted viewport/widget position to this HUD canvas's local units. */
	bool ConvertViewportWidgetPositionToHUDCanvasLocal(
		const FVector2D& ViewportWidgetPosition,
		FVector2D& OutCanvasLocalPosition) const;

	/** Resolves a local hand card directly into HUD-canvas centre/size units. */
	bool GetLocalHandCardPresentationAnchor(
		const FGuid& CardInstanceId,
		int32 FallbackHandIndex,
		FVector2D& OutCanvasCenter,
		FVector2D& OutCanvasSize) const;

	/** Resolves one anonymous opponent hand slot directly into HUD-canvas centre/size units. */
	bool GetOpponentHandSlotPresentationAnchor(
		int32 HandIndex,
		FVector2D& OutCanvasCenter,
		FVector2D& OutCanvasSize) const;

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void BindHandWidget(UTCGHandWidgetBase* InHandWidget);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Match HUD")
void BindCardDetailWidget(UTCGCardDetailWidgetBase* InCardDetailWidget);

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD")
FTCGHUDHandCardSelectedSignature OnHUDHandCardSelected;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD")
FTCGHUDHandCardPressedSignature OnHUDHandCardPressed;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD")
FTCGHUDHandCardReleasedSignature OnHUDHandCardReleased;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD|Choice")
FTCGHUDChoiceCardToggledSignature OnHUDChoiceCardToggled;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD|Choice")
FTCGHUDChoiceActionSignature OnHUDChoiceConfirmed;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD|Choice")
FTCGHUDChoiceActionSignature OnHUDChoiceCancelled;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD|Effects")
FTCGHUDChoiceActionSignature OnHUDManualActivationRequested;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Match HUD|Turn")
FTCGHUDEndTurnRequestedSignature OnHUDEndTurnRequested;

protected:
virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(
		const FGeometry& InGeometry,
		const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(
		const FGeometry& InGeometry,
		const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(
		const FGeometry& InGeometry,
		const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Match HUD")
FTCGMatchHUDWidgetData HUDData;

UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Match HUD")
TObjectPtr<UTCGHandWidgetBase> HandWidget = nullptr;

UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Match HUD")
TObjectPtr<UTCGCardDetailWidgetBase> CardDetailWidget = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativePhase_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativePhaseStrip_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeTurnPlayer_Text = nullptr;

/** Monotonic action-turn count shown beside the phase badge. */
UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeTurnCount_Text = nullptr;

/** Compact public Aether values retained beside each player's Ward pips. */
UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeLocalAether_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeOpponentAether_Text = nullptr;

/** Three public Ward pips for each player; parallel arrays retain their inset fills. */
UPROPERTY(Transient)
TArray<TObjectPtr<UBorder>> NativeLocalWardOuterPips;

UPROPERTY(Transient)
TArray<TObjectPtr<UBorder>> NativeLocalWardInnerPips;

UPROPERTY(Transient)
TArray<TObjectPtr<UBorder>> NativeOpponentWardOuterPips;

UPROPERTY(Transient)
TArray<TObjectPtr<UBorder>> NativeOpponentWardInnerPips;

UPROPERTY(Transient)
TObjectPtr<UButton> NativeEndTurn_Button = nullptr;

/** Bright rounded frame behind the End Turn button, used for the attention glow. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeEndTurn_GlowBorder = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeEndTurn_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeLocalCounts_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeOpponentCounts_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> NativeHUDCanvas = nullptr;

/** Count-only card backs, except for one explicitly public activating card. */
UPROPERTY(Transient)
TObjectPtr<UScaleBox> NativeOpponentHand_ScaleBox = nullptr;

UPROPERTY(Transient)
TObjectPtr<UCanvasPanel> NativeOpponentHand_Row = nullptr;

/** Cached fan cells provide stable public anchors without exposing hidden card identity. */
UPROPERTY(Transient)
TArray<TObjectPtr<UWidget>> NativeOpponentHandCardLayoutWidgets;

	/** Anonymous stationary backs glide from their previous fan to the new public count. */
	TArray<FVector2D> PendingOpponentFanReflowOffsets;
	float OpponentFanReflowElapsedSeconds = -1.0f;
	float OpponentFanReflowDurationSeconds = 0.20f;

/** The sole face-up opponent hand widget allowed by an activation presentation. */
UPROPERTY(Transient)
TObjectPtr<UTCGCardWidgetBase> NativeOpponentHandEffectCardWidget = nullptr;

/** Non-interactive face-up stand-in when replication already removed a local source card. */
UPROPERTY(Transient)
TObjectPtr<USizeBox> NativeLocalHandEffectProxyContainer = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTCGCardWidgetBase> NativeLocalHandEffectProxyWidget = nullptr;

UPROPERTY(Transient)
TObjectPtr<UButton> NativeCardBrowserBackdrop = nullptr;

UPROPERTY(Transient)
TObjectPtr<UWidget> NativeCardBrowserFrame = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTCGHandWidgetBase> CardBrowserWidget = nullptr;

UPROPERTY(Transient)
TObjectPtr<UButton> NativeCardBrowserCloseButton = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeChoicePanel_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeChoicePanelInset_Border = nullptr;

/** The only non-button surface that intentionally captures choice-panel input. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeChoiceDragHandle_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceHeading_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceDragHint_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeChoiceContext_Border = nullptr;

/** Compact, non-interactive face-up source card shown beside the active choice context. */
UPROPERTY(Transient)
TObjectPtr<USizeBox> NativeChoiceSourceCard_Container = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTCGCardWidgetBase> NativeChoiceSourceCard_Widget = nullptr;

/**
 * Scrollable candidate strip embedded in the active choice panel. Keeping the
 * candidates beside the effect instructions makes graveyard/banish choices
 * usable without requiring interaction with the small world pile actors.
 */
UPROPERTY(Transient)
TObjectPtr<UTCGHandWidgetBase> NativeChoiceCards_Widget = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceSource_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceEffectName_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceEffectText_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceInstruction_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceSequence_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceProgress_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UHorizontalBox> NativeChoiceFooter_Row = nullptr;

UPROPERTY(Transient)
TObjectPtr<UButton> NativeChoiceConfirm_Button = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceConfirm_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UButton> NativeChoiceCancel_Button = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeChoiceCancel_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UButton> NativeManualActivation_Button = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeManualActivation_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeBattleCue_Border = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeBattleCue_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeActionCue_Border = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeActionCueHeading_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeActionCueDetail_Text = nullptr;

/** Temporary read-only pile inspection shown over (but never replacing) a rules browser. */
UPROPERTY(Transient)
TArray<FTCGCardWidgetData> InspectionCardBrowserCards;

UPROPERTY(Transient)
FText InspectionCardBrowserTitle;

/** Persistent rules-driven candidates retained while an inspection browser is open. */
UPROPERTY(Transient)
TArray<FTCGCardWidgetData> ChoiceCardBrowserCards;

UPROPERTY(Transient)
FText ChoiceCardBrowserTitle;

UPROPERTY(Transient)
FText BattlePresentationCueText;

bool bUsingNativeLayout = false;
/** Derived display state retained for existing presentation helpers. */
bool bCardBrowserOpen = false;
bool bInspectionCardBrowserOpen = false;
bool bChoiceCardBrowserOpen = false;
bool bChoicePresentationVisible = false;
bool bChoiceLocalChooser = false;
/** True only when the currently displayed browser is the rules-choice surface. */
bool bChoiceBrowserMode = false;
bool bChoiceCanCancel = false;
bool bChoiceCanConfirm = false;
/** True only for confirmations such as KEEP HAND that should commit on mouse press. */
bool bChoiceConfirmOnPress = false;
/** Suppresses the OnClicked event that follows an already-consumed OnPressed event. */
bool bChoiceConfirmPressConsumed = false;
bool bChoicePanelDragging = false;
FVector2D ChoicePanelDragStartPointerLocal = FVector2D::ZeroVector;
FVector2D ChoicePanelDragStartPosition = FVector2D(-100.0f, -312.0f);
FVector2D ChoicePanelDefaultPosition = FVector2D(-100.0f, -312.0f);
FVector2D ChoicePanelBrowserPosition = FVector2D(-100.0f, -80.0f);
bool bManualActivationVisible = false;
bool bManualActivationEnabled = false;
bool bEndTurnVisible = false;
bool bEndTurnEnabled = false;
	bool bEndTurnAttentionActive = false;
	float EndTurnAttentionPulseSeconds = 0.0f;
FText ChoiceHeading;
FText ChoiceSourceCardLabel;
FTCGCardWidgetData ChoiceSourceCardData;
bool bChoiceHasSourceCardData = false;
FText ChoiceEffectName;
FText ChoiceEffectText;
FText ChoiceInstruction;
FText ChoiceSequenceInstruction;
FText ChoiceProgress;
FText ChoiceConfirmLabel;
FText ChoiceCancelLabel;
TSet<FGuid> ChoiceSelectedCardInstanceIds;
bool bBattlePresentationActive = false;
bool bBattlePresentationEffectCue = false;
bool bOpponentHandEffectRevealActive = false;
FTCGCardWidgetData OpponentHandEffectRevealData;
float OpponentHandEffectRevealEndTimeSeconds = -1.0f;
int32 OpponentHandEffectChainSerial = INDEX_NONE;
int32 OpponentHandEffectChainIndex = INDEX_NONE;
bool bOpponentHandEffectLatestChainLink = false;
bool bActionPresentationActive = false;
bool bActionPresentationGold = false;
	bool bCurrentActionPresentationSlidesRight = false;
	bool bActionPresentationSlidingOut = false;
	bool bOpeningDuelQueuedOrShown = false;
	float ActionPresentationSlideElapsedSeconds = 0.0f;
	float ActionPresentationSlideDurationSeconds = 0.45f;
	float PhaseTransitionElapsedSeconds = -1.0f;
	float PhaseTransitionDurationSeconds = 0.52f;
	bool bPhaseStripHiddenForBattle = false;
	float PhaseStripBattleFadeElapsedSeconds = -1.0f;
	float PhaseStripBattleFadeStartOpacity = 1.0f;
	float PhaseStripBattleFadeTargetOpacity = 1.0f;
int32 RenderedOpponentHandCount = INDEX_NONE;
	int32 DisplayedOpponentHandCount = 0;
	int32 TargetOpponentHandCount = 0;
	int32 PendingOpponentDrawArrivals = 0;
	bool bDisplayedOpponentHandInitialized = false;
	TSet<FGuid> SuppressedLocalDrawCardIds;
	/** Owner-visible snapshots provide placeholders when the draw RPC beats hand replication. */
	UPROPERTY(Transient)
	TMap<FGuid, FTCGCardWidgetData> PendingLocalDrawPlaceholderCards;
	/** Stable append order for pending snapshots; TMap iteration order must never shape the fan. */
	UPROPERTY(Transient)
	TArray<FGuid> PendingLocalDrawPlaceholderOrder;
	/** A movement proxy, rather than the real hand widget, temporarily owns these cards. */
	TSet<FGuid> SuppressedLocalTravelCardIds;
	/** Departures whose authoritative local-hand removal has not arrived yet. */
	TSet<FGuid> PendingOutboundLocalHandRemovalIds;
	bool bOpponentHandTravelCountOverride = false;
	int32 OpponentHandTravelStationaryCount = 0;
	TSet<int32> QueuedDrawPresentationSerials;
	TSet<int32> PlacementTurnDrawPresentationSerials;
	TSet<int32> EmptyPlacementDrawPresentationSerials;
	float EmptyPlacementDrawHoldRemainingSeconds = -1.0f;
	TArray<FTCGDeferredDrawPresentation> DeferredDrawPresentations;
	TArray<FTCGActiveDrawPresentation> ActiveDrawPresentations;
	TOptional<FTCGActiveCardTravelPresentation> ActiveCardTravelPresentation;
	FTCGOnCardTravelPresentationFinished CardTravelPresentationFinishedEvent;
	FString LastPhaseTransitionSignature;
	bool bPhaseTransitionSignatureInitialized = false;

TArray<FTCGQueuedActionPresentation> QueuedActionPresentations;
FText CurrentActionPresentationHeading;
FText CurrentActionPresentationDetail;
FTimerHandle ActionPresentationTimerHandle;
FTimerHandle LocalHandEffectProxyTimerHandle;

void RefreshNativeHUDText();
void RefreshNativeOpponentHand();
void RefreshNativeCardBrowser();
void RefreshNativePlayerChoicePresentation();
	void ResetChoicePanelPosition();
	void StopChoicePanelDrag();
	FVector2D GetChoicePointerCanvasPosition(const FPointerEvent& PointerEvent) const;
	FVector2D ClampChoicePanelPosition(const FVector2D& DesiredPosition) const;
void RefreshNativeManualActivationAction();
void RefreshNativeEndTurnAction();
	void UpdateEndTurnAttentionAnimation(float InDeltaTime);
	void ResetEndTurnAttentionVisuals();
void RefreshNativeBattlePresentation();
void RefreshNativeActionPresentation();
	void PlayLocalHandEffectProxy(const FTCGCardWidgetData& CardData, float DurationSeconds);
	void ClearLocalHandEffectProxy();
	FText GetDisplayedPhaseText(const FTCGMatchHUDWidgetData& Data) const;
	FText GetDisplayedTurnText(const FTCGMatchHUDWidgetData& Data) const;
	void RefreshPhaseTransitionSignature(bool bAnimateChange);
	void TryFinishPlacementDrawPresentation(int32 PresentationSerial);
	void BeginPhaseTransitionAnimation();
	void UpdatePhaseTransitionAnimation(float InDeltaTime);
	void ResetPhaseTransitionVisuals();
	void UpdatePhaseStripBattleFade(float InDeltaTime);
	void RefreshDisplayedLocalHand();
	void RefreshActiveLocalDrawDestinations();
	void RefreshHandPresentationAvailability();
	void TryStartDeferredDrawPresentations();
	void StartDrawPresentationFlights(const FTCGDeferredDrawPresentation& DeferredPresentation);
	void CompleteDrawPresentation(int32 PresentationIndex);
	bool GetDrawDestination(
		bool bLocalPlayerDraw,
		int32 HandIndex,
		int32 ResultingHandCount,
		FVector2D& OutPosition,
		FVector2D& OutSize,
		float& OutRotationDegrees) const;
	void UpdateCardTravelPresentation(float InDeltaTime);
	void FinishCardTravelPresentation(bool bBroadcastCompletion);
	bool ConvertViewportWidgetSizeToHUDCanvasLocal(
		const FVector2D& ViewportCenter,
		const FVector2D& ViewportSize,
		FVector2D& OutCanvasSize) const;
	void EnsureOpeningDuelQueued();
	void FinishCurrentActionPresentation();
void StartNextActionPresentation();
void HandleActionPresentationExpired();

UFUNCTION()
void HandleCardBrowserBackdropClicked();

UFUNCTION()
void HandleCardBrowserCloseClicked();

UFUNCTION()
void HandleCardBrowserCardSelected(int32 HandIndex, UObject* SourceObject);

UFUNCTION()
void HandleCardBrowserCardHoverChanged(int32 HandIndex, UObject* SourceObject, bool bIsHovered);

UFUNCTION()
void HandleChoiceBrowserCardSelected(int32 HandIndex, UObject* SourceObject);

UFUNCTION()
void HandleChoiceBrowserCardHoverChanged(int32 HandIndex, UObject* SourceObject, bool bIsHovered);

UFUNCTION()
void HandleChoiceConfirmPressed();

UFUNCTION()
void HandleChoiceConfirmClicked();

UFUNCTION()
void HandleChoiceCancelClicked();

UFUNCTION()
void HandleManualActivationClicked();

UFUNCTION()
void HandleEndTurnClicked();

UFUNCTION()
void HandleHandCardSelected(int32 HandIndex, UObject* SourceObject);

UFUNCTION()
void HandleHandCardPressed(int32 HandIndex, UObject* SourceObject);

UFUNCTION()
void HandleHandCardReleased(int32 HandIndex, UObject* SourceObject);

UFUNCTION()
void HandleHandCardHoverChanged(int32 HandIndex, UObject* SourceObject, bool bIsHovered);

UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Match HUD")
void BP_OnHUDDataChanged();

UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Match HUD")
void BP_OnSelectionChanged(int32 SelectedHandIndex, UObject* SourceObject);
};
