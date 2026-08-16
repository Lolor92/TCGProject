#pragma once

#include "CoreMinimal.h"
#include "Board/TCG_CardPlacementTypes.h"
#include "GameFramework/PlayerController.h"
#include "GameState/TCG_BattlePresentationTypes.h"
#include "GameState/TCG_CardPresentationTypes.h"
#include "TimerManager.h"
#include "UI/TCGUIDataTypes.h"
#include "TCG_PlayerController.generated.h"

class ATCG_GameState;
class ATCG_CardVisualActor;
class ATCG_CardZoneActor;
class UTCGActivityLogWidgetBase;
class UTCGDeckBuilderWidget;
class UTCGFrontEndWidget;
class UTCGMatchHUDWidgetBase;
class UUserWidget;
struct FTCGCardInstance;

class FTCGDeferredDuplicateBattleFinishDrainsTest;
class FTCGReplicatedPublicPileMovementDefersBoardActorTest;
class FTCGSingleRequiredCardChoiceAutoConfirmPolicyTest;

enum class ETCGCardElement : uint8;
enum class ETCGCardLocation : uint8;

struct FTCGPendingClientDrawPresentation
{
	int32 PresentationSerial = 0;
	int32 DrawingPlayerIndex = INDEX_NONE;
	int32 DrawCount = 0;
	int32 ResultingHandCount = 0;
	ETCGDrawPresentationReason PresentationReason = ETCGDrawPresentationReason::Effect;
	/** Owner-only snapshots. Empty for every observer of a hidden draw. */
	TArray<FTCGDrawCardPresentationSnapshot> VisibleCards;
};

enum class ETCGDeferredBattlePresentationKind : uint8
{
	Start,
	Resolution,
	Finish
};

/** Preserves reliable RPC ordering when local card/effect animation is still busy. */
struct FTCGDeferredBattlePresentationCommand
{
	ETCGDeferredBattlePresentationKind Kind = ETCGDeferredBattlePresentationKind::Start;
	FTCGBattlePresentationEvent BattleEvent;
	FText ResolutionCue;
};

UCLASS()
class TCGPROJECT_API ATCG_PlayerController : public APlayerController
{
	GENERATED_BODY()
	friend class FTCGDeferredDuplicateBattleFinishDrainsTest;
	friend class FTCGReplicatedPublicPileMovementDefersBoardActorTest;
	friend class FTCGSingleRequiredCardChoiceAutoConfirmPolicyTest;

public:
	UFUNCTION(BlueprintCallable, Category="TCG|UI")
	void CreateMatchHUD();

	UFUNCTION(BlueprintCallable, Category="TCG|UI")
	void SetMatchHUDData(const FTCGMatchHUDWidgetData& InHUDData);

	UFUNCTION(BlueprintCallable, Category="TCG|UI")
	void RefreshMatchHUDFromGameState();

	UFUNCTION(BlueprintPure, Category="TCG|UI|Placement")
	bool HasSelectedHandCard() const { return SelectedHandCardInstanceId.IsValid(); }

	UFUNCTION(BlueprintPure, Category="TCG|UI|Placement")
	FGuid GetSelectedHandCardInstanceId() const { return SelectedHandCardInstanceId; }

	UFUNCTION(BlueprintPure, Category="TCG|UI|Placement")
	bool CanSelectedHandCardPlayToZone(FName ZoneId) const;

	/** True while an effect is waiting for one highlighted field-zone click. */
	UFUNCTION(BlueprintPure, Category="TCG|UI|Choice")
	bool IsResolvingHighlightedZoneChoice() const;

	UFUNCTION(BlueprintPure, Category="TCG|UI|Placement")
	TArray<FName> GetValidPlacementZoneIdsForSelectedHandCard() const;

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Placement")
	void TryPlaySelectedHandCardToZone(FName ZoneId);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Placement")
	void HandleCardZoneActorClicked(FName ZoneId);

	/** Opens the readable card browser for a public graveyard or banished pile. */
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Inspection")
	void HandleCardPileZoneClicked(int32 OwnerPlayerIndex, ETCGCardZoneType ZoneType);

	UFUNCTION(Client, Reliable)
	void ClientSetAssignedPlayerIndex(int32 NewPlayerIndex);

