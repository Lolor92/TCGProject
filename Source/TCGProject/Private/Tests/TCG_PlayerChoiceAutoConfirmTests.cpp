#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PlayerController/TCG_PlayerController.h"

namespace TCGPlayerChoiceAutoConfirmTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	FTCGPlayerChoicePresentationData MakeMandatorySingleCardChoice(
		const ETCGPlayerChoiceKind ChoiceKind,
		const FGuid& EligibleCardId)
	{
		FTCGPlayerChoicePresentationData Choice;
		Choice.bIsPending = true;
		Choice.bViewerIsChooser = true;
		Choice.ChoiceKind = ChoiceKind;
		Choice.RequiredCount = 1;
		Choice.MinimumCount = 1;
		Choice.EligibleCardInstanceIds.Add(EligibleCardId);
		return Choice;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSingleRequiredCardChoiceAutoConfirmPolicyTest,
	"TCG.UI.Choices.SingleRequiredCardAutoConfirmPolicy",
	TCGPlayerChoiceAutoConfirmTests::TestFlags)

bool FTCGSingleRequiredCardChoiceAutoConfirmPolicyTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPlayerChoiceAutoConfirmTests;
	(void)Parameters;

	const FGuid EligibleCardId = FGuid::NewGuid();
	const FGuid OtherCardId = FGuid::NewGuid();
	const TArray<FGuid> EligibleSelection{ EligibleCardId };
	const TArray<FGuid> IneligibleSelection{ OtherCardId };

	FTCGPlayerChoicePresentationData DiscardChoice =
		MakeMandatorySingleCardChoice(
			ETCGPlayerChoiceKind::DiscardFromHand,
			EligibleCardId);
	TestTrue(
		TEXT("A selected card immediately completes a mandatory discard-one choice"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			DiscardChoice,
			EligibleSelection,
			false,
			false));

	FTCGPlayerChoicePresentationData TargetChoice =
		MakeMandatorySingleCardChoice(
			ETCGPlayerChoiceKind::EffectTarget,
			EligibleCardId);
	TestTrue(
		TEXT("The existing mandatory one-target shortcut remains enabled"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			TargetChoice,
			EligibleSelection,
			false,
			false));

	DiscardChoice.bCanCancel = true;
	TestFalse(
		TEXT("A cancelable picker retains its explicit confirmation step"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			DiscardChoice,
			EligibleSelection,
			false,
			false));
	DiscardChoice.bCanCancel = false;

	DiscardChoice.MinimumCount = 0;
	TestFalse(
		TEXT("A picker that accepts zero cards remains reversible"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			DiscardChoice,
			EligibleSelection,
			false,
			false));
	DiscardChoice.MinimumCount = 1;

	FTCGPlayerChoicePresentationData OptionalChoice =
		MakeMandatorySingleCardChoice(
			ETCGPlayerChoiceKind::OptionalEffect,
			EligibleCardId);
	TestFalse(
		TEXT("An optional-effect card selection never accepts the effect implicitly"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			OptionalChoice,
			EligibleSelection,
			false,
			false));

	FTCGPlayerChoicePresentationData CardThenZoneChoice =
		MakeMandatorySingleCardChoice(
			ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone,
			EligibleCardId);
	TestFalse(
		TEXT("A card-then-zone sequence advances through its explicit next step"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			CardThenZoneChoice,
			EligibleSelection,
			false,
			false));

	TestFalse(
		TEXT("An ineligible identity can never be auto-submitted"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			TargetChoice,
			IneligibleSelection,
			false,
			false));

	TargetChoice.RequiredCount = 2;
	TargetChoice.MinimumCount = 2;
	TestFalse(
		TEXT("A multi-card picker waits for the full selection and confirmation"),
		ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
			TargetChoice,
			EligibleSelection,
			false,
			false));

	return true;
}

#endif
