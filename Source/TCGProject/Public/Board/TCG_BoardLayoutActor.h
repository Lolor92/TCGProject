#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Board/TCG_CardPlacementTypes.h"
#include "TCG_BoardLayoutActor.generated.h"

class ATCG_CardZoneActor;
class UStaticMeshComponent;

UCLASS(Blueprintable)
class TCGPROJECT_API ATCG_BoardLayoutActor : public AActor
{
	GENERATED_BODY()

public:
	ATCG_BoardLayoutActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Rebuilds the zone list by finding every card zone actor in the level with this board id. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Board")
	void RefreshZoneRegistry();

	/** Creates or updates the two-player board preset based on the rough reference layout. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "TCG|Preset")
	void CreateOrUpdateTwoPlayerReferencePreset();

	/** Assigns this board as the placement anchor for every registered zone. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "TCG|Placement")
	void AssignThisAsAnchorForZones();

	/** Saves every registered zone's current transform relative to this board actor. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "TCG|Placement")
	void CaptureAllZonePlacements();

	/** Restores every registered zone to its saved transform relative to this board actor. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "TCG|Placement")
	void RestoreAllZonePlacements();

	/** Returns the cached zones that belong to this board layout. */
	UFUNCTION(BlueprintPure, Category = "TCG|Board")
	TArray<ATCG_CardZoneActor*> GetRegisteredZones() const;

	/** Finds the first registered zone whose board/player/type/index/name matches the requested id. */
	UFUNCTION(BlueprintPure, Category = "TCG|Board")
	ATCG_CardZoneActor* FindZone(const FTCGCardZoneId& ZoneId) const;

