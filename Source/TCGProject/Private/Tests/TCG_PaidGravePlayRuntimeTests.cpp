#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGPaidGravePlayRuntimeTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	struct FScopedTestGameState
	{
		~FScopedTestGameState()
		{
			TestWorld.DestroyTestWorld(true);
		}

		ATCG_GameState* Create(FAutomationTestBase& Test)
		{
			if (!TestWorld.CreateTestWorld(EWorldType::Game))
			{
				Test.AddError(TEXT("Unable to create the temporary TCG test world."));
				TestWorld.ForwardErrorMessages(&Test);
				return nullptr;
			}

			ATCG_GameState* GameState =
				TestWorld.GetTestWorld()->SpawnActor<ATCG_GameState>();
			if (!GameState)
			{
				Test.AddError(TEXT("Unable to spawn ATCG_GameState."));
			}
			return GameState;
		}

		FTestWorldWrapper TestWorld;
	};

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionId,
		const ETCGCardElement Element,
		const int32 Cost)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionId);
		Definition->DisplayName = FText::FromString(DefinitionId);
		Definition->Element = Element;
		Definition->CardKind = ETCGCardKind::Unit;
		Definition->Cost = Cost;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = 2;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddDefinitionCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const ETCGCardLocation Location,
		const int32 OwnerPlayerIndex = 0)
	{
		const FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			OwnerPlayerIndex,
			Location);
		return Card ? Card->CardInstanceId : FGuid();
	}

	FTCGEffectTargetFilter MakeOwnGraveyardUnitFilter()
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = ETCGEffectTargetMode::Controller;
		Filter.RequiredLocation = ETCGCardLocation::Graveyard;
		Filter.bRequireTopCard = false;
		Filter.bRequireCardKind = true;
		Filter.RequiredCardKind = ETCGCardKind::Unit;
		return Filter;
	}

	FTCGEffectChainEntry MakeEntry(
		const FTCGCardInstance& Source,
		const FTCGCardEffectRef& EffectRef)
	{
		FTCGEffectChainEntry Entry;
		Entry.SourceCardInstanceId = Source.CardInstanceId;
		Entry.TargetCardInstanceId = Source.CardInstanceId;
		Entry.SourceCardDefinitionId = Source.CardDefinitionId;
		Entry.SourceLocationAtActivation = Source.Location;
		Entry.SourceZoneIdAtActivation = Source.ZoneId;
		Entry.ControllerPlayerIndex = Source.OwnerPlayerIndex;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = Source.Location == ETCGCardLocation::Board;
		Entry.bRequiresTargetOnBoard = Entry.bRequiresSourceOnBoard;
		return Entry;
	}

	bool HasExactPair(
		const FTCGPendingPlayGraveyardCardToEmptyZoneChoice& Pending,
		const FGuid CardInstanceId,
		const FName ZoneId)
	{
		for (int32 PairIndex = 0;
			PairIndex < Pending.EligiblePairCardInstanceIds.Num();
			++PairIndex)
		{
			if (Pending.EligiblePairZoneIds.IsValidIndex(PairIndex)
				&& Pending.EligiblePairCardInstanceIds[PairIndex] == CardInstanceId
				&& Pending.EligiblePairZoneIds[PairIndex] == ZoneId)
			{
				return true;
			}
		}
		return false;
	}

	void AdvanceAetherToPersonalTurnWithoutCarry(
		ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const int32 PersonalTurn)
	{
		for (int32 Turn = 1; Turn <= PersonalTurn; ++Turn)
		{
			GameState.RefreshAetherForPlacementTurn(PlayerIndex);
			if (Turn < PersonalTurn)
			{
				GameState.SpendAether(
					PlayerIndex,
					GameState.GetCurrentAether(PlayerIndex));
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidGravePlayEmptyAndOverlayCostTest,
	"TCG.Effects.GravePlay.Paid.EmptyAndOverlayUseExactCost",
	TCGPaidGravePlayRuntimeTests::TestFlags)

bool FTCGPaidGravePlayEmptyAndOverlayCostTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPaidGravePlayRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* HostDefinition = AddDefinition(
		*GameState, TEXT("PaidHost"), ETCGCardElement::Dark, 2);
	UTCG_CardDefinition* OverlayDefinition = AddDefinition(
		*GameState, TEXT("PaidOverlay"), ETCGCardElement::Dark, 3);
	UTCG_CardDefinition* EmptyDefinition = AddDefinition(
		*GameState, TEXT("PaidEmpty"), ETCGCardElement::Dark, 2);
	const FGuid HostId = AddDefinitionCard(
		*GameState, *HostDefinition, ETCGCardLocation::Hand);
	const FGuid OverlayId = AddDefinitionCard(
		*GameState, *OverlayDefinition, ETCGCardLocation::Graveyard);
	const FGuid EmptyId = AddDefinitionCard(
		*GameState, *EmptyDefinition, ETCGCardLocation::Graveyard);
	const FName HostZone = ATCG_GameState::GetFieldZoneId(0, 0);
	const FName EmptyZone = ATCG_GameState::GetFieldZoneId(0, 1);
	if (!GameState->PlaceCardAsNewStack(HostId, HostZone))
	{
		AddError(TEXT("Unable to stage the legal overlay host."));
		return false;
	}

	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 0, 3);
	TestEqual(TEXT("Fixture reaches 3 current Aether"),
		GameState->GetCurrentAether(0), 3);

	FTCGCardEffectRef Effect;
	Effect.EffectId = TEXT("PaidGravePairFixture");
	const FTCGCardInstance* OverlayCard = GameState->FindCardInstance(OverlayId);
	if (!OverlayCard)
	{
		return false;
	}
	const FTCGEffectChainEntry Entry = MakeEntry(*OverlayCard, Effect);
	const FTCGEffectTargetFilter Filter = MakeOwnGraveyardUnitFilter();
	TestTrue(TEXT("Paid empty-or-overlay picker opens"),
		GameState->BeginPendingPlayGraveyardCardToEmptyZoneChoice(
			0, Filter, Entry, false, true, true));
	TestTrue(TEXT("Cost 3 card exposes its legal Cost 2 overlay host"),
		HasExactPair(
			GameState->PendingPlayGraveyardCardToEmptyZoneChoice,
			OverlayId,
			HostZone));
	TestTrue(TEXT("Cost 2 card still exposes an empty destination"),
		HasExactPair(
			GameState->PendingPlayGraveyardCardToEmptyZoneChoice,
			EmptyId,
			EmptyZone));
	TestTrue(TEXT("Discounted overlay commits"),
		GameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
			0, OverlayId, HostZone));
	TestEqual(TEXT("Cost 3 over Cost 2 spends only 1 Aether"),
		GameState->GetCurrentAether(0), 2);

	const FTCGCardInstance* EmptyCard = GameState->FindCardInstance(EmptyId);
	if (!EmptyCard)
	{
		return false;
	}
	const FTCGEffectChainEntry EmptyEntry = MakeEntry(*EmptyCard, Effect);
	TestTrue(TEXT("A second paid picker opens"),
		GameState->BeginPendingPlayGraveyardCardToEmptyZoneChoice(
			0, Filter, EmptyEntry, false, true, true));
	TestTrue(TEXT("Full-cost empty play commits"),
		GameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
			0, EmptyId, EmptyZone));
	TestEqual(TEXT("Cost 2 into an empty zone spends the full 2 Aether"),
		GameState->GetCurrentAether(0), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidGravePlayIllegalOverlayTest,
	"TCG.Effects.GravePlay.Paid.IllegalOverlayIsNeverExposed",
	TCGPaidGravePlayRuntimeTests::TestFlags)