	/** Leaves the startup UI and exposes the live match HUD after deck validation. */
	UFUNCTION(Client, Reliable)
	void ClientEnterMatchFromSavedDeck();

	/** Returns the requesting player to the startup UI with an authoritative error. */
	UFUNCTION(Client, Reliable)
	void ClientRejectSavedDeckStart(const FString& FailureReason);

	UFUNCTION(Client, Reliable)
	void ClientPlayBattlePresentation(const FTCGBattlePresentationEvent& Event);

	UFUNCTION(Client, Reliable)
	void ClientApplyBattleResolutionStep(const FText& ResultCue);

	UFUNCTION(Client, Reliable)
	void ClientFinishBattlePresentation();

	/** Rebuilds the local HUD after an authoritative phase/round transition. */
	UFUNCTION(Client, Reliable)
	void ClientRefreshMatchHUD();

	UFUNCTION(Client, Reliable)
	void ClientQueueMatchActionPresentation(
		const FText& Heading,
		const FText& Detail,
		float DurationSeconds,
		bool bGold,
		bool bReplaceQueue);

	/**
	 * Presents a Ward loss only after this client has drained every earlier card
	 * movement. The damaged board half and the WARD BROKEN banner then start as
	 * one shared beat for every viewer.
	 */
	UFUNCTION(Client, Reliable)
	void ClientQueueWardBreakPresentation(
		int32 PresentationSerial,
		int32 DamagedPlayerIndex,
		const FText& Heading,
		const FText& Detail,
		float DurationSeconds,
		bool bReplaceQueue);

	/** Public draw cue; only the drawing player's client receives card identities. */
	UFUNCTION(Client, Reliable)
	void ClientQueueDrawPresentation(
		int32 PresentationSerial,
		int32 DrawingPlayerIndex,
		int32 DrawCount,
		int32 ResultingHandCount,
		ETCGDrawPresentationReason PresentationReason,
		const TArray<FTCGDrawCardPresentationSnapshot>& VisibleCards);

	/** Ordered public presentation for a played card or a resolving card effect. */
	UFUNCTION(Client, Reliable)
	void ClientQueueCardPresentation(const FTCGCardPresentationEvent& Event);

	/** Queue marker that releases temporary hand/pile reveals after the chain presents. */
	UFUNCTION(Client, Reliable)
	void ClientFinishEffectChainPresentation(int32 ChainSerial);

	/** Removes one resolved link's badge without waiting for lower chain links to finish. */
	UFUNCTION(Client, Reliable)
	void ClientFinishEffectChainLinkPresentation(int32 ChainSerial, int32 ChainIndex);

	/** Sanitized rules-choice state. Candidate identities are sent only to the chooser. */
	UFUNCTION(Client, Reliable)
	void ClientSyncPlayerChoicePresentation(const FTCGPlayerChoicePresentationData& ChoiceData);

	/** Public, server-confirmed target declaration recorded after the choice is accepted. */
	UFUNCTION(Client, Reliable)
	void ClientRecordTargetSelection(
		int32 ActingPlayerIndex,
		const FText& SourceCardName,
		const FText& EffectName,
		const FTCGCardPresentationEvent& TargetEvent);

	/** Starts every visible target's confirmation cue on the same client frame. */
	UFUNCTION(Client, Reliable)
	void ClientPlayEffectTargetConfirmation(
		const TArray<FTCGCardPresentationEvent>& TargetEvents,
		float DurationSeconds);

	/**
	 * Authority-only immediate push for a newly opened rules choice. Effect resolution
	 * calls this at suspension time so the client cannot keep using normal hand input
	 * while the server is already waiting for a choice.
	 */
	void PushServerPlayerChoicePresentation();

	/** Owner-only list produced from the authoritative once-per-turn/cost validator. */
	UFUNCTION(Client, Reliable)
	void ClientSyncManualActivationOptions(const TArray<FGuid>& EligibleCardInstanceIds);

	UFUNCTION(BlueprintPure, Category="TCG|UI")
	UTCGMatchHUDWidgetBase* GetMatchHUDWidget() const { return MatchHUDWidget; }