	/** Swaps the two play-surface colors locally so the near half always reads as the current player's side. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Presentation")
	void ApplyPresentationForLocalPlayer(int32 LocalPlayerIndex);

	/** Pulses the challenged player's complete board half red after a Ward breaks. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Presentation")
	void PlayWardBreakFieldPulse(int32 PlayerIndex, float DurationSeconds = 1.5f);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	/** Layered, shadowless playmat surfaces that mask the template grid without changing zone transforms. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BoardBackdrop;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> LocalPlaySurface;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> OpponentPlaySurface;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterRibbon;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> LocalAccentBand;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> OpponentAccentBand;

	/** Quiet layered watermark beneath the field rows. The meshes are decorative only. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterMedallionOuter;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterMedallionInner;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterCompassVertical;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterCompassHorizontal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterCompassDiagonalA;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterCompassDiagonalB;

	/** Fine navy rule nested inside the muted gold center divider. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> CenterRibbonInner;

	/** Four thin meshes per side form an outline-only turn cue around the active player's board half. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerZeroTurnOutlineTop;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerZeroTurnOutlineBottom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerZeroTurnOutlineLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerZeroTurnOutlineRight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerOneTurnOutlineTop;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerOneTurnOutlineBottom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerOneTurnOutlineLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PlayerOneTurnOutlineRight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	bool bUseFlatPlaymatPresentation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	FVector2D BackdropSize = FVector2D(3000.0f, 2200.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	FVector2D PlayerSurfaceSize = FVector2D(2050.0f, 840.0f);

	/** Deep slate surround shared with the navy UI panels. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatBackdropColor = FLinearColor(0.13f, 0.15f, 0.19f, 1.0f);

	/** Warm charcoal-taupe for the local half; dark enough for gold text and outlines. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor NearPlaySurfaceColor = FLinearColor(0.54f, 0.48f, 0.40f, 1.0f);

	/** Slightly cooler/darker opposing half, preserving clear board ownership. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor FarPlaySurfaceColor = FLinearColor(0.46f, 0.42f, 0.38f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatWatermarkOuterColor = FLinearColor(0.38f, 0.34f, 0.30f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatWatermarkInnerColor = FLinearColor(0.48f, 0.43f, 0.36f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatOrnamentColor = FLinearColor(0.62f, 0.48f, 0.27f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatGoldAccentColor = FLinearColor(0.72f, 0.52f, 0.25f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatMutedAccentColor = FLinearColor(0.50f, 0.40f, 0.31f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor PlaymatNavyRuleColor = FLinearColor(0.035f, 0.070f, 0.11f, 1.0f);

	/** Extends the playmat well beyond 1440p/wide-screen camera edges so the map checker floor never shows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	bool bFillViewportPresentation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	FVector2D MinimumViewportBackdropSize = FVector2D(7600.0f, 4400.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	FVector2D MinimumViewportPlayerSurfaceSize = FVector2D(7200.0f, 1800.0f);

	/** Length of each player's functional board half from the center divider to its outside rule. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "100.0"))
	float TurnFieldOutlineDepth = 840.0f;

	/** Base world-space thickness of the temporary player-field outline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	float TurnFieldOutlineThickness = 8.0f;

	/** Total time for exactly two turn-start outline pulses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "0.4"))
	float TurnFieldPulseDuration = 1.40f;

	/** Duration of one continuous pulse while gameplay is waiting for a player's rules choice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "0.5"))
	float WaitingChoiceFieldPulsePeriod = 1.25f;

	/** Peak color used by the one-shot player-half warning when a Ward breaks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation|Palette")
	FLinearColor WardBreakFieldPulseColor = FLinearColor(0.96f, 0.055f, 0.025f, 1.0f);

	/** Arranges each player's four field zones as one compact row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	bool bUseCompactRuntimeFieldLayout = true;

	/** Center-to-center spacing between adjacent field-zone columns. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "100.0"))
	float CompactFieldSlotSpacing = 356.0f;

	/** Distance from the center divider to each player's field row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "80.0"))
	float CompactFieldRowOffset = 390.0f;

	/** Expanded footprint that nearly fills the centre; seven-card local fans may brush the nearest corner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	FVector2D CompactFieldZoneHalfExtent = FVector2D(168.0f, 241.0f);

	/** Card-shaped footprint shared by the enlarged graveyard and banish rails. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	FVector2D RuntimePileZoneHalfExtent = FVector2D(137.0f, 195.0f);

	/** Card-shaped footprint shared by the main deck and Extra Deck backings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	FVector2D RuntimeDeckZoneHalfExtent = FVector2D(137.0f, 195.0f);

	/** Clear edge-to-edge gap between the outer deck and the graveyard directly inward from it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	float RuntimePileVerticalGap = 85.0f;

	/** Keeps the inner side piles clear of the expanded outer field slots and the centered phase strip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	float RuntimePileColumnOffset = 1000.0f;

	/** Distance from board center to each player's outer deck row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	float RuntimePileSharedRowOffset = 825.0f;

	/** Board id shared by all zone actors that belong to this layout. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "TCG|Board")
	FName BoardId = TEXT("MainBoard");

	/** Keeps map setup simple by registering matching zones automatically on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Board")
	bool bAutoRegisterZonesOnBeginPlay = true;

	/** Number of numbered field zones generated for each player by the reference preset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1"))
	int32 PresetFieldZoneCount = 4;

	/** Half-size used for every generated zone footprint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	FVector PresetZoneExtent = FVector(168.0, 241.0, 2.0);

	/** Half-size used for each generated hand area. Hands are dynamic, so the preset creates one area per player instead of fixed card slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	FVector PresetHandAreaExtent = FVector(450.0, 100.0, 2.0);

	/** Horizontal spacing between generated field slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	float PresetSlotSpacing = 356.0f;

	/** Distance from board center to each player's field row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	float PresetFieldRowOffset = 390.0f;

	/** Distance from board center to each player's hand row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	float PresetHandRowOffset = 525.0f;

	/** Distance from board center to the side pile columns for deck, graveyard, and banish. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	float PresetSidePileColumnOffset = 1000.0f;

	/** Clear edge-to-edge gap between the generated deck and graveyard rows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	float PresetPileVerticalGap = 85.0f;

	/** Distance from board center to each generated outer deck row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset", meta = (ClampMin = "1.0"))
	float PresetPileSharedRowOffset = 825.0f;

	/** Color assigned to generated Player 1 zones. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset")
	FColor PresetPlayerOneColor = FColor(0, 160, 255);

	/** Color assigned to generated Player 2 zones. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset")
	FColor PresetPlayerTwoColor = FColor(255, 120, 40);

	/** Enables generated zone debug shapes during play as well as in the editor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Preset")
	bool bPresetShowDebugShapesInGame = false;

	/** Cached list of level-placed zones. This is editor-visible for debugging but rebuilt at runtime. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "TCG|Board")
	TArray<TObjectPtr<ATCG_CardZoneActor>> RegisteredZones;

private:
	void UpdatePresentationSurface();
	void RefreshTurnFieldPulse(float DeltaSeconds);
	void BeginTurnFieldPulse(int32 PlayerIndex, int32 RoundNumber, int32 PlacementStepIndex);
	void ApplyTurnFieldPulseVisuals(float PulseAlpha);
	void ApplyWardBreakFieldPulseVisuals(float PulseAlpha);
	void ConfigureTurnFieldOutlineGeometry();
	void ApplyCompactRuntimeFieldLayout();
	void ApplyRuntimePilePresentationLayout();
	void EnsureRuntimeFieldZones();
	void PruneOutOfRangeFieldZones();
	void RemoveLegacyPresetHandPreviewSlots();
	void RemoveDuplicateZonesForId(const FTCGCardZoneId& ZoneId, ATCG_CardZoneActor* ZoneToKeep);
	ATCG_CardZoneActor* FindExactRegisteredZone(const FTCGCardZoneId& ZoneId) const;
	ATCG_CardZoneActor* CreateOrUpdatePresetZone(
		const FTCGCardZoneId& ZoneId,
		const FText& Label,
		const FTransform& AnchorRelativeTransform,
		const FVector& DebugExtent,
		const FColor& DebugColor);

	int32 PresentationViewerPlayerIndex = 0;
	int32 LastTurnPulseRoundNumber = INDEX_NONE;
	int32 LastTurnPulsePlacementStepIndex = INDEX_NONE;
	int32 LastTurnPulsePlayerIndex = INDEX_NONE;
	int32 ActiveTurnPulsePlayerIndex = INDEX_NONE;
	int32 ActiveChoicePulsePlayerIndex = INDEX_NONE;
	int32 ActiveWardBreakPulsePlayerIndex = INDEX_NONE;
	float TurnFieldPulseElapsedSeconds = 0.0f;
	float WaitingChoiceFieldPulseElapsedSeconds = 0.0f;
	float WardBreakFieldPulseElapsedSeconds = 0.0f;
	float WardBreakFieldPulseDurationSeconds = 1.5f;
};