bool FTCGPaidGravePlayIllegalOverlayTest::RunTest(const FString& Parameters)
{
	using namespace TCGPaidGravePlayRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* HostDefinition = AddDefinition(
		*GameState, TEXT("IllegalHost"), ETCGCardElement::Fire, 2);
	UTCG_CardDefinition* WrongElementDefinition = AddDefinition(
		*GameState, TEXT("WrongElement"), ETCGCardElement::Dark, 3);
	UTCG_CardDefinition* EqualCostDefinition = AddDefinition(
		*GameState, TEXT("EqualCost"), ETCGCardElement::Fire, 2);
	const FGuid HostId = AddDefinitionCard(
		*GameState, *HostDefinition, ETCGCardLocation::Hand);
	const FGuid WrongElementId = AddDefinitionCard(
		*GameState, *WrongElementDefinition, ETCGCardLocation::Graveyard);
	const FGuid EqualCostId = AddDefinitionCard(
		*GameState, *EqualCostDefinition, ETCGCardLocation::Graveyard);
	const FName HostZone = ATCG_GameState::GetFieldZoneId(0, 0);
	if (!GameState->PlaceCardAsNewStack(HostId, HostZone))
	{
		return false;
	}
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 0, 3);

	FTCGCardEffectRef Effect;
	Effect.EffectId = TEXT("IllegalPaidOverlayFixture");
	const FTCGCardInstance* Source = GameState->FindCardInstance(WrongElementId);
	if (!Source)
	{
		return false;
	}
	const FTCGEffectChainEntry Entry = MakeEntry(*Source, Effect);
	TestTrue(TEXT("Empty destinations keep the picker available"),
		GameState->BeginPendingPlayGraveyardCardToEmptyZoneChoice(
			0, MakeOwnGraveyardUnitFilter(), Entry, false, true, true));
	const FTCGPendingPlayGraveyardCardToEmptyZoneChoice& Pending =
		GameState->PendingPlayGraveyardCardToEmptyZoneChoice;
	TestFalse(TEXT("A different element cannot overlay the host"),
		HasExactPair(Pending, WrongElementId, HostZone));
	TestFalse(TEXT("An equal-Cost card cannot overlay the host"),
		HasExactPair(Pending, EqualCostId, HostZone));
	const int32 AetherBeforeRejectedPair = GameState->GetCurrentAether(0);
	TestFalse(TEXT("The server rejects an unexposed card/zone pair"),
		GameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
			0, WrongElementId, HostZone));
	TestEqual(TEXT("Illegal overlay submission spends no Aether"),
		GameState->GetCurrentAether(0), AetherBeforeRejectedPair);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidExactSourceGravePlayIdentityTest,
	"TCG.Effects.GravePlay.Paid.ExactSourceIdentity",
	TCGPaidGravePlayRuntimeTests::TestFlags)

