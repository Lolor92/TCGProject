#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameState/TCG_CardPresentationTypes.h"
#include "UI/TCGUIDataTypes.h"
#include "TCG_CardVisualActor.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class UWidgetComponent;
class UTCGCardWidgetBase;
class ATCG_CardVisualActor;
struct FTCGChainLinkBadgePresentation;

/** Fired after the actor's current presentation and every queued effect cue have finished. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FTCGOnCardVisualPresentationQueueIdle,
	ATCG_CardVisualActor*);

UCLASS(Blueprintable)
class TCGPROJECT_API ATCG_CardVisualActor : public AActor
{
GENERATED_BODY()

public:
ATCG_CardVisualActor();

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayAttackPresentation(FVector TargetWorldLocation, float DurationSeconds, bool bEffectCue);

/** Releases an attack card that is waiting exactly at the airborne clash point. */
void ReleaseAttackImpactPresentation();

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayDefenderImpactPresentation(FVector AttackerWorldLocation, float DurationSeconds);

/** Brief red warning glow and rapid vibration played before a field card dies. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayDeathPresentation(float DurationSeconds = 0.5f);

/** Starts death from the actor's current airborne transform instead of snapping home. */
void PlayDeathPresentationFromCurrentTransform(float DurationSeconds = 0.5f);

/** Brief drop-and-settle cue used when a card first enters a field zone. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayPlacementSlamPresentation(float DurationSeconds = 0.82f);

/** Raises, enlarges, and gold-highlights a card while one of its effects activates. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayEffectActivationPresentation(
	float DurationSeconds = 1.0f,
	float LiftDistance = 32.0f,
	float PeakScaleMultiplier = 1.25f);

/** Harmful/beneficial glow and centered reticle; never moves/scales the actor. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayEffectTargetConfirmationPresentation(
	float DurationSeconds = 1.5f,
	ETCGEffectTargetConfirmationTone Tone = ETCGEffectTargetConfirmationTone::Harmful);

/** Plays Deathmark's status-badge-only activation cue without moving this actor. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayDeathmarkStatusImpactPresentation();

/** Explicit direct Burn-tick badge cue; does not create or display a chain link. */
void PlayBurnStatusImpactPresentation(int32 Damage);

/** Explicit ordered DEF cue; remains reliable even if replicated state already left Board. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void PlayDefenseStatChangePresentation(int32 NewDefense, bool bIncreased);

/** Shows this card's persistent numbered position in the currently building chain. */
UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void SetChainLinkPresentation(int32 ChainSerial, int32 ChainIndex, bool bIsLatestChainLink);

void SetChainLinkPresentations(const TArray<FTCGChainLinkBadgePresentation>& Presentations);

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void ClearChainLinkPresentation();

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual|Presentation")
void CancelPresentation();

UFUNCTION(BlueprintPure, Category="TCG|Card Visual|Presentation")
bool IsPresentationAnimating() const;

/** Exact time left in the active motion plus every queued effect-activation motion. */
UFUNCTION(BlueprintPure, Category="TCG|Card Visual|Presentation")
float GetRemainingPresentationDurationSeconds() const;

/** Current Slate rotation used by the screen-space card face during presentation. */
float GetCurrentScreenFaceRotationDegrees() const
{
	return CurrentScreenFaceRotationDegrees;
}

/** Native completion event for presentation coordinators that need to reconcile final state. */
FTCGOnCardVisualPresentationQueueIdle& OnPresentationQueueIdle()
{
	return PresentationQueueIdleEvent;
}

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual")
void SetCardData(const FTCGCardWidgetData& InCardData);

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual")
void SetPreviewVisualState(bool bCanDropHere);

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual")
void SetPlacedVisualState();

UFUNCTION(BlueprintCallable, Category="TCG|Card Visual")
void SetVisualLayerPriority(int32 Priority);

UFUNCTION(BlueprintPure, Category="TCG|Card Visual")
const FTCGCardWidgetData& GetCardData() const { return CardData; }

