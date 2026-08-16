#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Board/TCG_CardPlacementTypes.h"
#include "TCG_CardZoneActor.generated.h"

class ATCG_BoardLayoutActor;
class UBoxComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

UCLASS(Blueprintable)
class TCGPROJECT_API ATCG_CardZoneActor : public AActor
{
	GENERATED_BODY()

public:
	ATCG_CardZoneActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Returns the replicated identity cards use to know which deck, hand, pile, or field slot they are in. */
	UFUNCTION(BlueprintPure, Category = "TCG|Zone")
	const FTCGCardZoneId& GetZoneId() const { return ZoneId; }

	/** Returns the simple gameplay zone name used by card instances, such as Player0_Field_0. */
	UFUNCTION(BlueprintPure, Category = "TCG|Zone")
	FName GetGameplayZoneName() const;

	/** Returns the editor/debug label, preferring CustomLabel, then ZoneName, then a generated label. */
	UFUNCTION(BlueprintPure, Category = "TCG|Zone")
	FText GetResolvedLabel() const;

	/** Applies the editable identity and debug footprint used by board presets and Blueprint setup tools. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Zone")
	void ConfigureZone(
		const FTCGCardZoneId& NewZoneId,
		const FText& NewCustomLabel,
		const FVector& NewDebugBoxExtent,
		const FRotator& NewDebugVisualRotation,
		const FColor& NewDebugColor,
		bool bNewShowDebugShapeInGame);

	/** Resizes the live footprint without changing the zone identity or saved placement. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Presentation")
	void SetRuntimeFootprintHalfExtent(FVector2D NewHalfExtent);

	/** Applies the short, synchronized turn-start cue to this zone's frame only. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Presentation")
	void SetTurnFieldPulseAlpha(float PulseAlpha);

	/** Sets the board actor used as this zone's placement anchor. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Placement")
	void SetPlacementAnchor(ATCG_BoardLayoutActor* NewPlacementAnchor);

	/** Saves this zone's current actor transform relative to its placement anchor, or as world space if no anchor is set. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "TCG|Placement")
	void CapturePlacementFromCurrentTransform();

	/** Moves this zone back to the saved transform, using the placement anchor as the parent reference. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "TCG|Placement")
	void RestorePlacementToSavedTransform();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UBoxComponent> DebugBounds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> ZoneLabel;

	/** Flat presentation layers. They preserve the gameplay transform while replacing debug wire boxes in play. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneFrame;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneFill;

	/** Second, fine inset rule that gives the slot a deliberate card-frame treatment. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneInnerFrame;

	/** Small integrated plate behind pile labels; field slots intentionally omit it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneLabelPlate;

	/** Four quiet rays form a code-native compass watermark in empty slots. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneMotifVertical;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneMotifHorizontal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneMotifDiagonalA;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ZoneMotifDiagonalB;

	/** Editable zone identity. Keep this stable once gameplay starts so cards can replicate zone changes cheaply. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "TCG|Zone")
	FTCGCardZoneId ZoneId;

	/** Optional visible name for this zone, such as "Player 1 Deck" or "Zone 3". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "TCG|Zone")
	FText CustomLabel;

	/** Board actor this zone is positioned relative to. Move the board actor to move the whole layout reference. */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "TCG|Placement")
	TObjectPtr<ATCG_BoardLayoutActor> PlacementAnchor;

	/** Saved transform relative to PlacementAnchor. If no anchor is set, this is treated as a saved world transform. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement")
	FTransform SavedAnchorRelativeTransform = FTransform::Identity;

	/** Half-size of the debug card footprint in Unreal units. Change this to match the intended card/slot size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_DebugBoxExtent, Category = "TCG|Debug Shape", meta = (ClampMin = "1.0"))
	FVector DebugBoxExtent = FVector(168.0, 241.0, 2.0);

	UFUNCTION()
	void OnRep_DebugBoxExtent();

	/** Local rotation for the debug footprint. Use this when the zone actor position is right but the card shape needs to turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Debug Shape")
	FRotator DebugVisualRotation = FRotator::ZeroRotator;

	/** Editor/debug color for the footprint and label. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Debug Shape")
	FColor DebugColor = FColor(0, 160, 255);

	/** Color used while this zone is a valid placement target for the selected hand card. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement")
	FColor PlacementHighlightColor = FColor::Yellow;

	/** Distinct color used for effect-driven zone choices. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement")
	FColor EffectChoiceHighlightColor = FColor(72, 210, 255);

	/** Enables the simple debug footprint during play as well as in the editor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Debug Shape")
	bool bShowDebugShapeInGame = false;

	/** Draws a quiet, shadowless card-slot treatment instead of BoxComponent debug visualization. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation")
	bool bUsePresentationVisualsInGame = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "1.0"))
	float PresentationBorderWidth = 4.0f;

	/** Toggles the text label above the debug footprint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Debug Label")
	bool bShowLabel = true;

	/** Scales the debug text without changing the zone shape. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Debug Label", meta = (ClampMin = "0.01"))
	float LabelScale = 0.45f;

	/** Raises the debug label above the footprint so it does not overlap the card shape. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Debug Label")
	float LabelHeightOffset = 4.0f;

	/** How often the zone asks the local player controller whether it should glow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement", meta = (ClampMin = "0.02", UIMin = "0.02"))
	float PlacementHighlightRefreshInterval = 0.05f;

	/** Speed of the soft pulse shown only on legal destinations for the selected hand card. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float PlacementGlowPulseSpeed = 4.5f;

	/** Makes mandatory effect targets read more urgently than normal placement targets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement", meta = (ClampMin = "1.0", UIMin = "1.0"))
	float EffectChoiceGlowPulseSpeedMultiplier = 1.65f;

	/** Maximum world-space expansion of the highlighted field-zone outline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Placement", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float PlacementGlowExpansion = 6.0f;

	/** Subtle frame expansion used by the two-pulse turn-start field cue. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float TurnFieldGlowExpansion = 3.0f;

private:
	/** Attaches or detaches this actor so anchor transform changes update the zone visually in the editor and in play. */
	void ApplyPlacementAnchorAttachment();

	/** Keeps editor-only/debug components in sync with editable properties. */
	void UpdateVisuals();
	void UpdatePresentationVisuals();
	void OrientLabelForLocalViewer();
	void RefreshPlacementHighlight();
	void SetPlacementHighlightActive(bool bActive, bool bEffectChoice = false);

	UFUNCTION()
	void HandleZoneClicked(AActor* TouchedActor, FKey ButtonPressed);

	float PlacementHighlightRefreshAccumulator = 0.0f;
	float PlacementHighlightPulseTime = 0.0f;
	float TurnFieldPulseAlpha = 0.0f;
	bool bPlacementHighlightActive = false;
	bool bEffectChoiceHighlightActive = false;
};
