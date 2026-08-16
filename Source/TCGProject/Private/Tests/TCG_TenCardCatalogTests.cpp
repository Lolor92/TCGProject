#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Modules/ModuleManager.h"
#include "Tests/AutomationCommon.h"

namespace TCGTenCardCatalogTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	struct FExpectedCard
	{
		FName DefinitionId;
		ETCGCardElement Element = ETCGCardElement::Fire;
		int32 Cost = 0;
		int32 Attack = 0;
		int32 Defense = 0;
		const TCHAR* PrimaryRulesText = TEXT("");
		const TCHAR* SecondaryRulesText = nullptr;
	};

	const TArray<FExpectedCard>& GetExpectedCards()
	{
		static const TArray<FExpectedCard> ExpectedCards =
		{
			{ TEXT("CinderwakeMartyr"), ETCGCardElement::Fire, 1, 1, 3, TEXT("PASSIVE: When this Unit takes damage from an enemy Unit, BURN that Unit.") },
			{ TEXT("GravegateRekindler"), ETCGCardElement::Fire, 1, 1, 2, TEXT("ON DEATH: Play a Fire Unit from your graveyard.") },
			{ TEXT("AshenDeathmark"), ETCGCardElement::Fire, 1, 1, 3, TEXT("ON PLAY: BURN a Unit and draw 1 card.") },
			{ TEXT("EmberdartDuelist"), ETCGCardElement::Fire, 1, 1, 1, TEXT("ON PLAY: Deal 1 damage to an enemy Unit and BURN it.") },
			{ TEXT("CinderwakeSalvager"), ETCGCardElement::Fire, 2, 1, 5, TEXT("ON PLAY: You may discard 1 card, then return 1 card from your graveyard to your hand."), TEXT("ON DEATH: BURN a Unit, then gain 1 Aether.") },
			{ TEXT("ScorchmendShaman"), ETCGCardElement::Fire, 2, 3, 4, TEXT("ON PLAY: BURN an enemy Unit and HEAL(1) an allied Unit.") },
			{ TEXT("GalecallArchivist"), ETCGCardElement::Fire, 3, 3, 7, TEXT("PASSIVE: When an enemy Unit is played, BURN it and HEAL(1) this Unit."), TEXT("PASSIVE: Your BURN deals 2 damage.") },
			{ TEXT("NightfallExecutioner"), ETCGCardElement::Dark, 3, 4, 4, TEXT("ON PLAY: Destroy a Unit.") },
			{ TEXT("InfernoTriarch"), ETCGCardElement::Fire, 3, 2, 7, TEXT("ON PLAY: BURN 3 Units.") },
			{ TEXT("EmberguardInterceptor"), ETCGCardElement::Fire, 1, 1, 1, TEXT("REACTION: When an allied Fire Unit is attacked, pay 1 Aether and discard this card: Negate the attack and BURN the attacker.") },
			{ TEXT("BlazeboundBastion"), ETCGCardElement::Fire, 2, 2, 6, TEXT("PASSIVE: This Unit gains +0/+1 for each BURNING Unit."), TEXT("TAUNT.") },
			{ TEXT("PyrebornResponder"), ETCGCardElement::Fire, 2, 3, 3, TEXT("AFTERBURN: You may play this from your hand for 0 Aether in an empty zone, and also BURN an enemy Unit.") },
			{ TEXT("WildfireJuggernaut"), ETCGCardElement::Fire, 3, 5, 8, TEXT("PASSIVE: This costs 1 less for each BURNING enemy Unit.") },
			{ TEXT("EmbercrestChanneler"), ETCGCardElement::Fire, 3, 5, 6, TEXT("ON PLAY: Gain 1 Aether for each BURNING enemy Unit.") },
			{ TEXT("TideglassCourier"), ETCGCardElement::Fire, 4, 6, 6, TEXT("ON PLAY: Destroy all BURNING Units.") },
			{ TEXT("GloamquillFamiliar"), ETCGCardElement::Dark, 1, 1, 2, TEXT("ON PLAY: Draw 1 card, then discard 1 card.") },
			{ TEXT("GravesiftAcolyte"), ETCGCardElement::Dark, 1, 1, 3, TEXT("ON PLAY: You may return 1 card from your graveyard to your hand, then discard 1 card.") },
			{ TEXT("NullgateInitiate"), ETCGCardElement::Dark, 1, 1, 3, TEXT("ON PLAY: You may discard 1 card, then play a Cost 1 card from your graveyard for 0 Aether.") },
			{ TEXT("DirgehandCourier"), ETCGCardElement::Dark, 1, 2, 3, TEXT("ON DEATH: Draw 1 card, then discard 2 cards.") },
			{ TEXT("OssuaryBulwark"), ETCGCardElement::Dark, 1, 1, 3, TEXT("PASSIVE: Whenever a card is discarded, this Unit gains +0/+1."), TEXT("TAUNT.") },
			{ TEXT("GloamreturnDuelist"), ETCGCardElement::Dark, 2, 3, 4, TEXT("WHEN DISCARDED: Play this in an empty zone for 0 Aether.") },
			{ TEXT("NethersparkBroker"), ETCGCardElement::Dark, 2, 2, 5, TEXT("ON PLAY: Discard 1 card."), TEXT("WHEN DISCARDED: Draw 1 card, then gain 1 Aether.") },
			{ TEXT("GraveledgerSavant"), ETCGCardElement::Dark, 2, 3, 5, TEXT("WHEN DISCARDED: Return another card from your graveyard to your hand.") },
			{ TEXT("SepulcherConductor"), ETCGCardElement::Dark, 2, 2, 6, TEXT("PASSIVE: Whenever a card is discarded, you may play a Cost 1 card from your graveyard.") },
			{ TEXT("CryptweaveMedium"), ETCGCardElement::Dark, 2, 2, 4, TEXT("ON PLAY: You may discard 1 card, then play a Cost 2 or lower card from your graveyard in an empty zone or over a Unit.") },
			{ TEXT("MournvaultCurator"), ETCGCardElement::Dark, 3, 4, 5, TEXT("ON PLAY: Return 1 card from your graveyard to your hand."), TEXT("PASSIVE: Whenever a card is discarded, this Unit gains +1/+0.") },
			{ TEXT("DreadcourtWarden"), ETCGCardElement::Dark, 3, 6, 7, TEXT("PASSIVE: When an enemy Unit is played, you may discard 1 card, then give it -1/0.") },
			{ TEXT("NightscriptBroker"), ETCGCardElement::Dark, 3, 5, 6, TEXT("WHEN DISCARDED: Pay 1 Aether, then your opponent discards 1 card.") },
			{ TEXT("DeathboundRevenant"), ETCGCardElement::Dark, 3, 4, 4, TEXT("WHEN AN ALLIED UNIT IS DESTROYED: You may discard 1 card to play this from your graveyard in an empty zone.") },
			{ TEXT("NecropolisSovereign"), ETCGCardElement::Dark, 4, 8, 8, TEXT("ON PLAY: Draw 2 cards, then discard 1 card."), TEXT("ON DEATH: Put 3 cards from your graveyard on the bottom of your deck, then draw 1 card.") },
		};
		return ExpectedCards;
	}

	const FExpectedCard* FindExpectedCard(const FName DefinitionId)
	{
		return GetExpectedCards().FindByPredicate(
			[DefinitionId](const FExpectedCard& Expected)
			{
				return Expected.DefinitionId == DefinitionId;
			});
	}

	void GetCardDefinitionAssets(TArray<FAssetData>& OutAssets)
	{
		FAssetRegistryModule& AssetRegistryModule =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
		const FName DataPath(TEXT("/Game/Data"));
		TArray<FString> PathsToScan;
		PathsToScan.Add(DataPath.ToString());
		AssetRegistry.ScanPathsSynchronous(PathsToScan, true);

		FARFilter Filter;
		Filter.PackagePaths.Add(DataPath);
		Filter.bRecursivePaths = true;
		AssetRegistry.GetAssets(Filter, OutAssets);
	}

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

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTenCardCatalogManifestTest,
	"TCG.Catalog.ThirtyCardManifest",
	TCGTenCardCatalogTests::TestFlags)