protected:
virtual void OnConstruction(const FTransform& Transform) override;
virtual void BeginPlay() override;
virtual void Tick(float DeltaSeconds) override;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<USceneComponent> SceneRoot;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UStaticMeshComponent> CardBody;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UStaticMeshComponent> CardFacePanel;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UStaticMeshComponent> CardHeaderBand;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UStaticMeshComponent> CardAccentStrip;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UStaticMeshComponent> CardEffectPanel;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UWidgetComponent> CardFace;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> CardNameText;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> AttackText;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> AttackLabelText;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> DefenseText;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> DefenseLabelText;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> ElementText;

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
TObjectPtr<UTextRenderComponent> EffectText;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FVector CardBodyScale = FVector(1.4f, 2.0f, 0.04f);

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FVector CardFaceLocalLocation = FVector(0.0f, 0.0f, 5.0f);

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FRotator CardFaceLocalRotation = FRotator(90.0f, -90.0f, 0.0f);

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FVector CardFaceLocalScale = FVector(0.385f, 0.385f, 0.385f);

/** Pulls an active chain face toward the camera along its projection ray so stacked faces cannot cover its badge. */
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual|Presentation", meta=(ClampMin="0.0"))
float ChainPresentationScreenDepthBoost = 300.0f;

/**
 * Screen-space face size used by a field/deck card at the standard 2.5 actor scale.
 * Public piles keep their smaller actor scale, so their faces remain proportionally
 * smaller without passing through the scene tonemapper.
 */
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FVector2D ScreenFaceSizeAtFieldScale = FVector2D(156.0f, 224.0f);

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual", meta=(ClampMin="0.01"))
float ScreenFaceReferenceActorScale = 2.5f;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FLinearColor ValidDropTint = FLinearColor(0.15f, 0.9f, 0.25f, 1.0f);

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FLinearColor InvalidDropTint = FLinearColor(0.1f, 0.55f, 1.0f, 1.0f);

/** Placed cards stay at full color; colored tinting is reserved for the active drag preview. */
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Card Visual")
FLinearColor PlacedTint = FLinearColor::White;

UPROPERTY(BlueprintReadOnly, Category="TCG|Card Visual")
FTCGCardWidgetData CardData;

private:
enum class EPresentationMode : uint8
{
	None,
	Attack,
	DefenderImpact,
	Death,
	PlacementSlam,
	EffectActivation
};

struct FQueuedEffectActivationPresentation
{
	float DurationSeconds = 1.0f;
	float LiftDistance = 32.0f;
	float PeakScaleMultiplier = 1.25f;
};

void ApplyCardDataToFaceWidget();
void ApplyTint(const FLinearColor& Tint);
void ApplyCardDataStyle();
void ResetPlacedFaceColorState();
void RefreshScreenFaceSize();
void RefreshChainPresentationScreenDepth();
void SetScreenFaceRotation(float AngleDegrees);
void SetPresentationScreenLayer(bool bUsePresentationLayer);
void RefreshPresentationVisibility();
void SetInspectionCollisionEnabled(bool bEnabled);
void BeginPresentation(EPresentationMode InMode, float DurationSeconds);
void StartEffectActivationPresentation(const FQueuedEffectActivationPresentation& Request);
void SetEffectActivationFocusAmount(float NormalizedAmount);
void SetDeathPresentationAmount(float NormalizedAmount);
void FinishPresentation(
	bool bStartPendingEffectActivation = true,
	bool bBroadcastQueueIdle = true);

EPresentationMode PresentationMode = EPresentationMode::None;
FTransform PresentationStartTransform = FTransform::Identity;
FVector PresentationStartScale = FVector::OneVector;
float PresentationStartScreenFaceRotationDegrees = 0.0f;
float CurrentScreenFaceRotationDegrees = 0.0f;
FVector PresentationDirection = FVector::ZeroVector;
FVector PresentationPeakLocation = FVector::ZeroVector;
FRotator PresentationFacingRotation = FRotator::ZeroRotator;
float PresentationElapsedSeconds = 0.0f;
float PresentationDurationSeconds = 1.0f;
bool bPresentationEffectCue = false;
bool bHoldAttackAtImpact = false;
bool bUsingPresentationScreenLayer = false;
bool bChainPresentationScreenDepthActive = false;
float PresentationEffectLiftDistance = 32.0f;
float PresentationEffectPeakScaleMultiplier = 1.25f;
int32 CurrentVisualLayerPriority = 0;
int32 PresentationStartVisualLayerPriority = 0;
TArray<FQueuedEffectActivationPresentation> QueuedEffectActivationPresentations;
FTCGOnCardVisualPresentationQueueIdle PresentationQueueIdleEvent;
};