bool FTCGPaidExactSourceGravePlayIdentityTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPaidGravePlayRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* Definition = AddDefinition(
		*GameState, TEXT("ExactRevenant"), ETCGCardElement::Dark, 1);
	const FGuid SourceId = AddDefinitionCard(
		*GameState, *Definition, ETCGCardLocation::Graveyard);
	const FGuid DuplicateId = AddDefinitionCard(
		*GameState, *Definition, ETCGCardLocation::Graveyard);
	GameState->RefreshAetherForPlacementTurn(0);

	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnYourUnitDestroyed;
	Effect.EffectId = TEXT("ExactSourcePaidReturn");
	FTCGEffectStep PlaySource;
	PlaySource.StepType =
		ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether;
	PlaySource.Timing = ETCGEffectStepTiming::Resolution;
	PlaySource.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	Effect.Steps.Add(PlaySource);
	const FTCGCardInstance* Source = GameState->FindCardInstance(SourceId);
	if (!Source)
	{
		return false;
	}
	const FTCGEffectChainEntry Entry = MakeEntry(*Source, Effect);
	TestTrue(TEXT("The exact-source paid return is activation-legal"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(TEXT("Resolving opens the exact-source destination picker"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry }));
	TestTrue(TEXT("The exact-source picker is pending"),
		GameState->HasPendingPlayToEmptyZoneChoice());
	TestEqual(TEXT("The pending card identity is the triggering source"),
		GameState->PendingPlayToEmptyZoneChoice.CardToPlayInstanceId,
		SourceId);
	TArray<FName> ZoneOptions;
	GameState->GetPendingPlayToEmptyZoneChoiceOptions(ZoneOptions);
	if (ZoneOptions.IsEmpty())
	{
		AddError(TEXT("The exact-source picker exposed no empty zone."));
		return false;
	}
	TestTrue(TEXT("The exact triggering source returns"),
		GameState->SubmitPendingPlayToEmptyZoneChoice(0, ZoneOptions[0]));
	const FTCGCardInstance* SourceAfter = GameState->FindCardInstance(SourceId);
	const FTCGCardInstance* DuplicateAfter = GameState->FindCardInstance(DuplicateId);
	TestTrue(TEXT("The exact source enters the board"),
		SourceAfter && SourceAfter->Location == ETCGCardLocation::Board);
	TestTrue(TEXT("The same-definition duplicate stays in the graveyard"),
		DuplicateAfter && DuplicateAfter->Location == ETCGCardLocation::Graveyard);
	TestEqual(TEXT("The exact source pays its normal Cost"),
		GameState->GetCurrentAether(0), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidGravePlayRequiresPreexistingTargetTest,
	"TCG.Effects.GravePlay.Paid.RequiresPreexistingTarget",
	TCGPaidGravePlayRuntimeTests::TestFlags)

bool FTCGPaidGravePlayRequiresPreexistingTargetTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPaidGravePlayRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState, TEXT("CryptweaveFixture"), ETCGCardElement::Dark, 2);
	UTCG_CardDefinition* FodderDefinition = AddDefinition(
		*GameState, TEXT("CryptweaveFodder"), ETCGCardElement::Dark, 1);
	UTCG_CardDefinition* InvalidDefinition = AddDefinition(
		*GameState, TEXT("CryptweaveTooExpensive"), ETCGCardElement::Dark, 3);
	UTCG_CardDefinition* ValidDefinition = AddDefinition(
		*GameState, TEXT("CryptweaveValidTarget"), ETCGCardElement::Dark, 2);
	const FGuid SourceId = AddDefinitionCard(
		*GameState, *SourceDefinition, ETCGCardLocation::Hand);
	AddDefinitionCard(*GameState, *FodderDefinition, ETCGCardLocation::Hand);
	if (!GameState->PlaceCardAsNewStack(
		SourceId, ATCG_GameState::GetFieldZoneId(0, 0)))
	{
		AddError(TEXT("Unable to stage the Cryptweave source."));
		return false;
	}
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 0, 2);

	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnPlay;
	Effect.EffectId = TEXT("CryptweavePreexistingTargetFixture");
	Effect.bOptional = true;
	FTCGEffectStep Discard;
	Discard.StepType = ETCGEffectStepType::DiscardCards;
	Discard.Timing = ETCGEffectStepTiming::Resolution;
	Discard.TargetMode = ETCGEffectTargetMode::Controller;
	Discard.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	Discard.Value = 1;
	Effect.Steps.Add(Discard);
	FTCGEffectStep PlayFromGraveyard;
	PlayFromGraveyard.StepType =
		ETCGEffectStepType::PlayGraveyardCardToZonePayAether;
	PlayFromGraveyard.Timing = ETCGEffectStepTiming::Resolution;
	PlayFromGraveyard.TargetMode = ETCGEffectTargetMode::Controller;
	PlayFromGraveyard.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	PlayFromGraveyard.bRequiresPreviousStepSuccess = true;
	PlayFromGraveyard.bDeferTargetAvailabilityUntilResolution = false;
	PlayFromGraveyard.TargetFilter = MakeOwnGraveyardUnitFilter();
	PlayFromGraveyard.TargetFilter.bRequireMaximumCost = true;
	PlayFromGraveyard.TargetFilter.MaximumCost = 2;
	Effect.Steps.Add(PlayFromGraveyard);

	const FTCGCardInstance* Source = GameState->FindCardInstance(SourceId);
	if (!Source)
	{
		return false;
	}
	const FTCGEffectChainEntry Entry = MakeEntry(*Source, Effect);
	TestFalse(TEXT("Cryptweave is unavailable with an empty graveyard"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	AddDefinitionCard(*GameState, *InvalidDefinition, ETCGCardLocation::Graveyard);
	TestFalse(TEXT("A Cost 3 graveyard card does not enable Cryptweave"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	AddDefinitionCard(*GameState, *ValidDefinition, ETCGCardLocation::Graveyard);
	TestTrue(TEXT("A pre-existing affordable Cost 2 target enables Cryptweave"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGenericSpendAetherOpponentDiscardTest,
	"TCG.Effects.Costs.SpendAether.OptionalDeclineAndOpponentDiscard",
	TCGPaidGravePlayRuntimeTests::TestFlags)

bool FTCGGenericSpendAetherOpponentDiscardTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPaidGravePlayRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState, TEXT("AetherDiscardSource"), ETCGCardElement::Dark, 1);
	UTCG_CardDefinition* OpponentCardDefinition = AddDefinition(
		*GameState, TEXT("OpponentDiscard"), ETCGCardElement::Fire, 1);
	const FGuid SourceId = AddDefinitionCard(
		*GameState, *SourceDefinition, ETCGCardLocation::Board);
	const FGuid OpponentCardId = AddDefinitionCard(
		*GameState, *OpponentCardDefinition, ETCGCardLocation::Hand, 1);
	FTCGCardInstance* Source = GameState->FindCardInstance(SourceId);
	if (!Source)
	{
		return false;
	}
	Source->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Source->StackId = FGuid::NewGuid();
	Source->StackIndex = 0;
	GameState->RefreshAetherForPlacementTurn(0);

	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnCardDiscardedByEffect;
	Effect.EffectId = TEXT("PayOneOpponentDiscard");
	Effect.bOptional = true;
	FTCGEffectStep PayAether;
	PayAether.StepType = ETCGEffectStepType::SpendAether;
	PayAether.Timing = ETCGEffectStepTiming::ActivationCost;
	PayAether.Value = 1;
	Effect.Steps.Add(PayAether);
	FTCGEffectStep OpponentDiscard;
	OpponentDiscard.StepType = ETCGEffectStepType::DiscardCards;
	OpponentDiscard.TargetMode = ETCGEffectTargetMode::Opponent;
	OpponentDiscard.Timing = ETCGEffectStepTiming::Resolution;
	OpponentDiscard.SelectionMode = ETCGEffectSelectionMode::Automatic;
	OpponentDiscard.Value = 1;
	OpponentDiscard.bRequiresPreviousStepSuccess = true;
	Effect.Steps.Add(OpponentDiscard);

	FTCGEffectChainEntry Entry = MakeEntry(*Source, Effect);
	TestTrue(TEXT("Pay-1 opponent discard is activation-legal at 1 Aether"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	// Suspending for an optional confirmation intentionally reports no completed
	// resolution yet; the pending prompt is the observable success condition.
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry });
	TestTrue(TEXT("Optional prompt is pending"),
		GameState->PendingOptionalEffectChoice.bIsPending);
	TestEqual(TEXT("Opening the optional prompt spends no Aether"),
		GameState->GetCurrentAether(0), 1);
	TestTrue(TEXT("Declining the optional effect succeeds"),
		GameState->SubmitPendingOptionalEffectChoice(0, false));
	TestEqual(TEXT("Declining spends no Aether"),
		GameState->GetCurrentAether(0), 1);
	TestEqual(TEXT("Declining discards no opponent card"),
		GameState->FindCardInstance(OpponentCardId)->Location,
		ETCGCardLocation::Hand);

	Effect.bOptional = false;
	Entry = MakeEntry(*Source, Effect);
	TestTrue(TEXT("Accepted mandatory fixture resolves"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry }));
	TestEqual(TEXT("The generic ActivationCost spends exactly 1 Aether"),
		GameState->GetCurrentAether(0), 0);
	TestEqual(TEXT("The opponent discards after payment"),
		GameState->FindCardInstance(OpponentCardId)->Location,
		ETCGCardLocation::Graveyard);
	TestFalse(TEXT("The effect is unavailable with no Aether"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
