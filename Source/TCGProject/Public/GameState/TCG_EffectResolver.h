#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_GameState.h"
#include "TCG_EffectResolver.generated.h"

class ATCG_GameState;

UCLASS()
class TCGPROJECT_API UTCG_EffectResolver : public UObject
{
	GENERATED_BODY()

public:
	static bool DoesCardEffectMatchTrigger(const FTCGCardEffectRef& EffectRef, ETCGEffectTrigger Trigger);
	/** Global destruction witnesses activate once for one simultaneous event by rule. */
	static bool IsOncePerDestructionEventTrigger(ETCGEffectTrigger Trigger);
	/**
	 * Assigns an event identity to unscoped entries and removes duplicate authored
	 * once-per-event links within each identity. Existing identities are preserved.
	 */
	static void PrepareEventScopedChain(
		TArray<FTCGEffectChainEntry>& Chain,
		const FGuid& PreferredEventId = FGuid());
	static bool AddCardTriggerToChain(ATCG_GameState* GameState, TArray<FTCGEffectChainEntry>& Chain, const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId, ETCGEffectTrigger Trigger, FName EffectId);
	static bool AddCardEffectRefToChain(ATCG_GameState* GameState, TArray<FTCGEffectChainEntry>& Chain, const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId, const FTCGCardEffectRef& EffectRef);
	static void ApplyDebugEffectChainEntryRequirements(ATCG_GameState* GameState, FTCGEffectChainEntry& ChainEntry);
	static bool CanActivateEffectChainEntry(const ATCG_GameState* GameState, const FTCGEffectChainEntry& ChainEntry);
	/**
	 * Returns whether assigning CandidateTargetCardInstanceId to the authored
	 * activation-target step can pay every activation cost bound to that step.
	 * Costs that do not consume this declaration do not affect the result.
	 */
	static bool CanPayActivationCostForTargetDeclaration(
		const ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry,
		int32 TargetStepIndex,
		const FGuid& CandidateTargetCardInstanceId);
	/**
	 * Preflights the complete resolution branch immediately after an AndAlso
	 * connector against current state. OutNextConnectorIndex is the exclusive end
	 * of this branch (or Steps.Num()).
	 */
	static bool CanBeginAndAlsoContinuation(
		const ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry,
		int32 AndAlsoStepIndex,
		int32& OutNextConnectorIndex);
	static bool CanResolveEffectChainEntry(const ATCG_GameState* GameState, const FTCGEffectChainEntry& ChainEntry);
};
