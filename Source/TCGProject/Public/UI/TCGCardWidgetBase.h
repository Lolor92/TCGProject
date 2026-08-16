#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameState/TCG_CardPresentationTypes.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGCardWidgetBase.generated.h"

class UButton;
class UBorder;
class UDragDropOperation;
class UImage;
class UOverlay;
class URichTextBlock;
class USizeBox;
class UTextBlock;
class UVerticalBox;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGCardWidgetClickedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGCardWidgetRightClickedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGCardWidgetPressedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGCardWidgetReleasedSignature, int32, HandIndex, UObject*, SourceObject);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTCGCardWidgetHoverChangedSignature, int32, HandIndex, bool, bIsHovered);

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGChainLinkBadgePresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category="TCG|UI|Card|Presentation")
	int32 ChainSerial = INDEX_NONE;

	UPROPERTY(BlueprintReadWrite, Category="TCG|UI|Card|Presentation")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadWrite, Category="TCG|UI|Card|Presentation")
	bool bIsLatestChainLink = false;
};

UCLASS(Blueprintable)
class TCGPROJECT_API UTCGCardWidgetBase : public UUserWidget
{
GENERATED_BODY()

public:
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void SetCardData(const FTCGCardWidgetData& InCardData);

UFUNCTION(BlueprintPure, Category="TCG|UI|Card")
const FTCGCardWidgetData& GetCardData() const { return CardData; }

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void SetSelected(bool bInSelected);

UFUNCTION(BlueprintPure, Category="TCG|UI|Card")
bool IsSelected() const { return bSelected; }

/** Enables the raised hover pose used by interactive cards in the local hand. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void SetHoverPresentationEnabled(bool bInEnabled);

/** Gates the playable rest lift, entrance bounce, and gold pulse independently of hover. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void SetPlayablePresentationEnabled(bool bInEnabled);

/**
 * Opts this card into generic UMG dragging for editor/browser surfaces.
 * Disabled by default so match hand, field, and choice interactions are unchanged.
 */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Drag Drop")
void SetDragDropInteractionEnabled(bool bInEnabled, FName InInteractionContext);

UFUNCTION(BlueprintPure, Category="TCG|UI|Card|Drag Drop")
bool IsDragDropInteractionEnabled() const { return bDragDropInteractionEnabled; }

UFUNCTION(BlueprintPure, Category="TCG|UI|Card|Drag Drop")
FName GetDragDropInteractionContext() const { return DragDropInteractionContext; }

/**
 * Uses adaptive, smaller rules typography for the enlarged read-only inspector.
 * Hand and field cards keep their normal compact-card typography.
 */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void SetInspectorPreviewPresentationEnabled(bool bInEnabled);

UFUNCTION(BlueprintPure, Category="TCG|UI|Card")
bool IsHoverPresented() const { return bHoverPresentationEnabled && bCardHovered; }

/**
 * Plays the short, gold activation focus used when this card resolves an effect.
 * Hand cards use the lift and scale directly; world-card actors can drive only
 * the focus amount so their physical actor transform remains authoritative.
 */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void PlayEffectActivationPresentation(
	float DurationSeconds = 1.0f,
	float PeakScaleMultiplier = 1.25f,
	float LiftAmount = -54.0f);

/** Drives the shared gold focus envelope externally, primarily for world card faces. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void SetEffectActivationPresentationAmount(float NormalizedAmount, bool bApplyWidgetTransform = true);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void ClearEffectActivationPresentation();

/**
 * Shows the shared harmful/beneficial target treatment without moving the card.
 * Every selected target can run this timeline simultaneously while authority
 * keeps effect resolution suspended for the same duration.
 */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void PlayEffectTargetConfirmationPresentation(
	float DurationSeconds = 1.5f,
	ETCGEffectTargetConfirmationTone Tone = ETCGEffectTargetConfirmationTone::Harmful);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void ClearEffectTargetConfirmationPresentation();

/** Drives the clipped broken-glass treatment used immediately before death. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void SetDeathPresentationAmount(float NormalizedAmount);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void ClearDeathPresentation();

/** Explicitly plays Burn's badge-only damage impact for a direct End Phase tick. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void PlayBurnStatusImpactPresentation(int32 Damage);

/** Plays Deathmark's badge-only activation impact. The transient badge remains
 * visible for the complete pulse even when authoritative consumption has already
 * removed the status from the card. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void PlayDeathmarkStatusImpactPresentation();

/** Forces the DEF badge's one-shot red/green pulse from an ordered presentation cue. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void PlayDefenseStatChangePresentation(int32 NewDefense, bool bIncreased);

/** Shows a persistent rotating numbered chain badge until the owning chain closes. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void SetChainLinkPresentation(int32 ChainSerial, int32 ChainIndex, bool bIsLatestChainLink);

/** Displays several non-overlapping badges when one visible Unit represents multiple sources. */
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void SetChainLinkPresentations(const TArray<FTCGChainLinkBadgePresentation>& Presentations);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card|Presentation")
void ClearChainLinkPresentation();

UFUNCTION(BlueprintPure, Category="TCG|UI|Card|Presentation")
int32 GetChainLinkPresentationSerial() const { return ChainLinkPresentationSerial; }

UFUNCTION(BlueprintPure, Category="TCG|UI|Card|Presentation")
bool IsEffectActivationPresenting() const
{
	return EffectActivationElapsedSeconds >= 0.0f || EffectActivationAmount > KINDA_SMALL_NUMBER;
}

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void NotifyCardClicked();

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void NotifyCardRightClicked();

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void NotifyCardPressed();

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card")
void NotifyCardReleased();

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Card")
FTCGCardWidgetClickedSignature OnCardClicked;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Card")
FTCGCardWidgetRightClickedSignature OnCardRightClicked;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Card")
FTCGCardWidgetPressedSignature OnCardPressed;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Card")
FTCGCardWidgetReleasedSignature OnCardReleased;

UPROPERTY(BlueprintAssignable, Category="TCG|UI|Card")
FTCGCardWidgetHoverChangedSignature OnCardHoverChanged;

protected:
virtual TSharedRef<SWidget> RebuildWidget() override;
virtual void NativeConstruct() override;
virtual void NativeDestruct() override;
virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;
virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
virtual void NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation) override;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Card")
FTCGCardWidgetData CardData;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Card")
bool bSelected = false;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card")
TObjectPtr<UButton> Root_Button = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card")
TObjectPtr<UTextBlock> CardName_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card")
TObjectPtr<UTextBlock> Attack_Text = nullptr;