	/** Public-only chooser identity used by world presentation; never exposes private choice candidates. */
	UFUNCTION(BlueprintPure, Category="TCG|UI|Choice")
	int32 GetPendingChoicePlayerIndex() const;

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnRep_PlayerState() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI")
	TSubclassOf<UTCGMatchHUDWidgetBase> MatchHUDWidgetClass;

	/** Uses the clean responsive native HUD instead of the early debug Widget Blueprint layout. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI")
	bool bUsePolishedNativeHUD = true;

	UPROPERTY(BlueprintReadOnly, Category="TCG|UI")
	TObjectPtr<UTCGMatchHUDWidgetBase> MatchHUDWidget = nullptr;

	/** Full-screen startup choice shown before any match is seeded. */
	UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Front End")
	TObjectPtr<UTCGFrontEndWidget> FrontEndWidget = nullptr;

	/** Persistent editor instance so an unfinished in-memory deck survives Back/Open. */
	UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Front End")
	TObjectPtr<UTCGDeckBuilderWidget> DeckBuilderWidget = nullptr;

	bool bFrontEndAwaitingCatalog = false;

	/** Separate right-side rail so activity history never competes with the left inspector. */
	UPROPERTY(BlueprintReadOnly, Category="TCG|UI")
	TObjectPtr<UTCGActivityLogWidgetBase> ActivityLogWidget = nullptr;

