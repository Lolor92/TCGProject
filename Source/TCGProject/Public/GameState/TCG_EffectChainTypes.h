#pragma once

#include "CoreMinimal.h"
#include "Cards/TCG_CardTypes.h"
#include "TCG_EffectChainTypes.generated.h"

USTRUCT(BlueprintType)
struct FTCGEffectChainEntry
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	int32 ChainIndex = INDEX_NONE;

	/** Runtime identity for this exact activation. Preserved when the entry is deferred. */
	FGuid ActivationId;

	/** Runtime identity of the activation this response is answering. */
	FGuid RespondingToActivationId;

	/**
	 * Authority-only identity of the gameplay event that created this trigger.
	 * Several chain arrays may be deferred and merged before activation; retaining
	 * this identity keeps once-per-event effects deduplicated inside their original
	 * event without suppressing a later, separate destruction event.
	 */
	FGuid TriggerEventId;

	/**
	 * Authority-only recursion guards inherited from the simultaneous movement
	 * event that created this link. Keeping the complete event set on every link
	 * preserves the guard across APNAP ordering, optional prompts, and suspension.
	 */
	TArray<FString> MovementRecursionGuardKeys;

	/** Authority-only key committed after a manual once-per-turn activation succeeds. */
	FString ManualEffectUsageKey;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FGuid SourceCardInstanceId;

	/**
	 * Exact zone occupied by the printed source when this activation was created.
	 * Self-moving steps must revalidate this snapshot so a stale Graveyard effect,
	 * for example, cannot resolve after a higher chain link banishes that card.
	 * None preserves legacy/manual test entries that predate the snapshot.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	ETCGCardLocation SourceLocationAtActivation = ETCGCardLocation::None;

	/** Exact field lane occupied by the printed source before activation costs move it. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FName SourceZoneIdAtActivation = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FGuid TargetCardInstanceId;

	/** Exact field lane occupied by the trigger target when this activation was created. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FName TargetZoneIdAtActivation = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FGuid SecondaryTargetCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	TArray<FGuid> SelectedTargetCardInstanceIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FName SourceCardDefinitionId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	ETCGEffectTrigger Trigger = ETCGEffectTrigger::None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FName EffectId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	FTCGCardEffectRef EffectRef;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	int32 ControllerPlayerIndex = INDEX_NONE;

	/** Number of Essence beneath the source when this chain link was created. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	int32 SourceMaterialCountAtTrigger = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	bool bRequiresSourceOnBoard = true;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	bool bRequiresTargetOnBoard = true;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	bool bRequiresSourceInTargetStack = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	bool bRequiresSourceUnderTarget = false;

	/** Runtime pipeline marker: the optional yes/no window has already completed. */
	bool bOptionalAcceptanceProcessed = false;

	/**
	 * Runtime pipeline marker: every activation target was declared and every
	 * activation cost was paid. Resolution must never charge those costs again.
	 */
	bool bActivationPreparationProcessed = false;

	/** Number of leading SelectedTargetCardInstanceIds declared at activation. */
	int32 DeclaredActivationTargetCount = 0;

	/** Exact declared target ids keyed by their authored activation step index. */
	TMap<int32, TArray<FGuid>> DeclaredTargetsByStep;

	/**
	 * Material-count snapshots aligned with DeclaredTargetsByStep. Relational
	 * declarations can still compare against a first target that was legally
	 * consumed as an activation cost and therefore is not revalidated.
	 */
	TMap<int32, TArray<int32>> DeclaredTargetMaterialCountsByStep;

	/** Resume cursor used only while this candidate link is being activated. */
	int32 ActivationNextStepIndex = 0;

	/** Previous activation step result, preserved across an asynchronous choice. */
	bool bActivationPreviousStepSucceeded = true;

	/** Runtime presentation marker: this chain link has already received its public focus cue. */
	bool bActivationPresentationProcessed = false;

	/** Runtime pipeline marker: opponent activation responses have already been queued. */
	bool bOpponentResponsesProcessed = false;

	/** Runtime marker: this entry belongs to one simultaneously-created trigger batch. */
	bool bIsSimultaneousTriggerBatchEntry = false;

	/** Runtime marker: batch ordering is complete and must not be requested again. */
	bool bSimultaneousTriggerBatchFinalized = false;
};