/** Optional separate DEF value. Existing Blueprint cards fall back to a combined ATK/DEF string. */
UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card")
TObjectPtr<UTextBlock> Defense_Text = nullptr;

/** Printed placement Cost. Blueprint cards may bind this; the native card supplies a top-right badge. */
UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card")
TObjectPtr<UTextBlock> Cost_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card")
TObjectPtr<UTextBlock> Element_Text = nullptr;

/** Native presentation widgets used when this class is instantiated without a Widget Blueprint. */
UPROPERTY(Transient)
TObjectPtr<USizeBox> NativeRoot_SizeBox = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeFrame_Border = nullptr;

/** Soft halo shown only for playable cards in the compact local hand. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativePlayableGlow_Border = nullptr;

/** Red whole-card halo shown only while an active Burn tick is presented. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeBurnTickGlow_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeBody_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeHeader_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeArt_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UImage> NativeArtwork_Image = nullptr;

/** Broken-glass death overlay, clipped inside the art face below all printed gameplay UI. */
UPROPERTY(Transient)
TObjectPtr<UImage> NativeDeathOverlay_Image = nullptr;

/** Independent red halo reserved for confirmed effect targets. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeTargetGlow_Border = nullptr;

/** Low-opacity red wash over the target card while the reticle is present. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeTargetVeil_Border = nullptr;

/** Centered reticle container; its own pivot prevents root-card transforms. */
UPROPERTY(Transient)
TObjectPtr<USizeBox> NativeTargetReticle_SizeBox = nullptr;