	// Fallback used only before the replicated player index is available.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI")
	int32 LocalPlayerIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category="TCG|UI")
	int32 AssignedLocalPlayerIndex = INDEX_NONE;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|Camera")
	FVector Player0CameraLocation = FVector(0.0f, -1200.0f, 900.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|Camera")
	FRotator Player0CameraRotation = FRotator(-55.0f, 90.0f, 0.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|Camera")
	FVector Player1CameraLocation = FVector(0.0f, 1200.0f, 900.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|Camera")
	FRotator Player1CameraRotation = FRotator(-55.0f, -90.0f, 0.0f);

	/** Legacy serialized camera offset retained for Blueprint compatibility; the balanced HUD no longer uses it. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|Camera")
	float PolishedHUDCameraRightOffset = 190.0f;

	/** Small viewer-relative nudge that aligns the projected field with the centered phase strip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|Camera")
	float DualRailBoardCameraRightOffset = 22.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Debug")
	bool bUseDebugHUDData = true;

	/** Legacy serialized setting; authoritative match startup now belongs to GameMode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Debug")
	bool bSeedDebugMatchWhenEmpty = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement")
	bool bDrawPlacementDebugHighlights = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement", meta=(ClampMin="1.0", UIMin="1.0"))
	float PlacementHighlightLineThickness = 8.0f;
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement")
bool bDrawDragPreview = true;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement")
TSubclassOf<ATCG_CardVisualActor> CardVisualActorClass;

UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Placement")
TObjectPtr<ATCG_CardVisualActor> DragPreviewCardActor = nullptr;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement")
FVector DragPreviewExtent = FVector(70.0f, 100.0f, 4.0f);

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement")
float DragPreviewHeightOffset = 28.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement")
float DragPreviewLineThickness = 4.0f;

// Pixel padding around projected field-zone bounds for drag release.
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement", meta=(ClampMin="0.0", UIMin="0.0"))
float DragDropZoneScreenPadding = 35.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Placement", meta=(ClampMin="10.0", UIMin="10.0"))
float DragDropZoneScreenSearchRadius = 300.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual")
float HandVisualDistanceFromCamera = 520.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual")
float HandVisualHorizontalSpacing = 95.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual")
float HandVisualVerticalOffset = -145.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual")
float HandVisualDepthSpacing = 2.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual")
float FieldVisualHeightOffset = 18.0f;

/** Fills the large single-row field zones while retaining clear UI gaps. */
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.1"))
float FieldCardVisualScale = 2.40f;

/** Base reveal between the top card and the first material, before field-card scale is applied. */
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.0", UIMin="0.0"))
float FieldStackFirstRevealDistance = 25.0f;

/** Each deeper material contributes less length, keeping large stacks compact. */
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.1", ClampMax="1.0", UIMin="0.1", UIMax="1.0"))
float FieldStackRevealDecay = 0.70f;

/** Public deck cards fill the enlarged side-rail footprint. */
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.1"))
float DeckCardVisualScale = 1.95f;

/** Graveyard and banish cards use the same readable size as the deck. */
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.1"))
float PileCardVisualScale = 1.95f;

/** Horizontal reveal between simultaneous pile activations (about half the enlarged pile card). */
UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.0", UIMin="0.0"))
float PileChainCardRevealDistance = 137.0f;

UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TCG|UI|Card Visual", meta=(ClampMin="0.1"))
float DragCardVisualScale = 2.40f;

	TMap<FGuid, TWeakObjectPtr<ATCG_CardVisualActor>> CardVisualActors;
	TArray<FTCGCardPresentationEvent> PendingCardPresentations;
	/** A Ward cue received behind the reliable card FIFO, waiting for it to drain. */
	bool bWardBreakPresentationPending = false;
	int32 PendingWardBreakPresentationSerial = INDEX_NONE;
	int32 PendingWardBreakDamagedPlayerIndex = INDEX_NONE;
	FText PendingWardBreakHeading;
	FText PendingWardBreakDetail;
	float PendingWardBreakDurationSeconds = 1.5f;
	bool bPendingWardBreakReplacesActionQueue = false;
	/** Effect chains whose queued/active card-focus beats still own pile/hand overrides. */
	TSet<int32> ActiveEffectPresentationChainSerials;
	/** Ordered public pile sources retained until their owning effect chain finishes. */
	TMap<FName, TArray<FTCGCardPresentationEvent>> ActivePilePresentationOverrides;
	/** All visible chain links, grouped by chain, used to keep badges alive between FIFO cues. */
	TMap<int32, TArray<FTCGCardPresentationEvent>> ActiveChainLinkPresentationEvents;
	/** Finish markers received before their local FIFO beats have completed. */
	TSet<int32> FinishedEffectPresentationChainSerials;
	/** Per-link finish markers retained until that link's local focus/travel beat is done. */
	TMap<int32, TSet<int32>> FinishedEffectPresentationChainLinkIndices;
	int32 ActiveCardPresentationChainSerial = INDEX_NONE;
	int32 ActiveCardPresentationChainIndex = INDEX_NONE;
	TArray<FTCGDeferredBattlePresentationCommand> DeferredBattlePresentationCommands;
	TArray<FTCGPendingClientDrawPresentation> PendingDrawPresentations;
	TSet<int32> SeenDrawPresentationSerials;
	TSet<int32> OpeningDrawPresentationPlayers;
	/** Cards temporarily owned by the screen-space travel proxy instead of replicated world sync. */
	TSet<FGuid> MovementPresentationOwnedCardIds;
	/** Dying field cards pinned at their source zones until their queued movement begins. */
	TSet<FGuid> StatPresentationOwnedCardIds;
	/**
	 * Public destination replication can beat the matching Controller RPC because
	 * those travel on separate actor channels. Keep the existing board actor at
	 * its source until the ordered presentation queue takes ownership.
	 */
	TSet<FGuid> ReplicatedMovementDeferredCardIds;
	/** Members of the currently active simultaneous stat-change beat. */
	TArray<FGuid> ActiveStatChangeCardIds;
	/** Participants retained at the clash point until the impact feedback arrives. */
	FGuid ActiveBattleAttackerVisualCardInstanceId;
	FGuid ActiveBattleDefenderVisualCardInstanceId;
	FTCGCardPresentationEvent ActiveCardMovementEvent;
	FTCGCardWidgetData ActiveCardMovementCardData;
	int32 ActiveCardMovementSerial = INDEX_NONE;
	float ActiveCardMovementArrivalSeconds = 0.0f;
	bool bCardMovementAwaitingTravelCompletion = false;
	/** Bounded geometry/HUD acquisition retry for the CardMoved entry at the FIFO head. */
	int32 CardMovementStartRetrySerial = INDEX_NONE;
	int32 CardMovementStartRetryCount = 0;
	double CardMovementStartRetryBeganSeconds = -1.0;
	bool bReceivedAuthoritativeDrawPresentation = false;
	bool bObservedMeaningfulMatchSnapshot = false;
	bool bCardPresentationActive = false;
	bool bClearCardPresentationOverridesWhenIdle = false;
	bool bDeferredHUDRefreshDuringCardPresentation = false;
	bool bLocalBattleMotionHoldActive = false;
	bool bBattlePhaseStripFadeOutPending = false;
	bool bBattlePhaseStripFadedOut = false;
	bool bBattlePhaseStripFadeInPending = false;
	FTCGBattlePresentationEvent PendingBattleAfterPhaseStripFadeEvent;
	int32 ActiveBattleActivityEntryId = INDEX_NONE;
	FTCGCardWidgetData ActiveBattleActivityCardData;
	bool bHasActiveBattleActivityCardData = false;
	FString LastActivityPhaseSignature;
	bool bActivityPhaseSignatureInitialized = false;
	FString LastServerPlayerChoiceSignature;
	FString LastServerManualActivationSignature;
	FTCGPlayerChoicePresentationData ActivePlayerChoice;
	TArray<FGuid> ManualActivationEligibleCardInstanceIds;
	TArray<FGuid> SelectedChoiceCardInstanceIds;
	TArray<FName> SelectedChoiceZoneIds;
	bool bChoiceAwaitingZoneSelection = false;
	bool bChoiceSubmissionPending = false;
	bool bManualActivationSubmissionPending = false;
	/** The authoritative choice is retained while an earlier visual FIFO beat finishes. */
	bool bPlayerChoicePresentationDeferred = false;
	FTimerHandle CardPresentationTimerHandle;
	FTimerHandle CardMovementWatchdogTimerHandle;
	FTimerHandle LocalBattleMotionTimerHandle;
	FTimerHandle BattlePhaseStripFadeOutTimerHandle;
	FTimerHandle BattlePhaseStripFadeInTimerHandle;

	UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Presentation")
	bool bBattlePresentationActive = false;

UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Placement")
	FGuid SelectedHandCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Inspection")
	FGuid InspectedCardInstanceId;

	/**
	 * Last public play/effect preview received by this client. HUD snapshot refreshes
	 * briefly clear the detail widget, so retain the self-contained presentation
	 * data as a fallback until another public card cue replaces it.
	 */
	UPROPERTY(Transient)
	FTCGCardWidgetData LastPublicCardPreviewData;
	bool bHasLastPublicCardPreview = false;

	UPROPERTY(BlueprintReadOnly, Category="TCG|UI|Placement")
	bool bIsDraggingHandCard = false;

	bool bSuppressNextZoneActorClick = false;

	void PushDebugHUDData();
	int32 ResolveLocalPlayerIndex() const;
	void ApplyFixedBoardCamera();
	void RefreshAllLocalMatchHUDs();
	void CreateActivityLog();
	void CreateFrontEnd();
	void ShowFrontEnd(const FText& StatusMessage = FText::GetEmpty(), bool bIsError = false);
	void ShowDeckBuilder();
	void RefreshDeckBuilderLibrary(bool bLoadSelectedDeck = true);
	void ShowPendingMatchHUD();
	void EnterLiveMatchUI();
	void RefreshFrontEndSavedDeckStatus();
	void ApplyMenuInputMode(UUserWidget* FocusWidget);
	void ApplyMatchInputMode();
	void AppendPhaseActivityIfChanged(const FTCGMatchHUDWidgetData& NewHUDData);
	void AppendCardPresentationActivity(const FTCGCardPresentationEvent& Event);
	void AppendCardMovementActivity(
		const FTCGCardPresentationEvent& Event,
		const FTCGCardWidgetData& CardData);
	void AppendTargetSelectionActivity(
		int32 ActingPlayerIndex,
		const FText& SourceCardName,
		const FText& EffectName,
		const FTCGCardPresentationEvent& TargetEvent);
	void AppendDrawPresentationActivity(
		const FTCGPendingClientDrawPresentation& Presentation,
		const TArray<FTCGCardWidgetData>& VisibleCards);
	void AppendBattleActivity(
		const FTCGBattlePresentationEvent& Event,
		const FTCGCardWidgetData& AttackerData,
		const FTCGCardWidgetData& DefenderData);
	void AppendBattleResolutionActivity(const FText& ResultCue);
	FText GetActivityPlayerLabel(int32 PlayerIndex) const;
	void EnqueueClientDrawPresentation(
		int32 PresentationSerial,
		int32 DrawingPlayerIndex,
		int32 DrawCount,
		int32 ResultingHandCount,
		ETCGDrawPresentationReason PresentationReason,
		const TArray<FTCGDrawCardPresentationSnapshot>& VisibleCards,
		bool bAuthoritative);
	void TryDispatchPendingDrawPresentations();
	void QueueOpeningDrawFallbackIfNeeded(
		const ATCG_GameState& TCGGameState,
		const FTCGMatchHUDWidgetData& NewHUDData);
	void TryStartNextCardPresentation();
	void CompleteCurrentCardPresentation();
	void TryDispatchPendingWardBreakPresentation();
	void PresentCardPreview(const FTCGCardPresentationEvent& Event);
	bool StartStatChangeBatchPresentation(const FTCGCardPresentationEvent& Event);
	void FinalizeActiveStatChangePins();
	bool StartCardMovedPresentation(const FTCGCardPresentationEvent& Event);
	bool BuildCardMovedPresentationData(
		const FTCGCardPresentationEvent& Event,
		FTCGCardWidgetData& OutCardData) const;
	bool ResolveCardTravelAnchor(
		const FTCGCardPresentationEvent& Event,
		bool bSource,
		FVector2D& OutCanvasCenter,
		FVector2D& OutCanvasSize) const;
	int32 ResolveCardTravelHandIndex(
		const FTCGCardPresentationEvent& Event,
		bool bSource) const;
	bool IsCardTravelHandEndpointPresent(
		const FTCGCardPresentationEvent& Event,
		bool bSource) const;
	int32 ResolveOpponentStationaryHandCount(
		const FTCGCardPresentationEvent& Event) const;
	bool ProjectWorldAnchorToHUDCanvas(
		const FVector& WorldLocation,
		FVector2D& OutCanvasCenter) const;
	void ResetCardMovementStartRetry();
	void SkipUnstartableCardMovementPresentation(const FTCGCardPresentationEvent& Event);
	void HandleCardTravelPresentationFinished(int32 PresentationSerial);
	void HandleCardTravelPresentationWatchdog();
	void CompleteCardMovementPresentation();
	float StartCardPlayedPresentation(const FTCGCardPresentationEvent& Event);
	float StartEffectCardPresentation(const FTCGCardPresentationEvent& Event);
	void AddPilePresentationOverride(const FTCGCardPresentationEvent& Event);
	bool RemovePilePresentationOverridesForChain(int32 ChainSerial);
	bool RemovePilePresentationOverridesForCard(const FGuid& CardInstanceId);
	bool HasQueuedOrActiveCardPresentationForChain(int32 ChainSerial) const;
	bool HasQueuedOrActiveCardPresentationForChainLink(int32 ChainSerial, int32 ChainIndex) const;
	void TryFinalizeFinishedEffectPresentationChainLinks();
	void TryFinalizeFinishedEffectPresentationChains();
	void ClearPriorChainLinkPresentationsBeforeChain(int32 NewChainSerial);
	void RegisterChainLinkPresentation(const FTCGCardPresentationEvent& Event);
	void RemoveChainLinkPresentationsForChain(int32 ChainSerial);
	void RefreshActiveChainLinkPresentations();
	void ClearCardPresentationOverrides();
	void CompleteLocalBattleMotionHold();
	bool StartBattlePresentationMotion(const FTCGBattlePresentationEvent& Event);
	void CompleteBattlePhaseStripFadeOut();
	void CompleteBattlePhaseStripFadeIn();
	void CommitFinishedBattlePresentation();
	/** Commits an already-dequeued Finish command without re-entering its FIFO gate. */
	void FinishBattlePresentationNow();
	void TryContinueDeferredBattlePresentation();
	void HandleCardVisualPresentationQueueIdle(ATCG_CardVisualActor* CardActor);
	void ReconcileCardVisualActorsAfterPresentation();
	FName MakePilePresentationKey(int32 OwnerPlayerIndex, ETCGCardLocation Location) const;
	bool BuildPresentationCardData(
		const FTCGCardPresentationEvent& Event,
		FTCGCardWidgetData& OutCardData,
		FTCGCardInstance& OutCardSnapshot) const;
	bool ProjectDeckToWidgetPosition(int32 DrawingPlayerIndex, FVector2D& OutWidgetPosition) const;
	void RefreshPlacementHighlights();
	void ClearPlacementHighlights();
	bool TryResolveZoneIdFromActor(const AActor* Actor, FName& OutZoneId) const;
	bool DoesActorMatchZoneId(const AActor* Actor, FName ZoneId) const;
	void HandleBoardZoneClick();
	void PollServerPendingPlayerChoice();
	void PollServerManualActivationOptions();
	bool BuildServerPlayerChoicePresentation(FTCGPlayerChoicePresentationData& OutChoiceData) const;
	FString BuildPlayerChoiceSignature(const FTCGPlayerChoicePresentationData& ChoiceData) const;
	bool IsPresentationBusyForPlayerChoice() const;
	void TryPresentDeferredPlayerChoice();
	void ForceRefreshPlayerChoiceForAllClients();
	void ForceRefreshManualActivationForAllClients();
	void RefreshPlayerChoicePresentation();
	void ClearLocalPlayerChoicePresentation();
	void TogglePlayerChoiceCard(FGuid CardInstanceId);
	void TogglePlayerChoiceZone(FName ZoneId);
	bool IsLocalPlayerChoosing() const;
	bool IsChoiceCardEligible(FGuid CardInstanceId) const;
	bool IsChoiceZoneEligible(FName ZoneId) const;
	bool IsManualActivationEligible(FGuid CardInstanceId) const;
	bool CanConfirmPlayerChoice() const;
	/**
	 * True only for a complete, mandatory, one-step card picker. Keeping this as a
	 * shared policy prevents individual cards from growing their own redundant
	 * confirm-button exceptions.
	 */
	static bool ShouldAutoConfirmSingleCardSelectionForChoice(
		const FTCGPlayerChoicePresentationData& ChoiceData,
		const TArray<FGuid>& SelectedCardInstanceIds,
		bool bAwaitingZoneSelection,
		bool bSubmissionPending);
	bool ChoiceUsesCardBrowser() const;
	void BuildChoiceBrowserCards(TArray<FTCGCardWidgetData>& OutCards) const;
	void DecorateCardDataForChoice(FTCGCardWidgetData& InOutCardData) const;
	const FTCGOptionalEffectChoiceOptionData* GetSelectedOptionalEffectOption() const;
	FText GetPlayerChoiceHeading() const;
	FText GetPlayerChoiceInstruction() const;
	FText GetPlayerChoiceProgress() const;
	FText GetPlayerChoiceConfirmLabel() const;
	FText GetPlayerChoiceCancelLabel() const;

	void EndHandCardDrag();
	void DrawHandCardDragPreview();
	void DestroyHandDragPreview();
	bool ShouldDeferReplicatedPublicPileMovement(const FTCGCardInstance& Card);
	void SyncCardVisualActorsFromGameState(const ATCG_GameState& TCGGameState);
	ATCG_CardVisualActor* GetOrCreateCardVisualActor(const FTCGCardWidgetData& CardData);
	void MoveCardVisualActorToHandSlot(ATCG_CardVisualActor& CardActor, int32 HandIndex) const;
	bool MoveCardVisualActorToFieldZone(ATCG_CardVisualActor& CardActor, FName ZoneId) const;
	bool MoveCardVisualActorToPileZone(
		ATCG_CardVisualActor& CardActor,
		int32 OwnerPlayerIndex,
		ETCGCardZoneType ZoneType,
		int32 LayerIndex,
		int32 LayerCount) const;
	bool MoveCardVisualActorToPileChainFan(
		ATCG_CardVisualActor& CardActor,
		int32 OwnerPlayerIndex,
		ETCGCardZoneType ZoneType,
		int32 FanIndex,
		int32 FanCount) const;
	bool ResolveStackedFieldCardTransform(
		FName ZoneId,
		int32 OwnerPlayerIndex,
		int32 StackIndex,
		int32 TopStackIndex,
		FTransform& OutCardTransform) const;
	bool MoveCardVisualActorToStackedFieldZone(
		ATCG_CardVisualActor& CardActor,
		FName ZoneId,
		int32 OwnerPlayerIndex,
		int32 StackIndex,
		int32 TopStackIndex) const;
	bool FindFieldZoneActor(FName ZoneId, ATCG_CardZoneActor*& OutZoneActor) const;
	bool FindPileZoneActor(int32 OwnerPlayerIndex, ETCGCardZoneType ZoneType, ATCG_CardZoneActor*& OutZoneActor) const;
	bool GetCursorBoardPreviewLocation(FVector& OutPreviewLocation, FName& OutHoveredZoneId) const;
	bool ResolveDragDropZoneFromCursor(FName& OutZoneId, FString& OutDebugInfo) const;
	bool GetProjectedZoneScreenRect(const AActor& ZoneActor, FVector2D& OutMin, FVector2D& OutMax) const;
	FString BuildPlacementSummaryLog(const ATCG_GameState& TCGGameState) const;
	FTCGCardWidgetData FindLocalHandCardDataByHandIndex(int32 HandIndex) const;
	FTCGMatchHUDWidgetData BuildHUDDataFromGameState(const ATCG_GameState& TCGGameState, int32 ForPlayerIndex) const;
	FTCGCardWidgetData BuildCardWidgetDataFromCard(const ATCG_GameState& TCGGameState, const FTCGCardInstance& Card, int32 HandIndex) const;
	FName GetCardElementName(ETCGCardElement Element) const;

	UFUNCTION()
	void HandleHUDHandCardSelected(int32 HandIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleHUDHandCardPressed(int32 HandIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleHUDHandCardReleased(int32 HandIndex, UObject* SourceObject);

	UFUNCTION()
	void HandleCardVisualActorClicked(AActor* TouchedActor, FKey ButtonPressed);

	/** Updates the read-only detail rail without changing placement or choice state. */
	UFUNCTION()
	void HandleCardVisualActorHovered(AActor* TouchedActor);

	UFUNCTION()
	void HandleHUDChoiceCardToggled(FGuid CardInstanceId);

	UFUNCTION()
	void HandleHUDChoiceConfirmed();

	UFUNCTION()
	void HandleHUDChoiceCancelled();

	UFUNCTION()
	void HandleHUDManualActivationRequested();

	UFUNCTION()
	void HandleHUDEndTurnRequested();

	UFUNCTION()
	void HandleActivityLogCardSelected(int32 EntryId);

	UFUNCTION()
	void HandleFrontEndPlayRequested();

	UFUNCTION()
	void HandleFrontEndDeckBuilderRequested();

	UFUNCTION()
	void HandleDeckBuilderBackRequested();

	UFUNCTION()
	void HandleDeckBuilderSaveRequested();

	UFUNCTION()
	void HandleDeckBuilderDeckSelectionRequested(FString DeckName);

	UFUNCTION()
	void HandleDeckBuilderDeleteDeckRequested(FString DeckName);

	/** Sends physical card IDs; GameState resolves and validates every ID on authority. */
	UFUNCTION(Server, Reliable)
	void ServerRequestStartMatchWithSavedDeck(
		const TArray<FName>& MainDeckCardIds,
		const TArray<FName>& ExtraDeckCardIds);

	UFUNCTION(Server, Reliable)
	void ServerTryPlaySelectedHandCardToZone(FGuid CardInstanceId, FName ZoneId);

	/** Submits one mandatory battle click; GameState validates the current stage and legal card. */
	UFUNCTION(Server, Reliable)
	void ServerSelectBattleCard(FGuid CardInstanceId);

	/** The GameState remains the sole validator and executor for every choice kind. */
	UFUNCTION(Server, Reliable)
	void ServerSubmitPlayerChoice(
		ETCGPlayerChoiceKind ChoiceKind,
		const TArray<FGuid>& SelectedCardInstanceIds,
		const TArray<FName>& SelectedZoneIds,
		bool bDecline);

	UFUNCTION(Server, Reliable)
	void ServerActivateMainPhaseCardEffect(FGuid CardInstanceId);

	/** Authority validates the controller-owned player before ending the turn. */
	UFUNCTION(Server, Reliable)
	void ServerEndPlayerTurn();

	/** Starts the authority-side Ward duration only after this client begins its deferred cue. */
	UFUNCTION(Server, Reliable)
	void ServerNotifyWardBreakPresentationStarted(int32 PresentationSerial);

};