bool FTCGTenCardCatalogManifestTest::RunTest(const FString& Parameters)
{
	using namespace TCGTenCardCatalogTests;
	(void)Parameters;

	TArray<FAssetData> Assets;
	GetCardDefinitionAssets(Assets);
	TestTrue(TEXT("/Game/Data contains every required base-catalog asset"),
		Assets.Num() >= GetExpectedCards().Num());

	TSet<FName> SeenDefinitionIds;
	for (const FAssetData& Asset : Assets)
	{
		const UTCG_CardDefinition* Definition = Cast<UTCG_CardDefinition>(Asset.GetAsset());
		TestNotNull(
			*FString::Printf(TEXT("%s loads as a card definition"), *Asset.GetObjectPathString()),
			Definition);
		if (!Definition)
		{
			continue;
		}

		const FExpectedCard* Expected = FindExpectedCard(Definition->CardDefinitionId);
		// Supplemental cards live below /Game/Data/Requested. They are validated
		// by their own idempotent authoring tool and must not invalidate the fixed
		// thirty-card deck recipe exercised by this base-catalog test.
		if (!Expected)
		{
			continue;
		}
		TestFalse(
			*FString::Printf(TEXT("%s appears only once"), *Definition->CardDefinitionId.ToString()),
			SeenDefinitionIds.Contains(Definition->CardDefinitionId));
		SeenDefinitionIds.Add(Definition->CardDefinitionId);

		TestEqual(
			*FString::Printf(TEXT("%s has its required element"), *Expected->DefinitionId.ToString()),
			Definition->Element,
			Expected->Element);
		TestEqual(
			*FString::Printf(TEXT("%s has its required Cost"), *Expected->DefinitionId.ToString()),
			Definition->Cost,
			Expected->Cost);
		TestTrue(
			*FString::Printf(TEXT("%s is not Cost 0"), *Expected->DefinitionId.ToString()),
			Definition->Cost > 0);
		TestEqual(
			*FString::Printf(TEXT("%s has its required ATK"), *Expected->DefinitionId.ToString()),
			Definition->BaseAttack,
			Expected->Attack);
		TestEqual(
			*FString::Printf(TEXT("%s has its required DEF"), *Expected->DefinitionId.ToString()),
			Definition->BaseDefense,
			Expected->Defense);
		const int32 ExpectedEffectCount = Expected->SecondaryRulesText ? 2 : 1;
		TestEqual(
			*FString::Printf(TEXT("%s has the required authored-effect count"), *Expected->DefinitionId.ToString()),
			Definition->Effects.Num(),
			ExpectedEffectCount);
		if (Definition->Effects.Num() != ExpectedEffectCount)
		{
			continue;
		}

		TestEqual(
			*FString::Printf(TEXT("%s uses its primary concise rules text"), *Expected->DefinitionId.ToString()),
			Definition->Effects[0].RulesText.ToString(),
			FString(Expected->PrimaryRulesText));
		FString ExpectedDescription(Expected->PrimaryRulesText);
		if (Expected->SecondaryRulesText)
		{
			TestEqual(
				*FString::Printf(TEXT("%s uses its second concise rules text"), *Expected->DefinitionId.ToString()),
				Definition->Effects[1].RulesText.ToString(),
				FString(Expected->SecondaryRulesText));
			ExpectedDescription += TEXT("\n\n");
			ExpectedDescription += Expected->SecondaryRulesText;
		}
		TestEqual(
			*FString::Printf(TEXT("%s description matches all printed effects"), *Expected->DefinitionId.ToString()),
			Definition->Description.ToString(),
			ExpectedDescription);
		for (int32 EffectIndex = 0; EffectIndex < Definition->Effects.Num(); ++EffectIndex)
		{
			const bool bExpectedImmediatePassive =
				(Expected->DefinitionId == TEXT("OssuaryBulwark") && EffectIndex == 0)
				|| (Expected->DefinitionId == TEXT("MournvaultCurator") && EffectIndex == 1);
			TestEqual(
				*FString::Printf(TEXT("%s effect %d uses the expected passive resolution mode"), *Expected->DefinitionId.ToString(), EffectIndex),
				Definition->Effects[EffectIndex].bResolveImmediatelyAsPassive,
				bExpectedImmediatePassive);
		}

		if (Expected->DefinitionId == TEXT("CinderwakeMartyr"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Cinderwake is a passive marker"), Effect.Trigger, ETCGEffectTrigger::None);
			TestEqual(TEXT("Cinderwake has one passive step"), Effect.Steps.Num(), 1);
			if (Effect.Steps.Num() == 1)
			{
				TestEqual(TEXT("Cinderwake burns the Unit that damages it"),
					Effect.Steps[0].StepType, ETCGEffectStepType::BurnDamagerWhenDamaged);
				TestEqual(TEXT("Cinderwake's passive is carried by its source Unit"),
					Effect.Steps[0].TargetMode, ETCGEffectTargetMode::SourceCard);
				TestEqual(TEXT("Cinderwake applies Burn for two turns"), Effect.Steps[0].Value, 2);
			}
		}
		else if (Expected->DefinitionId == TEXT("GravegateRekindler"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Gravegate Rekindler triggers On Death"),
				Effect.Trigger, ETCGEffectTrigger::OnDestroyed);
			TestEqual(TEXT("Gravegate Rekindler triggers from its controller's graveyard"),
				Effect.SourceFilter.RequiredLocation, ETCGCardLocation::Graveyard);
			TestEqual(TEXT("Gravegate Rekindler has one paid graveyard-play step"),
				Effect.Steps.Num(), 1);
			if (Effect.Steps.Num() == 1)
			{
				const FTCGEffectStep& PlayStep = Effect.Steps[0];
				TestEqual(TEXT("Gravegate Rekindler pays to play a graveyard card"),
					PlayStep.StepType, ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether);
				TestEqual(TEXT("Gravegate Rekindler's controller chooses the card and zone"),
					PlayStep.SelectionMode, ETCGEffectSelectionMode::PlayerChoice);
				TestEqual(TEXT("Gravegate Rekindler chooses from its controller's graveyard"),
					PlayStep.TargetFilter.RequiredLocation, ETCGCardLocation::Graveyard);
				TestTrue(TEXT("Gravegate Rekindler requires a Fire card"),
					PlayStep.TargetFilter.bRequireElement);
				TestEqual(TEXT("Gravegate Rekindler requires the Fire element"),
					PlayStep.TargetFilter.RequiredElement, ETCGCardElement::Fire);
				TestTrue(TEXT("Gravegate Rekindler requires a Unit"),
					PlayStep.TargetFilter.bRequireCardKind);
				TestEqual(TEXT("Gravegate Rekindler requires the Unit card kind"),
					PlayStep.TargetFilter.RequiredCardKind, ETCGCardKind::Unit);
				TestFalse(TEXT("Gravegate Rekindler may play itself"),
					PlayStep.TargetFilter.bExcludeSourceCard);
			}
		}
		else if (Expected->DefinitionId == TEXT("AshenDeathmark"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Ashen Deathmark is an On Play effect"), Effect.Trigger, ETCGEffectTrigger::OnPlay);
			TestEqual(TEXT("Ashen Deathmark selects, burns, then draws"), Effect.Steps.Num(), 3);
			if (Effect.Steps.Num() == 3)
			{
				const FTCGEffectStep& SelectStep = Effect.Steps[0];
				const FTCGEffectStep& BurnStep = Effect.Steps[1];
				const FTCGEffectStep& DrawStep = Effect.Steps[2];
				TestEqual(TEXT("Ashen Deathmark declares a Unit target"), SelectStep.StepType, ETCGEffectStepType::SelectTarget);
				TestEqual(TEXT("Ashen Deathmark declares its target during activation"), SelectStep.Timing, ETCGEffectStepTiming::ActivationTarget);
				TestEqual(TEXT("Ashen Deathmark can target either field"), SelectStep.TargetMode, ETCGEffectTargetMode::AnyPlayer);
				TestEqual(TEXT("Ashen Deathmark's filter covers either field"), SelectStep.TargetFilter.OwnerMode, ETCGEffectTargetMode::AnyPlayer);
				TestFalse(TEXT("Ashen Deathmark does not exclude its own card"), SelectStep.TargetFilter.bExcludeSourceCard);
				TestFalse(TEXT("Ashen Deathmark may target itself"), SelectStep.TargetFilter.bExcludeSourceUnit);
				TestEqual(TEXT("Ashen Deathmark applies Burn"), BurnStep.StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Ashen Deathmark burns its declared target"), BurnStep.SelectedTargetStepIndex, 0);
				TestEqual(TEXT("Ashen Deathmark Burn lasts two turns"), BurnStep.Value, 2);
				TestEqual(TEXT("Ashen Deathmark draws after applying Burn"), DrawStep.StepType, ETCGEffectStepType::DrawCards);
				TestEqual(TEXT("Ashen Deathmark draws for its controller"), DrawStep.TargetMode, ETCGEffectTargetMode::Controller);
				TestEqual(TEXT("Ashen Deathmark draws one card"), DrawStep.Value, 1);
			}
		}
		else if (Expected->DefinitionId == TEXT("EmberdartDuelist"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Emberdart is an On Play effect"), Effect.Trigger, ETCGEffectTrigger::OnPlay);
			TestEqual(TEXT("Emberdart selects, damages, and burns"), Effect.Steps.Num(), 3);
			if (Effect.Steps.Num() == 3)
			{
				TestEqual(TEXT("Emberdart selects an enemy Unit"), Effect.Steps[0].TargetMode, ETCGEffectTargetMode::Opponent);
				TestEqual(TEXT("Emberdart deals one damage"), Effect.Steps[1].StepType, ETCGEffectStepType::DealDamage);
				TestEqual(TEXT("Emberdart's damage is one"), Effect.Steps[1].Value, 1);
				TestEqual(TEXT("Emberdart applies Burn to the same target"), Effect.Steps[2].StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Emberdart Burn reuses its declared target"), Effect.Steps[2].SelectedTargetStepIndex, 0);
				TestEqual(TEXT("Emberdart Burn lasts two turns"), Effect.Steps[2].Value, 2);
			}
		}
		else if (Expected->DefinitionId == TEXT("CinderwakeSalvager"))
		{
			const FTCGCardEffectRef& OnPlayEffect = Definition->Effects[0];
			const FTCGCardEffectRef& OnDeathEffect = Definition->Effects[1];
			TestEqual(TEXT("Cinderwake Salvager has an On Play effect"),
				OnPlayEffect.Trigger, ETCGEffectTrigger::OnPlay);
			TestTrue(TEXT("Cinderwake Salvager's On Play effect is optional"),
				OnPlayEffect.bOptional);
			TestEqual(TEXT("Cinderwake Salvager discards, selects after the discard, and returns"),
				OnPlayEffect.Steps.Num(), 3);
			if (OnPlayEffect.Steps.Num() == 3)
			{
				const FTCGEffectStep& DiscardStep = OnPlayEffect.Steps[0];
				const FTCGEffectStep& SelectStep = OnPlayEffect.Steps[1];
				const FTCGEffectStep& ReturnStep = OnPlayEffect.Steps[2];
				TestEqual(TEXT("Cinderwake Salvager discards one card first"),
					DiscardStep.StepType, ETCGEffectStepType::DiscardCards);
				TestEqual(TEXT("Cinderwake Salvager discards exactly one card"),
					DiscardStep.Value, 1);
				TestEqual(TEXT("Cinderwake Salvager selects the return card during resolution"),
					SelectStep.Timing, ETCGEffectStepTiming::Resolution);
				TestTrue(TEXT("Cinderwake Salvager defers graveyard availability until after discard"),
					SelectStep.bDeferTargetAvailabilityUntilResolution);
				TestTrue(TEXT("Cinderwake Salvager's graveyard choice depends on its discard"),
					SelectStep.bRequiresPreviousStepSuccess);
				TestEqual(TEXT("Cinderwake Salvager selects from its controller's graveyard"),
					SelectStep.TargetFilter.RequiredLocation, ETCGCardLocation::Graveyard);
				TestEqual(TEXT("Cinderwake Salvager returns the selected graveyard card"),
					ReturnStep.StepType, ETCGEffectStepType::MoveSelectedTargetsToHand);
				TestEqual(TEXT("Cinderwake Salvager binds its return to the deferred selection"),
					ReturnStep.SelectedTargetStepIndex, 1);
				TestTrue(TEXT("Cinderwake Salvager only returns after a successful selection"),
					ReturnStep.bRequiresPreviousStepSuccess);
			}

			TestEqual(TEXT("Cinderwake Salvager has an On Death effect"),
				OnDeathEffect.Trigger, ETCGEffectTrigger::OnDestroyed);
			TestEqual(TEXT("Cinderwake Salvager Burns, then conditionally gains Aether"),
				OnDeathEffect.Steps.Num(), 3);
			if (OnDeathEffect.Steps.Num() == 3)
			{
				TestEqual(TEXT("Cinderwake Salvager may Burn a Unit on either field"),
					OnDeathEffect.Steps[0].TargetMode, ETCGEffectTargetMode::AnyPlayer);
				TestEqual(TEXT("Cinderwake Salvager applies Burn"),
					OnDeathEffect.Steps[1].StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Cinderwake Salvager gains current Aether"),
					OnDeathEffect.Steps[2].StepType, ETCGEffectStepType::GainAether);
				TestEqual(TEXT("Cinderwake Salvager gains exactly one Aether"),
					OnDeathEffect.Steps[2].Value, 1);
				TestTrue(TEXT("Cinderwake Salvager gains Aether only when Burn succeeds"),
					OnDeathEffect.Steps[2].bRequiresPreviousStepSuccess);
			}
		}
		else if (Expected->DefinitionId == TEXT("GalecallArchivist"))
		{
			const FTCGCardEffectRef& EnemyPlayWatcher = Definition->Effects[0];
			const FTCGCardEffectRef& BurnMastery = Definition->Effects[1];
			TestTrue(TEXT("Galecall's enemy-play watcher is displayed as a passive"), EnemyPlayWatcher.bDisplayAsPassive);
			TestTrue(TEXT("Galecall's Burn modifier is displayed as a passive"), BurnMastery.bDisplayAsPassive);
			TestEqual(TEXT("Galecall watches enemy Units being played"),
				EnemyPlayWatcher.Trigger, ETCGEffectTrigger::OnOpponentUnitPlayed);
			TestEqual(TEXT("Galecall's enemy-play watcher Burns the played Unit and heals itself"),
				EnemyPlayWatcher.Steps.Num(), 2);
			if (EnemyPlayWatcher.Steps.Num() == 2)
			{
				TestEqual(TEXT("Galecall Burns the newly played enemy"),
					EnemyPlayWatcher.Steps[0].StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Galecall binds Burn to the trigger target"),
					EnemyPlayWatcher.Steps[0].TargetMode, ETCGEffectTargetMode::TriggerTarget);
				TestEqual(TEXT("Galecall Burn lasts two turns"), EnemyPlayWatcher.Steps[0].Value, 2);
				TestEqual(TEXT("Galecall Heals itself"), EnemyPlayWatcher.Steps[1].StepType, ETCGEffectStepType::HealDefense);
				TestEqual(TEXT("Galecall's heal targets its source Unit"), EnemyPlayWatcher.Steps[1].TargetMode, ETCGEffectTargetMode::SourceCard);
				TestEqual(TEXT("Galecall heals one DEF"), EnemyPlayWatcher.Steps[1].Value, 1);
			}
			TestEqual(TEXT("Galecall Burn mastery is a passive marker"), BurnMastery.Trigger, ETCGEffectTrigger::None);
			TestEqual(TEXT("Galecall Burn mastery has one step"), BurnMastery.Steps.Num(), 1);
			if (BurnMastery.Steps.Num() == 1)
			{
				TestEqual(TEXT("Galecall changes Burn to two damage"), BurnMastery.Steps[0].StepType, ETCGEffectStepType::BurnDealsTwoDamage);
				TestEqual(TEXT("Galecall's authored Burn damage is two"), BurnMastery.Steps[0].Value, 2);
			}
		}
		else if (Expected->DefinitionId == TEXT("ScorchmendShaman"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Scorchmend is one four-step combined effect"), Effect.Steps.Num(), 4);
			if (Effect.Steps.Num() == 4)
			{
				TestEqual(TEXT("Scorchmend declares the enemy target first"), Effect.Steps[0].TargetMode, ETCGEffectTargetMode::Opponent);
				TestEqual(TEXT("Scorchmend declares the allied target second"), Effect.Steps[1].TargetMode, ETCGEffectTargetMode::Controller);
				TestEqual(TEXT("Scorchmend applies Burn in the combined effect"), Effect.Steps[2].StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Scorchmend heals in the same combined effect"), Effect.Steps[3].StepType, ETCGEffectStepType::HealDefense);
			}
			TestFalse(TEXT("Scorchmend has no Then divider"),
				Effect.Steps.ContainsByPredicate([](const FTCGEffectStep& Step)
				{
					return Step.StepType == ETCGEffectStepType::Then;
				}));
		}
		else if (Expected->DefinitionId == TEXT("EmberguardInterceptor"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Emberguard reacts when an allied Fire Unit is attacked"),
				Effect.Trigger, ETCGEffectTrigger::OnAlliedFireUnitAttacked);
			TestTrue(TEXT("Emberguard's reaction is optional"), Effect.bOptional);
			TestTrue(TEXT("Emberguard is sourced from its controller's hand"), Effect.bUseSourceFilter);
			TestEqual(TEXT("Emberguard's source filter is Hand"),
				Effect.SourceFilter.RequiredLocation, ETCGCardLocation::Hand);
			TestEqual(TEXT("Emberguard has affordability, discard, negate, and Burn steps"),
				Effect.Steps.Num(), 4);
			if (Effect.Steps.Num() == 4)
			{
				TestEqual(TEXT("Emberguard declares its Aether requirement"),
					Effect.Steps[0].StepType, ETCGEffectStepType::SpendAether);
				TestEqual(TEXT("Emberguard checks Aether before target and cost stages"),
					Effect.Steps[0].Timing, ETCGEffectStepTiming::ActivationRequirement);
				TestEqual(TEXT("Emberguard costs one Aether"), Effect.Steps[0].Value, 1);
				TestEqual(TEXT("Emberguard discards itself as its activation cost"),
					Effect.Steps[1].StepType, ETCGEffectStepType::DiscardSource);
				TestEqual(TEXT("Emberguard's discard is an activation cost"),
					Effect.Steps[1].Timing, ETCGEffectStepTiming::ActivationCost);
				TestEqual(TEXT("Emberguard negates the active attack"),
					Effect.Steps[2].StepType, ETCGEffectStepType::NegateAttack);
				TestEqual(TEXT("Emberguard Burns the attacker"),
					Effect.Steps[3].StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Emberguard's Burn targets the attacker"),
					Effect.Steps[3].TargetMode, ETCGEffectTargetMode::TriggerTarget);
			}
		}
		else if (Expected->DefinitionId == TEXT("BlazeboundBastion"))
		{
			const FTCGCardEffectRef& DefensePassive = Definition->Effects[0];
			const FTCGCardEffectRef& TauntPassive = Definition->Effects[1];
			TestEqual(TEXT("Blazebound's DEF scaling is a passive marker"),
				DefensePassive.Trigger, ETCGEffectTrigger::None);
			TestEqual(TEXT("Blazebound carries one DEF-per-Burning marker"),
				DefensePassive.Steps.Num(), 1);
			if (DefensePassive.Steps.Num() == 1)
			{
				TestEqual(TEXT("Blazebound gains DEF per Burning Unit"),
					DefensePassive.Steps[0].StepType, ETCGEffectStepType::DefensePerBurningUnit);
				TestEqual(TEXT("Blazebound gains one DEF per Burning Unit"),
					DefensePassive.Steps[0].Value, 1);
			}
			TestEqual(TEXT("Blazebound has one Taunt marker"), TauntPassive.Steps.Num(), 1);
			if (TauntPassive.Steps.Num() == 1)
			{
				TestEqual(TEXT("Blazebound also carries Taunt"),
					TauntPassive.Steps[0].StepType, ETCGEffectStepType::Taunt);
			}
		}
		else if (Expected->DefinitionId == TEXT("PyrebornResponder"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Pyreborn triggers after a Unit is destroyed by Burn"),
				Effect.Trigger, ETCGEffectTrigger::OnAnyUnitDestroyedByBurn);
			TestTrue(TEXT("Pyreborn's free play is optional"), Effect.bOptional);
			TestEqual(TEXT("Pyreborn triggers from hand"),
				Effect.SourceFilter.RequiredLocation, ETCGCardLocation::Hand);
			TestEqual(TEXT("Pyreborn has a free-play opening and optional Burn continuation"),
				Effect.Steps.Num(), 4);
			if (Effect.Steps.Num() == 4)
			{
				TestEqual(TEXT("Pyreborn plays itself into an empty zone"),
					Effect.Steps[0].StepType, ETCGEffectStepType::PlaySourceToEmptyZone);
				TestEqual(TEXT("Pyreborn's controller chooses its empty lane"),
					Effect.Steps[0].SelectionMode, ETCGEffectSelectionMode::PlayerChoice);
				TestEqual(TEXT("Pyreborn's Burn is an independent optional continuation"),
					Effect.Steps[1].StepType, ETCGEffectStepType::AndAlso);
				TestEqual(TEXT("Pyreborn targets an enemy after it enters play"),
					Effect.Steps[2].StepType, ETCGEffectStepType::SelectTarget);
				TestEqual(TEXT("Pyreborn's branch target is selected during resolution"),
					Effect.Steps[2].Timing, ETCGEffectStepTiming::Resolution);
				TestEqual(TEXT("Pyreborn targets the opponent's board"),
					Effect.Steps[2].TargetFilter.OwnerMode, ETCGEffectTargetMode::Opponent);
				TestEqual(TEXT("Pyreborn applies Burn to the selected enemy"),
					Effect.Steps[3].StepType, ETCGEffectStepType::ApplyBurn);
				TestEqual(TEXT("Pyreborn's Burn uses its branch target"),
					Effect.Steps[3].SelectedTargetStepIndex, 2);
				TestEqual(TEXT("Pyreborn applies the default two-turn Burn"),
					Effect.Steps[3].Value, 2);
				TestEqual(TEXT("Pyreborn applies the default one-damage Burn"),
					Effect.Steps[3].BurnDamagePerTick, 1);
			}
		}
		else if (Expected->DefinitionId == TEXT("WildfireJuggernaut"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Wildfire's reduction is a passive marker"),
				Effect.Trigger, ETCGEffectTrigger::None);
			TestEqual(TEXT("Wildfire has one cost-reduction marker"), Effect.Steps.Num(), 1);
			if (Effect.Steps.Num() == 1)
			{
				TestEqual(TEXT("Wildfire reduces its cost per Burning enemy"),
					Effect.Steps[0].StepType, ETCGEffectStepType::CostReducedPerBurningEnemyUnit);
				TestEqual(TEXT("Wildfire reduces Cost by one per Burning enemy"),
					Effect.Steps[0].Value, 1);
			}
		}
		else if (Expected->DefinitionId == TEXT("EmbercrestChanneler"))
		{
			const FTCGCardEffectRef& Effect = Definition->Effects[0];
			TestEqual(TEXT("Embercrest's Aether gain triggers On Play"),
				Effect.Trigger, ETCGEffectTrigger::OnPlay);
			TestEqual(TEXT("Embercrest has one Aether-gain step"), Effect.Steps.Num(), 1);
			if (Effect.Steps.Num() == 1)
			{
				TestEqual(TEXT("Embercrest gains Aether"),
					Effect.Steps[0].StepType, ETCGEffectStepType::GainAether);
				TestEqual(TEXT("Embercrest scales from Burning enemy Units"),
					Effect.Steps[0].ValueMode, ETCGEffectValueMode::BurningEnemyUnits);
				TestEqual(TEXT("Embercrest gains one per matching Unit"), Effect.Steps[0].Value, 1);
			}
		}
	}

	TestEqual(TEXT("Every required DefinitionId was found exactly once"),
		SeenDefinitionIds.Num(),
		GetExpectedCards().Num());
	for (const FExpectedCard& Expected : GetExpectedCards())
	{
		TestTrue(
			*FString::Printf(TEXT("Catalog contains %s"), *Expected.DefinitionId.ToString()),
			SeenDefinitionIds.Contains(Expected.DefinitionId));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTideglassCourierDefinitionTest,
	"TCG.Catalog.TideglassCourier.ExactDefinition",
	TCGTenCardCatalogTests::TestFlags)

bool FTCGTideglassCourierDefinitionTest::RunTest(const FString& Parameters)
{
	using namespace TCGTenCardCatalogTests;
	(void)Parameters;

	TArray<FAssetData> Assets;
	GetCardDefinitionAssets(Assets);
	const UTCG_CardDefinition* TideglassCourier = nullptr;
	for (const FAssetData& Asset : Assets)
	{
		const UTCG_CardDefinition* Definition = Cast<UTCG_CardDefinition>(Asset.GetAsset());
		if (Definition && Definition->CardDefinitionId == TEXT("TideglassCourier"))
		{
			TideglassCourier = Definition;
			break;
		}
	}

	TestNotNull(TEXT("Tideglass Courier definition exists"), TideglassCourier);
	if (!TideglassCourier)
	{
		return false;
	}

	TestEqual(TEXT("Tideglass Courier has the exact display name"),
		TideglassCourier->DisplayName.ToString(), FString(TEXT("Tideglass Courier")));
	TestEqual(TEXT("Tideglass Courier is Fire"),
		TideglassCourier->Element, ETCGCardElement::Fire);
	TestEqual(TEXT("Tideglass Courier costs 4"), TideglassCourier->Cost, 4);
	TestEqual(TEXT("Tideglass Courier has 6 ATK"), TideglassCourier->BaseAttack, 6);
	TestEqual(TEXT("Tideglass Courier has 6 DEF"), TideglassCourier->BaseDefense, 6);
	TestEqual(TEXT("Tideglass Courier uses the Dreampool Rusalka artwork"),
		TideglassCourier->CardArt.ToSoftObjectPath().GetAssetName(),
		FString(TEXT("T_CardArt_Dreampool_Rusalka")));
	TestEqual(TEXT("Tideglass Courier has one printed effect"),
		TideglassCourier->Effects.Num(), 1);
	if (TideglassCourier->Effects.Num() != 1)
	{
		return false;
	}

	const FTCGCardEffectRef& Effect = TideglassCourier->Effects[0];
	TestEqual(TEXT("Tideglass Courier triggers On Play"),
		Effect.Trigger, ETCGEffectTrigger::OnPlay);
	TestEqual(TEXT("Tideglass Courier has one effect step"), Effect.Steps.Num(), 1);
	if (Effect.Steps.Num() != 1)
	{
		return false;
	}

	const FTCGEffectStep& DestroyStep = Effect.Steps[0];
	TestEqual(TEXT("Tideglass Courier destroys all Burning Units"),
		DestroyStep.StepType, ETCGEffectStepType::DestroyAllBurningUnits);
	TestEqual(TEXT("Tideglass Courier checks both fields"),
		DestroyStep.TargetMode, ETCGEffectTargetMode::AnyPlayer);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkCatalogAuthoredContractsTest,
	"TCG.Catalog.Dark.AuthoredContracts",
	TCGTenCardCatalogTests::TestFlags)

bool FTCGDarkCatalogAuthoredContractsTest::RunTest(const FString& Parameters)
{
	using namespace TCGTenCardCatalogTests;
	(void)Parameters;

	TArray<FAssetData> Assets;
	GetCardDefinitionAssets(Assets);
	TMap<FName, const UTCG_CardDefinition*> Definitions;
	for (const FAssetData& Asset : Assets)
	{
		if (const UTCG_CardDefinition* Definition = Cast<UTCG_CardDefinition>(Asset.GetAsset()))
		{
			Definitions.Add(Definition->CardDefinitionId, Definition);
		}
	}

	const UTCG_CardDefinition* Gravesift = Definitions.FindRef(TEXT("GravesiftAcolyte"));
	TestNotNull(TEXT("Gravesift Acolyte exists"), Gravesift);
	if (Gravesift && Gravesift->Effects.Num() == 1)
	{
		TestTrue(TEXT("Gravesift's return-and-discard effect is optional"),
			Gravesift->Effects[0].bOptional);
	}

	const UTCG_CardDefinition* Nullgate = Definitions.FindRef(TEXT("NullgateInitiate"));
	TestNotNull(TEXT("Nullgate Initiate exists"), Nullgate);
	if (Nullgate && Nullgate->Effects.Num() == 1
		&& Nullgate->Effects[0].Steps.Num() == 3)
	{
		const FTCGCardEffectRef& Effect = Nullgate->Effects[0];
		const FTCGEffectStep& SelectionStep = Effect.Steps[1];
		TestTrue(TEXT("Nullgate's On Play effect is optional"), Effect.bOptional);
		TestTrue(TEXT("Nullgate selects an exact Cost"),
			SelectionStep.TargetFilter.bRequireMinimumCost
			&& SelectionStep.TargetFilter.bRequireMaximumCost);
		TestEqual(TEXT("Nullgate selects Cost 1 cards"),
			SelectionStep.TargetFilter.MinimumCost, 1);
		TestEqual(TEXT("Nullgate's graveyard play is free"),
			Effect.Steps[2].StepType,
			ETCGEffectStepType::PlaySelectedTargetToEmptyZone);
	}

	const UTCG_CardDefinition* Ossuary = Definitions.FindRef(TEXT("OssuaryBulwark"));
	TestNotNull(TEXT("Ossuary Bulwark exists"), Ossuary);
	if (Ossuary && Ossuary->Effects.Num() == 2)
	{
		TestEqual(TEXT("Ossuary watches card discards"), Ossuary->Effects[0].Trigger,
			ETCGEffectTrigger::OnCardDiscardedByEffect);
		TestTrue(TEXT("Ossuary's DEF gain resolves as a passive"),
			Ossuary->Effects[0].bResolveImmediatelyAsPassive);
		TestEqual(TEXT("Ossuary permanently modifies DEF"),
			Ossuary->Effects[0].Steps[0].StepType, ETCGEffectStepType::ModifyDefense);
		TestEqual(TEXT("Ossuary also has TAUNT"),
			Ossuary->Effects[1].Steps[0].StepType, ETCGEffectStepType::Taunt);
	}

	const UTCG_CardDefinition* Cryptweave = Definitions.FindRef(TEXT("CryptweaveMedium"));
	TestNotNull(TEXT("Cryptweave Medium exists"), Cryptweave);
	if (Cryptweave && Cryptweave->Effects.Num() == 1
		&& Cryptweave->Effects[0].Steps.Num() == 2)
	{
		TestTrue(TEXT("Cryptweave's graveyard play is optional"),
			Cryptweave->Effects[0].bOptional);
		const FTCGEffectStep& PlayStep = Cryptweave->Effects[0].Steps[1];
		TestEqual(TEXT("Cryptweave uses the paid empty-or-occupied grave play"),
			PlayStep.StepType, ETCGEffectStepType::PlayGraveyardCardToZonePayAether);
		TestTrue(TEXT("Cryptweave accepts Cost 2 or lower"),
			PlayStep.TargetFilter.bRequireMaximumCost);
		TestEqual(TEXT("Cryptweave's Cost ceiling is 2"),
			PlayStep.TargetFilter.MaximumCost, 2);
		TestFalse(TEXT("Cryptweave accepts Unit and Support cards"),
			PlayStep.TargetFilter.bRequireCardKind);
		TestTrue(TEXT("Cryptweave waits until its discard has resolved"),
			PlayStep.bRequiresPreviousStepSuccess);
		TestFalse(TEXT("Cryptweave requires a pre-existing graveyard target"),
			PlayStep.bDeferTargetAvailabilityUntilResolution);
	}

	const UTCG_CardDefinition* Dreadcourt = Definitions.FindRef(TEXT("DreadcourtWarden"));
	TestNotNull(TEXT("Dreadcourt Warden exists"), Dreadcourt);
	if (Dreadcourt && Dreadcourt->Effects.Num() == 1
		&& Dreadcourt->Effects[0].Steps.Num() == 2)
	{
		const FTCGCardEffectRef& Effect = Dreadcourt->Effects[0];
		TestTrue(TEXT("Dreadcourt's discard response is optional"), Effect.bOptional);
		TestEqual(TEXT("Dreadcourt discards only after acceptance"),
			Effect.Steps[0].Timing, ETCGEffectStepTiming::ActivationCost);
		TestEqual(TEXT("Dreadcourt applies a permanent ATK reduction"),
			Effect.Steps[1].StepType, ETCGEffectStepType::ModifyAttack);
	}

	const UTCG_CardDefinition* Deathbound = Definitions.FindRef(TEXT("DeathboundRevenant"));
	TestNotNull(TEXT("Deathbound Revenant exists"), Deathbound);
	if (Deathbound && Deathbound->Effects.Num() == 1
		&& Deathbound->Effects[0].Steps.Num() == 2)
	{
		const FTCGCardEffectRef& Effect = Deathbound->Effects[0];
		TestEqual(TEXT("Deathbound watches allied destruction"),
			Effect.Trigger, ETCGEffectTrigger::OnYourUnitDestroyed);
		TestTrue(TEXT("Deathbound cannot witness its own destruction"),
			Effect.TriggerFilter.bExcludeSourceCard);
		TestTrue(TEXT("Deathbound only witnesses an allied Unit"),
			Effect.TriggerFilter.bRequireCardKind);
		TestEqual(TEXT("Deathbound's witness kind is Unit"),
			Effect.TriggerFilter.RequiredCardKind, ETCGCardKind::Unit);
		TestEqual(TEXT("Deathbound tests the pre-move destroyed Unit"),
			Effect.TriggerFilter.RequiredLocation, ETCGCardLocation::None);
		TestTrue(TEXT("Deathbound's return is optional"), Effect.bOptional);
		TestEqual(TEXT("Deathbound discards before returning"),
			Effect.Steps[0].Timing, ETCGEffectStepTiming::ActivationCost);
		TestEqual(TEXT("Deathbound pays its normal Aether cost from the graveyard"),
			Effect.Steps[1].StepType,
			ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether);
	}

	const UTCG_CardDefinition* Sovereign = Definitions.FindRef(TEXT("NecropolisSovereign"));
	TestNotNull(TEXT("Necropolis Sovereign exists"), Sovereign);
	if (Sovereign && Sovereign->Effects.Num() == 2)
	{
		TestEqual(TEXT("Necropolis Sovereign draws two On Play"),
			Sovereign->Effects[0].Steps[0].Value, 2);
		TestEqual(TEXT("Necropolis Sovereign declares three graveyard cards On Death"),
			Sovereign->Effects[1].Steps[0].Value, 3);
		TestEqual(TEXT("Necropolis Sovereign bottoms the selected cards"),
			Sovereign->Effects[1].Steps[1].StepType,
			ETCGEffectStepType::MoveSelectedTargetsToBottomDeck);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStandardMatchAwaitsSavedDeckTest,
	"TCG.Decks.Standard.AwaitsSavedDeck",
	TCGTenCardCatalogTests::TestFlags)

bool FTCGStandardMatchAwaitsSavedDeckTest::RunTest(const FString& Parameters)
{
	using namespace TCGTenCardCatalogTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGDeckRecipeEntry& Player0Main = GameState->Player0DeckRecipe.AddDefaulted_GetRef();
	Player0Main.CardDefinitionId = TEXT("GloamquillFamiliar");
	FTCGDeckRecipeEntry& Player1Main = GameState->Player1DeckRecipe.AddDefaulted_GetRef();
	Player1Main.CardDefinitionId = TEXT("CinderwakeMartyr");
	FTCGDeckRecipeEntry& Player0Extra = GameState->Player0ExtraDeckRecipe.AddDefaulted_GetRef();
	Player0Extra.CardDefinitionId = TEXT("NecropolisSovereign");
	FTCGDeckRecipeEntry& Player1Extra = GameState->Player1ExtraDeckRecipe.AddDefaulted_GetRef();
	Player1Extra.CardDefinitionId = TEXT("TideglassCourier");
	GameState->bUseFixedThreeCardFireTestSetup = true;
	GameState->bUseSharedWaterPrototypeDecks = true;
	GameState->Player0DeckElement = ETCGCardElement::Water;
	GameState->Player1DeckElement = ETCGCardElement::Earth;
	GameState->InitialHandSize = 99;
	GameState->CardsDrawnPerPlayerAtRoundStart = 99;
	GameState->OpeningDrawPhasePresentationSeconds = 99.0f;

	GameState->ConfigureStandardFireMatch();

	TestTrue(TEXT("Player 0 Main Deck waits for a saved deck"),
		GameState->Player0DeckRecipe.IsEmpty());
	TestTrue(TEXT("Player 1 Main Deck waits for a saved deck"),
		GameState->Player1DeckRecipe.IsEmpty());
	TestTrue(TEXT("Player 0 Extra Deck waits for a saved deck"),
		GameState->Player0ExtraDeckRecipe.IsEmpty());
	TestTrue(TEXT("Player 1 Extra Deck waits for a saved deck"),
		GameState->Player1ExtraDeckRecipe.IsEmpty());
	TestFalse(TEXT("Standard setup disables the fixed three-card test package"),
		GameState->bUseFixedThreeCardFireTestSetup);
	TestFalse(TEXT("Standard setup disables the shared Water prototype decks"),
		GameState->bUseSharedWaterPrototypeDecks);
	TestEqual(TEXT("Standard setup preserves Player 0's ordinary Dark element"),
		GameState->Player0DeckElement, ETCGCardElement::Dark);
	TestEqual(TEXT("Standard setup preserves Player 1's ordinary Fire element"),
		GameState->Player1DeckElement, ETCGCardElement::Fire);
	TestEqual(TEXT("Standard setup enforces the four-card opening hand"),
		GameState->InitialHandSize, 4);
	TestEqual(TEXT("Standard setup preserves one round-start draw"),
		GameState->CardsDrawnPerPlayerAtRoundStart, 1);
	TestEqual(TEXT("Standard setup preserves the opening presentation timing"),
		GameState->OpeningDrawPhasePresentationSeconds, 1.15f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
