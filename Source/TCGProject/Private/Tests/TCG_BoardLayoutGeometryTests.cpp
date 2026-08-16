#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Board/TCG_BoardLayoutActor.h"
#include "Board/TCG_CardZoneActor.h"
#include "Components/BoxComponent.h"
#include "Tests/AutomationCommon.h"

namespace TCGBoardLayoutGeometryTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	struct FZoneFootprint
	{
		FTCGCardZoneId ZoneId;
		FBox2D Bounds;
	};

	FString DescribeZone(const FTCGCardZoneId& ZoneId)
	{
		return FString::Printf(
			TEXT("Player %d %s %d"),
			ZoneId.PlayerIndex,
			*UEnum::GetValueAsString(ZoneId.ZoneType),
			ZoneId.ZoneIndex);
	}

	bool TryBuildFootprint(
		const ATCG_CardZoneActor& Zone,
		FZoneFootprint& OutFootprint)
	{
		const UBoxComponent* BoundsComponent =
			Zone.FindComponentByClass<UBoxComponent>();
		if (!BoundsComponent)
		{
			return false;
		}

		const FBoxSphereBounds WorldBounds = BoundsComponent->CalcBounds(
			BoundsComponent->GetComponentTransform());
		OutFootprint.ZoneId = Zone.GetZoneId();
		OutFootprint.Bounds = FBox2D(
			FVector2D(
				WorldBounds.Origin.X - WorldBounds.BoxExtent.X,
				WorldBounds.Origin.Y - WorldBounds.BoxExtent.Y),
			FVector2D(
				WorldBounds.Origin.X + WorldBounds.BoxExtent.X,
				WorldBounds.Origin.Y + WorldBounds.BoxExtent.Y));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBoardLayoutVisibleZoneNonOverlapTest,
	"TCG.Board.Layout.VisibleZonesDoNotOverlap",
	TCGBoardLayoutGeometryTests::TestFlags)