UPROPERTY(Transient)
TObjectPtr<UImage> NativeTargetReticle_Image = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeEffect_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeAttack_Border = nullptr;

/** Independently animated ATK badge inside the combat-stat container. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeAttackStat_Border = nullptr;

/** Independently animated DEF badge inside the combat-stat container. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeDefenseStat_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeCost_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeArtMonogram_Text = nullptr;

/** Shared navy/gold identity mark shown only while this card is face down. */
UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeCardBackMark_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<URichTextBlock> NativeEffect_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeStatus_Text = nullptr;

/** Separate, hoverable runtime status pills; they never share the action-state label. */
UPROPERTY(Transient)
TObjectPtr<UVerticalBox> NativeStatus_Column = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeBurnStatus_Border = nullptr;

/** Static flame glyph inside the animated Burn status badge. */
UPROPERTY(Transient)
TObjectPtr<UImage> NativeBurnStatusIcon_Image = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeBurnStatus_Text = nullptr;

/** Persistent public badge shown while the active Unit is CURSED. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeCurseStatus_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeCurseStatus_Text = nullptr;

/** Runtime-granted Deathwatch stat effect, separate from printed rules. */
UPROPERTY(Transient)
TObjectPtr<UBorder> NativeGrantedDeathwatchStatus_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeGrantedDeathwatchStatus_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeDeathmarkStatus_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeDeathmarkStatus_Text = nullptr;

/** Native Master-Duel-style chain markers layered above the card face. */
UPROPERTY(Transient)
TObjectPtr<UOverlay> NativeCardRoot_Overlay = nullptr;

UPROPERTY(Transient)
TArray<TObjectPtr<USizeBox>> NativeChainBadge_SizeBoxes;

UPROPERTY(Transient)
TArray<TObjectPtr<UBorder>> NativeChainGlow_Borders;

UPROPERTY(Transient)
TArray<TObjectPtr<UOverlay>> NativeChainSpinner_Overlays;

UPROPERTY(Transient)
TArray<TObjectPtr<UBorder>> NativeChainNumber_Borders;

UPROPERTY(Transient)
TArray<TObjectPtr<UTextBlock>> NativeChainNumber_Texts;

UFUNCTION()
void HandleRootButtonClicked();

UFUNCTION()
void HandleRootButtonPressed();

UFUNCTION()
void HandleRootButtonReleased();

void RefreshCardText();
void RefreshNativeCardStyle();
void RefreshPresentationTargets();
void TriggerPlayableBounce();
void AddNativeChainBadgeVisual(int32 VisualIndex);
/** Starts another badge-only impact. A second lifecycle cue is queued rather
 * than replacing a pulse already in progress. */
static void QueueStatusBadgeImpact(float& ElapsedSeconds, int32& QueuedImpactCount);
/** Advances the shared 1 -> peak -> 1 impact envelope. Returns its normalized
 * intensity and reports when the final queued pulse has completed. */
static float TickStatusBadgeImpact(
	float DeltaSeconds,
	float& ElapsedSeconds,
	int32& QueuedImpactCount,
	bool& bOutFinalImpactCompleted);
/** Applies an impact only to the supplied status badge. This must never alter
 * the card widget or its world actor transform. */
static void ApplyStatusBadgeImpactVisual(
	UBorder* StatusBadge,
	bool bBadgeVisible,
	float ImpactAmount,
	const FLinearColor& RestingColor,
	const FLinearColor& FlareColor);
/** Advances one ATK/DEF value-change pulse and clears its signed direction on completion. */
static float TickStatChangePulse(float DeltaSeconds, float& ElapsedSeconds, int8& Direction);
/** Scales only the changed stat rectangle and keeps its new number red/green for the pulse. */
static void ApplyStatChangePulseVisual(
	UBorder* StatBadge,
	UTextBlock* StatText,
	float PulseAmount,
	int8 Direction,
	int32 CurrentValue,
	int32 PrintedValue);