bool FTCGBoardLayoutVisibleZoneNonOverlapTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGBoardLayoutGeometryTests;
	(void)Parameters;

	FTestWorldWrapper TestWorld;
	if (!TestWorld.CreateTestWorld(EWorldType::Game))
	{
		TestWorld.ForwardErrorMessages(this);
		return false;
	}

	UWorld* World = TestWorld.GetTestWorld();
	ATCG_BoardLayoutActor* Board =
		World ? World->SpawnActor<ATCG_BoardLayoutActor>() : nullptr;
	if (!Board)
	{
		AddError(TEXT("Unable to spawn the board layout in the temporary test world."));
		return false;
	}

	// Generate the same complete layout used by the saved reference map, then let
	// BeginPlay apply the runtime field and public-pile presentation overrides.
	Board->CreateOrUpdateTwoPlayerReferencePreset();
	Board->DispatchBeginPlay();

	TArray<FZoneFootprint> VisibleFootprints;
	int32 FieldZoneCount = 0;
	int32 PublicPileZoneCount = 0;
	FVector2D DeckHalfExtents[2] = { FVector2D::ZeroVector, FVector2D::ZeroVector };
	FVector2D ExtraDeckHalfExtents[2] = { FVector2D::ZeroVector, FVector2D::ZeroVector };
	for (ATCG_CardZoneActor* Zone : Board->GetRegisteredZones())
	{
		if (!Zone)
		{
			continue;
		}

		const ETCGCardZoneType ZoneType = Zone->GetZoneId().ZoneType;
		if (ZoneType == ETCGCardZoneType::Hand)
		{
			// Hand cards are camera-relative presentation actors, while the legacy
			// hand-area zone is intentionally hidden and non-colliding at runtime.
			continue;
		}

		if (ZoneType == ETCGCardZoneType::Field)
		{
			++FieldZoneCount;
		}
		else if (ZoneType == ETCGCardZoneType::Deck
			|| ZoneType == ETCGCardZoneType::ExtraDeck
			|| ZoneType == ETCGCardZoneType::Graveyard
			|| ZoneType == ETCGCardZoneType::Banish)
		{
			++PublicPileZoneCount;
		}
		else
		{
			continue;
		}

		FZoneFootprint Footprint;
		if (!TryBuildFootprint(*Zone, Footprint))
		{
			AddError(FString::Printf(
				TEXT("%s has no box footprint."),
				*DescribeZone(Zone->GetZoneId())));
			continue;
		}

		const int32 PlayerIndex = Zone->GetZoneId().PlayerIndex;
		if (PlayerIndex >= 0 && PlayerIndex < 2)
		{
			const FVector2D HalfExtent = Footprint.Bounds.GetSize() * 0.5f;
			if (ZoneType == ETCGCardZoneType::Deck)
			{
				DeckHalfExtents[PlayerIndex] = HalfExtent;
			}
			else if (ZoneType == ETCGCardZoneType::ExtraDeck)
			{
				ExtraDeckHalfExtents[PlayerIndex] = HalfExtent;
			}
		}
		VisibleFootprints.Add(Footprint);
	}

	TestEqual(TEXT("The layout contains four field zones for each player"), FieldZoneCount, 8);
	TestEqual(
		TEXT("The layout contains both players' deck, Extra Deck, graveyard, and banish zones"),
		PublicPileZoneCount,
		8);
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		TestTrue(
			*FString::Printf(TEXT("Player %d Extra Deck backing matches the main deck footprint"), PlayerIndex),
			ExtraDeckHalfExtents[PlayerIndex].Equals(
				DeckHalfExtents[PlayerIndex],
				KINDA_SMALL_NUMBER));
	}
	TestTrue(
		TEXT("The two mirrored Extra Deck backings have equal footprints"),
		ExtraDeckHalfExtents[0].Equals(ExtraDeckHalfExtents[1], KINDA_SMALL_NUMBER));

	float MinimumClearance = TNumericLimits<float>::Max();
	float MinimumFieldToPileClearance = TNumericLimits<float>::Max();
	for (int32 FirstIndex = 0; FirstIndex < VisibleFootprints.Num(); ++FirstIndex)
	{
		const FZoneFootprint& First = VisibleFootprints[FirstIndex];
		for (int32 SecondIndex = FirstIndex + 1;
			SecondIndex < VisibleFootprints.Num();
			++SecondIndex)
		{
			const FZoneFootprint& Second = VisibleFootprints[SecondIndex];
			const float HorizontalGap = FMath::Max(
				First.Bounds.Min.X,
				Second.Bounds.Min.X)
				- FMath::Min(First.Bounds.Max.X, Second.Bounds.Max.X);
			const float VerticalGap = FMath::Max(
				First.Bounds.Min.Y,
				Second.Bounds.Min.Y)
				- FMath::Min(First.Bounds.Max.Y, Second.Bounds.Max.Y);
			const float PairClearance = FMath::Max(HorizontalGap, VerticalGap);
			MinimumClearance = FMath::Min(MinimumClearance, PairClearance);
			const bool bFirstIsField = First.ZoneId.ZoneType == ETCGCardZoneType::Field;
			const bool bSecondIsField = Second.ZoneId.ZoneType == ETCGCardZoneType::Field;
			if (bFirstIsField != bSecondIsField)
			{
				MinimumFieldToPileClearance = FMath::Min(
					MinimumFieldToPileClearance,
					PairClearance);
			}

			if (PairClearance < 1.0f)
			{
				AddError(FString::Printf(
					TEXT("Visible zone footprints overlap or leave less than one world unit: %s and %s (clearance %.2f)."),
					*DescribeZone(First.ZoneId),
					*DescribeZone(Second.ZoneId),
					PairClearance));
			}
		}
	}

	TestTrue(
		TEXT("Every visible zone footprint has positive edge-to-edge clearance"),
		MinimumClearance >= 1.0f);
	TestTrue(
		TEXT("The enlarged side piles retain at least 20 world units of clearance from the field"),
		MinimumFieldToPileClearance >= 20.0f);
	return true;
}

#endif