void ClearStatChangePresentations();

bool bUsingNativeLayout = false;
bool bHoverPresentationEnabled = false;
bool bPlayablePresentationEnabled = false;
bool bInspectorPreviewPresentationEnabled = false;
bool bDragDropInteractionEnabled = false;
bool bDragWasDetected = false;
FName DragDropInteractionContext = NAME_None;
bool bCardHovered = false;
bool bHasReceivedCardData = false;
float CurrentPresentationLift = 0.0f;
float TargetPresentationLift = 0.0f;
float CurrentPresentationScale = 1.0f;
float TargetPresentationScale = 1.0f;
float CurrentPlayableGlowOpacity = 0.0f;
float PlayableBounceElapsed = -1.0f;
float PresentationPulseSeconds = 0.0f;
/** Signed, independently timed ATK and DEF changes; -1 is decrease, +1 is increase. */
float AttackStatPulseElapsedSeconds = -1.0f;
float DefenseStatPulseElapsedSeconds = -1.0f;
int8 AttackStatPulseDirection = 0;
int8 DefenseStatPulseDirection = 0;
/** One-shot pulse started when Burn is applied or when existing Burn deals damage. */
float BurnBadgeImpactElapsed = -1.0f;
/** Whole-card Burn glow started only by actual Burn damage, never application/refresh. */
float BurnTickGlowElapsedSeconds = -1.0f;
/** Further Burn lifecycle cues received while the badge is already pulsing. */
int32 BurnBadgeQueuedImpactCount = 0;
/** Damage retained while a Burn application or final tick finishes its badge pulse. */
int32 BurnBadgeImpactDisplayDamage = 0;
/** Accurate transient hint shown during the one-shot Burn badge pulse. */
FText BurnBadgeImpactToolTip;
/** One-shot badge-only pulse started when Deathmark is granted or consumed. */
float DeathmarkBadgeImpactElapsed = -1.0f;
/** Further Deathmark lifecycle cues received while the badge is already pulsing. */
int32 DeathmarkBadgeQueuedImpactCount = 0;
/** Duration retained so an activated Deathmark remains visible while its pulse finishes. */
int32 DeathmarkBadgeImpactDisplayTurns = 0;
/** Accurate transient hint retained after the authoritative Deathmark is consumed. */
FText DeathmarkBadgeImpactToolTip;
float EffectActivationElapsedSeconds = -1.0f;
float EffectActivationDurationSeconds = 1.0f;
float EffectActivationAmount = 0.0f;
float EffectActivationPeakScaleMultiplier = 1.25f;
float EffectActivationLiftAmount = -54.0f;
bool bApplyEffectActivationWidgetTransform = true;
/** Independent target-confirmation timeline; -1 means inactive. */
float EffectTargetConfirmationElapsedSeconds = -1.0f;
float EffectTargetConfirmationDurationSeconds = 1.5f;
float EffectTargetConfirmationAmount = 0.0f;
float EffectTargetReticleRotationDegrees = 0.0f;
ETCGEffectTargetConfirmationTone EffectTargetConfirmationTone =
	ETCGEffectTargetConfirmationTone::Harmful;
/** Independent broken-glass opacity; target-confirmation visuals remain unrelated. */
float DeathPresentationAmount = 0.0f;
int32 ChainLinkPresentationSerial = INDEX_NONE;
int32 ChainLinkPresentationIndex = INDEX_NONE;
bool bChainLinkPresentationLatest = false;
float ChainLinkRotationDegrees = 0.0f;
TArray<FTCGChainLinkBadgePresentation> ChainLinkPresentations;
TArray<float> ChainLinkRotationDegreesByVisual;

UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Card")
void BP_OnCardDataChanged();

UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Card")
void BP_OnSelectedChanged(bool bNewSelected);
};
