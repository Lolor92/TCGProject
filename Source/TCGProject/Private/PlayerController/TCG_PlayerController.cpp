#include "PlayerController/TCG_PlayerController.h"

#include "Board/TCG_BoardLayoutActor.h"
#include "Board/TCG_CardZoneActor.h"

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "Components/InputComponent.h"
#include "Deck/TCG_DeckSaveGame.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameMode/TCG_GameMode.h"
#include "GameState/TCG_GameState.h"
#include "GameState/TCG_PresentationConstants.h"
#include "InputCoreTypes.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Pawn/TCG_BoardCameraPawn.h"
#include "PlayerState/TCG_PlayerState.h"
#include "TimerManager.h"
#include "UI/TCGActivityLogWidgetBase.h"
#include "UI/TCGCardWidgetBase.h"
#include "UI/TCGDeckBuilderWidget.h"
#include "UI/TCGFrontEndWidget.h"
#include "UI/TCGMatchHUDWidgetBase.h"
#include "UnrealClient.h"
#include "Visual/TCG_CardVisualActor.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
	constexpr int32 MaxCardMovementStartRetryCount = 90;
	constexpr double MaxCardMovementStartRetrySeconds = 1.25;
	// Travel proxies are screen-space widgets. Keep their anchors aligned with
	// the resting card faces instead of the much larger world-space card bodies.
	const FVector2D BoardCardTravelCanvasSize(150.0f, 215.0f);
	const FVector2D PileCardTravelCanvasSize(122.0f, 175.0f);
	const FName RuntimeBurnTickEffectId(TEXT("Runtime_BurnTick"));
	const FName RuntimeDeathmarkEffectId(TEXT("Runtime_GrantedBurnAdjacentAlliesOnDeath"));

	bool ValidateSavedDeckAgainstLocalCatalog(
		ATCG_GameState* GameState,
		const UTCG_DeckSaveGame& SavedDeck,
		FString& OutFailureReason)
	{
		if (!GameState)
		{
			OutFailureReason = TEXT("The card catalog is not available yet.");
			return false;
		}
		if (GameState->DebugCardDefinitions.IsEmpty())
		{
			GameState->LoadCardDefinitionsFromDataFolder();
		}

		TMap<FName, const UTCG_CardDefinition*> DefinitionsById;
		for (const UTCG_CardDefinition* Definition : GameState->DebugCardDefinitions)
		{
			if (Definition && !Definition->CardDefinitionId.IsNone())
			{
				DefinitionsById.Add(Definition->CardDefinitionId, Definition);
			}
		}

		for (const FName CardId : SavedDeck.MainDeckCardIds)
		{
			const UTCG_CardDefinition* const* FoundDefinition = DefinitionsById.Find(CardId);
			if (!FoundDefinition || !*FoundDefinition)
			{
				OutFailureReason = FString::Printf(
					TEXT("Main Deck references an unknown card: %s."),
					*CardId.ToString());
				return false;
			}
			if ((*FoundDefinition)->Cost >= 4)
			{
				OutFailureReason = FString::Printf(
					TEXT("%s is Cost %d and can only be placed in the Extra Deck."),
					*(*FoundDefinition)->DisplayName.ToString(),
					(*FoundDefinition)->Cost);
				return false;
			}
		}

		for (const FName CardId : SavedDeck.ExtraDeckCardIds)
		{
			if (!DefinitionsById.Contains(CardId))
			{
				OutFailureReason = FString::Printf(
					TEXT("Extra Deck references an unknown card: %s."),
					*CardId.ToString());
				return false;
			}
		}

		OutFailureReason.Reset();
		return true;
	}

	UTexture2D* LoadTCGCardArtworkCached(const TSoftObjectPtr<UTexture2D>& SoftArtwork)
	{
		if (SoftArtwork.IsNull())
		{
			return nullptr;
		}

		static TMap<FSoftObjectPath, TWeakObjectPtr<UTexture2D>> LoadedArtwork;
		static TSet<FSoftObjectPath> MissingArtwork;
		const FSoftObjectPath ArtworkPath = SoftArtwork.ToSoftObjectPath();

		if (const TWeakObjectPtr<UTexture2D>* CachedArtwork = LoadedArtwork.Find(ArtworkPath))
		{
			if (UTexture2D* Texture = CachedArtwork->Get())
			{
				return Texture;
			}
		}

		if (MissingArtwork.Contains(ArtworkPath))
		{
			return nullptr;
		}

		UTexture2D* Texture = SoftArtwork.LoadSynchronous();
		if (Texture)
		{
			LoadedArtwork.Add(ArtworkPath, Texture);
		}
		else
		{
			MissingArtwork.Add(ArtworkPath);
		}

		return Texture;
	}

	const TMap<FName, TSoftObjectPtr<UTexture2D>>& GetTCGPrototypeArtworkByDefinitionId()
	{
		static const TMap<FName, TSoftObjectPtr<UTexture2D>> ArtworkByDefinitionId = []
		{
			TMap<FName, TSoftObjectPtr<UTexture2D>> Artwork;
			Artwork.Add(TEXT("debugfiredecka"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Fire_Deck_A.T_CardArt_Debug_Fire_Deck_A"))));
			Artwork.Add(TEXT("debugfiredeckb"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Fire_Deck_B.T_CardArt_Debug_Fire_Deck_B"))));
			Artwork.Add(TEXT("debugearthdecka"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Earth_Deck_A.T_CardArt_Debug_Earth_Deck_A"))));
			Artwork.Add(TEXT("debugearthdeckb"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Earth_Deck_B.T_CardArt_Debug_Earth_Deck_B"))));
			Artwork.Add(TEXT("debugdarkdecka"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Dark_Deck_A.T_CardArt_Debug_Dark_Deck_A"))));
			Artwork.Add(TEXT("debugdarkdeckb"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Dark_Deck_B.T_CardArt_Debug_Dark_Deck_B"))));
			Artwork.Add(TEXT("debuglightdecka"), TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Light_Deck_A.T_CardArt_Debug_Light_Deck_A"))));

			const TSoftObjectPtr<UTexture2D> RusalkaArtwork(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Dreampool_Rusalka.T_CardArt_Dreampool_Rusalka")));
			// Normalization removes punctuation, so these cover the asset, display, and debug ID variants.
			Artwork.Add(TEXT("dreampoolrusalka"), RusalkaArtwork);
			Artwork.Add(TEXT("dadreampoolrusalka"), RusalkaArtwork);
			Artwork.Add(TEXT("debugwaterrusalka"), RusalkaArtwork);
			return Artwork;
		}();

		return ArtworkByDefinitionId;
	}

	const TMap<ETCGCardElement, TSoftObjectPtr<UTexture2D>>& GetTCGPrototypeArtworkByElement()
	{
		static const TMap<ETCGCardElement, TSoftObjectPtr<UTexture2D>> ArtworkByElement = []
		{
			TMap<ETCGCardElement, TSoftObjectPtr<UTexture2D>> Artwork;
			Artwork.Add(ETCGCardElement::Fire, TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Fire_Deck_A.T_CardArt_Debug_Fire_Deck_A"))));
			Artwork.Add(ETCGCardElement::Wind, TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Dark_Deck_B.T_CardArt_Debug_Dark_Deck_B"))));
			Artwork.Add(ETCGCardElement::Earth, TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Earth_Deck_A.T_CardArt_Debug_Earth_Deck_A"))));
			Artwork.Add(ETCGCardElement::Water, TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Dreampool_Rusalka.T_CardArt_Dreampool_Rusalka"))));
			Artwork.Add(ETCGCardElement::Light, TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Light_Deck_A.T_CardArt_Debug_Light_Deck_A"))));
			Artwork.Add(ETCGCardElement::Dark, TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Art/Cards/T_CardArt_Debug_Dark_Deck_A.T_CardArt_Debug_Dark_Deck_A"))));
			return Artwork;
		}();

		return ArtworkByElement;
	}

	UTexture2D* ResolveTCGCardArtwork(const FName CardDefinitionId, const ETCGCardElement Element)
	{
		FString NormalizedDefinitionId = CardDefinitionId.ToString();
		NormalizedDefinitionId.ToLowerInline();
		NormalizedDefinitionId.ReplaceInline(TEXT("_"), TEXT(""));
		NormalizedDefinitionId.ReplaceInline(TEXT("-"), TEXT(""));
		NormalizedDefinitionId.ReplaceInline(TEXT(" "), TEXT(""));

		if (const TSoftObjectPtr<UTexture2D>* DefinitionArtwork =
			GetTCGPrototypeArtworkByDefinitionId().Find(FName(*NormalizedDefinitionId)))
		{
			if (UTexture2D* Texture = LoadTCGCardArtworkCached(*DefinitionArtwork))
			{
				return Texture;
			}
		}

		if (const TSoftObjectPtr<UTexture2D>* ElementArtwork = GetTCGPrototypeArtworkByElement().Find(Element))
		{
			return LoadTCGCardArtworkCached(*ElementArtwork);
		}

		return nullptr;
	}

	void TCGScreenDebug(const UObject* WorldContextObject, const FString& Message, const FColor& Color = FColor::Yellow)
	{
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.0f, Color, Message);
		}

		UE_LOG(LogTemp, Warning, TEXT("%s"), *Message);
	}

	FString NormalizeTCGZoneText(FString Text)
	{
		Text.ToLowerInline();

		FString Normalized;
		Normalized.Reserve(Text.Len());
		for (const TCHAR Character : Text)
		{
			if (FChar::IsAlnum(Character))
			{
				Normalized.AppendChar(Character);
			}
		}

		return Normalized;
	}

	bool ParseTCGFieldZoneId(const FName ZoneId, int32& OutPlayerIndex, int32& OutFieldIndex)
	{
		FString PlayerPart;
		FString FieldPart;
		if (!ZoneId.ToString().Split(TEXT("_Field_"), &PlayerPart, &FieldPart))
		{
			return false;
		}

		PlayerPart.RemoveFromStart(TEXT("Player"));
		return LexTryParseString(OutPlayerIndex, *PlayerPart)
			&& LexTryParseString(OutFieldIndex, *FieldPart);
	}

	TArray<FString> BuildTCGZoneAliases(const FName ZoneId)
	{
		TArray<FString> Aliases;
		Aliases.Add(NormalizeTCGZoneText(ZoneId.ToString()));

		int32 PlayerIndex = INDEX_NONE;
		int32 FieldIndex = INDEX_NONE;
		if (!ParseTCGFieldZoneId(ZoneId, PlayerIndex, FieldIndex))
		{
			return Aliases;
		}

		const TArray<FString> RawAliases = {
			FString::Printf(TEXT("Player%d_Field_%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("Player%dField%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("Player%d Field %d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("Player%d_FieldZone_%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("Player%dFieldZone%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("Player%d_Zone_%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("Player%dZone%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("P%d_Field_%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("P%dField%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("P%d_Zone_%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("P%dZone%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("P%d_FieldZone_%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("P%dFieldZone%d"), PlayerIndex, FieldIndex),
			FString::Printf(TEXT("FieldZone%d"), FieldIndex),
			FString::Printf(TEXT("Field_%d"), FieldIndex),
			FString::Printf(TEXT("Field%d"), FieldIndex),
			FString::Printf(TEXT("Zone_%d"), FieldIndex),
			FString::Printf(TEXT("Zone%d"), FieldIndex),
			FString::Printf(TEXT("Slot_%d"), FieldIndex),
			FString::Printf(TEXT("Slot%d"), FieldIndex)
		};

		for (const FString& RawAlias : RawAliases)
		{
			Aliases.AddUnique(NormalizeTCGZoneText(RawAlias));
		}

		return Aliases;
	}

	bool DoesTextMatchTCGZone(const FString& CandidateText, const FName ZoneId)
	{
		const FString NormalizedCandidate = NormalizeTCGZoneText(CandidateText);
		if (NormalizedCandidate.IsEmpty())
		{
			return false;
		}

		for (const FString& Alias : BuildTCGZoneAliases(ZoneId))
		{
			if (!Alias.IsEmpty() && NormalizedCandidate.Contains(Alias))
			{
				return true;
			}
		}

		return false;
	}

	FString HumanizeTCGEffectIdentifier(FString Identifier);
	FText GetTCGTriggerDisplayText(ETCGEffectTrigger Trigger);
	FTCGOptionalEffectChoiceOptionData BuildTCGOptionalEffectOptionData(
		const ATCG_GameState& GameState,
		const FGuid& OptionId,
		const FGuid& SourceCardInstanceId,
		FName EffectId,
		ETCGEffectTrigger Trigger);

	ETCGCardTravelVisualStyle ResolveTCGCardTravelVisualStyle(
		const ETCGCardTravelStyle TravelStyle)
	{
		switch (TravelStyle)
		{
		case ETCGCardTravelStyle::Play:
			return ETCGCardTravelVisualStyle::PlayToField;
		case ETCGCardTravelStyle::Discard:
			return ETCGCardTravelVisualStyle::Discard;
		case ETCGCardTravelStyle::Destroyed:
			return ETCGCardTravelVisualStyle::Destroyed;
		case ETCGCardTravelStyle::Mill:
			return ETCGCardTravelVisualStyle::Mill;
		case ETCGCardTravelStyle::Banish:
			return ETCGCardTravelVisualStyle::Banish;
		case ETCGCardTravelStyle::Return:
			return ETCGCardTravelVisualStyle::ReturnToHand;
		case ETCGCardTravelStyle::Recover:
			return ETCGCardTravelVisualStyle::Recover;
		case ETCGCardTravelStyle::Revive:
			return ETCGCardTravelVisualStyle::Revive;
		case ETCGCardTravelStyle::Attach:
			return ETCGCardTravelVisualStyle::Attach;
		default:
			return ETCGCardTravelVisualStyle::Generic;
		}
	}
}

void ATCG_PlayerController::BeginPlay()
{
	Super::BeginPlay();

	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;

	CreateMatchHUD();
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (ActivityLogWidget)
	{
		ActivityLogWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	CreateFrontEnd();
	ApplyFixedBoardCamera();

	if (bUseDebugHUDData)
	{
		PushDebugHUDData();
	}
	else
	{
		RefreshMatchHUDFromGameState();
	}

#if !UE_BUILD_SHIPPING
	// Deterministic native-UI capture hook used for visual regression checks.
	// It is inert in ordinary play and omitted from Shipping builds.
	const bool bOpenDeckBuilderForCapture = FParse::Param(
		FCommandLine::Get(),
		TEXT("TCGOpenDeckBuilder"));
	const bool bAutoPlaySavedDeckForCapture = FParse::Param(
		FCommandLine::Get(),
		TEXT("TCGAutoPlaySavedDeck"));
	if (bOpenDeckBuilderForCapture)
	{
		ShowDeckBuilder();
	}
	if (bAutoPlaySavedDeckForCapture && GetWorld())
	{
		FTimerHandle AutoPlayTimerHandle;
		GetWorldTimerManager().SetTimer(
			AutoPlayTimerHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				HandleFrontEndPlayRequested();
			}),
			1.0f,
			false);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("TCGCaptureUI")) && GetWorld())
	{
		FTimerHandle ScreenshotTimerHandle;
		GetWorldTimerManager().SetTimer(
			ScreenshotTimerHandle,
			FTimerDelegate::CreateWeakLambda(
				this,
				[this, bOpenDeckBuilderForCapture, bAutoPlaySavedDeckForCapture]()
				{
					const FString ScreenshotName = bAutoPlaySavedDeckForCapture
						? TEXT("TCG_Mulligan_QA.png")
						: (bOpenDeckBuilderForCapture
							? TEXT("TCG_DeckBuilder_QA.png")
							: TEXT("TCG_FrontEnd_QA.png"));
					FScreenshotRequest::RequestScreenshot(
						FPaths::Combine(FPaths::ScreenShotDir(), ScreenshotName),
						true,
						false);

					FTimerHandle ExitTimerHandle;
					GetWorldTimerManager().SetTimer(
						ExitTimerHandle,
						FTimerDelegate::CreateLambda([]()
						{
							FPlatformMisc::RequestExit(false);
						}),
						1.0f,
						false);
				}),
			bAutoPlaySavedDeckForCapture ? 4.0f : 2.0f,
			false);
	}
#endif
}

void ATCG_PlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// UTCGCardWidgetBase owns drag placement. Field-zone actors also forward
	// left clicks so a selected hand card can be placed without dragging.
	// Enter is a resilient accessibility path for every already-valid modal
	// choice, including keeping an opening hand with zero selected cards.
	if (InputComponent)
	{
		InputComponent->BindKey(
			EKeys::Enter,
			IE_Pressed,
			this,
			&ATCG_PlayerController::HandleHUDChoiceConfirmed);
	}
}

void ATCG_PlayerController::PlayerTick(const float DeltaTime)
{
Super::PlayerTick(DeltaTime);

	if (bFrontEndAwaitingCatalog
		&& IsLocalPlayerController()
		&& FrontEndWidget
		&& FrontEndWidget->GetVisibility() != ESlateVisibility::Collapsed
		&& GetWorld()
		&& GetWorld()->GetGameState<ATCG_GameState>())
	{
		RefreshFrontEndSavedDeckStatus();
	}

	if (HasAuthority())
	{
		PollServerPendingPlayerChoice();
		PollServerManualActivationOptions();
	}

	if (!PendingDrawPresentations.IsEmpty())
	{
		TryDispatchPendingDrawPresentations();
	}
	if (!PendingCardPresentations.IsEmpty())
	{
		// Draw geometry, HUD construction, and replicated zone actors can become
		// available a frame after the reliable movement RPC. Keep the FIFO entry in
		// place and retry instead of dropping its authoritative motion cue.
		TryStartNextCardPresentation();
	}
	if (bWardBreakPresentationPending)
	{
		TryDispatchPendingWardBreakPresentation();
	}
	if (!DeferredBattlePresentationCommands.IsEmpty())
	{
		TryContinueDeferredBattlePresentation();
	}
	if (bPlayerChoicePresentationDeferred)
	{
		TryPresentDeferredPlayerChoice();
	}

if (bIsDraggingHandCard)
{
#if PLATFORM_WINDOWS
const bool bLeftMouseDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
#else
const bool bLeftMouseDown = IsInputKeyDown(EKeys::LeftMouseButton);
#endif

if (!bLeftMouseDown)
{
EndHandCardDrag();
return;
}
}

DrawHandCardDragPreview();
}

void ATCG_PlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	CreateMatchHUD();
	ApplyFixedBoardCamera();

	if (!bUseDebugHUDData)
	{
		RefreshMatchHUDFromGameState();
	}
}

void ATCG_PlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	CreateMatchHUD();
	ApplyFixedBoardCamera();
	RefreshFrontEndSavedDeckStatus();

	if (!bUseDebugHUDData)
	{
		RefreshMatchHUDFromGameState();
	}
}

void ATCG_PlayerController::ClientSetAssignedPlayerIndex_Implementation(const int32 NewPlayerIndex)
{
	AssignedLocalPlayerIndex = NewPlayerIndex;
	LocalPlayerIndex = NewPlayerIndex;

	CreateMatchHUD();
	ApplyFixedBoardCamera();
	RefreshFrontEndSavedDeckStatus();

	if (!bUseDebugHUDData)
	{
		RefreshMatchHUDFromGameState();
	}
}

void ATCG_PlayerController::ClientEnterMatchFromSavedDeck_Implementation()
{
	EnterLiveMatchUI();
}

void ATCG_PlayerController::ClientRejectSavedDeckStart_Implementation(const FString& FailureReason)
{
	ShowFrontEnd(FText::FromString(FailureReason), true);
}

void ATCG_PlayerController::ClientPlayBattlePresentation_Implementation(
	const FTCGBattlePresentationEvent& Event)
{
	if (!IsLocalPlayerController() || !MatchHUDWidget || !GetWorld())
	{
		return;
	}
	if (bCardPresentationActive
		|| !PendingCardPresentations.IsEmpty()
		|| bLocalBattleMotionHoldActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation()))
	{
		FTCGDeferredBattlePresentationCommand& Command = DeferredBattlePresentationCommands.AddDefaulted_GetRef();
		Command.Kind = ETCGDeferredBattlePresentationKind::Start;
		Command.BattleEvent = Event;
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	const FTCGCardInstance* AttackerCard = TCGGameState
		? TCGGameState->FindCardInstance(Event.AttackerCardInstanceId)
		: nullptr;
	const FTCGCardInstance* DefenderCard = TCGGameState
		? TCGGameState->FindCardInstance(Event.DefenderCardInstanceId)
		: nullptr;
	if (!TCGGameState || !AttackerCard || !DefenderCard)
	{
		return;
	}

	if (!bBattlePhaseStripFadedOut)
	{
		bBattlePresentationActive = true;
		bBattlePhaseStripFadeOutPending = true;
		PendingBattleAfterPhaseStripFadeEvent = Event;
		bLocalBattleMotionHoldActive = true;
		MatchHUDWidget->SetBattlePresentationActive(true);
		MatchHUDWidget->SetBattlePresentationCue(FText::GetEmpty(), false);
		MatchHUDWidget->SetPhaseStripHiddenForBattle(true);
		GetWorld()->GetTimerManager().SetTimer(
			BattlePhaseStripFadeOutTimerHandle,
			this,
			&ATCG_PlayerController::CompleteBattlePhaseStripFadeOut,
			TCGPresentationTiming::BattlePhaseStripFadeDurationSeconds,
			false);
		return;
	}

	StartBattlePresentationMotion(Event);
}

bool ATCG_PlayerController::StartBattlePresentationMotion(
	const FTCGBattlePresentationEvent& Event)
{
	if (!IsLocalPlayerController() || !MatchHUDWidget || !GetWorld())
	{
		return false;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	const FTCGCardInstance* AttackerCard = TCGGameState
		? TCGGameState->FindCardInstance(Event.AttackerCardInstanceId)
		: nullptr;
	const FTCGCardInstance* DefenderCard = TCGGameState
		? TCGGameState->FindCardInstance(Event.DefenderCardInstanceId)
		: nullptr;
	if (!TCGGameState || !AttackerCard || !DefenderCard)
	{
		return false;
	}

	bBattlePresentationActive = true;
	ActiveBattleAttackerVisualCardInstanceId = Event.AttackerCardInstanceId;
	ActiveBattleDefenderVisualCardInstanceId = Event.DefenderCardInstanceId;
	bIsDraggingHandCard = false;
	DestroyHandDragPreview();
	SelectedHandCardInstanceId.Invalidate();
	ClearPlacementHighlights();

	const FTCGCardWidgetData AttackerData = BuildCardWidgetDataFromCard(
		*TCGGameState,
		*AttackerCard,
		INDEX_NONE);
	const FTCGCardWidgetData DefenderData = BuildCardWidgetDataFromCard(
		*TCGGameState,
		*DefenderCard,
		INDEX_NONE);
	AppendBattleActivity(Event, AttackerData, DefenderData);
	ATCG_CardVisualActor* AttackerActor = GetOrCreateCardVisualActor(AttackerData);
	ATCG_CardVisualActor* DefenderActor = GetOrCreateCardVisualActor(DefenderData);
	if (AttackerActor && DefenderActor)
	{
		AttackerActor->CancelPresentation();
		DefenderActor->CancelPresentation();
		MoveCardVisualActorToFieldZone(*AttackerActor, Event.AttackerZoneId);
		MoveCardVisualActorToFieldZone(*DefenderActor, Event.DefenderZoneId);
		AttackerActor->SetPlacedVisualState();
		DefenderActor->SetPlacedVisualState();

		const FVector DefenderStartLocation = DefenderActor->GetActorLocation();
		const bool bAnyEffectCue = Event.bAttackerEffectCue || Event.bDefenderResponseCue;
		AttackerActor->PlayAttackPresentation(
			DefenderStartLocation,
			Event.DurationSeconds,
			bAnyEffectCue);
		// The defender stays planted and upright. Damage/stat/death feedback is
		// applied to it at the attacker's held near-overlap impact frame.
	}

	MatchHUDWidget->InspectCard(AttackerData);
	MatchHUDWidget->ClearActionPresentations();
	MatchHUDWidget->SetBattlePresentationActive(true);
	// The duel log already records the matchup. Let the synchronized cards carry
	// the action instead of covering the board with a duplicate attack banner.
	MatchHUDWidget->SetBattlePresentationCue(FText::GetEmpty(), false);

	// Keep the client-side ordering authoritative even if several reliable RPCs
	// arrive together after a hitch. Resolution and the next declaration wait for
	// the locally started attack/impact motion, rather than cancelling it.
	bLocalBattleMotionHoldActive = true;
	GetWorld()->GetTimerManager().SetTimer(
		LocalBattleMotionTimerHandle,
		this,
		&ATCG_PlayerController::CompleteLocalBattleMotionHold,
		FMath::Max(
			0.05f,
			Event.DurationSeconds * TCGPresentationTiming::BattleImpactNormalizedTime),
		false);
	return true;
}

void ATCG_PlayerController::ClientApplyBattleResolutionStep_Implementation(const FText& ResultCue)
{
	if (bCardPresentationActive
		|| !PendingCardPresentations.IsEmpty()
		|| bLocalBattleMotionHoldActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation()))
	{
		FTCGDeferredBattlePresentationCommand& Command = DeferredBattlePresentationCommands.AddDefaulted_GetRef();
		Command.Kind = ETCGDeferredBattlePresentationKind::Resolution;
		Command.ResolutionCue = ResultCue;
		return;
	}

	// Effect activations emitted by the resolution are an ordered presentation beat.
	// Do not cancel them when the result text arrives in the same reliable RPC stream.
	for (const FGuid& ParticipantId : {
		ActiveBattleAttackerVisualCardInstanceId,
		ActiveBattleDefenderVisualCardInstanceId })
	{
		if (const TWeakObjectPtr<ATCG_CardVisualActor>* CardActor =
			CardVisualActors.Find(ParticipantId);
			CardActor && CardActor->IsValid())
		{
			CardActor->Get()->ReleaseAttackImpactPresentation();
		}
	}
	ActiveBattleAttackerVisualCardInstanceId.Invalidate();
	ActiveBattleDefenderVisualCardInstanceId.Invalidate();
	AppendBattleResolutionActivity(ResultCue);
	RefreshMatchHUDFromGameState();
	bBattlePresentationActive = true;
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetBattlePresentationActive(true);
		MatchHUDWidget->SetBattlePresentationCue(ResultCue, false);
	}

	if (UWorld* World = GetWorld())
	{
		FTimerHandle DelayedBattleResultRefreshHandle;
		World->GetTimerManager().SetTimer(
			DelayedBattleResultRefreshHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				RefreshMatchHUDFromGameState();
			}),
			0.08f,
			false);
	}
}

void ATCG_PlayerController::ClientFinishBattlePresentation_Implementation()
{
	if (bCardPresentationActive
		|| !PendingCardPresentations.IsEmpty()
		|| bLocalBattleMotionHoldActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation())
		|| !DeferredBattlePresentationCommands.IsEmpty())
	{
		FTCGDeferredBattlePresentationCommand& Command = DeferredBattlePresentationCommands.AddDefaulted_GetRef();
		Command.Kind = ETCGDeferredBattlePresentationKind::Finish;
		return;
	}

	FinishBattlePresentationNow();
}

void ATCG_PlayerController::FinishBattlePresentationNow()
{
	for (TPair<FGuid, TWeakObjectPtr<ATCG_CardVisualActor>>& Entry : CardVisualActors)
	{
		if (ATCG_CardVisualActor* CardActor = Entry.Value.Get())
		{
			CardActor->CancelPresentation();
		}
	}
	ActiveBattleAttackerVisualCardInstanceId.Invalidate();
	ActiveBattleDefenderVisualCardInstanceId.Invalidate();
	if (MatchHUDWidget
		&& bBattlePhaseStripFadedOut
		&& !bBattlePhaseStripFadeInPending)
	{
		// Keep combat/input locally locked until the command strip is fully back.
		// This also keeps a reliable next battle command behind the fade-in beat.
		MatchHUDWidget->SetBattlePresentationCue(FText::GetEmpty(), false);
		MatchHUDWidget->SetPhaseStripHiddenForBattle(false);
		bBattlePhaseStripFadeInPending = true;
		bLocalBattleMotionHoldActive = true;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				BattlePhaseStripFadeInTimerHandle,
				this,
				&ATCG_PlayerController::CompleteBattlePhaseStripFadeIn,
				TCGPresentationTiming::BattlePhaseStripFadeDurationSeconds,
				false);
			return;
		}
	}

	bBattlePhaseStripFadeOutPending = false;
	bBattlePhaseStripFadedOut = false;
	bBattlePhaseStripFadeInPending = false;
	CommitFinishedBattlePresentation();
}

void ATCG_PlayerController::CommitFinishedBattlePresentation()
{

	bBattlePresentationActive = false;
	if (ActivityLogWidget && ActiveBattleActivityEntryId != INDEX_NONE)
	{
		ActivityLogWidget->SetEntryActive(ActiveBattleActivityEntryId, false);
	}
	ActiveBattleActivityEntryId = INDEX_NONE;
	bHasActiveBattleActivityCardData = false;
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetBattlePresentationCue(FText::GetEmpty(), false);
		MatchHUDWidget->SetBattlePresentationActive(false);
	}
	RefreshMatchHUDFromGameState();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			RefreshMatchHUDFromGameState();
		}));

		FTimerHandle DelayedBattleFinishRefreshHandle;
		World->GetTimerManager().SetTimer(
			DelayedBattleFinishRefreshHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				RefreshMatchHUDFromGameState();
			}),
			0.10f,
			false);
	}
}

void ATCG_PlayerController::CompleteBattlePhaseStripFadeOut()
{
	if (!bBattlePhaseStripFadeOutPending)
	{
		return;
	}

	bBattlePhaseStripFadeOutPending = false;
	bBattlePhaseStripFadedOut = true;
	if (MatchHUDWidget)
	{
		// Commit the exact endpoint before any world-space attack motion starts.
		MatchHUDWidget->CompletePhaseStripBattleFade(true);
	}

	const FTCGBattlePresentationEvent Event = PendingBattleAfterPhaseStripFadeEvent;
	PendingBattleAfterPhaseStripFadeEvent = FTCGBattlePresentationEvent();
	// Keep the same hold continuously across the fade/attack handoff. Stat, death,
	// and resolution RPCs that arrived during the fade remain behind the impact.
	if (!StartBattlePresentationMotion(Event))
	{
		FinishBattlePresentationNow();
	}
}

void ATCG_PlayerController::CompleteBattlePhaseStripFadeIn()
{
	if (!bBattlePhaseStripFadeInPending)
	{
		return;
	}

	bBattlePhaseStripFadeInPending = false;
	bBattlePhaseStripFadedOut = false;
	if (MatchHUDWidget)
	{
		// Do not release the local presentation/input lock on a partially faded strip.
		MatchHUDWidget->CompletePhaseStripBattleFade(false);
	}
	bLocalBattleMotionHoldActive = false;
	CommitFinishedBattlePresentation();

	if (!PendingCardPresentations.IsEmpty())
	{
		TryStartNextCardPresentation();
	}
	else
	{
		TryContinueDeferredBattlePresentation();
	}
}

void ATCG_PlayerController::CompleteLocalBattleMotionHold()
{
	bLocalBattleMotionHoldActive = false;
	if (!PendingCardPresentations.IsEmpty())
	{
		TryStartNextCardPresentation();
		return;
	}
	TryContinueDeferredBattlePresentation();
}

void ATCG_PlayerController::TryContinueDeferredBattlePresentation()
{
	if (bCardPresentationActive
		|| !PendingCardPresentations.IsEmpty()
		|| bLocalBattleMotionHoldActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation())
		|| DeferredBattlePresentationCommands.IsEmpty())
	{
		return;
	}

	const FTCGDeferredBattlePresentationCommand Command = DeferredBattlePresentationCommands[0];
	DeferredBattlePresentationCommands.RemoveAt(0);
	switch (Command.Kind)
	{
	case ETCGDeferredBattlePresentationKind::Start:
		ClientPlayBattlePresentation_Implementation(Command.BattleEvent);
		break;

	case ETCGDeferredBattlePresentationKind::Resolution:
		ClientApplyBattleResolutionStep_Implementation(Command.ResolutionCue);
		// Preserve a small readable result beat if network backlog collapsed the
		// server's normal result pause into the same client frame.
		if (!DeferredBattlePresentationCommands.IsEmpty() && GetWorld())
		{
			bLocalBattleMotionHoldActive = true;
			GetWorld()->GetTimerManager().SetTimer(
				LocalBattleMotionTimerHandle,
				this,
				&ATCG_PlayerController::CompleteLocalBattleMotionHold,
				0.10f,
				false);
		}
		break;

	case ETCGDeferredBattlePresentationKind::Finish:
		// This command has already passed through the FIFO gate. Calling the RPC
		// implementation again would see any later Finish marker and append itself
		// behind it forever ([Finish, Finish] would only rotate). Commit directly.
		FinishBattlePresentationNow();
		break;
	}
}

void ATCG_PlayerController::ClientQueueMatchActionPresentation_Implementation(
	const FText& Heading,
	const FText& Detail,
	const float DurationSeconds,
	const bool bGold,
	const bool bReplaceQueue)
{
	if (!IsLocalPlayerController() || !MatchHUDWidget)
	{
		return;
	}

	if (bReplaceQueue)
	{
		MatchHUDWidget->ClearActionPresentations();
	}
	MatchHUDWidget->QueueActionPresentation(Heading, Detail, DurationSeconds, bGold);
}

void ATCG_PlayerController::ClientQueueWardBreakPresentation_Implementation(
	const int32 PresentationSerial,
	const int32 DamagedPlayerIndex,
	const FText& Heading,
	const FText& Detail,
	const float DurationSeconds,
	const bool bReplaceQueue)
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	// Card movement and Ward cues use the same reliable Controller channel, so all
	// earlier deaths have already entered PendingCardPresentations by this point.
	// Retain the cue until the local FIFO and its screen-space travel proxy are idle.
	bWardBreakPresentationPending = true;
	PendingWardBreakPresentationSerial = PresentationSerial;
	PendingWardBreakDamagedPlayerIndex = DamagedPlayerIndex;
	PendingWardBreakHeading = Heading;
	PendingWardBreakDetail = Detail;
	PendingWardBreakDurationSeconds = FMath::Max(0.15f, DurationSeconds);
	bPendingWardBreakReplacesActionQueue = bReplaceQueue;
	TryDispatchPendingWardBreakPresentation();
}

void ATCG_PlayerController::TryDispatchPendingWardBreakPresentation()
{
	if (!bWardBreakPresentationPending
		|| !IsLocalPlayerController()
		|| !MatchHUDWidget
		|| bCardPresentationActive
		|| !PendingCardPresentations.IsEmpty()
		|| bLocalBattleMotionHoldActive
		|| MatchHUDWidget->HasActiveDrawPresentation()
		|| MatchHUDWidget->HasActiveCardTravelPresentation())
	{
		return;
	}

	const int32 PresentationSerial = PendingWardBreakPresentationSerial;
	const int32 DamagedPlayerIndex = PendingWardBreakDamagedPlayerIndex;
	const FText Heading = PendingWardBreakHeading;
	const FText Detail = PendingWardBreakDetail;
	const float DurationSeconds = PendingWardBreakDurationSeconds;
	const bool bReplaceQueue = bPendingWardBreakReplacesActionQueue;
	bWardBreakPresentationPending = false;
	PendingWardBreakPresentationSerial = INDEX_NONE;
	PendingWardBreakDamagedPlayerIndex = INDEX_NONE;
	PendingWardBreakHeading = FText::GetEmpty();
	PendingWardBreakDetail = FText::GetEmpty();
	PendingWardBreakDurationSeconds = 1.5f;
	bPendingWardBreakReplacesActionQueue = false;

	TArray<AActor*> BoardLayoutActors;
	UGameplayStatics::GetAllActorsOfClass(
		this,
		ATCG_BoardLayoutActor::StaticClass(),
		BoardLayoutActors);
	for (AActor* BoardActor : BoardLayoutActors)
	{
		if (ATCG_BoardLayoutActor* BoardLayout = Cast<ATCG_BoardLayoutActor>(BoardActor))
		{
			BoardLayout->PlayWardBreakFieldPulse(
				DamagedPlayerIndex,
				DurationSeconds);
		}
	}

	if (bReplaceQueue)
	{
		MatchHUDWidget->ClearActionPresentations();
	}
	MatchHUDWidget->QueueActionPresentation(
		Heading,
		Detail,
		DurationSeconds,
		true);
	ServerNotifyWardBreakPresentationStarted(PresentationSerial);
}

void ATCG_PlayerController::ClientQueueDrawPresentation_Implementation(
	const int32 PresentationSerial,
	const int32 DrawingPlayerIndex,
	const int32 DrawCount,
	const int32 ResultingHandCount,
	const ETCGDrawPresentationReason PresentationReason,
	const TArray<FTCGDrawCardPresentationSnapshot>& VisibleCards)
{
	EnqueueClientDrawPresentation(
		PresentationSerial,
		DrawingPlayerIndex,
		DrawCount,
		ResultingHandCount,
		PresentationReason,
		VisibleCards,
		true);
}

void ATCG_PlayerController::ClientQueueCardPresentation_Implementation(
	const FTCGCardPresentationEvent& Event)
{
	if (!IsLocalPlayerController()
		|| (Event.Kind != ETCGCardPresentationKind::CardMoved
			&& !Event.CardInstanceId.IsValid())
		|| (Event.Kind == ETCGCardPresentationKind::StatChangeBatch
			&& Event.StatChanges.IsEmpty()))
	{
		return;
	}

	// Public card focus must never remain hidden behind a pile browser. Closing it
	// here covers immediate play previews as well as effect cues waiting in the FIFO.
	if (Event.Kind != ETCGCardPresentationKind::CardMoved
		&& MatchHUDWidget
		&& MatchHUDWidget->IsCardBrowserOpen())
	{
		MatchHUDWidget->CloseCardBrowser();
	}
	if (Event.ChainSerial != INDEX_NONE)
	{
		if (Event.Kind == ETCGCardPresentationKind::EffectActivation)
		{
			// Chain serials are authoritative visual boundaries. Deferred trigger
			// processing can keep a parent presentation serial open after that chain
			// has logically resolved, but none of its badges may survive into the new
			// chain. Remaining FIFO motion and pile ownership are handled separately.
			ClearPriorChainLinkPresentationsBeforeChain(Event.ChainSerial);
		}
		ActiveEffectPresentationChainSerials.Add(Event.ChainSerial);
		FinishedEffectPresentationChainSerials.Remove(Event.ChainSerial);
		// A later chain may overlap the current FIFO. Its pile/hand focus
		// remains authoritative until that chain sends its own finish marker.
		bClearCardPresentationOverridesWhenIdle = false;
		if (Event.Kind == ETCGCardPresentationKind::EffectActivation)
		{
			// Badge state follows authoritative chain construction immediately. The
			// lift/focus animation remains FIFO, but a queued Chain 2 must replace an
			// older Chain 1 badge on the same card without waiting for that later beat.
			RegisterChainLinkPresentation(Event);
		}
	}

	// Every play is a first-class FIFO beat. Building the slam from the RPC
	// snapshot avoids relying on the relative arrival order of this Controller RPC
	// and the replicated GameState card location.
	PendingCardPresentations.Add(Event);
	TryStartNextCardPresentation();
}

void ATCG_PlayerController::ClientFinishEffectChainPresentation_Implementation(const int32 ChainSerial)
{
	if (ActivityLogWidget)
	{
		ActivityLogWidget->SetChainActive(ChainSerial, false);
	}
	if (ChainSerial != INDEX_NONE)
	{
		ActiveEffectPresentationChainSerials.Remove(ChainSerial);
		FinishedEffectPresentationChainSerials.Add(ChainSerial);
		TryFinalizeFinishedEffectPresentationChains();
	}

	if (ActiveEffectPresentationChainSerials.IsEmpty())
	{
		bClearCardPresentationOverridesWhenIdle = true;
		if (!bCardPresentationActive && PendingCardPresentations.IsEmpty())
		{
			ClearCardPresentationOverrides();
		}
	}
}

void ATCG_PlayerController::ClientFinishEffectChainLinkPresentation_Implementation(
	const int32 ChainSerial,
	const int32 ChainIndex)
{
	if (ChainSerial == INDEX_NONE || ChainIndex <= 0)
	{
		return;
	}

	FinishedEffectPresentationChainLinkIndices.FindOrAdd(ChainSerial).Add(ChainIndex);
	TryFinalizeFinishedEffectPresentationChainLinks();
}

void ATCG_PlayerController::TryStartNextCardPresentation()
{
	if (bCardPresentationActive
		|| bLocalBattleMotionHoldActive
		|| PendingCardPresentations.IsEmpty()
		|| !GetWorld()
		|| (MatchHUDWidget
			&& (MatchHUDWidget->HasActiveDrawPresentation()
				|| MatchHUDWidget->HasActiveCardTravelPresentation())))
	{
		return;
	}

	const FTCGCardPresentationEvent Event = PendingCardPresentations[0];
	if (Event.Kind == ETCGCardPresentationKind::StatChangeBatch)
	{
		ResetCardMovementStartRetry();
		PendingCardPresentations.RemoveAt(0);
		if (!StartStatChangeBatchPresentation(Event))
		{
			TryStartNextCardPresentation();
		}
		return;
	}
	if (Event.Kind == ETCGCardPresentationKind::CardMoved)
	{
		// History is authoritative data, not an animation side effect. Append it as
		// soon as this FIFO item reaches the head so a missing visual anchor cannot
		// make a real movement disappear from the duel log. Retry duplicates are
		// rejected by SequenceSerial + Kind.
		FTCGCardWidgetData ActivityCardData;
		if (BuildCardMovedPresentationData(Event, ActivityCardData))
		{
			AppendCardMovementActivity(Event, ActivityCardData);
			if (Event.TravelStyle == ETCGCardTravelStyle::Play
				|| Event.TravelStyle == ETCGCardTravelStyle::Revive)
			{
				FTCGCardPresentationEvent PlayedEvent = Event;
				PlayedEvent.Kind = ETCGCardPresentationKind::CardPlayed;
				PlayedEvent.SourceLocation = Event.DestinationLocation;
				PlayedEvent.SourceZoneId = Event.DestinationZoneId;
				PlayedEvent.SourceLocationIndex = Event.DestinationLocationIndex;
				PlayedEvent.SourceStackId = Event.DestinationStackId;
				PlayedEvent.SourceStackIndex = Event.DestinationStackIndex;
				PlayedEvent.OwnerPlayerIndex = Event.DestinationOwnerPlayerIndex != INDEX_NONE
					? Event.DestinationOwnerPlayerIndex
					: Event.OwnerPlayerIndex;
				AppendCardPresentationActivity(PlayedEvent);
			}
		}

		if (CardMovementStartRetrySerial != Event.SequenceSerial)
		{
			ResetCardMovementStartRetry();
			CardMovementStartRetrySerial = Event.SequenceSerial;
			CardMovementStartRetryBeganSeconds = GetWorld()->GetTimeSeconds();
		}

		// Starting can legitimately fail while the HUD or a projected zone is still
		// acquiring geometry. Retry briefly, but never let one malformed/missing
		// endpoint strand every later effect, battle cue, and player choice.
		if (!StartCardMovedPresentation(Event))
		{
			++CardMovementStartRetryCount;
			const double RetrySeconds = GetWorld()->GetTimeSeconds()
				- CardMovementStartRetryBeganSeconds;
			if (CardMovementStartRetryCount >= MaxCardMovementStartRetryCount
				|| RetrySeconds >= MaxCardMovementStartRetrySeconds)
			{
				PendingCardPresentations.RemoveAt(0);
				SkipUnstartableCardMovementPresentation(Event);
			}
			return;
		}
		ResetCardMovementStartRetry();
		PendingCardPresentations.RemoveAt(0);
		return;
	}

	ResetCardMovementStartRetry();
	PendingCardPresentations.RemoveAt(0);
	bCardPresentationActive = true;
	ActiveCardPresentationChainSerial = Event.ChainSerial;
	ActiveCardPresentationChainIndex = Event.ChainIndex;
	PresentCardPreview(Event);
	AppendCardPresentationActivity(Event);

	float PresentationSeconds = 0.05f;
	if (Event.Kind == ETCGCardPresentationKind::CardPlayed)
	{
		PresentationSeconds = FMath::Max(0.05f, StartCardPlayedPresentation(Event));
	}
	else
	{
		PresentationSeconds = FMath::Max(0.05f, StartEffectCardPresentation(Event));
	}
	GetWorld()->GetTimerManager().SetTimer(
		CardPresentationTimerHandle,
		this,
		&ATCG_PlayerController::CompleteCurrentCardPresentation,
		PresentationSeconds,
		false);
}

void ATCG_PlayerController::CompleteCurrentCardPresentation()
{
	bCardPresentationActive = false;
	ActiveCardPresentationChainSerial = INDEX_NONE;
	ActiveCardPresentationChainIndex = INDEX_NONE;
	FinalizeActiveStatChangePins();
	TryFinalizeFinishedEffectPresentationChainLinks();
	TryFinalizeFinishedEffectPresentationChains();
	if (!PendingCardPresentations.IsEmpty())
	{
		TryStartNextCardPresentation();
		return;
	}

	if (bClearCardPresentationOverridesWhenIdle)
	{
		ClearCardPresentationOverrides();
	}

	if (bDeferredHUDRefreshDuringCardPresentation)
	{
		bDeferredHUDRefreshDuringCardPresentation = false;
		RefreshMatchHUDFromGameState();
	}
	TryDispatchPendingDrawPresentations();
	TryDispatchPendingWardBreakPresentation();

	TryContinueDeferredBattlePresentation();
	TryPresentDeferredPlayerChoice();
}

void ATCG_PlayerController::ResetCardMovementStartRetry()
{
	CardMovementStartRetrySerial = INDEX_NONE;
	CardMovementStartRetryCount = 0;
	CardMovementStartRetryBeganSeconds = -1.0;
}

void ATCG_PlayerController::SkipUnstartableCardMovementPresentation(
	const FTCGCardPresentationEvent& Event)
{
	UE_LOG(
		LogTemp,
		Warning,
		TEXT("Skipping card movement presentation %d after HUD/anchor acquisition timed out."),
		Event.SequenceSerial);
	ResetCardMovementStartRetry();
	if (Event.CardInstanceId.IsValid())
	{
		ReplicatedMovementDeferredCardIds.Remove(Event.CardInstanceId);
		StatPresentationOwnedCardIds.Remove(Event.CardInstanceId);
		MovementPresentationOwnedCardIds.Remove(Event.CardInstanceId);
	}
	if (MatchHUDWidget)
	{
		MatchHUDWidget->EndCardTravelHandStaging();
	}
	RefreshMatchHUDFromGameState();
	TryStartNextCardPresentation();
	TryDispatchPendingDrawPresentations();
	TryContinueDeferredBattlePresentation();
	TryPresentDeferredPlayerChoice();
}

bool ATCG_PlayerController::BuildCardMovedPresentationData(
	const FTCGCardPresentationEvent& Event,
	FTCGCardWidgetData& OutCardData) const
{
	OutCardData = FTCGCardWidgetData();
	const bool bHasPublicIdentity = !Event.CardDefinitionId.IsNone();
	const int32 DestinationOwnerPlayerIndex = Event.DestinationOwnerPlayerIndex != INDEX_NONE
		? Event.DestinationOwnerPlayerIndex
		: Event.OwnerPlayerIndex;
	const ETCGCardLocation PresentationLocation = Event.DestinationLocation != ETCGCardLocation::None
		? Event.DestinationLocation
		: Event.SourceLocation;

	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (bHasPublicIdentity && TCGGameState)
	{
		FTCGCardInstance Snapshot;
		if (Event.CardInstanceId.IsValid())
		{
			if (const FTCGCardInstance* ReplicatedCard =
				TCGGameState->FindCardInstance(Event.CardInstanceId))
			{
				Snapshot = *ReplicatedCard;
			}
		}
		Snapshot.CardInstanceId = Event.CardInstanceId;
		Snapshot.CardDefinitionId = Event.CardDefinitionId;
		Snapshot.OwnerPlayerIndex = DestinationOwnerPlayerIndex;
		Snapshot.Location = PresentationLocation;
		Snapshot.LocationIndex = Event.DestinationLocationIndex;
		Snapshot.ZoneId = Event.DestinationZoneId;
		Snapshot.StackId = Event.DestinationStackId;
		Snapshot.StackIndex = Event.DestinationStackIndex;
		Snapshot.Element = Event.Element;
		Snapshot.BaseAttack = Event.Attack;
		Snapshot.BaseDefense = Event.Defense;
		Snapshot.CurrentDefense = Event.Defense;
		Snapshot.Cost = Event.Cost;
		OutCardData = BuildCardWidgetDataFromCard(*TCGGameState, Snapshot, INDEX_NONE);
	}

	OutCardData.CardInstanceId = Event.CardInstanceId;
	OutCardData.CardDefinitionId = bHasPublicIdentity
		? Event.CardDefinitionId
		: NAME_None;
	OutCardData.CardName = bHasPublicIdentity
		? (!Event.CardName.IsEmpty()
			? Event.CardName
			: FText::FromName(Event.CardDefinitionId))
		: FText::GetEmpty();
	if (bHasPublicIdentity && !Event.CardArtPath.IsNull())
	{
		OutCardData.CardArt = LoadTCGCardArtworkCached(
			TSoftObjectPtr<UTexture2D>(Event.CardArtPath));
	}
	if (bHasPublicIdentity && !OutCardData.CardArt)
	{
		OutCardData.CardArt = ResolveTCGCardArtwork(Event.CardDefinitionId, Event.Element);
	}
	if (!bHasPublicIdentity)
	{
		OutCardData.CardArt = nullptr;
		OutCardData.Effects.Reset();
	}
	OutCardData.Attack = bHasPublicIdentity ? Event.Attack : 0;
	OutCardData.Defense = bHasPublicIdentity ? Event.Defense : 0;
	if (bHasPublicIdentity
		&& OutCardData.PrintedAttack == 0
		&& OutCardData.PrintedDefense == 0)
	{
		OutCardData.PrintedAttack = Event.Attack;
		OutCardData.PrintedDefense = Event.Defense;
	}
	OutCardData.Cost = bHasPublicIdentity ? Event.Cost : 0;
	OutCardData.Element = bHasPublicIdentity ? GetCardElementName(Event.Element) : NAME_None;
	OutCardData.HandIndex = INDEX_NONE;
	OutCardData.StackCount = 1;
	OutCardData.bIsTopCard = true;
	OutCardData.bIsOnBoard = PresentationLocation == ETCGCardLocation::Board;
	OutCardData.bIsFaceDown = Event.bStartFaceDownForViewer;
	OutCardData.bIsPlayable = false;
	OutCardData.bCanOverlay = false;
	OutCardData.bIsChoiceEligible = false;
	OutCardData.bIsChoiceSelected = false;
	OutCardData.bCanActivate = false;
	OutCardData.SourceObject = nullptr;

	switch (PresentationLocation)
	{
	case ETCGCardLocation::Deck:
		OutCardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Deck", "Deck");
		break;
	case ETCGCardLocation::ExtraDeck:
		OutCardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "ExtraDeck", "Extra Deck");
		break;
	case ETCGCardLocation::Hand:
		OutCardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Hand", "Hand");
		break;
	case ETCGCardLocation::Board:
		OutCardData.ZoneLabel = Event.DestinationZoneId.IsNone()
			? NSLOCTEXT("TCGCardLocation", "Board", "Field")
			: FText::FromName(Event.DestinationZoneId);
		break;
	case ETCGCardLocation::Graveyard:
		OutCardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Graveyard", "Graveyard");
		break;
	case ETCGCardLocation::Banish:
		OutCardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Banish", "Banishment");
		break;
	default:
		OutCardData.ZoneLabel = FText::GetEmpty();
		break;
	}

	return true;
}

int32 ATCG_PlayerController::ResolveCardTravelHandIndex(
	const FTCGCardPresentationEvent& Event,
	const bool bSource) const
{
	const int32 OwnerPlayerIndex = bSource || Event.DestinationOwnerPlayerIndex == INDEX_NONE
		? Event.OwnerPlayerIndex
		: Event.DestinationOwnerPlayerIndex;
	const int32 SavedLocationIndex = bSource
		? Event.SourceLocationIndex
		: Event.DestinationLocationIndex;
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (!TCGGameState || !TCGGameState->IsValidPlayerIndex(OwnerPlayerIndex))
	{
		return FMath::Max(0, SavedLocationIndex);
	}

	TArray<FTCGCardInstance> HandCards;
	TCGGameState->GetCardsInHand(OwnerPlayerIndex, HandCards);
	int32 DerivedHandIndex = 0;
	for (int32 HandIndex = 0; HandIndex < HandCards.Num(); ++HandIndex)
	{
		const FTCGCardInstance& HandCard = HandCards[HandIndex];
		if (Event.CardInstanceId.IsValid()
			&& HandCard.CardInstanceId == Event.CardInstanceId)
		{
			return HandIndex;
		}
		if (SavedLocationIndex != INDEX_NONE
			&& HandCard.LocationIndex < SavedLocationIndex)
		{
			++DerivedHandIndex;
		}
	}

	return FMath::Clamp(DerivedHandIndex, 0, HandCards.Num());
}

bool ATCG_PlayerController::IsCardTravelHandEndpointPresent(
	const FTCGCardPresentationEvent& Event,
	const bool bSource) const
{
	const ETCGCardLocation EndpointLocation = bSource
		? Event.SourceLocation
		: Event.DestinationLocation;
	if (EndpointLocation != ETCGCardLocation::Hand)
	{
		return false;
	}

	const int32 OwnerPlayerIndex = bSource || Event.DestinationOwnerPlayerIndex == INDEX_NONE
		? Event.OwnerPlayerIndex
		: Event.DestinationOwnerPlayerIndex;
	const int32 EndpointLocationIndex = bSource
		? Event.SourceLocationIndex
		: Event.DestinationLocationIndex;
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (!TCGGameState)
	{
		return false;
	}

	for (const FTCGCardInstance& Card : TCGGameState->MatchCards)
	{
		if (Card.OwnerPlayerIndex != OwnerPlayerIndex
			|| Card.Location != ETCGCardLocation::Hand)
		{
			continue;
		}
		if ((Event.CardInstanceId.IsValid()
				&& Card.CardInstanceId == Event.CardInstanceId)
			|| (EndpointLocationIndex != INDEX_NONE
				&& Card.LocationIndex == EndpointLocationIndex))
		{
			return true;
		}
	}

	return false;
}

int32 ATCG_PlayerController::ResolveOpponentStationaryHandCount(
	const FTCGCardPresentationEvent& Event) const
{
	if (!MatchHUDWidget)
	{
		return 0;
	}

	const int32 LocalIndex = ResolveLocalPlayerIndex();
	int32 StationaryCount = FMath::Max(0, MatchHUDWidget->GetHUDData().OpponentHandCount);
	const auto IsOpponentHandEndpoint = [LocalIndex](
		const FTCGCardPresentationEvent& Candidate,
		const bool bSource)
	{
		const ETCGCardLocation Location = bSource
			? Candidate.SourceLocation
			: Candidate.DestinationLocation;
		const int32 OwnerIndex = bSource || Candidate.DestinationOwnerPlayerIndex == INDEX_NONE
			? Candidate.OwnerPlayerIndex
			: Candidate.DestinationOwnerPlayerIndex;
		return Location == ETCGCardLocation::Hand && OwnerIndex != LocalIndex;
	};

	// The active proxy owns the moving hand card. Remove it from the stationary
	// count only when the replicated snapshot still includes that endpoint.
	if (IsOpponentHandEndpoint(Event, true))
	{
		if (IsCardTravelHandEndpointPresent(Event, true))
		{
			--StationaryCount;
		}
	}
	else if (IsOpponentHandEndpoint(Event, false)
		&& IsCardTravelHandEndpointPresent(Event, false))
	{
		--StationaryCount;
	}

	// A batch can replicate its final hand count before its movement RPCs are
	// presented. Restore future departures and hide future arrivals so the FIFO
	// still shows each anonymous card back exactly once, in chronological order.
	for (int32 PendingIndex = 1;
		PendingIndex < PendingCardPresentations.Num();
		++PendingIndex)
	{
		const FTCGCardPresentationEvent& Future = PendingCardPresentations[PendingIndex];
		if (Future.Kind != ETCGCardPresentationKind::CardMoved)
		{
			continue;
		}
		if (IsOpponentHandEndpoint(Future, true)
			&& !IsCardTravelHandEndpointPresent(Future, true))
		{
			++StationaryCount;
		}
		else if (IsOpponentHandEndpoint(Future, false)
			&& IsCardTravelHandEndpointPresent(Future, false))
		{
			--StationaryCount;
		}
	}

	return FMath::Max(0, StationaryCount);
}

bool ATCG_PlayerController::ProjectWorldAnchorToHUDCanvas(
	const FVector& WorldLocation,
	FVector2D& OutCanvasCenter) const
{
	OutCanvasCenter = FVector2D::ZeroVector;
	if (!MatchHUDWidget)
	{
		return false;
	}

	FVector2D ViewportWidgetPosition;
	return UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
		const_cast<ATCG_PlayerController*>(this),
		WorldLocation,
		ViewportWidgetPosition,
		false)
		&& MatchHUDWidget->ConvertViewportWidgetPositionToHUDCanvasLocal(
			ViewportWidgetPosition,
			OutCanvasCenter);
}

bool ATCG_PlayerController::ResolveCardTravelAnchor(
	const FTCGCardPresentationEvent& Event,
	const bool bSource,
	FVector2D& OutCanvasCenter,
	FVector2D& OutCanvasSize) const
{
	OutCanvasCenter = FVector2D::ZeroVector;
	OutCanvasSize = FVector2D::ZeroVector;
	if (!MatchHUDWidget)
	{
		return false;
	}

	const ETCGCardLocation Location = bSource
		? Event.SourceLocation
		: Event.DestinationLocation;
	const int32 OwnerPlayerIndex = bSource || Event.DestinationOwnerPlayerIndex == INDEX_NONE
		? Event.OwnerPlayerIndex
		: Event.DestinationOwnerPlayerIndex;
	const FName ZoneId = bSource ? Event.SourceZoneId : Event.DestinationZoneId;
	const bool bLocalOwner = OwnerPlayerIndex == ResolveLocalPlayerIndex();

	if (Location == ETCGCardLocation::Hand)
	{
		const int32 HandIndex = ResolveCardTravelHandIndex(Event, bSource);
		const bool bResolvedHandAnchor = bLocalOwner
			? MatchHUDWidget->GetLocalHandCardPresentationAnchor(
				Event.CardInstanceId,
				HandIndex,
				OutCanvasCenter,
				OutCanvasSize)
			: MatchHUDWidget->GetOpponentHandSlotPresentationAnchor(
				HandIndex,
				OutCanvasCenter,
				OutCanvasSize);
		if (bResolvedHandAnchor)
		{
			return true;
		}
	}

	FVector WorldAnchor = FVector::ZeroVector;
	bool bHasWorldAnchor = false;
	if (bSource
		&& Event.CardInstanceId.IsValid()
		&& (Location == ETCGCardLocation::Board
			|| Location == ETCGCardLocation::ExtraDeck
			|| Location == ETCGCardLocation::Graveyard
			|| Location == ETCGCardLocation::Banish))
	{
		const TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActor =
			CardVisualActors.Find(Event.CardInstanceId);
		// The world actor still represents the last frame the viewer actually saw.
		// Trust that visible transform even when GameState replication has already
		// advanced the logical card location on its separate network channel.
		if (ExistingActor
			&& ExistingActor->IsValid())
		{
			WorldAnchor = ExistingActor->Get()->GetActorLocation();
			bHasWorldAnchor = true;
		}
	}

	if (!bHasWorldAnchor
		&& !bSource
		&& Location == ETCGCardLocation::Board)
	{
		int32 TopStackIndex = FMath::Max(0, Event.DestinationStackIndex);
		if (const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr)
		{
			for (const FTCGCardInstance& StackCard : TCGGameState->MatchCards)
			{
				if (StackCard.Location == ETCGCardLocation::Board
					&& StackCard.ZoneId == ZoneId)
				{
					TopStackIndex = FMath::Max(TopStackIndex, StackCard.StackIndex);
				}
			}
		}

		FTransform DestinationTransform;
		if (ResolveStackedFieldCardTransform(
			ZoneId,
			OwnerPlayerIndex,
			FMath::Max(0, Event.DestinationStackIndex),
			TopStackIndex,
			DestinationTransform))
		{
			// The HUD proxy finishes at the exact first frame of the world-space
			// slam, including overlay reveal offsets and the board's orientation.
			WorldAnchor = DestinationTransform.GetLocation()
				+ (DestinationTransform.GetUnitAxis(EAxis::Z)
					* TCGPresentationMotion::PlacementSlamStartHeight);
			bHasWorldAnchor = true;
		}
		OutCanvasSize = BoardCardTravelCanvasSize;
	}

	if (!bHasWorldAnchor && Location == ETCGCardLocation::Board)
	{
		ATCG_CardZoneActor* ZoneActor = nullptr;
		if (FindFieldZoneActor(ZoneId, ZoneActor) && ZoneActor)
		{
			WorldAnchor = ZoneActor->GetActorLocation()
				+ (ZoneActor->GetActorUpVector()
					* (FieldVisualHeightOffset
						+ (!bSource
							? TCGPresentationMotion::PlacementSlamStartHeight
							: 0.0f)));
			bHasWorldAnchor = true;
		}
		OutCanvasSize = BoardCardTravelCanvasSize;
	}
	else if (!bHasWorldAnchor
		&& (Location == ETCGCardLocation::Deck
			|| Location == ETCGCardLocation::ExtraDeck
			|| Location == ETCGCardLocation::Graveyard
			|| Location == ETCGCardLocation::Banish))
	{
		const ETCGCardZoneType ZoneType = Location == ETCGCardLocation::Deck
			? ETCGCardZoneType::Deck
			: (Location == ETCGCardLocation::ExtraDeck
				? ETCGCardZoneType::ExtraDeck
			: (Location == ETCGCardLocation::Graveyard
				? ETCGCardZoneType::Graveyard
				: ETCGCardZoneType::Banish));
		ATCG_CardZoneActor* ZoneActor = nullptr;
		if (FindPileZoneActor(OwnerPlayerIndex, ZoneType, ZoneActor) && ZoneActor)
		{
			WorldAnchor = ZoneActor->GetActorLocation()
				+ FVector(0.0f, 0.0f, FieldVisualHeightOffset);
			bHasWorldAnchor = true;
		}
		OutCanvasSize = PileCardTravelCanvasSize;
	}

	if (bHasWorldAnchor && ProjectWorldAnchorToHUDCanvas(WorldAnchor, OutCanvasCenter))
	{
		if (OutCanvasSize.X <= 1.0f || OutCanvasSize.Y <= 1.0f)
		{
			switch (Location)
			{
			case ETCGCardLocation::Board:
				OutCanvasSize = BoardCardTravelCanvasSize;
				break;
			case ETCGCardLocation::Deck:
			case ETCGCardLocation::ExtraDeck:
				OutCanvasSize = PileCardTravelCanvasSize;
				break;
			case ETCGCardLocation::Graveyard:
			case ETCGCardLocation::Banish:
				OutCanvasSize = PileCardTravelCanvasSize;
				break;
			default:
				OutCanvasSize = FVector2D(146.0f, 210.0f);
				break;
			}
		}
		return true;
	}

	// Zone actors and hand widgets can legitimately lag one reliable RPC. Once the
	// HUD canvas itself is valid, use a resolution-aware endpoint rather than ever
	// stranding an anonymous/private movement in the FIFO.
	int32 ViewportSizeX = 0;
	int32 ViewportSizeY = 0;
	GetViewportSize(ViewportSizeX, ViewportSizeY);
	const float ViewportScale = FMath::Max(
		0.01f,
		UWidgetLayoutLibrary::GetViewportScale(this));
	const FVector2D ViewportWidgetSize(
		static_cast<float>(ViewportSizeX) / ViewportScale,
		static_cast<float>(ViewportSizeY) / ViewportScale);
	if (ViewportWidgetSize.X <= 1.0f || ViewportWidgetSize.Y <= 1.0f)
	{
		return false;
	}

	FVector2D FallbackFraction(0.5f, bLocalOwner ? 0.68f : 0.32f);
	switch (Location)
	{
	case ETCGCardLocation::Hand:
		FallbackFraction = FVector2D(
			0.5f,
			bLocalOwner ? 0.92f : 0.05f);
		OutCanvasSize = FVector2D(146.0f, 210.0f);
		break;
	case ETCGCardLocation::Deck:
		FallbackFraction = FVector2D(bLocalOwner ? 0.73f : 0.27f, bLocalOwner ? 0.88f : 0.12f);
		OutCanvasSize = PileCardTravelCanvasSize;
		break;
	case ETCGCardLocation::ExtraDeck:
		FallbackFraction = FVector2D(bLocalOwner ? 0.27f : 0.73f, bLocalOwner ? 0.88f : 0.12f);
		OutCanvasSize = PileCardTravelCanvasSize;
		break;
	case ETCGCardLocation::Graveyard:
		FallbackFraction = FVector2D(bLocalOwner ? 0.73f : 0.27f, bLocalOwner ? 0.67f : 0.33f);
		OutCanvasSize = PileCardTravelCanvasSize;
		break;
	case ETCGCardLocation::Banish:
		FallbackFraction = FVector2D(bLocalOwner ? 0.27f : 0.73f, bLocalOwner ? 0.67f : 0.33f);
		OutCanvasSize = PileCardTravelCanvasSize;
		break;
	case ETCGCardLocation::Board:
		OutCanvasSize = BoardCardTravelCanvasSize;
		break;
	default:
		OutCanvasSize = FVector2D(118.0f, 170.0f);
		break;
	}

	return MatchHUDWidget->ConvertViewportWidgetPositionToHUDCanvasLocal(
		ViewportWidgetSize * FallbackFraction,
		OutCanvasCenter);
}

bool ATCG_PlayerController::StartStatChangeBatchPresentation(
	const FTCGCardPresentationEvent& Event)
{
	if (!IsLocalPlayerController()
		|| !GetWorld()
		|| Event.Kind != ETCGCardPresentationKind::StatChangeBatch
		|| Event.StatChanges.IsEmpty())
	{
		return false;
	}

	bCardPresentationActive = true;
	ActiveCardPresentationChainSerial = Event.ChainSerial;
	ActiveCardPresentationChainIndex = Event.ChainIndex;
	bDeferredHUDRefreshDuringCardPresentation = true;
	ActiveStatChangeCardIds.Reset();

	for (const FTCGCardStatChangePresentationSnapshot& Snapshot : Event.StatChanges)
	{
		if (!Snapshot.CardInstanceId.IsValid() || Snapshot.ZoneId.IsNone())
		{
			continue;
		}

		FTCGCardPresentationEvent SourceEvent;
		SourceEvent.SequenceSerial = Event.SequenceSerial;
		SourceEvent.Kind = ETCGCardPresentationKind::CardMoved;
		SourceEvent.CardInstanceId = Snapshot.CardInstanceId;
		SourceEvent.CardDefinitionId = Snapshot.CardDefinitionId;
		SourceEvent.CardName = Snapshot.CardName;
		SourceEvent.CardArtPath = Snapshot.CardArtPath;
		SourceEvent.ControllerPlayerIndex = Snapshot.OwnerPlayerIndex;
		SourceEvent.OwnerPlayerIndex = Snapshot.OwnerPlayerIndex;
		SourceEvent.SourceLocation = ETCGCardLocation::Board;
		SourceEvent.SourceZoneId = Snapshot.ZoneId;
		SourceEvent.SourceStackId = Snapshot.StackId;
		SourceEvent.SourceStackIndex = Snapshot.StackIndex;
		SourceEvent.DestinationOwnerPlayerIndex = Snapshot.OwnerPlayerIndex;
		SourceEvent.DestinationLocation = ETCGCardLocation::Board;
		SourceEvent.DestinationZoneId = Snapshot.ZoneId;
		SourceEvent.DestinationStackId = Snapshot.StackId;
		SourceEvent.DestinationStackIndex = Snapshot.StackIndex;
		SourceEvent.Element = Snapshot.Element;
		SourceEvent.Attack = Snapshot.Attack;
		SourceEvent.Defense = Snapshot.PreviousDefense;
		SourceEvent.Cost = Snapshot.Cost;

		FTCGCardWidgetData SourceCardData;
		if (!BuildCardMovedPresentationData(SourceEvent, SourceCardData))
		{
			continue;
		}
		SourceCardData.Attack = Snapshot.Attack;
		SourceCardData.PrintedAttack = Snapshot.PrintedAttack;
		SourceCardData.Defense = Snapshot.PreviousDefense;
		SourceCardData.PrintedDefense = Snapshot.PrintedDefense;
		SourceCardData.bIsOnBoard = true;
		SourceCardData.bIsTopCard = true;
		SourceCardData.bIsFaceDown = false;

		ActiveStatChangeCardIds.AddUnique(Snapshot.CardInstanceId);
		if (Snapshot.bLethal)
		{
			// Replicated graveyard state can arrive before the movement RPC. Keep a
			// lethal source pinned until its fractured travel proxy takes ownership.
			StatPresentationOwnedCardIds.Add(Snapshot.CardInstanceId);
		}
		ATCG_CardVisualActor* CardActor = GetOrCreateCardVisualActor(SourceCardData);
		if (!CardActor)
		{
			continue;
		}

		if (!Event.bBattleImpact)
		{
			CardActor->CancelPresentation();
			MoveCardVisualActorToStackedFieldZone(
				*CardActor,
				Snapshot.ZoneId,
				Snapshot.OwnerPlayerIndex,
				FMath::Max(0, Snapshot.StackIndex),
				FMath::Max(0, Snapshot.StackIndex));
			CardActor->SetPlacedVisualState();
		}
		CardActor->SetActorHiddenInGame(false);
		CardActor->SetActorEnableCollision(true);

		FTCGCardWidgetData ChangedCardData = SourceCardData;
		ChangedCardData.Defense = Snapshot.Defense;
		CardActor->SetCardData(ChangedCardData);
		// Explicitly force the cue after staging. This remains reliable if replicated
		// graveyard state had already replaced the actor's previous widget snapshot.
		CardActor->PlayDefenseStatChangePresentation(
			Snapshot.Defense,
			Snapshot.Defense > Snapshot.PreviousDefense);
		if (Snapshot.BurnTickDamage > 0)
		{
			CardActor->PlayBurnStatusImpactPresentation(Snapshot.BurnTickDamage);
		}
		if (Snapshot.bLethal)
		{
			if (Event.bBattleImpact)
			{
				CardActor->PlayDeathPresentationFromCurrentTransform(Event.DurationSeconds);
			}
			else
			{
				CardActor->PlayDeathPresentation(Event.DurationSeconds);
			}
		}
	}

	if (Event.bBattleImpact)
	{
		// A retaliation-prevention effect may leave one participant without a stat
		// snapshot. Release every nonlethal participant together once impact lands.
		for (const FGuid& ParticipantId : {
			ActiveBattleAttackerVisualCardInstanceId,
			ActiveBattleDefenderVisualCardInstanceId })
		{
			if (const TWeakObjectPtr<ATCG_CardVisualActor>* CardActor =
				CardVisualActors.Find(ParticipantId);
				CardActor && CardActor->IsValid())
			{
				CardActor->Get()->ReleaseAttackImpactPresentation();
			}
		}
		ActiveBattleAttackerVisualCardInstanceId.Invalidate();
		ActiveBattleDefenderVisualCardInstanceId.Invalidate();
	}

	GetWorld()->GetTimerManager().SetTimer(
		CardPresentationTimerHandle,
		this,
		&ATCG_PlayerController::CompleteCurrentCardPresentation,
		FMath::Max(0.05f, Event.DurationSeconds),
		false);
	return true;
}

void ATCG_PlayerController::FinalizeActiveStatChangePins()
{
	// The matching reliable movement RPC may be in a later network packet. The
	// authority emits it unconditionally after this committed batch, so retain each
	// source-zone pin until that movement successfully starts or is explicitly
	// skipped. Releasing here would let replicated Graveyard state jump the card
	// ahead of its delayed travel cue on a high-latency client.
	ActiveStatChangeCardIds.Reset();
}

bool ATCG_PlayerController::StartCardMovedPresentation(
	const FTCGCardPresentationEvent& Event)
{
	if (!IsLocalPlayerController()
		|| !MatchHUDWidget
		|| !GetWorld()
		|| MatchHUDWidget->HasActiveDrawPresentation()
		|| MatchHUDWidget->HasActiveCardTravelPresentation())
	{
		return false;
	}

	FTCGCardWidgetData CardData;
	FVector2D StartCanvasCenter;
	FVector2D EndCanvasCenter;
	FVector2D StartCanvasSize;
	FVector2D EndCanvasSize;
	if (!BuildCardMovedPresentationData(Event, CardData)
		|| !ResolveCardTravelAnchor(Event, true, StartCanvasCenter, StartCanvasSize)
		|| !ResolveCardTravelAnchor(Event, false, EndCanvasCenter, EndCanvasSize))
	{
		return false;
	}

	const float TotalPresentationSeconds = FMath::Max(0.05f, Event.DurationSeconds);
	const bool bBoardArrival = Event.DestinationLocation == ETCGCardLocation::Board;
	const float ArrivalSlamSeconds = bBoardArrival
		? FMath::Clamp(TotalPresentationSeconds * 0.35f, 0.10f, 0.25f)
		: 0.0f;
	FTCGCardTravelPresentationRequest Request;
	Request.PresentationSerial = Event.SequenceSerial;
	Request.CardData = CardData;
	Request.bStartFaceDown = Event.bStartFaceDownForViewer;
	Request.bEndFaceDown = Event.bEndFaceDownForViewer;
	Request.StartCanvasCenter = StartCanvasCenter;
	Request.EndCanvasCenter = EndCanvasCenter;
	Request.StartCanvasSize = StartCanvasSize;
	Request.EndCanvasSize = EndCanvasSize;
	Request.bEndsAtPlacementSlamStart = bBoardArrival;
	Request.bEndsInHand = Event.DestinationLocation == ETCGCardLocation::Hand;
	Request.DurationSeconds = FMath::Max(0.05f, TotalPresentationSeconds - ArrivalSlamSeconds);
	Request.VisualStyle = bBoardArrival
		? ETCGCardTravelVisualStyle::PlayToField
		: ResolveTCGCardTravelVisualStyle(Event.TravelStyle);
	if (!MatchHUDWidget->StartCardTravelPresentation(Request))
	{
		return false;
	}

	// Resolve both hand anchors before staging. The proxy then exclusively owns
	// the moving card while the HUD filters a local identity or adjusts only the
	// anonymous opponent count. No private opponent card data is synthesized.
	const int32 ViewerPlayerIndex = ResolveLocalPlayerIndex();
	const int32 DestinationOwnerPlayerIndex = Event.DestinationOwnerPlayerIndex != INDEX_NONE
		? Event.DestinationOwnerPlayerIndex
		: Event.OwnerPlayerIndex;
	const bool bTouchesLocalHand =
		(Event.SourceLocation == ETCGCardLocation::Hand
			&& Event.OwnerPlayerIndex == ViewerPlayerIndex)
		|| (Event.DestinationLocation == ETCGCardLocation::Hand
			&& DestinationOwnerPlayerIndex == ViewerPlayerIndex);
	const bool bDepartsLocalHand =
		Event.SourceLocation == ETCGCardLocation::Hand
		&& Event.OwnerPlayerIndex == ViewerPlayerIndex
		&& Event.DestinationLocation != ETCGCardLocation::Hand;
	const bool bTouchesOpponentHand =
		(Event.SourceLocation == ETCGCardLocation::Hand
			&& Event.OwnerPlayerIndex != ViewerPlayerIndex)
		|| (Event.DestinationLocation == ETCGCardLocation::Hand
			&& DestinationOwnerPlayerIndex != ViewerPlayerIndex);
	MatchHUDWidget->BeginCardTravelHandStaging(
		Event.CardInstanceId,
		bTouchesLocalHand,
		bTouchesOpponentHand,
		bTouchesOpponentHand ? ResolveOpponentStationaryHandCount(Event) : 0);
	if (bDepartsLocalHand)
	{
		MatchHUDWidget->HoldLocalHandDepartureUntilReplicated(Event.CardInstanceId);
	}

	ActiveCardMovementEvent = Event;
	ActiveCardMovementCardData = CardData;
	ActiveCardMovementSerial = Event.SequenceSerial;
	ActiveCardMovementArrivalSeconds = ArrivalSlamSeconds;
	bCardMovementAwaitingTravelCompletion = true;
	bCardPresentationActive = true;
	ActiveCardPresentationChainSerial = Event.ChainSerial;
	ActiveCardPresentationChainIndex = Event.ChainIndex;
	bDeferredHUDRefreshDuringCardPresentation = true;

	if (Event.CardInstanceId.IsValid())
	{
		ReplicatedMovementDeferredCardIds.Remove(Event.CardInstanceId);
		StatPresentationOwnedCardIds.Remove(Event.CardInstanceId);
		MovementPresentationOwnedCardIds.Add(Event.CardInstanceId);
		if (const TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActor =
			CardVisualActors.Find(Event.CardInstanceId))
		{
			if (ExistingActor->IsValid())
			{
				ExistingActor->Get()->CancelPresentation();
				ExistingActor->Get()->SetActorEnableCollision(false);
				ExistingActor->Get()->SetActorHiddenInGame(true);
			}
		}
	}
	// The travel proxy now owns the visible card. Re-route any active chain badges
	// to it before the hidden world actor can leave a gap in the chain display.
	RefreshActiveChainLinkPresentations();

	if (!Event.CardDefinitionId.IsNone())
	{
		FTCGCardWidgetData PreviewData = CardData;
		PreviewData.bIsFaceDown = false;
		InspectedCardInstanceId = Event.CardInstanceId;
		LastPublicCardPreviewData = PreviewData;
		bHasLastPublicCardPreview = true;
		MatchHUDWidget->PreviewCard(PreviewData);
	}
	GetWorld()->GetTimerManager().SetTimer(
		CardMovementWatchdogTimerHandle,
		this,
		&ATCG_PlayerController::HandleCardTravelPresentationWatchdog,
		Request.DurationSeconds + 0.75f,
		false);
	return true;
}

void ATCG_PlayerController::HandleCardTravelPresentationFinished(
	const int32 PresentationSerial)
{
	if (!bCardMovementAwaitingTravelCompletion
		|| PresentationSerial != ActiveCardMovementSerial)
	{
		return;
	}

	bCardMovementAwaitingTravelCompletion = false;
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(CardMovementWatchdogTimerHandle);
	}

	if (ActiveCardMovementEvent.DestinationLocation == ETCGCardLocation::Board
		&& ActiveCardMovementEvent.CardInstanceId.IsValid())
	{
		FTCGCardWidgetData ArrivalCardData = ActiveCardMovementCardData;
		ArrivalCardData.bIsFaceDown = ActiveCardMovementEvent.bEndFaceDownForViewer;
		ATCG_CardVisualActor* CardActor = GetOrCreateCardVisualActor(
			ArrivalCardData);
		if (CardActor)
		{
			CardActor->CancelPresentation();
			int32 TopStackIndex = FMath::Max(
				0,
				ActiveCardMovementEvent.DestinationStackIndex);
			if (const ATCG_GameState* TCGGameState = GetWorld()
				? GetWorld()->GetGameState<ATCG_GameState>()
				: nullptr)
			{
				for (const FTCGCardInstance& StackCard : TCGGameState->MatchCards)
				{
					if (StackCard.Location == ETCGCardLocation::Board
						&& StackCard.ZoneId == ActiveCardMovementEvent.DestinationZoneId)
					{
						TopStackIndex = FMath::Max(TopStackIndex, StackCard.StackIndex);
					}
				}
			}

			const int32 DestinationOwnerPlayerIndex =
				ActiveCardMovementEvent.DestinationOwnerPlayerIndex != INDEX_NONE
					? ActiveCardMovementEvent.DestinationOwnerPlayerIndex
					: ActiveCardMovementEvent.OwnerPlayerIndex;
			if (MoveCardVisualActorToStackedFieldZone(
				*CardActor,
				ActiveCardMovementEvent.DestinationZoneId,
				DestinationOwnerPlayerIndex,
				FMath::Max(0, ActiveCardMovementEvent.DestinationStackIndex),
				TopStackIndex))
			{
				CardActor->SetActorHiddenInGame(false);
				CardActor->SetActorEnableCollision(true);
				CardActor->SetPlacedVisualState();
				CardActor->PlayPlacementSlamPresentation(
					FMath::Max(0.05f, ActiveCardMovementArrivalSeconds));
				GetWorld()->GetTimerManager().SetTimer(
					CardPresentationTimerHandle,
					this,
					&ATCG_PlayerController::CompleteCardMovementPresentation,
					FMath::Max(
						0.05f,
						CardActor->GetRemainingPresentationDurationSeconds()),
					false);
				return;
			}
		}
	}

	CompleteCardMovementPresentation();
}

void ATCG_PlayerController::HandleCardTravelPresentationWatchdog()
{
	if (!bCardMovementAwaitingTravelCompletion)
	{
		return;
	}

	if (MatchHUDWidget)
	{
		MatchHUDWidget->CancelCardTravelPresentation(false);
	}
	HandleCardTravelPresentationFinished(ActiveCardMovementSerial);
}

void ATCG_PlayerController::CompleteCardMovementPresentation()
{
	if (!bCardPresentationActive)
	{
		return;
	}

	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(CardMovementWatchdogTimerHandle);
		GetWorld()->GetTimerManager().ClearTimer(CardPresentationTimerHandle);
	}
	bCardMovementAwaitingTravelCompletion = false;
	if (MatchHUDWidget)
	{
		MatchHUDWidget->EndCardTravelHandStaging();
	}

	const FGuid CardInstanceId = ActiveCardMovementEvent.CardInstanceId;
	if (CardInstanceId.IsValid())
	{
		if (const TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActor =
			CardVisualActors.Find(CardInstanceId))
		{
			if (ExistingActor->IsValid())
			{
				// Commit the ordered cue's destination before releasing its ownership
				// guards. Board -> public-pile replication can arrive before or after the
				// Controller RPC; leaving the hidden source snapshot marked bIsOnBoard
				// lets the next reconciliation mistake this already-consumed move for a
				// new cross-channel gap and pin the card back on its former field zone.
				FTCGCardWidgetData SettledCardData = ActiveCardMovementCardData;
				SettledCardData.bIsFaceDown =
					ActiveCardMovementEvent.bEndFaceDownForViewer;
				ExistingActor->Get()->SetCardData(SettledCardData);
				ExistingActor->Get()->SetActorHiddenInGame(false);
				ExistingActor->Get()->SetActorEnableCollision(true);
			}
		}
		ReplicatedMovementDeferredCardIds.Remove(CardInstanceId);
		StatPresentationOwnedCardIds.Remove(CardInstanceId);
		MovementPresentationOwnedCardIds.Remove(CardInstanceId);
	}

	if (const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr)
	{
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}

	ActiveCardMovementEvent = FTCGCardPresentationEvent();
	ActiveCardMovementCardData = FTCGCardWidgetData();
	ActiveCardMovementSerial = INDEX_NONE;
	ActiveCardMovementArrivalSeconds = 0.0f;
	CompleteCurrentCardPresentation();
}

bool ATCG_PlayerController::BuildPresentationCardData(
	const FTCGCardPresentationEvent& Event,
	FTCGCardWidgetData& OutCardData,
	FTCGCardInstance& OutCardSnapshot) const
{
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (!TCGGameState)
	{
		return false;
	}

	if (const FTCGCardInstance* ReplicatedCard = TCGGameState->FindCardInstance(Event.CardInstanceId))
	{
		OutCardSnapshot = *ReplicatedCard;
	}
	else
	{
		OutCardSnapshot = FTCGCardInstance();
	}

	// Controller RPCs and GameState properties travel on separate network channels.
	// Apply the authoritative pre-resolution snapshot so a hand/grave activation is
	// presented from the right place even if replication already shows its result.
	OutCardSnapshot.CardInstanceId = Event.CardInstanceId;
	if (!Event.CardDefinitionId.IsNone())
	{
		OutCardSnapshot.CardDefinitionId = Event.CardDefinitionId;
	}
	OutCardSnapshot.OwnerPlayerIndex = Event.OwnerPlayerIndex;
	OutCardSnapshot.Location = Event.SourceLocation;
	OutCardSnapshot.LocationIndex = Event.SourceLocationIndex;
	OutCardSnapshot.ZoneId = Event.SourceZoneId;
	OutCardSnapshot.StackIndex = Event.SourceStackIndex;
	OutCardSnapshot.StackId = Event.SourceStackId;
	OutCardSnapshot.Element = Event.Element;
	OutCardSnapshot.BaseAttack = Event.Attack;
	OutCardSnapshot.BaseDefense = Event.Defense;
	OutCardSnapshot.CurrentDefense = Event.Defense;
	OutCardSnapshot.Cost = Event.Cost;

	int32 PresentationHandIndex = INDEX_NONE;
	if (Event.SourceLocation == ETCGCardLocation::Hand)
	{
		// LocationIndex is a persistent zone sequence, not the zero-based fan slot.
		// Derive the ordinal from the current same-owner hand. If replication has
		// already moved the source card, insert its snapshot at the position implied
		// by the saved index so both clients reveal the same stable hand slot.
		TArray<FTCGCardInstance> CurrentHand;
		TCGGameState->GetCardsInHand(Event.OwnerPlayerIndex, CurrentHand);
		PresentationHandIndex = 0;
		bool bFoundSourceInHand = false;
		for (int32 HandIndex = 0; HandIndex < CurrentHand.Num(); ++HandIndex)
		{
			const FTCGCardInstance& HandCard = CurrentHand[HandIndex];
			if (HandCard.CardInstanceId == Event.CardInstanceId)
			{
				PresentationHandIndex = HandIndex;
				bFoundSourceInHand = true;
				break;
			}
			if (HandCard.LocationIndex < Event.SourceLocationIndex)
			{
				++PresentationHandIndex;
			}
		}
		if (!bFoundSourceInHand)
		{
			PresentationHandIndex = FMath::Clamp(
				PresentationHandIndex,
				0,
				CurrentHand.Num());
		}
	}

	OutCardData = BuildCardWidgetDataFromCard(
		*TCGGameState,
		OutCardSnapshot,
		PresentationHandIndex);
	OutCardData.bIsFaceDown = false;
	OutCardData.Attack = Event.Attack;
	OutCardData.Defense = Event.Defense;
	if (OutCardData.PrintedAttack == 0 && OutCardData.PrintedDefense == 0)
	{
		OutCardData.PrintedAttack = Event.Attack;
		OutCardData.PrintedDefense = Event.Defense;
	}
	OutCardData.Cost = Event.Cost;
	return true;
}

void ATCG_PlayerController::PresentCardPreview(const FTCGCardPresentationEvent& Event)
{
	if (!MatchHUDWidget)
	{
		return;
	}
	if (MatchHUDWidget->IsCardBrowserOpen())
	{
		MatchHUDWidget->CloseCardBrowser();
	}

	FTCGCardWidgetData CardData;
	FTCGCardInstance CardSnapshot;
	if (!BuildPresentationCardData(Event, CardData, CardSnapshot))
	{
		return;
	}

	InspectedCardInstanceId = Event.CardInstanceId;
	LastPublicCardPreviewData = CardData;
	bHasLastPublicCardPreview = true;
	SelectedHandCardInstanceId.Invalidate();
	ClearPlacementHighlights();
	MatchHUDWidget->InspectCard(CardData);
}

float ATCG_PlayerController::StartCardPlayedPresentation(const FTCGCardPresentationEvent& Event)
{
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const float SlamSeconds = TCGGameState
		? FMath::Max(0.05f, TCGGameState->PlacementSlamPresentationSeconds)
		: FMath::Max(0.05f, Event.DurationSeconds);
	if (!TCGGameState || Event.SourceZoneId.IsNone())
	{
		return SlamSeconds;
	}

	FTCGCardWidgetData CardData;
	FTCGCardInstance CardSnapshot;
	if (!BuildPresentationCardData(Event, CardData, CardSnapshot))
	{
		return SlamSeconds;
	}

	const bool bTransitioningFromPresentationPile =
		RemovePilePresentationOverridesForCard(Event.CardInstanceId);
	if (bTransitioningFromPresentationPile)
	{
		// A played pile card relinquishes only its own override. Reconcile now so
		// another active chain underneath it is restored before the slam begins.
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}

	ATCG_CardVisualActor* CardActor = GetOrCreateCardVisualActor(CardData);
	if (!CardActor)
	{
		return SlamSeconds;
	}

	// The owning client can already be running its optimistic slam. Keep that
	// motion and use its exact remaining duration instead of restarting it. A pile
	// focus, however, must restore its captured transform before moving to Board.
	if (CardActor->IsPresentationAnimating())
	{
		if (!bTransitioningFromPresentationPile)
		{
			return FMath::Max(0.05f, CardActor->GetRemainingPresentationDurationSeconds());
		}
		CardActor->CancelPresentation();
	}

	int32 TopStackIndex = FMath::Max(0, Event.SourceStackIndex);
	for (const FTCGCardInstance& StackCard : TCGGameState->MatchCards)
	{
		if (StackCard.Location == ETCGCardLocation::Board
			&& StackCard.ZoneId == Event.SourceZoneId)
		{
			TopStackIndex = FMath::Max(TopStackIndex, StackCard.StackIndex);
		}
	}

	MoveCardVisualActorToStackedFieldZone(
		*CardActor,
		Event.SourceZoneId,
		Event.OwnerPlayerIndex,
		FMath::Max(0, Event.SourceStackIndex),
		TopStackIndex);
	CardActor->PlayPlacementSlamPresentation(SlamSeconds);
	return FMath::Max(SlamSeconds, CardActor->GetRemainingPresentationDurationSeconds());
}

FName ATCG_PlayerController::MakePilePresentationKey(
	const int32 OwnerPlayerIndex,
	const ETCGCardLocation Location) const
{
	return FName(*FString::Printf(TEXT("P%d_L%d"), OwnerPlayerIndex, static_cast<int32>(Location)));
}

void ATCG_PlayerController::AddPilePresentationOverride(const FTCGCardPresentationEvent& Event)
{
	if (!Event.CardInstanceId.IsValid()
		|| (Event.SourceLocation != ETCGCardLocation::Graveyard
			&& Event.SourceLocation != ETCGCardLocation::Banish))
	{
		return;
	}

	TArray<FTCGCardPresentationEvent>& PileEntries = ActivePilePresentationOverrides.FindOrAdd(
		MakePilePresentationKey(Event.OwnerPlayerIndex, Event.SourceLocation));

	// Keep every different source from the same chain. Re-registering the same card
	// only updates its snapshot and ordering; it must not erase its pile neighbours.
	PileEntries.RemoveAll([&Event](const FTCGCardPresentationEvent& ExistingEvent)
	{
		return ExistingEvent.CardInstanceId == Event.CardInstanceId
			&& ExistingEvent.ChainSerial == Event.ChainSerial;
	});
	PileEntries.Add(Event);
	PileEntries.Sort([](const FTCGCardPresentationEvent& A, const FTCGCardPresentationEvent& B)
	{
		if (A.ChainSerial != B.ChainSerial)
		{
			return A.SequenceSerial < B.SequenceSerial;
		}
		return A.ChainIndex < B.ChainIndex;
	});
}

bool ATCG_PlayerController::RemovePilePresentationOverridesForChain(const int32 ChainSerial)
{
	if (ChainSerial == INDEX_NONE)
	{
		return false;
	}

	bool bRemovedAny = false;
	for (auto PileIt = ActivePilePresentationOverrides.CreateIterator(); PileIt; ++PileIt)
	{
		TArray<FTCGCardPresentationEvent>& PileEntries = PileIt.Value();
		bRemovedAny |= PileEntries.RemoveAll([ChainSerial](const FTCGCardPresentationEvent& Entry)
		{
			return Entry.ChainSerial == ChainSerial;
		}) > 0;
		if (PileEntries.IsEmpty())
		{
			PileIt.RemoveCurrent();
		}
	}
	return bRemovedAny;
}

bool ATCG_PlayerController::RemovePilePresentationOverridesForCard(const FGuid& CardInstanceId)
{
	if (!CardInstanceId.IsValid())
	{
		return false;
	}

	bool bRemovedAny = false;
	for (auto PileIt = ActivePilePresentationOverrides.CreateIterator(); PileIt; ++PileIt)
	{
		TArray<FTCGCardPresentationEvent>& PileEntries = PileIt.Value();
		bRemovedAny |= PileEntries.RemoveAll([&CardInstanceId](const FTCGCardPresentationEvent& Entry)
		{
			return Entry.CardInstanceId == CardInstanceId;
		}) > 0;
		if (PileEntries.IsEmpty())
		{
			PileIt.RemoveCurrent();
		}
	}
	return bRemovedAny;
}

bool ATCG_PlayerController::HasQueuedOrActiveCardPresentationForChain(const int32 ChainSerial) const
{
	if (ChainSerial == INDEX_NONE)
	{
		return false;
	}
	if (bCardPresentationActive && ActiveCardPresentationChainSerial == ChainSerial)
	{
		return true;
	}

	const TArray<FTCGCardPresentationEvent>* ChainEvents =
		ActiveChainLinkPresentationEvents.Find(ChainSerial);
	auto DoesMovementCarryChainBadge = [ChainEvents](const FTCGCardPresentationEvent& MovementEvent)
	{
		if (!ChainEvents || MovementEvent.Kind != ETCGCardPresentationKind::CardMoved)
		{
			return false;
		}
		return ChainEvents->ContainsByPredicate(
			[&MovementEvent](const FTCGCardPresentationEvent& ChainEvent)
			{
				return ChainEvent.CardInstanceId == MovementEvent.CardInstanceId
					|| (ChainEvent.SourceLocation == ETCGCardLocation::Board
						&& ChainEvent.SourceStackId.IsValid()
						&& ChainEvent.SourceStackId == MovementEvent.SourceStackId);
			});
	};

	if (bCardMovementAwaitingTravelCompletion
		&& DoesMovementCarryChainBadge(ActiveCardMovementEvent))
	{
		return true;
	}
	return PendingCardPresentations.ContainsByPredicate(
		[ChainSerial, &DoesMovementCarryChainBadge](const FTCGCardPresentationEvent& PendingEvent)
		{
			return PendingEvent.ChainSerial == ChainSerial
				|| DoesMovementCarryChainBadge(PendingEvent);
		});
}

bool ATCG_PlayerController::HasQueuedOrActiveCardPresentationForChainLink(
	const int32 ChainSerial,
	const int32 ChainIndex) const
{
	if (ChainSerial == INDEX_NONE || ChainIndex <= 0)
	{
		return false;
	}

	if (bCardPresentationActive
		&& ActiveCardPresentationChainSerial == ChainSerial
		&& ActiveCardPresentationChainIndex == ChainIndex)
	{
		return true;
	}

	const TArray<FTCGCardPresentationEvent>* ChainEvents =
		ActiveChainLinkPresentationEvents.Find(ChainSerial);
	const FTCGCardPresentationEvent* LinkEvent = ChainEvents
		? ChainEvents->FindByPredicate([ChainIndex](const FTCGCardPresentationEvent& Event)
		{
			return Event.ChainIndex == ChainIndex;
		})
		: nullptr;
	const auto DoesMovementCarryLinkBadge = [LinkEvent](
		const FTCGCardPresentationEvent& MovementEvent)
	{
		if (!LinkEvent || MovementEvent.Kind != ETCGCardPresentationKind::CardMoved)
		{
			return false;
		}
		return LinkEvent->CardInstanceId == MovementEvent.CardInstanceId
			|| (LinkEvent->SourceLocation == ETCGCardLocation::Board
				&& LinkEvent->SourceStackId.IsValid()
				&& LinkEvent->SourceStackId == MovementEvent.SourceStackId);
	};

	if (bCardMovementAwaitingTravelCompletion
		&& DoesMovementCarryLinkBadge(ActiveCardMovementEvent))
	{
		return true;
	}

	return PendingCardPresentations.ContainsByPredicate(
		[ChainSerial, ChainIndex, &DoesMovementCarryLinkBadge](
			const FTCGCardPresentationEvent& PendingEvent)
		{
			return (PendingEvent.ChainSerial == ChainSerial
					&& PendingEvent.ChainIndex == ChainIndex)
				|| DoesMovementCarryLinkBadge(PendingEvent);
		});
}

void ATCG_PlayerController::TryFinalizeFinishedEffectPresentationChainLinks()
{
	bool bChangedPresentation = false;
	for (auto ChainIt = FinishedEffectPresentationChainLinkIndices.CreateIterator();
		ChainIt;
		++ChainIt)
	{
		const int32 ChainSerial = ChainIt.Key();
		TSet<int32>& FinishedLinkIndices = ChainIt.Value();
		for (auto LinkIt = FinishedLinkIndices.CreateIterator(); LinkIt; ++LinkIt)
		{
			const int32 ChainIndex = *LinkIt;
			if (HasQueuedOrActiveCardPresentationForChainLink(ChainSerial, ChainIndex))
			{
				continue;
			}

			if (TArray<FTCGCardPresentationEvent>* ChainEvents =
				ActiveChainLinkPresentationEvents.Find(ChainSerial))
			{
				bChangedPresentation |= ChainEvents->RemoveAll(
					[ChainIndex](const FTCGCardPresentationEvent& Event)
					{
						return Event.ChainIndex == ChainIndex;
					}) > 0;
				if (ChainEvents->IsEmpty())
				{
					ActiveChainLinkPresentationEvents.Remove(ChainSerial);
				}
			}

			for (auto PileIt = ActivePilePresentationOverrides.CreateIterator();
				PileIt;
				++PileIt)
			{
				TArray<FTCGCardPresentationEvent>& PileEntries = PileIt.Value();
				bChangedPresentation |= PileEntries.RemoveAll(
					[ChainSerial, ChainIndex](const FTCGCardPresentationEvent& Event)
					{
						return Event.ChainSerial == ChainSerial
							&& Event.ChainIndex == ChainIndex;
					}) > 0;
				if (PileEntries.IsEmpty())
				{
					PileIt.RemoveCurrent();
				}
			}
			LinkIt.RemoveCurrent();
		}

		if (FinishedLinkIndices.IsEmpty())
		{
			ChainIt.RemoveCurrent();
		}
	}

	if (bChangedPresentation)
	{
		if (const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr)
		{
			SyncCardVisualActorsFromGameState(*TCGGameState);
		}
		RefreshActiveChainLinkPresentations();
	}
}

void ATCG_PlayerController::TryFinalizeFinishedEffectPresentationChains()
{
	bool bChangedPresentation = false;
	for (auto FinishedIt = FinishedEffectPresentationChainSerials.CreateIterator(); FinishedIt; ++FinishedIt)
	{
		const int32 ChainSerial = *FinishedIt;
		if (HasQueuedOrActiveCardPresentationForChain(ChainSerial))
		{
			continue;
		}

		bChangedPresentation |= RemovePilePresentationOverridesForChain(ChainSerial);
		if (ActiveChainLinkPresentationEvents.Contains(ChainSerial))
		{
			RemoveChainLinkPresentationsForChain(ChainSerial);
			bChangedPresentation = true;
		}
		FinishedEffectPresentationChainLinkIndices.Remove(ChainSerial);
		FinishedIt.RemoveCurrent();
	}

	if (bChangedPresentation)
	{
		if (const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr)
		{
			// Removing an inner owner exposes the previous still-active pile card.
			SyncCardVisualActorsFromGameState(*TCGGameState);
		}
		RefreshActiveChainLinkPresentations();
	}
}

void ATCG_PlayerController::ClearPriorChainLinkPresentationsBeforeChain(const int32 NewChainSerial)
{
	bool bRemovedPresentation = false;
	for (auto ChainIt = ActiveChainLinkPresentationEvents.CreateIterator(); ChainIt; ++ChainIt)
	{
		if (ChainIt.Key() == NewChainSerial)
		{
			continue;
		}

		const int32 RemovedChainSerial = ChainIt.Key();
		ChainIt.RemoveCurrent();
		FinishedEffectPresentationChainLinkIndices.Remove(RemovedChainSerial);
		bRemovedPresentation = true;
	}

	if (bRemovedPresentation)
	{
		RefreshActiveChainLinkPresentations();
	}
}

void ATCG_PlayerController::RegisterChainLinkPresentation(const FTCGCardPresentationEvent& Event)
{
	if (Event.ChainSerial == INDEX_NONE || Event.ChainIndex <= 0 || !Event.CardInstanceId.IsValid())
	{
		return;
	}

	TArray<FTCGCardPresentationEvent>& ChainEvents =
		ActiveChainLinkPresentationEvents.FindOrAdd(Event.ChainSerial);
	ChainEvents.RemoveAll([&Event](const FTCGCardPresentationEvent& ExistingEvent)
	{
		return ExistingEvent.ChainIndex == Event.ChainIndex;
	});
	ChainEvents.Add(Event);
	ChainEvents.Sort([](const FTCGCardPresentationEvent& A, const FTCGCardPresentationEvent& B)
	{
		return A.ChainIndex < B.ChainIndex;
	});
	RefreshActiveChainLinkPresentations();
}

void ATCG_PlayerController::RemoveChainLinkPresentationsForChain(const int32 ChainSerial)
{
	if (ChainSerial != INDEX_NONE)
	{
		ActiveChainLinkPresentationEvents.Remove(ChainSerial);
	}
}

void ATCG_PlayerController::RefreshActiveChainLinkPresentations()
{
	for (const TPair<FGuid, TWeakObjectPtr<ATCG_CardVisualActor>>& ActorEntry : CardVisualActors)
	{
		if (ActorEntry.Value.IsValid())
		{
			ActorEntry.Value->ClearChainLinkPresentation();
		}
	}
	if (MatchHUDWidget)
	{
		MatchHUDWidget->ClearChainLinkPresentations();
	}

	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;

	TMap<int32, int32> HighestIndexByChain;
	TMap<FGuid, int32> NewestSequenceBySource;
	TMap<FGuid, int32> NewestChainBySource;
	for (const TPair<int32, TArray<FTCGCardPresentationEvent>>& ChainEntry
		: ActiveChainLinkPresentationEvents)
	{
		for (const FTCGCardPresentationEvent& Event : ChainEntry.Value)
		{
			int32& HighestIndex = HighestIndexByChain.FindOrAdd(Event.ChainSerial, INDEX_NONE);
			HighestIndex = FMath::Max(HighestIndex, Event.ChainIndex);
			int32& NewestSequence = NewestSequenceBySource.FindOrAdd(
				Event.CardInstanceId, INDEX_NONE);
			if (Event.SequenceSerial >= NewestSequence)
			{
				NewestSequence = Event.SequenceSerial;
				NewestChainBySource.Add(Event.CardInstanceId, Event.ChainSerial);
			}
		}
	}

	TMap<FGuid, TArray<FTCGChainLinkBadgePresentation>> BadgesByVisibleCard;
	TMap<FName, TArray<FGuid>> MovedPileCardsByPile;
	TMap<FGuid, FTCGCardPresentationEvent> MovedPileEventsByCard;
	for (const TPair<int32, TArray<FTCGCardPresentationEvent>>& ChainEntry
		: ActiveChainLinkPresentationEvents)
	{
		for (const FTCGCardPresentationEvent& Event : ChainEntry.Value)
		{
			// A later chain involving the same source supersedes its still-draining FIFO
			// badge. Multiple links from that source inside the new chain remain valid.
			if (NewestChainBySource.FindRef(Event.CardInstanceId) != Event.ChainSerial)
			{
				continue;
			}

			FGuid VisibleCardId = Event.CardInstanceId;
			const FTCGCardInstance* CurrentCard = TCGGameState
				? TCGGameState->FindCardInstance(Event.CardInstanceId)
				: nullptr;
			const bool bReplicatedMovementDeferred = CurrentCard
				&& ShouldDeferReplicatedPublicPileMovement(*CurrentCard);
			const bool bSourcePresentedOnBoard = bReplicatedMovementDeferred
				? Event.SourceLocation == ETCGCardLocation::Board
				: (CurrentCard
					? CurrentCard->Location == ETCGCardLocation::Board
					: Event.SourceLocation == ETCGCardLocation::Board);
			if (bSourcePresentedOnBoard)
			{
				// Printed and gained effects belong to their real source for rules, but
				// their badge belongs to the visible active Unit on top of that stack.
				const FGuid SourceStackId = bReplicatedMovementDeferred
					? Event.SourceStackId
					: (CurrentCard ? CurrentCard->StackId : Event.SourceStackId);
				const FName SourceZoneId = bReplicatedMovementDeferred
					? Event.SourceZoneId
					: (CurrentCard ? CurrentCard->ZoneId : Event.SourceZoneId);
				const FTCGCardInstance* TopCard = SourceStackId.IsValid() && TCGGameState
					? TCGGameState->FindTopCardInStack(SourceStackId)
					: nullptr;
				if (!TopCard && TCGGameState && !SourceZoneId.IsNone())
				{
					// The reliable activation cue can beat the replicated stack id. A field
					// zone contains only one stack, so its active card is the safe fallback.
					TopCard = TCGGameState->FindTopCardInZone(SourceZoneId);
				}
				if (TopCard)
				{
					VisibleCardId = TopCard->CardInstanceId;
				}
			}

			FTCGChainLinkBadgePresentation Badge;
			Badge.ChainSerial = Event.ChainSerial;
			Badge.ChainIndex = Event.ChainIndex;
			Badge.bIsLatestChainLink =
				HighestIndexByChain.FindRef(Event.ChainSerial) == Event.ChainIndex;
			BadgesByVisibleCard.FindOrAdd(VisibleCardId).Add(Badge);

			if (MatchHUDWidget && CurrentCard
				&& CurrentCard->Location == ETCGCardLocation::Hand)
			{
				MatchHUDWidget->SetHandCardChainLinkPresentation(
					Event.CardInstanceId,
					Event.ChainSerial,
					Event.ChainIndex,
					Badge.bIsLatestChainLink);
			}

			if (CurrentCard
				&& !bReplicatedMovementDeferred
				&& (CurrentCard->Location == ETCGCardLocation::Graveyard
					|| CurrentCard->Location == ETCGCardLocation::Banish)
				&& CurrentCard->Location != Event.SourceLocation)
			{
				const FName PileKey = MakePilePresentationKey(
					CurrentCard->OwnerPlayerIndex, CurrentCard->Location);
				MovedPileCardsByPile.FindOrAdd(PileKey).AddUnique(Event.CardInstanceId);
				MovedPileEventsByCard.Add(Event.CardInstanceId, Event);
			}
		}
	}

	for (TPair<FGuid, TArray<FTCGChainLinkBadgePresentation>>& BadgeEntry
		: BadgesByVisibleCard)
	{
		BadgeEntry.Value.Sort([](
			const FTCGChainLinkBadgePresentation& A,
			const FTCGChainLinkBadgePresentation& B)
		{
			if (A.ChainSerial != B.ChainSerial)
			{
				return A.ChainSerial < B.ChainSerial;
			}
			return A.ChainIndex < B.ChainIndex;
		});
		if (const TWeakObjectPtr<ATCG_CardVisualActor>* Actor = CardVisualActors.Find(BadgeEntry.Key);
			Actor && Actor->IsValid())
		{
			Actor->Get()->SetChainLinkPresentations(BadgeEntry.Value);
		}
		if (MatchHUDWidget)
		{
			MatchHUDWidget->SetTravelCardChainLinkPresentations(
				BadgeEntry.Key,
				BadgeEntry.Value);
		}
	}

	// A committed source can move while lower links still resolve. Move its visual
	// immediately to a compact pile fan so the badge follows it instead of remaining
	// hidden beneath the Unit that replaced it on the field.
	for (const TPair<FName, TArray<FGuid>>& PileEntry : MovedPileCardsByPile)
	{
		for (int32 FanIndex = 0; FanIndex < PileEntry.Value.Num(); ++FanIndex)
		{
			const FGuid& CardId = PileEntry.Value[FanIndex];
			const FTCGCardPresentationEvent* Event = MovedPileEventsByCard.Find(CardId);
			const FTCGCardInstance* CurrentCard = TCGGameState
				? TCGGameState->FindCardInstance(CardId)
				: nullptr;
			const TWeakObjectPtr<ATCG_CardVisualActor>* Actor = CardVisualActors.Find(CardId);
			if (!Event || !CurrentCard || !Actor || !Actor->IsValid())
			{
				continue;
			}
			if (ReplicatedMovementDeferredCardIds.Contains(CardId)
				|| StatPresentationOwnedCardIds.Contains(CardId)
				|| MovementPresentationOwnedCardIds.Contains(CardId))
			{
				continue;
			}
			if (Actor->Get()->IsPresentationAnimating())
			{
				Actor->Get()->CancelPresentation();
			}
			const ETCGCardZoneType ZoneType = CurrentCard->Location == ETCGCardLocation::Graveyard
				? ETCGCardZoneType::Graveyard
				: ETCGCardZoneType::Banish;
			MoveCardVisualActorToPileChainFan(
				*Actor->Get(),
				CurrentCard->OwnerPlayerIndex,
				ZoneType,
				FanIndex,
				PileEntry.Value.Num());
			Actor->Get()->SetPlacedVisualState();
		}
	}
}

float ATCG_PlayerController::StartEffectCardPresentation(const FTCGCardPresentationEvent& Event)
{
	FTCGCardWidgetData CardData;
	FTCGCardInstance CardSnapshot;
	if (!BuildPresentationCardData(Event, CardData, CardSnapshot))
	{
		return FMath::Max(0.05f, Event.DurationSeconds);
	}

	const float EffectSeconds = FMath::Max(0.20f, Event.DurationSeconds);
	if (Event.SourceLocation == ETCGCardLocation::Hand)
	{
		if (MatchHUDWidget)
		{
			MatchHUDWidget->PlayHandEffectActivation(
				CardData,
				Event.OwnerPlayerIndex == ResolveLocalPlayerIndex(),
				EffectSeconds,
				Event.ChainSerial,
				Event.ChainIndex,
				true);
			RefreshActiveChainLinkPresentations();
		}
		return EffectSeconds;
	}

	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (!TCGGameState)
	{
		return EffectSeconds;
	}

	if (Event.SourceLocation == ETCGCardLocation::Graveyard
		|| Event.SourceLocation == ETCGCardLocation::Banish)
	{
		AddPilePresentationOverride(Event);
	}

	SyncCardVisualActorsFromGameState(*TCGGameState);
	ATCG_CardVisualActor* CardActor = GetOrCreateCardVisualActor(CardData);
	if (!CardActor)
	{
		return EffectSeconds;
	}

	if (Event.SourceLocation == ETCGCardLocation::Board)
	{
		if (!Event.SourceZoneId.IsNone() && !CardActor->IsPresentationAnimating())
		{
			int32 TopStackIndex = FMath::Max(0, Event.SourceStackIndex);
			for (const FTCGCardInstance& StackCard : TCGGameState->MatchCards)
			{
				if (StackCard.Location == ETCGCardLocation::Board
					&& StackCard.ZoneId == Event.SourceZoneId)
				{
					TopStackIndex = FMath::Max(TopStackIndex, StackCard.StackIndex);
				}
			}
			MoveCardVisualActorToStackedFieldZone(
				*CardActor,
				Event.SourceZoneId,
				Event.OwnerPlayerIndex,
				FMath::Max(0, Event.SourceStackIndex),
				TopStackIndex);
		}
	}
	else if (Event.SourceLocation == ETCGCardLocation::Graveyard
		|| Event.SourceLocation == ETCGCardLocation::Banish)
	{
		// Replicated final state may have already begun a Board slam for a card
		// whose activation snapshot belongs to this pile. Restore/cancel that motion
		// and present the activation from its authoritative pre-resolution location.
		if (CardActor->IsPresentationAnimating())
		{
			CardActor->CancelPresentation();
		}
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}

	const bool bRuntimeBurnTick = Event.EffectId == RuntimeBurnTickEffectId;
	const bool bRuntimeDeathmark = Event.EffectId == RuntimeDeathmarkEffectId;
	if (bRuntimeDeathmark)
	{
		CardActor->PlayDeathmarkStatusImpactPresentation();
	}

	// Runtime statuses communicate activation through their own badge impact.
	// Their self-sourced chain entries must not lift or scale the entire card.
	if (!bRuntimeBurnTick && !bRuntimeDeathmark)
	{
		CardActor->PlayEffectActivationPresentation(EffectSeconds);
	}
	RefreshActiveChainLinkPresentations();
	return FMath::Max(
		(bRuntimeBurnTick || bRuntimeDeathmark)
			? TCGPresentationTiming::StatusBadgeImpactDurationSeconds
			: EffectSeconds,
		CardActor->GetRemainingPresentationDurationSeconds());
}

void ATCG_PlayerController::ClearCardPresentationOverrides()
{
	bClearCardPresentationOverridesWhenIdle = false;
	ActivePilePresentationOverrides.Reset();
	ActiveChainLinkPresentationEvents.Reset();
	ActiveEffectPresentationChainSerials.Reset();
	FinishedEffectPresentationChainSerials.Reset();
	FinishedEffectPresentationChainLinkIndices.Reset();
	ActiveCardPresentationChainSerial = INDEX_NONE;
	ActiveCardPresentationChainIndex = INDEX_NONE;
	if (MatchHUDWidget)
	{
		MatchHUDWidget->ClearChainLinkPresentations();
		MatchHUDWidget->ClearOpponentHandEffectReveal();
	}
	for (const TPair<FGuid, TWeakObjectPtr<ATCG_CardVisualActor>>& ActorEntry : CardVisualActors)
	{
		if (ActorEntry.Value.IsValid())
		{
			ActorEntry.Value->ClearChainLinkPresentation();
		}
	}

	if (const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr)
	{
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}
}

void ATCG_PlayerController::EnqueueClientDrawPresentation(
	const int32 PresentationSerial,
	const int32 DrawingPlayerIndex,
	const int32 DrawCount,
	const int32 ResultingHandCount,
	const ETCGDrawPresentationReason PresentationReason,
	const TArray<FTCGDrawCardPresentationSnapshot>& VisibleCards,
	const bool bAuthoritative)
{
	const bool bEmptyPlacementDraw =
		PresentationReason == ETCGDrawPresentationReason::PlacementTurn && DrawCount == 0;
	bReceivedAuthoritativeDrawPresentation |= bAuthoritative;
	if (!IsLocalPlayerController()
		|| (DrawCount <= 0 && !bEmptyPlacementDraw)
		|| SeenDrawPresentationSerials.Contains(PresentationSerial))
	{
		return;
	}
	if (PresentationReason == ETCGDrawPresentationReason::OpeningHand
		&& OpeningDrawPresentationPlayers.Contains(DrawingPlayerIndex))
	{
		return;
	}

	SeenDrawPresentationSerials.Add(PresentationSerial);
	if (PresentationReason == ETCGDrawPresentationReason::OpeningHand)
	{
		OpeningDrawPresentationPlayers.Add(DrawingPlayerIndex);
	}
	FTCGPendingClientDrawPresentation& Pending = PendingDrawPresentations.AddDefaulted_GetRef();
	Pending.PresentationSerial = PresentationSerial;
	Pending.DrawingPlayerIndex = DrawingPlayerIndex;
	Pending.DrawCount = DrawCount;
	Pending.ResultingHandCount = ResultingHandCount;
	Pending.PresentationReason = PresentationReason;
	Pending.VisibleCards = VisibleCards;
	TryDispatchPendingDrawPresentations();
}

void ATCG_PlayerController::TryDispatchPendingDrawPresentations()
{
	if (!IsLocalPlayerController() || !MatchHUDWidget || !GetWorld())
	{
		return;
	}
	if (bCardPresentationActive || !PendingCardPresentations.IsEmpty())
	{
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	if (!TCGGameState)
	{
		return;
	}

	for (int32 PendingIndex = 0; PendingIndex < PendingDrawPresentations.Num();)
	{
		FTCGPendingClientDrawPresentation& Pending = PendingDrawPresentations[PendingIndex];
		// Do not classify a private draw until this controller has an authoritative
		// player identity. Falling back to LocalPlayerIndex (0) here can make a late
		// Player 2 client treat Player 1's hidden draw as its own while channels are
		// still opening.
		const ATCG_PlayerState* LocalPlayerState = GetPlayerState<ATCG_PlayerState>();
		const bool bHasAuthoritativeLocalPlayerIndex =
			AssignedLocalPlayerIndex != INDEX_NONE
			|| (LocalPlayerState
				&& TCGGameState->IsValidPlayerIndex(LocalPlayerState->PlayerIndex));
		if (!bHasAuthoritativeLocalPlayerIndex)
		{
			return;
		}

		const int32 ResolvedLocalPlayerIndex = ResolveLocalPlayerIndex();
		const bool bLocalPlayerDraw = Pending.DrawingPlayerIndex == ResolvedLocalPlayerIndex;
		TArray<FTCGDrawCardPresentationSnapshot> VisibleSnapshots = Pending.VisibleCards;
		TSet<FGuid> UniqueVisibleIds;
		bool bHasCompleteUniqueSnapshot = VisibleSnapshots.Num() == Pending.DrawCount;
		for (const FTCGDrawCardPresentationSnapshot& Snapshot : VisibleSnapshots)
		{
			if (!Snapshot.CardInstanceId.IsValid()
				|| Snapshot.CardDefinitionId.IsNone()
				|| UniqueVisibleIds.Contains(Snapshot.CardInstanceId))
			{
				bHasCompleteUniqueSnapshot = false;
				break;
			}
			UniqueVisibleIds.Add(Snapshot.CardInstanceId);
		}

		if (bLocalPlayerDraw && !bHasCompleteUniqueSnapshot)
		{
			TArray<FTCGCardInstance> LocalHandCards;
			TCGGameState->GetCardsInHand(Pending.DrawingPlayerIndex, LocalHandCards);
			if (LocalHandCards.Num() < Pending.DrawCount)
			{
				++PendingIndex;
				continue;
			}
			VisibleSnapshots.Reset(Pending.DrawCount);
			const int32 FirstDrawnIndex = LocalHandCards.Num() - Pending.DrawCount;
			for (int32 HandIndex = FirstDrawnIndex; HandIndex < LocalHandCards.Num(); ++HandIndex)
			{
				const FTCGCardInstance& HandCard = LocalHandCards[HandIndex];
				FTCGDrawCardPresentationSnapshot& Snapshot = VisibleSnapshots.AddDefaulted_GetRef();
				Snapshot.CardInstanceId = HandCard.CardInstanceId;
				Snapshot.CardDefinitionId = HandCard.CardDefinitionId;
				if (const UTCG_CardDefinition* CardDefinition =
					TCGGameState->FindDebugCardDefinitionById(HandCard.CardDefinitionId))
				{
					Snapshot.CardName = CardDefinition->DisplayName;
					Snapshot.CardArtPath = CardDefinition->CardArt.ToSoftObjectPath();
				}
				Snapshot.Element = HandCard.Element;
				Snapshot.Attack = TCGGameState->GetFinalAttack(HandCard.CardInstanceId);
				Snapshot.Defense = HandCard.BaseDefense;
				Snapshot.Cost = HandCard.Cost;
			}
		}

		TArray<FTCGCardWidgetData> VisibleCards;
		if (bLocalPlayerDraw)
		{
			VisibleCards.Reserve(VisibleSnapshots.Num());
			for (const FTCGDrawCardPresentationSnapshot& Snapshot : VisibleSnapshots)
			{
				// Build the log/flight card from immutable RPC data. In particular, do
				// not call BuildCardWidgetDataFromCard here: that function intentionally
				// consults the replicated match and local definition catalog, whose actor
				// channel/loading order is independent from this PlayerController RPC.
				FTCGCardWidgetData CardData;
				CardData.CardInstanceId = Snapshot.CardInstanceId;
				CardData.CardDefinitionId = Snapshot.CardDefinitionId;
				CardData.CardName = !Snapshot.CardName.IsEmpty()
					? Snapshot.CardName
					: FText::FromName(Snapshot.CardDefinitionId);
				if (!Snapshot.CardArtPath.IsNull())
				{
					CardData.CardArt = LoadTCGCardArtworkCached(
						TSoftObjectPtr<UTexture2D>(Snapshot.CardArtPath));
				}
				// Backward-compatible fallback for debug snapshots or assets authored
				// without presentation metadata. A valid authoritative snapshot from the
				// current catalog takes the self-contained path above.
				if (!CardData.CardArt)
				{
					if (const UTCG_CardDefinition* CardDefinition =
						TCGGameState->FindDebugCardDefinitionById(Snapshot.CardDefinitionId))
					{
						CardData.CardArt = LoadTCGCardArtworkCached(CardDefinition->CardArt);
						if (Snapshot.CardName.IsEmpty() && !CardDefinition->DisplayName.IsEmpty())
						{
							CardData.CardName = CardDefinition->DisplayName;
						}
					}
				}
				if (!CardData.CardArt)
				{
					CardData.CardArt = ResolveTCGCardArtwork(
						Snapshot.CardDefinitionId,
						Snapshot.Element);
				}
				CardData.Attack = Snapshot.Attack;
				CardData.PrintedAttack = Snapshot.Attack;
				CardData.Defense = Snapshot.Defense;
				CardData.PrintedDefense = Snapshot.Defense;
				CardData.Cost = Snapshot.Cost;
				CardData.Element = GetCardElementName(Snapshot.Element);
				CardData.HandIndex = INDEX_NONE;
				CardData.StackCount = 1;
				CardData.MaterialCount = 0;
				CardData.bIsTopCard = true;
				CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Hand", "Hand");
				CardData.bIsPlayable = false;
				CardData.bIsFaceDown = false;
				VisibleCards.Add(MoveTemp(CardData));
			}
			if (VisibleCards.Num() != Pending.DrawCount)
			{
				++PendingIndex;
				continue;
			}
		}

		FVector2D DeckWidgetPosition(-1.0f, -1.0f);
		ProjectDeckToWidgetPosition(Pending.DrawingPlayerIndex, DeckWidgetPosition);
		MatchHUDWidget->QueueDrawPresentation(
			Pending.PresentationSerial,
			bLocalPlayerDraw,
			VisibleCards,
			Pending.DrawCount,
			Pending.ResultingHandCount,
			Pending.PresentationReason,
			DeckWidgetPosition);
		AppendDrawPresentationActivity(Pending, VisibleCards);
		PendingDrawPresentations.RemoveAt(PendingIndex);
	}
}

void ATCG_PlayerController::QueueOpeningDrawFallbackIfNeeded(
	const ATCG_GameState& TCGGameState,
	const FTCGMatchHUDWidgetData& NewHUDData)
{
	// Reliable owner/observer RPCs are the source of truth in network matches.
	// A GameState RepNotify may beat the PlayerController channel for a joining
	// client; allowing this speculative fallback to enqueue first causes the later
	// self-contained RPC to be discarded by OpeningDrawPresentationPlayers. Keep
	// this recovery path only for the standalone HUD/debug flow that has no remote
	// channel to wait for.
	if (GetNetMode() != NM_Standalone)
	{
		return;
	}

	if (bObservedMeaningfulMatchSnapshot || TCGGameState.MatchCards.IsEmpty())
	{
		return;
	}

	bObservedMeaningfulMatchSnapshot = true;
	const bool bOpeningWindow = TCGGameState.RoundNumber == 1
		&& TCGGameState.PlacementStepIndex == 0
		&& (TCGGameState.CurrentPhase == ETCGMatchPhase::RoundStart
			|| TCGGameState.CurrentPhase == ETCGMatchPhase::Placement);
	if (bReceivedAuthoritativeDrawPresentation || !bOpeningWindow)
	{
		return;
	}

	TArray<FTCGDrawCardPresentationSnapshot> LocalOpeningCards;
	LocalOpeningCards.Reserve(NewHUDData.LocalHand.Cards.Num());
	for (const FTCGCardWidgetData& CardData : NewHUDData.LocalHand.Cards)
	{
		FTCGDrawCardPresentationSnapshot& Snapshot = LocalOpeningCards.AddDefaulted_GetRef();
		Snapshot.CardInstanceId = CardData.CardInstanceId;
		Snapshot.CardDefinitionId = CardData.CardDefinitionId;
		Snapshot.CardName = CardData.CardName;
		if (const UTCG_CardDefinition* CardDefinition =
			TCGGameState.FindDebugCardDefinitionById(CardData.CardDefinitionId))
		{
			Snapshot.CardArtPath = CardDefinition->CardArt.ToSoftObjectPath();
		}
		else if (CardData.CardArt)
		{
			Snapshot.CardArtPath = FSoftObjectPath(CardData.CardArt->GetPathName());
		}
		if (const FTCGCardInstance* Card =
			TCGGameState.FindCardInstance(CardData.CardInstanceId))
		{
			Snapshot.Element = Card->Element;
		}
		Snapshot.Attack = CardData.Attack;
		Snapshot.Defense = CardData.Defense;
		Snapshot.Cost = CardData.Cost;
	}
	if (!LocalOpeningCards.IsEmpty())
	{
		EnqueueClientDrawPresentation(
			-1,
			ResolveLocalPlayerIndex(),
			LocalOpeningCards.Num(),
			LocalOpeningCards.Num(),
			ETCGDrawPresentationReason::OpeningHand,
			LocalOpeningCards,
			false);
	}

	if (NewHUDData.OpponentHandCount > 0)
	{
		EnqueueClientDrawPresentation(
			-2,
			1 - ResolveLocalPlayerIndex(),
			NewHUDData.OpponentHandCount,
			NewHUDData.OpponentHandCount,
			ETCGDrawPresentationReason::OpeningHand,
			TArray<FTCGDrawCardPresentationSnapshot>(),
			false);
	}
}

bool ATCG_PlayerController::ProjectDeckToWidgetPosition(
	const int32 DrawingPlayerIndex,
	FVector2D& OutWidgetPosition) const
{
	OutWidgetPosition = FVector2D(-1.0f, -1.0f);
	// Opening-hand events are emitted in the same frame that the board camera is
	// installed. Its projection matrix is not stable until the first few ticks,
	// so use the HUD's resolution-aware deck-side fallback for that initial deal.
	if (!GetWorld() || GetWorld()->GetTimeSeconds() < 0.25f)
	{
		return false;
	}

	ATCG_CardZoneActor* DeckZoneActor = nullptr;
	if (!FindPileZoneActor(DrawingPlayerIndex, ETCGCardZoneType::Deck, DeckZoneActor) || !DeckZoneActor)
	{
		return false;
	}

	return UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
		const_cast<ATCG_PlayerController*>(this),
		DeckZoneActor->GetActorLocation(),
		OutWidgetPosition,
		false);
}

void ATCG_PlayerController::CreateMatchHUD()
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	if (MatchHUDWidget)
	{
		MatchHUDWidget->OnCardTravelPresentationFinished().RemoveAll(this);
		MatchHUDWidget->OnCardTravelPresentationFinished().AddUObject(
			this,
			&ATCG_PlayerController::HandleCardTravelPresentationFinished);
		CreateActivityLog();
		TryStartNextCardPresentation();
		return;
	}

	TSubclassOf<UTCGMatchHUDWidgetBase> HUDClass = MatchHUDWidgetClass;
	if (bUsePolishedNativeHUD || !HUDClass)
	{
		HUDClass = UTCGMatchHUDWidgetBase::StaticClass();
	}

	MatchHUDWidget = CreateWidget<UTCGMatchHUDWidgetBase>(this, HUDClass);
	if (MatchHUDWidget)
	{
		MatchHUDWidget->OnHUDHandCardSelected.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDHandCardSelected);
		MatchHUDWidget->OnHUDHandCardPressed.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDHandCardPressed);
		MatchHUDWidget->OnHUDHandCardReleased.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDHandCardReleased);
		MatchHUDWidget->OnHUDChoiceCardToggled.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDChoiceCardToggled);
		MatchHUDWidget->OnHUDChoiceConfirmed.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDChoiceConfirmed);
		MatchHUDWidget->OnHUDChoiceCancelled.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDChoiceCancelled);
		MatchHUDWidget->OnHUDManualActivationRequested.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDManualActivationRequested);
		MatchHUDWidget->OnHUDEndTurnRequested.AddUniqueDynamic(this, &ATCG_PlayerController::HandleHUDEndTurnRequested);
		MatchHUDWidget->OnCardTravelPresentationFinished().RemoveAll(this);
		MatchHUDWidget->OnCardTravelPresentationFinished().AddUObject(
			this,
			&ATCG_PlayerController::HandleCardTravelPresentationFinished);
		// Keep the HUD in the local player's game layer so presentation-only card
		// faces can temporarily render above it. AddToViewport would place the HUD
		// in a separate global layer that always covers screen-space world widgets.
		MatchHUDWidget->AddToPlayerScreen(0);
		TryDispatchPendingDrawPresentations();
		TryStartNextCardPresentation();
		RefreshPlayerChoicePresentation();
	}
	CreateActivityLog();
}

void ATCG_PlayerController::CreateActivityLog()
{
	if (!IsLocalPlayerController() || ActivityLogWidget)
	{
		return;
	}

	ActivityLogWidget = CreateWidget<UTCGActivityLogWidgetBase>(
		this,
		UTCGActivityLogWidgetBase::StaticClass());
	if (ActivityLogWidget)
	{
		ActivityLogWidget->OnCardSelected.AddUniqueDynamic(
			this,
			&ATCG_PlayerController::HandleActivityLogCardSelected);
		// The independent rail stays interactive during choices and pile browsing;
		// its narrow right anchor never blocks the centered modal content.
		ActivityLogWidget->AddToViewport(2);
	}
}

void ATCG_PlayerController::CreateFrontEnd()
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	if (!FrontEndWidget)
	{
		FrontEndWidget = CreateWidget<UTCGFrontEndWidget>(
			this,
			UTCGFrontEndWidget::StaticClass());
		if (FrontEndWidget)
		{
			FrontEndWidget->OnPlayRequested.AddUniqueDynamic(
				this,
				&ATCG_PlayerController::HandleFrontEndPlayRequested);
			FrontEndWidget->OnDeckBuilderRequested.AddUniqueDynamic(
				this,
				&ATCG_PlayerController::HandleFrontEndDeckBuilderRequested);
			FrontEndWidget->AddToPlayerScreen(100);
		}
	}

	if (FrontEndWidget)
	{
		FrontEndWidget->SetVisibility(ESlateVisibility::Visible);
		RefreshFrontEndSavedDeckStatus();
		ApplyMenuInputMode(FrontEndWidget);
	}
}

void ATCG_PlayerController::ShowFrontEnd(
	const FText& StatusMessage,
	const bool bIsError)
{
	CreateFrontEnd();
	if (!FrontEndWidget)
	{
		return;
	}

	if (DeckBuilderWidget)
	{
		DeckBuilderWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (ActivityLogWidget)
	{
		ActivityLogWidget->SetVisibility(ESlateVisibility::Collapsed);
	}

	FrontEndWidget->SetVisibility(ESlateVisibility::Visible);
	RefreshFrontEndSavedDeckStatus();
	if (!StatusMessage.IsEmpty())
	{
		const FText Message = bIsError
			? FText::Format(
				NSLOCTEXT("TCGFrontEnd", "StartErrorFormat", "START FAILED  •  {0}"),
				StatusMessage)
			: StatusMessage;
		FrontEndWidget->SetSavedDeckStatus(Message);
	}
	ApplyMenuInputMode(FrontEndWidget);
}

void ATCG_PlayerController::RefreshFrontEndSavedDeckStatus()
{
	if (!FrontEndWidget)
	{
		return;
	}

	FString FailureReason;
	UTCG_DeckSaveGame* SavedDeck = UTCG_DeckSaveGame::LoadSavedDeck(FailureReason);
	bool bCanPlay = SavedDeck != nullptr;
	ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	bFrontEndAwaitingCatalog = bCanPlay && !TCGGameState;
	if (bCanPlay)
	{
		bCanPlay = ValidateSavedDeckAgainstLocalCatalog(
			TCGGameState,
			*SavedDeck,
			FailureReason);
	}

	FrontEndWidget->SetPlayEnabled(bCanPlay);
	if (bCanPlay)
	{
		FrontEndWidget->SetSavedDeckStatus(FText::Format(
			NSLOCTEXT(
				"TCGFrontEnd",
				"SavedDeckReadyFormat",
				"{0}  •  MAIN {1}/30  •  EXTRA {2}/3  •  READY"),
			FText::FromString(SavedDeck->DeckName),
			FText::AsNumber(SavedDeck->MainDeckCardIds.Num()),
			FText::AsNumber(SavedDeck->ExtraDeckCardIds.Num())));
	}
	else
	{
		FrontEndWidget->SetSavedDeckStatus(FailureReason.IsEmpty()
			? NSLOCTEXT(
				"TCGFrontEnd",
				"NoSavedDeck",
				"BUILD AND SAVE A 30-CARD MAIN DECK + 3-CARD EXTRA DECK TO PLAY")
			: FText::FromString(FailureReason));
	}
}

void ATCG_PlayerController::ShowPendingMatchHUD()
{
	if (FrontEndWidget)
	{
		FrontEndWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (DeckBuilderWidget)
	{
		DeckBuilderWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	CreateMatchHUD();
	if (MatchHUDWidget)
	{
		// Only authored HUD children should enter Slate's hit-test grid. The
		// viewport-sized wrapper must pass blank-space clicks through to board actors.
		MatchHUDWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	if (ActivityLogWidget)
	{
		// The log is a viewport-sized wrapper around a narrow right rail. A Visible
		// wrapper wins Slate hit testing over the match HUD and blocks choice cards,
		// wheel scrolling, and KEEP HAND across the entire screen.
		ActivityLogWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	ApplyMatchInputMode();
}

void ATCG_PlayerController::EnterLiveMatchUI()
{
	ShowPendingMatchHUD();
	RefreshMatchHUDFromGameState();
	TryDispatchPendingDrawPresentations();
	TryStartNextCardPresentation();
}

void ATCG_PlayerController::ApplyMenuInputMode(UUserWidget* FocusWidget)
{
	(void)FocusWidget;
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;

	FInputModeUIOnly InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);
}

void ATCG_PlayerController::ApplyMatchInputMode()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;

	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);
}

void ATCG_PlayerController::ShowDeckBuilder()
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (TCGGameState && TCGGameState->DebugCardDefinitions.IsEmpty())
	{
		TCGGameState->LoadCardDefinitionsFromDataFolder();
	}

	if (!DeckBuilderWidget)
	{
		DeckBuilderWidget = CreateWidget<UTCGDeckBuilderWidget>(
			this,
			UTCGDeckBuilderWidget::StaticClass());
		if (DeckBuilderWidget)
		{
			DeckBuilderWidget->OnBackRequested.AddUniqueDynamic(
				this,
				&ATCG_PlayerController::HandleDeckBuilderBackRequested);
			DeckBuilderWidget->OnSaveRequested.AddUniqueDynamic(
				this,
				&ATCG_PlayerController::HandleDeckBuilderSaveRequested);
			DeckBuilderWidget->OnDeckSelectionRequested.AddUniqueDynamic(
				this,
				&ATCG_PlayerController::HandleDeckBuilderDeckSelectionRequested);
			DeckBuilderWidget->OnDeleteDeckRequested.AddUniqueDynamic(
				this,
				&ATCG_PlayerController::HandleDeckBuilderDeleteDeckRequested);
			DeckBuilderWidget->AddToPlayerScreen(110);
		}
	}
	if (!DeckBuilderWidget)
	{
		ShowFrontEnd(
			NSLOCTEXT("TCGFrontEnd", "BuilderCreationFailed", "The deck builder could not be opened."),
			true);
		return;
	}

	TArray<UTCG_CardDefinition*> Catalog;
	if (TCGGameState)
	{
		Catalog.Reserve(TCGGameState->DebugCardDefinitions.Num());
		for (UTCG_CardDefinition* Definition : TCGGameState->DebugCardDefinitions)
		{
			if (Definition)
			{
				Catalog.Add(Definition);
			}
		}
	}
	DeckBuilderWidget->SetCatalog(Catalog);
	RefreshDeckBuilderLibrary(true);

	if (Catalog.IsEmpty())
	{
		DeckBuilderWidget->SetStatusMessage(
			NSLOCTEXT("TCGDeckBuilder", "CatalogUnavailable", "No authored cards were found in /Game/Data."));
	}

	if (FrontEndWidget)
	{
		FrontEndWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (ActivityLogWidget)
	{
		ActivityLogWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	DeckBuilderWidget->SetVisibility(ESlateVisibility::Visible);
	ApplyMenuInputMode(DeckBuilderWidget);
}

void ATCG_PlayerController::RefreshDeckBuilderLibrary(const bool bLoadSelectedDeck)
{
	if (!DeckBuilderWidget)
	{
		return;
	}

	UTCG_DeckSaveGame* DeckLibrary = UTCG_DeckSaveGame::LoadOrCreate(this);
	if (!DeckLibrary)
	{
		DeckBuilderWidget->SetDeckLibrary(TArray<FString>(), FString());
		if (bLoadSelectedDeck)
		{
			DeckBuilderWidget->BeginNewDeckDraft();
		}
		DeckBuilderWidget->SetStatusMessage(NSLOCTEXT(
			"TCGDeckBuilder", "DeckLibraryUnavailable", "The saved deck library could not be opened."));
		return;
	}

	DeckBuilderWidget->SetDeckLibrary(
		DeckLibrary->GetDeckNames(),
		DeckLibrary->SelectedDeckName);
	if (!bLoadSelectedDeck)
	{
		return;
	}

	FTCGSavedDeckEntry SelectedDeck;
	FString FailureReason;
	if (DeckLibrary->GetSelectedDeck(SelectedDeck, FailureReason))
	{
		DeckBuilderWidget->SetEditingDeck(
			SelectedDeck.DeckName,
			SelectedDeck.MainDeckCardIds,
			SelectedDeck.ExtraDeckCardIds,
			true);
	}
	else
	{
		DeckBuilderWidget->BeginNewDeckDraft();
	}
}

void ATCG_PlayerController::HandleFrontEndPlayRequested()
{
	FString FailureReason;
	UTCG_DeckSaveGame* SavedDeck = UTCG_DeckSaveGame::LoadSavedDeck(FailureReason);
	if (!SavedDeck
		|| !ValidateSavedDeckAgainstLocalCatalog(
			GetWorld() ? GetWorld()->GetGameState<ATCG_GameState>() : nullptr,
			*SavedDeck,
			FailureReason))
	{
		ShowFrontEnd(FText::FromString(FailureReason), true);
		return;
	}

	if (FrontEndWidget)
	{
		FrontEndWidget->SetPlayEnabled(false);
		FrontEndWidget->SetSavedDeckStatus(
			NSLOCTEXT("TCGFrontEnd", "ValidatingDeck", "VALIDATING SAVED DECK…"));
	}

	// Expose the already-created HUD before sending the request so reliable
	// opening-draw presentations cannot complete unseen behind the menu.
	ShowPendingMatchHUD();
	ServerRequestStartMatchWithSavedDeck(
		SavedDeck->MainDeckCardIds,
		SavedDeck->ExtraDeckCardIds);
}

void ATCG_PlayerController::HandleFrontEndDeckBuilderRequested()
{
	ShowDeckBuilder();
}

void ATCG_PlayerController::HandleDeckBuilderBackRequested()
{
	ShowFrontEnd();
}

void ATCG_PlayerController::HandleDeckBuilderSaveRequested()
{
	if (!DeckBuilderWidget || !DeckBuilderWidget->IsDeckComplete())
	{
		if (DeckBuilderWidget)
		{
			DeckBuilderWidget->SetStatusMessage(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"IncompleteDeckSave",
					"Fill all 30 Main Deck slots and all 3 Extra Deck slots before saving."));
		}
		return;
	}

	const FString DeckName = DeckBuilderWidget->GetDeckName();
	if (DeckName.IsEmpty() || DeckName.Len() > 32)
	{
		DeckBuilderWidget->SetStatusMessage(NSLOCTEXT(
			"TCGDeckBuilder",
			"InvalidDeckNameSave",
			"Enter a deck name from 1 to 32 characters before saving."));
		return;
	}

	const FString PriorSavedDeckName = DeckBuilderWidget->GetActiveSavedDeckName();
	FString FailureReason;
	bool bSaved = UTCG_DeckSaveGame::SaveDeck(
		DeckName,
		DeckBuilderWidget->GetMainDeckCardIds(),
		DeckBuilderWidget->GetExtraDeckCardIds(),
		FailureReason);
	if (bSaved
		&& !PriorSavedDeckName.IsEmpty()
		&& !PriorSavedDeckName.Equals(DeckName, ESearchCase::IgnoreCase))
	{
		FString RenameFailureReason;
		if (!UTCG_DeckSaveGame::DeleteNamedDeck(PriorSavedDeckName, RenameFailureReason))
		{
			// The newly named deck is already safe on disk. Keep both entries and
			// report the cleanup problem instead of risking the successful save.
			FailureReason = FString::Printf(
				TEXT("Deck saved, but the old name could not be removed: %s"),
				*RenameFailureReason);
			bSaved = false;
		}
	}
	if (bSaved)
	{
		RefreshDeckBuilderLibrary(true);
		DeckBuilderWidget->SetStatusMessage(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "NamedDeckSaved", "{0} SAVED  -  READY TO PLAY"),
			FText::FromString(DeckName)));
	}
	else
	{
		DeckBuilderWidget->SetStatusMessage(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "DeckSaveFailed", "SAVE FAILED  -  {0}"),
			FText::FromString(FailureReason)));
	}
	RefreshFrontEndSavedDeckStatus();
}

void ATCG_PlayerController::HandleDeckBuilderDeckSelectionRequested(FString DeckName)
{
	DeckName.TrimStartAndEndInline();
	if (!DeckBuilderWidget || DeckName.IsEmpty())
	{
		return;
	}

	FString FailureReason;
	if (!UTCG_DeckSaveGame::SelectSavedDeck(DeckName, FailureReason))
	{
		DeckBuilderWidget->SetStatusMessage(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "DeckSelectFailed", "LOAD FAILED  -  {0}"),
			FText::FromString(FailureReason)));
		return;
	}

	RefreshDeckBuilderLibrary(true);
	DeckBuilderWidget->SetStatusMessage(FText::Format(
		NSLOCTEXT("TCGDeckBuilder", "NamedDeckLoaded", "LOADED {0}"),
		FText::FromString(DeckName)));
	RefreshFrontEndSavedDeckStatus();
}

void ATCG_PlayerController::HandleDeckBuilderDeleteDeckRequested(FString DeckName)
{
	DeckName.TrimStartAndEndInline();
	if (!DeckBuilderWidget || DeckName.IsEmpty())
	{
		return;
	}

	FString FailureReason;
	if (!UTCG_DeckSaveGame::DeleteNamedDeck(DeckName, FailureReason))
	{
		DeckBuilderWidget->SetStatusMessage(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "DeckDeleteFailed", "DELETE FAILED  -  {0}"),
			FText::FromString(FailureReason)));
		return;
	}

	RefreshDeckBuilderLibrary(true);
	DeckBuilderWidget->SetStatusMessage(FText::Format(
		NSLOCTEXT("TCGDeckBuilder", "NamedDeckDeleted", "DELETED {0}"),
		FText::FromString(DeckName)));
	RefreshFrontEndSavedDeckStatus();
}

FText ATCG_PlayerController::GetActivityPlayerLabel(const int32 PlayerIndex) const
{
	return PlayerIndex == ResolveLocalPlayerIndex()
		? NSLOCTEXT("TCGActivityLog", "You", "YOU")
		: NSLOCTEXT("TCGActivityLog", "Opponent", "OPPONENT");
}

void ATCG_PlayerController::AppendPhaseActivityIfChanged(
	const FTCGMatchHUDWidgetData& NewHUDData)
{
	if (NewHUDData.MatchPhase == ETCGMatchPhase::WaitingForPlayers)
	{
		return;
	}

	const FString Signature = FString::Printf(
		TEXT("%d|%d|%d|%s"),
		NewHUDData.RoundNumber,
		static_cast<int32>(NewHUDData.MatchPhase),
		NewHUDData.PlacementStepNumber,
		*NewHUDData.TurnPlayerText.ToString());
	if (bActivityPhaseSignatureInitialized
		&& Signature.Equals(LastActivityPhaseSignature, ESearchCase::CaseSensitive))
	{
		return;
	}
	bActivityPhaseSignatureInitialized = true;
	LastActivityPhaseSignature = Signature;

	CreateActivityLog();
	if (!ActivityLogWidget)
	{
		return;
	}

	FTCGActivityLogEntryData Entry;
	Entry.Kind = ETCGActivityLogKind::Phase;
	Entry.Eyebrow = NSLOCTEXT("TCGActivityLog", "PhaseEyebrow", "PHASE");
	switch (NewHUDData.MatchPhase)
	{
	case ETCGMatchPhase::RoundStart:
		Entry.Title = NSLOCTEXT("TCGActivityLog", "DrawPhase", "DRAW PHASE");
		break;
	case ETCGMatchPhase::Placement:
		Entry.Title = NSLOCTEXT("TCGActivityLog", "MainPhase", "MAIN PHASE");
		break;
	case ETCGMatchPhase::Battle:
		// Battle is retained as a legacy/internal enum value, but attacks now happen
		// within the open Main Phase and must not be advertised as another phase.
		Entry.Title = NSLOCTEXT("TCGActivityLog", "LegacyBattleAsMainPhase", "MAIN PHASE");
		break;
	case ETCGMatchPhase::RoundEnd:
		Entry.Title = NSLOCTEXT("TCGActivityLog", "EndPhase", "END PHASE");
		break;
	case ETCGMatchPhase::GameOver:
		Entry.Title = NSLOCTEXT("TCGActivityLog", "GameOver", "GAME OVER");
		break;
	default:
		Entry.Title = UEnum::GetDisplayValueAsText(NewHUDData.MatchPhase);
		break;
	}
	Entry.ActionText = NewHUDData.TurnPlayerText;
	ActivityLogWidget->AddActivityEntry(Entry);
}

void ATCG_PlayerController::AppendCardPresentationActivity(
	const FTCGCardPresentationEvent& Event)
{
	CreateActivityLog();
	if (!ActivityLogWidget)
	{
		return;
	}

	FTCGCardWidgetData CardData;
	FTCGCardInstance CardSnapshot;
	if (!BuildPresentationCardData(Event, CardData, CardSnapshot))
	{
		return;
	}

	FTCGActivityLogEntryData Entry;
	Entry.EventSerial = Event.SequenceSerial;
	Entry.ChainSerial = Event.ChainSerial;
	Entry.ActingPlayerIndex = Event.ControllerPlayerIndex != INDEX_NONE
		? Event.ControllerPlayerIndex
		: Event.OwnerPlayerIndex;
	Entry.Kind = Event.Kind == ETCGCardPresentationKind::EffectActivation
		? ETCGActivityLogKind::EffectActivated
		: ETCGActivityLogKind::CardPlayed;
	Entry.Title = CardData.CardName;
	Entry.bHasCardData = true;
	Entry.CardData = CardData;
	Entry.CardData.bIsFaceDown = false;
	Entry.CardData.bIsPlayable = false;
	Entry.CardData.bCanActivate = false;
	Entry.CardData.bIsChoiceEligible = false;
	Entry.CardData.bIsChoiceSelected = false;

	const FText PlayerLabel = GetActivityPlayerLabel(Entry.ActingPlayerIndex);
	Entry.Eyebrow = Event.ChainIndex > 0
		? FText::Format(
			NSLOCTEXT("TCGActivityLog", "ChainEyebrow", "CHAIN {0}  •  {1}"),
			FText::AsNumber(Event.ChainIndex),
			PlayerLabel)
		: PlayerLabel;

	if (Event.Kind == ETCGCardPresentationKind::CardPlayed)
	{
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Played", "PLAYED");
		Entry.DetailText = FText::Format(
			NSLOCTEXT("TCGActivityLog", "PlayedDetail", "{0}  •  COST {1}  •  ATK {2}  •  DEF {3}"),
			FText::FromName(CardData.Element),
			FText::AsNumber(CardData.Cost),
			FText::AsNumber(CardData.Attack),
			FText::AsNumber(CardData.Defense));
	}
	else
	{
		FText EffectName = Event.EffectName;
		FText EffectText = Event.EffectText;
		if (const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr)
		{
			const FTCGOptionalEffectChoiceOptionData EffectContext =
				BuildTCGOptionalEffectOptionData(
					*TCGGameState,
					FGuid(),
					Event.CardInstanceId,
					Event.EffectId,
					Event.Trigger);
			if (EffectName.IsEmpty())
			{
				EffectName = EffectContext.EffectName;
			}
			if (EffectText.IsEmpty())
			{
				EffectText = EffectContext.EffectText;
			}
		}
		Entry.ActionText = EffectName.IsEmpty()
			? NSLOCTEXT("TCGActivityLog", "Activated", "EFFECT ACTIVATED")
			: EffectName;

		FString CompactRules = EffectText.ToString();
		CompactRules.ReplaceInline(TEXT("\r"), TEXT(""));
		CompactRules.ReplaceInline(TEXT("\n"), TEXT(" "));
		CompactRules.TrimStartAndEndInline();
		// The activity rail is scrollable and its rows now grow with wrapped content.
		// Preserve the complete resolving effect here rather than irreversibly
		// truncating it before the widget has a chance to lay it out.
		Entry.DetailText = FText::FromString(CompactRules);
		Entry.bActive = Event.ChainSerial == INDEX_NONE
			|| !FinishedEffectPresentationChainSerials.Contains(Event.ChainSerial);
		// Only the newest unresolved public effect pulses; older chain rows remain
		// readable and keep their chain number without competing for attention.
		ActivityLogWidget->ClearAllActiveEntries();
	}

	ActivityLogWidget->AddActivityEntry(Entry);
}

void ATCG_PlayerController::AppendCardMovementActivity(
	const FTCGCardPresentationEvent& Event,
	const FTCGCardWidgetData& CardData)
{
	if (Event.Kind != ETCGCardPresentationKind::CardMoved)
	{
		return;
	}
	// Play and revive transitions already append one PLAYED row below. Treat that
	// row as the movement record instead of showing the same transition twice.
	if (Event.TravelStyle == ETCGCardTravelStyle::Play
		|| Event.TravelStyle == ETCGCardTravelStyle::Revive)
	{
		return;
	}

	CreateActivityLog();
	if (!ActivityLogWidget)
	{
		return;
	}

	FTCGActivityLogEntryData Entry;
	Entry.EventSerial = Event.SequenceSerial;
	Entry.ActingPlayerIndex = Event.ControllerPlayerIndex != INDEX_NONE
		? Event.ControllerPlayerIndex
		: Event.OwnerPlayerIndex;
	const bool bActivationCost = Event.MoveReason == ETCGCardMoveReason::ActivationCost;
	Entry.Kind = bActivationCost
		? ETCGActivityLogKind::Cost
		: ETCGActivityLogKind::Movement;
	Entry.Eyebrow = GetActivityPlayerLabel(Entry.ActingPlayerIndex);
	Entry.Title = !CardData.CardName.IsEmpty()
		? CardData.CardName
		: NSLOCTEXT("TCGActivityLog", "HiddenMovedCard", "Hidden card");

	if (bActivationCost)
	{
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "CostPaid", "COST PAID");
		Entry.DetailText = Event.DestinationLocation == ETCGCardLocation::Graveyard
			? NSLOCTEXT(
				"TCGActivityLog",
				"ActivationCostToGraveyard",
				"Sent to the graveyard to activate an effect.")
			: NSLOCTEXT(
				"TCGActivityLog",
				"ActivationCostCommitted",
				"Committed to activate an effect.");
	}
	else
	{
		if (Event.MoveReason == ETCGCardMoveReason::CardEffectSend
			&& Event.DestinationLocation == ETCGCardLocation::Graveyard)
		{
			Entry.ActionText = NSLOCTEXT(
				"TCGActivityLog",
				"SentToGraveyard",
				"SENT TO GRAVEYARD");
		}
		else if (Event.MoveReason == ETCGCardMoveReason::Mulligan)
		{
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Mulliganed", "MULLIGANED");
		}
		else switch (Event.TravelStyle)
		{
		case ETCGCardTravelStyle::Discard:
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Discarded", "DISCARDED");
			break;
		case ETCGCardTravelStyle::Destroyed:
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Destroyed", "DESTROYED");
			break;
		case ETCGCardTravelStyle::Mill:
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Milled", "MILLED");
			break;
		case ETCGCardTravelStyle::Banish:
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Banished", "BANISHED");
			break;
		case ETCGCardTravelStyle::Return:
			if (Event.DestinationLocation == ETCGCardLocation::Hand)
			{
				Entry.ActionText = NSLOCTEXT("TCGActivityLog", "ReturnedToHand", "RETURNED TO HAND");
			}
			else if (Event.DestinationLocation == ETCGCardLocation::Deck)
			{
				Entry.ActionText = NSLOCTEXT("TCGActivityLog", "ReturnedToDeck", "RETURNED TO DECK");
			}
			else
			{
				Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Returned", "RETURNED");
			}
			break;
		case ETCGCardTravelStyle::Recover:
			Entry.ActionText = Event.DestinationLocation == ETCGCardLocation::Hand
				? NSLOCTEXT("TCGActivityLog", "Recovered", "RECOVERED")
				: NSLOCTEXT("TCGActivityLog", "RecoveredToDeck", "RETURNED TO DECK");
			break;
		case ETCGCardTravelStyle::Attach:
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Attached", "ATTACHED");
			break;
		default:
			Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Moved", "MOVED");
			break;
		}

		auto GetLocationText = [this](
			const ETCGCardLocation Location,
			const FName ZoneId,
			const int32 OwnerPlayerIndex)
		{
			switch (Location)
			{
		case ETCGCardLocation::Deck:
				return NSLOCTEXT("TCGActivityLog", "MoveDeck", "Deck");
			case ETCGCardLocation::ExtraDeck:
				return NSLOCTEXT("TCGActivityLog", "MoveExtraDeck", "Extra Deck");
			case ETCGCardLocation::Hand:
				return NSLOCTEXT("TCGActivityLog", "MoveHand", "Hand");
			case ETCGCardLocation::Board:
			{
				int32 ZonePlayerIndex = OwnerPlayerIndex;
				int32 FieldIndex = INDEX_NONE;
				if (ParseTCGFieldZoneId(ZoneId, ZonePlayerIndex, FieldIndex))
				{
					return ZonePlayerIndex == ResolveLocalPlayerIndex()
						? FText::Format(
							NSLOCTEXT("TCGActivityLog", "MoveYourField", "Your field {0}"),
							FText::AsNumber(FieldIndex + 1))
						: FText::Format(
							NSLOCTEXT("TCGActivityLog", "MoveOpponentField", "Opponent field {0}"),
							FText::AsNumber(FieldIndex + 1));
				}
				return NSLOCTEXT("TCGActivityLog", "MoveField", "Field");
			}
			case ETCGCardLocation::Graveyard:
				return NSLOCTEXT("TCGActivityLog", "MoveGraveyard", "Graveyard");
			case ETCGCardLocation::Banish:
				return NSLOCTEXT("TCGActivityLog", "MoveBanishment", "Banishment");
			default:
				return NSLOCTEXT("TCGActivityLog", "MoveUnknown", "Unknown");
			}
		};
		Entry.DetailText = FText::Format(
			NSLOCTEXT("TCGActivityLog", "MovementDetail", "{0}  ->  {1}"),
			GetLocationText(Event.SourceLocation, Event.SourceZoneId, Event.OwnerPlayerIndex),
			GetLocationText(
				Event.DestinationLocation,
				Event.DestinationZoneId,
				Event.DestinationOwnerPlayerIndex != INDEX_NONE
					? Event.DestinationOwnerPlayerIndex
					: Event.OwnerPlayerIndex));
	}
	Entry.bHasCardData = !Event.CardDefinitionId.IsNone();
	if (Entry.bHasCardData)
	{
		Entry.CardData = CardData;
		Entry.CardData.bIsFaceDown = false;
		Entry.CardData.bIsPlayable = false;
		Entry.CardData.bCanActivate = false;
		Entry.CardData.bIsChoiceEligible = false;
		Entry.CardData.bIsChoiceSelected = false;
	}
	ActivityLogWidget->AddActivityEntry(Entry);
}

void ATCG_PlayerController::AppendTargetSelectionActivity(
	const int32 ActingPlayerIndex,
	const FText& SourceCardName,
	const FText& EffectName,
	const FTCGCardPresentationEvent& TargetEvent)
{
	CreateActivityLog();
	if (!ActivityLogWidget)
	{
		return;
	}

	FTCGCardWidgetData TargetCardData;
	BuildCardMovedPresentationData(TargetEvent, TargetCardData);
	const bool bTargetIdentityVisible = !TargetEvent.CardDefinitionId.IsNone()
		&& !TargetCardData.CardName.IsEmpty();

	FTCGActivityLogEntryData Entry;
	Entry.EventSerial = TargetEvent.SequenceSerial;
	Entry.ActingPlayerIndex = ActingPlayerIndex;
	Entry.Kind = ETCGActivityLogKind::Target;
	Entry.Eyebrow = GetActivityPlayerLabel(ActingPlayerIndex);
	Entry.Title = !SourceCardName.IsEmpty()
		? SourceCardName
		: (!EffectName.IsEmpty()
			? EffectName
			: NSLOCTEXT("TCGActivityLog", "EffectTarget", "Effect target"));
	Entry.ActionText = NSLOCTEXT("TCGActivityLog", "TargetSelected", "TARGETED");
	Entry.DetailText = bTargetIdentityVisible
		? FText::Format(
			NSLOCTEXT("TCGActivityLog", "TargetCardDetail", "Target: {0}"),
			TargetCardData.CardName)
		: NSLOCTEXT("TCGActivityLog", "HiddenTargetDetail", "Target: hidden card");
	Entry.bHasCardData = bTargetIdentityVisible;
	if (Entry.bHasCardData)
	{
		Entry.CardData = TargetCardData;
		Entry.CardData.bIsFaceDown = false;
		Entry.CardData.bIsPlayable = false;
		Entry.CardData.bCanActivate = false;
		Entry.CardData.bIsChoiceEligible = false;
		Entry.CardData.bIsChoiceSelected = false;
	}
	ActivityLogWidget->AddActivityEntry(Entry);
}

void ATCG_PlayerController::AppendDrawPresentationActivity(
	const FTCGPendingClientDrawPresentation& Presentation,
	const TArray<FTCGCardWidgetData>& VisibleCards)
{
	if (Presentation.DrawCount <= 0)
	{
		return;
	}
	CreateActivityLog();
	if (!ActivityLogWidget)
	{
		return;
	}

	FTCGActivityLogEntryData Entry;
	Entry.EventSerial = Presentation.PresentationSerial;
	Entry.ActingPlayerIndex = Presentation.DrawingPlayerIndex;
	Entry.Kind = ETCGActivityLogKind::Draw;
	Entry.Eyebrow = GetActivityPlayerLabel(Presentation.DrawingPlayerIndex);
	Entry.Title = Presentation.DrawCount == 1
		? FText::Format(
			NSLOCTEXT("TCGActivityLog", "DrewOne", "{0} drew 1 card"),
			GetActivityPlayerLabel(Presentation.DrawingPlayerIndex))
		: FText::Format(
			NSLOCTEXT("TCGActivityLog", "DrewMany", "{0} drew {1} cards"),
			GetActivityPlayerLabel(Presentation.DrawingPlayerIndex),
			FText::AsNumber(Presentation.DrawCount));
	switch (Presentation.PresentationReason)
	{
	case ETCGDrawPresentationReason::OpeningHand:
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "OpeningDraw", "OPENING DRAW");
		break;
	case ETCGDrawPresentationReason::Mulligan:
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "MulliganDraw", "MULLIGAN DRAW");
		break;
	case ETCGDrawPresentationReason::PlacementTurn:
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "TurnDraw", "DRAW PHASE");
		break;
	case ETCGDrawPresentationReason::WardBreak:
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "WardBreakDraw", "WARD BREAK");
		break;
	default:
		Entry.ActionText = NSLOCTEXT("TCGActivityLog", "EffectDraw", "DRAW BY EFFECT");
		break;
	}
	Entry.DetailText = FText::Format(
		NSLOCTEXT("TCGActivityLog", "HandCount", "Hand now: {0}"),
		FText::AsNumber(Presentation.ResultingHandCount));

	// Draw identities are deliberately client-specific. The drawing player's RPC
	// carries the real cards, while every other client receives only the count.
	// Keeping that distinction in the log data lets the UI render a useful card
	// strip without ever inferring or exposing an opponent's hidden hand.
	Entry.RelatedCardData = VisibleCards;
	for (FTCGCardWidgetData& VisibleCard : Entry.RelatedCardData)
	{
		VisibleCard.bIsFaceDown = false;
		VisibleCard.bIsPlayable = false;
		VisibleCard.bCanOverlay = false;
		VisibleCard.bCanActivate = false;
	}
	Entry.HiddenCardCount = FMath::Max(0, Presentation.DrawCount - Entry.RelatedCardData.Num());
	if (!Entry.RelatedCardData.IsEmpty())
	{
		// Row-level inspection follows the newest card, while the compact strip can
		// expose every locally-visible draw independently.
		Entry.bHasCardData = true;
		Entry.CardData = Entry.RelatedCardData.Last();
	}
	ActivityLogWidget->AddActivityEntry(Entry);
}

void ATCG_PlayerController::AppendBattleActivity(
	const FTCGBattlePresentationEvent& Event,
	const FTCGCardWidgetData& AttackerData,
	const FTCGCardWidgetData& DefenderData)
{
	CreateActivityLog();
	if (!ActivityLogWidget)
	{
		return;
	}

	ActivityLogWidget->ClearAllActiveEntries();
	FTCGActivityLogEntryData Entry;
	Entry.ActingPlayerIndex = Event.AttackerPlayerIndex;
	if (Entry.ActingPlayerIndex != 0 && Entry.ActingPlayerIndex != 1)
	{
		// Compatibility for an older/partially replicated presentation event: prefer
		// the authoritative card owner, then the encoded zone owner. Field-index
		// parity was an implementation detail and is deliberately not used as a rule.
		const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr;
		const FTCGCardInstance* AttackerCard = TCGGameState
			? TCGGameState->FindCardInstance(Event.AttackerCardInstanceId)
			: nullptr;
		if (AttackerCard
			&& TCGGameState->IsValidPlayerIndex(AttackerCard->OwnerPlayerIndex))
		{
			Entry.ActingPlayerIndex = AttackerCard->OwnerPlayerIndex;
		}
		else
		{
			int32 ZonePlayerIndex = INDEX_NONE;
			int32 ZoneFieldIndex = INDEX_NONE;
			if (ParseTCGFieldZoneId(Event.AttackerZoneId, ZonePlayerIndex, ZoneFieldIndex)
				&& (ZonePlayerIndex == 0 || ZonePlayerIndex == 1))
			{
				Entry.ActingPlayerIndex = ZonePlayerIndex;
			}
		}
	}
	Entry.Kind = ETCGActivityLogKind::Battle;
	Entry.Eyebrow = Entry.ActingPlayerIndex == 0 || Entry.ActingPlayerIndex == 1
		? GetActivityPlayerLabel(Entry.ActingPlayerIndex)
		: NSLOCTEXT("TCGActivityLog", "UnknownBattlePlayer", "PLAYER");
	Entry.Title = AttackerData.CardName;
	Entry.ActionText = Event.bAttackerEffectCue || Event.bDefenderResponseCue
		? NSLOCTEXT("TCGActivityLog", "EffectAttack", "EFFECT + ATTACK")
		: NSLOCTEXT("TCGActivityLog", "Attack", "ATTACK");
	Entry.DetailText = FText::Format(
		NSLOCTEXT("TCGActivityLog", "AttackDetail", "vs {0}  •  ATK {1} → DEF {2}  •  ATK {3} → DEF {4}"),
		DefenderData.CardName,
		FText::AsNumber(AttackerData.Attack),
		FText::AsNumber(DefenderData.Defense),
		FText::AsNumber(DefenderData.Attack),
		FText::AsNumber(AttackerData.Defense));
	Entry.bActive = true;
	Entry.bHasCardData = true;
	Entry.CardData = AttackerData;
	Entry.CardData.bIsFaceDown = false;
	ActiveBattleActivityEntryId = ActivityLogWidget->AddActivityEntry(Entry);
	ActiveBattleActivityCardData = Entry.CardData;
	bHasActiveBattleActivityCardData = true;
}

void ATCG_PlayerController::AppendBattleResolutionActivity(const FText& ResultCue)
{
	CreateActivityLog();
	if (!ActivityLogWidget || ResultCue.IsEmpty())
	{
		return;
	}
	if (ActiveBattleActivityEntryId != INDEX_NONE)
	{
		ActivityLogWidget->SetEntryActive(ActiveBattleActivityEntryId, false);
	}

	FTCGActivityLogEntryData Entry;
	Entry.Kind = ETCGActivityLogKind::Resolution;
	Entry.Eyebrow = NSLOCTEXT("TCGActivityLog", "BattleResultEyebrow", "BATTLE");
	Entry.Title = bHasActiveBattleActivityCardData
		? ActiveBattleActivityCardData.CardName
		: NSLOCTEXT("TCGActivityLog", "BattleResult", "BATTLE RESULT");
	Entry.ActionText = NSLOCTEXT("TCGActivityLog", "Resolution", "RESOLUTION");
	Entry.DetailText = ResultCue;
	Entry.bHasCardData = bHasActiveBattleActivityCardData;
	if (Entry.bHasCardData)
	{
		Entry.CardData = ActiveBattleActivityCardData;
	}
	ActivityLogWidget->AddActivityEntry(Entry);
}

void ATCG_PlayerController::HandleActivityLogCardSelected(const int32 EntryId)
{
	if (!ActivityLogWidget || !MatchHUDWidget)
	{
		return;
	}
	FTCGActivityLogEntryData Entry;
	if (!ActivityLogWidget->GetActivityEntry(EntryId, Entry)
		|| !Entry.bHasCardData
		|| !Entry.CardData.CardInstanceId.IsValid())
	{
		return;
	}

	if (MatchHUDWidget->IsCardBrowserOpen())
	{
		MatchHUDWidget->CloseCardBrowser();
	}
	InspectedCardInstanceId = Entry.CardData.CardInstanceId;
	LastPublicCardPreviewData = Entry.CardData;
	bHasLastPublicCardPreview = true;
	SelectedHandCardInstanceId.Invalidate();
	bSuppressNextZoneActorClick = false;
	ClearPlacementHighlights();
	MatchHUDWidget->InspectCard(Entry.CardData);
}

void ATCG_PlayerController::SetMatchHUDData(const FTCGMatchHUDWidgetData& InHUDData)
{
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetHUDData(InHUDData);
	}
}

int32 ATCG_PlayerController::ResolveLocalPlayerIndex() const
{
	if (AssignedLocalPlayerIndex != INDEX_NONE)
	{
		return AssignedLocalPlayerIndex;
	}

	const ATCG_PlayerState* TCGPlayerState = GetPlayerState<ATCG_PlayerState>();
	if (TCGPlayerState && TCGPlayerState->PlayerIndex != INDEX_NONE)
	{
		return TCGPlayerState->PlayerIndex;
	}

	return LocalPlayerIndex;
}

int32 ATCG_PlayerController::GetPendingChoicePlayerIndex() const
{
	if (ActivePlayerChoice.bIsPending)
	{
		return ActivePlayerChoice.ChoosingPlayerIndex;
	}

	return INDEX_NONE;
}

void ATCG_PlayerController::PollServerPendingPlayerChoice()
{
	if (!HasAuthority())
	{
		return;
	}

	FTCGPlayerChoicePresentationData ChoiceData;
	BuildServerPlayerChoicePresentation(ChoiceData);
	const FString ChoiceSignature = BuildPlayerChoiceSignature(ChoiceData);
	if (ChoiceSignature == LastServerPlayerChoiceSignature)
	{
		return;
	}

	LastServerPlayerChoiceSignature = ChoiceSignature;
	ClientSyncPlayerChoicePresentation(ChoiceData);
}

void ATCG_PlayerController::PushServerPlayerChoicePresentation()
{
	if (!HasAuthority())
	{
		return;
	}

	// Do not rely on the per-frame signature poll for the first presentation of a
	// blocking choice. A reliable owner RPC must be queued before any further hand
	// input can be interpreted as an ordinary placement attempt.
	LastServerPlayerChoiceSignature = TEXT("<effect choice opened>");
	PollServerPendingPlayerChoice();
}

void ATCG_PlayerController::PollServerManualActivationOptions()
{
	if (!HasAuthority())
	{
		return;
	}

	TArray<FGuid> EligibleCardInstanceIds;
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	if (TCGGameState && RequestingPlayerState
		&& TCGGameState->IsValidPlayerIndex(RequestingPlayerState->PlayerIndex))
	{
		const int32 PlayerIndex = RequestingPlayerState->PlayerIndex;
		for (const FTCGCardInstance& Card : TCGGameState->MatchCards)
		{
			if (TCGGameState->CanActivateMainPhaseCardEffect(PlayerIndex, Card.CardInstanceId))
			{
				EligibleCardInstanceIds.Add(Card.CardInstanceId);
			}
		}
	}

	EligibleCardInstanceIds.Sort([](const FGuid& A, const FGuid& B)
	{
		return A.ToString(EGuidFormats::Digits) < B.ToString(EGuidFormats::Digits);
	});
	FString Signature;
	for (const FGuid& CardInstanceId : EligibleCardInstanceIds)
	{
		Signature += CardInstanceId.ToString(EGuidFormats::Digits) + TEXT("|");
	}
	if (Signature == LastServerManualActivationSignature)
	{
		return;
	}

	LastServerManualActivationSignature = Signature;
	ClientSyncManualActivationOptions(EligibleCardInstanceIds);
}

bool ATCG_PlayerController::BuildServerPlayerChoicePresentation(
	FTCGPlayerChoicePresentationData& OutChoiceData) const
{
	OutChoiceData = FTCGPlayerChoicePresentationData();
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (!TCGGameState)
	{
		return false;
	}

	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	const int32 ViewerPlayerIndex = RequestingPlayerState
		? RequestingPlayerState->PlayerIndex
		: INDEX_NONE;

	auto SetCommonChoiceData = [&OutChoiceData, ViewerPlayerIndex, TCGGameState](
		const ETCGPlayerChoiceKind ChoiceKind,
		const int32 PlayerIndex,
		const int32 RequiredCount,
		const FGuid& SourceCardInstanceId,
		const int32 ChainIndex)
	{
		OutChoiceData.bIsPending = true;
		OutChoiceData.ChoiceKind = ChoiceKind;
		OutChoiceData.ChoosingPlayerIndex = PlayerIndex;
		OutChoiceData.bViewerIsChooser = ViewerPlayerIndex == PlayerIndex;
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.RequiredCount = RequiredCount;
			OutChoiceData.MinimumCount = RequiredCount;
			OutChoiceData.SourceCardInstanceId = SourceCardInstanceId;
			OutChoiceData.ChainIndex = ChainIndex;

			FTCGEffectChainEntry ActiveEffectContext;
			const bool bHasExactEffectContext =
				TCGGameState->GetActivePendingChoiceEffectContext(ActiveEffectContext);
			const FGuid ContextSourceCardInstanceId =
				bHasExactEffectContext && ActiveEffectContext.SourceCardInstanceId.IsValid()
					? ActiveEffectContext.SourceCardInstanceId
					: SourceCardInstanceId;
			if (ContextSourceCardInstanceId.IsValid())
			{
				FTCGOptionalEffectChoiceOptionData Context =
					BuildTCGOptionalEffectOptionData(
						*TCGGameState,
						FGuid(),
						ContextSourceCardInstanceId,
						bHasExactEffectContext ? ActiveEffectContext.EffectId : NAME_None,
						bHasExactEffectContext ? ActiveEffectContext.Trigger : ETCGEffectTrigger::None);
				if (bHasExactEffectContext)
				{
					if (!ActiveEffectContext.EffectRef.DisplayName.IsEmpty())
					{
						Context.EffectName = ActiveEffectContext.EffectRef.DisplayName;
					}
					if (!ActiveEffectContext.EffectRef.RulesText.IsEmpty())
					{
						Context.EffectText = ActiveEffectContext.EffectRef.RulesText;
					}
				}
				OutChoiceData.EffectId = Context.EffectId;
				OutChoiceData.SourceCardName = Context.SourceCardName;
				OutChoiceData.EffectName = Context.EffectName;
				OutChoiceData.EffectText = Context.EffectText;
				OutChoiceData.TriggerText = Context.TriggerText;
			}
		}
	};

	// Opening mulligans are simultaneous private choices. Each player receives
	// only their own opening-hand candidates. Once one player has confirmed,
	// that client receives the same compact public waiting state used by effect
	// choices while the other player finishes, without exposing any selection.
	if (TCGGameState->HasAnyPendingMulliganChoice())
	{
		int32 ChoosingPlayerIndex = INDEX_NONE;
		if (TCGGameState->IsMulliganPendingForPlayer(ViewerPlayerIndex))
		{
			ChoosingPlayerIndex = ViewerPlayerIndex;
		}
		else
		{
			for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
			{
				if (TCGGameState->IsMulliganPendingForPlayer(PlayerIndex))
				{
					ChoosingPlayerIndex = PlayerIndex;
					break;
				}
			}
		}

		TArray<FGuid> MulliganOptions;
		if (ChoosingPlayerIndex == ViewerPlayerIndex)
		{
			TCGGameState->GetPendingMulliganChoiceOptions(
				ChoosingPlayerIndex,
				MulliganOptions);
		}
		SetCommonChoiceData(
			ETCGPlayerChoiceKind::Mulligan,
			ChoosingPlayerIndex,
			MulliganOptions.Num(),
			FGuid(),
			INDEX_NONE);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.MinimumCount = 0;
			OutChoiceData.bCanCancel = false;
			OutChoiceData.EligibleCardInstanceIds = MulliganOptions;
			OutChoiceData.VisibleCardInstanceIds = MulliganOptions;
		}
		return ChoosingPlayerIndex != INDEX_NONE;
	}

	if (TCGGameState->PendingExtraDeckToHandChoice.bIsPending)
	{
		const FTCGPendingExtraDeckToHandChoice& Pending =
			TCGGameState->PendingExtraDeckToHandChoice;
		SetCommonChoiceData(
			ETCGPlayerChoiceKind::ExtraDeckToHand,
			Pending.PlayerIndex,
			1,
			FGuid(),
			INDEX_NONE);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.bCanCancel = false;
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.VisibleCardInstanceIds = Pending.EligibleCardInstanceIds;
		}
		return true;
	}

	if (TCGGameState->PendingOptionalEffectChoice.bIsPending)
	{
		const FTCGPendingOptionalEffectChoice& Pending = TCGGameState->PendingOptionalEffectChoice;
		SetCommonChoiceData(
			ETCGPlayerChoiceKind::OptionalEffect,
			Pending.PlayerIndex,
			Pending.bOrderingMultipleEffects ? 1 : 0,
			Pending.SourceCardInstanceId,
			INDEX_NONE);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.bCanCancel = Pending.bCanDecline;
			OutChoiceData.bOrderingOptionalEffects = Pending.bOrderingMultipleEffects;
			OutChoiceData.bOrderingRequiredEffects = Pending.bOrderingRequiredEffects;
			OutChoiceData.NextOptionalChainLink =
				Pending.MandatoryChainLinkCount + Pending.AcceptedOptionalEffectCount + 1;
			OutChoiceData.OptionalEffectsRemaining =
				Pending.bOrderingMultipleEffects
					? Pending.EligibleOptionIds.Num()
					: 1;

			if (Pending.bOrderingMultipleEffects)
			{
				const int32 OptionCount = FMath::Min(
					Pending.EligibleOptionIds.Num(),
					FMath::Min(
						Pending.EligibleSourceCardInstanceIds.Num(),
						FMath::Min(
							Pending.EligibleEffectIds.Num(),
							Pending.EligibleTriggers.Num())));
				for (int32 OptionIndex = 0; OptionIndex < OptionCount; ++OptionIndex)
				{
					const FTCGOptionalEffectChoiceOptionData Option =
						BuildTCGOptionalEffectOptionData(
							*TCGGameState,
							Pending.EligibleOptionIds[OptionIndex],
							Pending.EligibleSourceCardInstanceIds[OptionIndex],
							Pending.EligibleEffectIds[OptionIndex],
							Pending.EligibleTriggers[OptionIndex]);
					OutChoiceData.OptionalEffectOptions.Add(Option);
					OutChoiceData.EligibleCardInstanceIds.Add(Option.OptionId);
				}
			}
			else
			{
				// SetCommonChoiceData normally obtained the exact suspended
				// effect (including per-effect title/rules text). Keep the
				// pending snapshot as a defensive fallback for legacy paths.
				FTCGEffectChainEntry ExactEffectContext;
				if (!TCGGameState->GetActivePendingChoiceEffectContext(ExactEffectContext))
				{
					const FTCGOptionalEffectChoiceOptionData Context =
						BuildTCGOptionalEffectOptionData(
							*TCGGameState,
							FGuid(),
							Pending.SourceCardInstanceId,
							Pending.EffectId,
							Pending.Trigger);
					OutChoiceData.EffectId = Context.EffectId;
					OutChoiceData.SourceCardName = Context.SourceCardName;
					OutChoiceData.EffectName = Context.EffectName;
					OutChoiceData.EffectText = Context.EffectText;
					OutChoiceData.TriggerText = Context.TriggerText;
				}
			}
		}
		return true;
	}
	if (TCGGameState->PendingEffectTargetChoice.bIsPending)
	{
		const FTCGPendingEffectTargetChoice& Pending = TCGGameState->PendingEffectTargetChoice;
		SetCommonChoiceData(
			ETCGPlayerChoiceKind::EffectTarget,
			Pending.PlayerIndex,
			FMath::Max(1, Pending.RequiredCount),
			Pending.SourceCardInstanceId,
			INDEX_NONE);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.bCanCancel = Pending.bCanCancel;
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.PreviouslySelectedCardInstanceIds =
				Pending.PreviouslySelectedCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingDiscardChoice.bIsPending)
	{
		const FTCGPendingDiscardChoice& Pending = TCGGameState->PendingDiscardChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::DiscardFromHand, Pending.PlayerIndex,
			Pending.RequiredCount, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingGraveyardToDeckChoice.bIsPending)
	{
		const FTCGPendingGraveyardToDeckChoice& Pending = TCGGameState->PendingGraveyardToDeckChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::GraveyardToDeck, Pending.PlayerIndex,
			Pending.RequiredCount, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.MinimumCount = Pending.MinimumCount;
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.VisibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.bDeckDestinationIsTop =
				Pending.Destination == ETCGDeckPlacementDestination::Top;
		}
		return true;
	}
	if (TCGGameState->PendingHandToTopDeckChoice.bIsPending)
	{
		const FTCGPendingHandToTopDeckChoice& Pending = TCGGameState->PendingHandToTopDeckChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::HandToTopDeck, Pending.PlayerIndex,
			Pending.RequiredCount, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingPlayToEmptyZoneChoice.bIsPending)
	{
		const FTCGPendingPlayToEmptyZoneChoice& Pending = TCGGameState->PendingPlayToEmptyZoneChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::PlaySourceToEmptyZone, Pending.PlayerIndex,
			1, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.bAllowOccupiedZones = Pending.bAllowOccupiedZones;
			OutChoiceData.bCanAddToHandInstead = Pending.bCanAddToHandInstead;
			OutChoiceData.TargetCardInstanceId = Pending.CardToPlayInstanceId;
			OutChoiceData.EligibleZoneIds = Pending.EligibleZoneIds;
		}
		return true;
	}
	if (TCGGameState->PendingAttachSourceToWaterUnitChoice.bIsPending)
	{
		const FTCGPendingAttachSourceToWaterUnitChoice& Pending =
			TCGGameState->PendingAttachSourceToWaterUnitChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::AttachSourceToWaterUnit, Pending.PlayerIndex,
			1, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleTargetCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingRevealDeckChoice.bIsPending)
	{
		const FTCGPendingRevealDeckChoice& Pending = TCGGameState->PendingRevealDeckChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::RevealDeckCard, Pending.PlayerIndex,
			Pending.RequiredCount, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.VisibleCardInstanceIds = Pending.RevealedCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending)
	{
		const FTCGPendingPlayGraveyardCardToEmptyZoneChoice& Pending =
			TCGGameState->PendingPlayGraveyardCardToEmptyZoneChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone, Pending.PlayerIndex,
			1, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.bCanCancel = Pending.bCanCancel;
			OutChoiceData.bAllowOccupiedZones = Pending.bAllowOccupiedZones;
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.VisibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.EligibleZoneIds = Pending.EligibleZoneIds;
			OutChoiceData.EligiblePairCardInstanceIds =
				Pending.EligiblePairCardInstanceIds;
			OutChoiceData.EligiblePairZoneIds = Pending.EligiblePairZoneIds;
		}
		return true;
	}
	if (TCGGameState->PendingGraveyardCardsToHandAndTopDeckChoice.bIsPending)
	{
		const FTCGPendingGraveyardCardsToHandAndTopDeckChoice& Pending =
			TCGGameState->PendingGraveyardCardsToHandAndTopDeckChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::GraveyardCardsToHandAndTopDeck, Pending.PlayerIndex,
			2, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleCardInstanceIds;
			OutChoiceData.VisibleCardInstanceIds = Pending.EligibleCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingRemoveMaterialChoice.bIsPending)
	{
		const FTCGPendingRemoveMaterialChoice& Pending = TCGGameState->PendingRemoveMaterialChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::RemoveMaterial, Pending.PlayerIndex,
			1, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.TargetCardInstanceId = Pending.TargetCardInstanceId;
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleMaterialCardInstanceIds;
			OutChoiceData.VisibleCardInstanceIds = Pending.EligibleMaterialCardInstanceIds;
		}
		return true;
	}
	if (TCGGameState->PendingSwapOpponentUnitZonesChoice.bIsPending)
	{
		const FTCGPendingSwapOpponentUnitZonesChoice& Pending =
			TCGGameState->PendingSwapOpponentUnitZonesChoice;
		SetCommonChoiceData(ETCGPlayerChoiceKind::SwapOpponentUnitZones, Pending.PlayerIndex,
			2, Pending.SourceCardInstanceId, Pending.ChainIndex);
		if (OutChoiceData.bViewerIsChooser)
		{
			OutChoiceData.EligibleCardInstanceIds = Pending.EligibleTargetCardInstanceIds;
		}
		return true;
	}

	return false;
}

FString ATCG_PlayerController::BuildPlayerChoiceSignature(
	const FTCGPlayerChoicePresentationData& ChoiceData) const
{
	FString Signature = FString::Printf(
		TEXT("%d|%d|%d|%d|%d|%d|%d|%d|%s|%s"),
		ChoiceData.bIsPending ? 1 : 0,
		static_cast<int32>(ChoiceData.ChoiceKind),
		ChoiceData.ChoosingPlayerIndex,
		ChoiceData.RequiredCount,
		ChoiceData.MinimumCount,
		ChoiceData.ChainIndex,
		ChoiceData.bViewerIsChooser ? 1 : 0,
		ChoiceData.bCanCancel ? 1 : 0,
		*ChoiceData.SourceCardInstanceId.ToString(EGuidFormats::Digits),
		*ChoiceData.TargetCardInstanceId.ToString(EGuidFormats::Digits));
	Signature += ChoiceData.bDeckDestinationIsTop ? TEXT("|TOP") : TEXT("|BOTTOM");
	Signature += TEXT("|EMPTY_ONLY");
	Signature += FString::Printf(
		TEXT("|E:%s|O:%d|OR:%d|N:%d|R:%d|SN:%s|EN:%s|ET:%s|TR:%s"),
		*ChoiceData.EffectId.ToString(),
		ChoiceData.bOrderingOptionalEffects ? 1 : 0,
		ChoiceData.bOrderingRequiredEffects ? 1 : 0,
		ChoiceData.NextOptionalChainLink,
		ChoiceData.OptionalEffectsRemaining,
		*ChoiceData.SourceCardName.ToString(),
		*ChoiceData.EffectName.ToString(),
		*ChoiceData.EffectText.ToString(),
		*ChoiceData.TriggerText.ToString());
	for (const FTCGOptionalEffectChoiceOptionData& Option : ChoiceData.OptionalEffectOptions)
	{
		Signature += FString::Printf(
			TEXT("|OPT:%s:%s:%s:%s:%s"),
			*Option.OptionId.ToString(EGuidFormats::Digits),
			*Option.SourceCardInstanceId.ToString(EGuidFormats::Digits),
			*Option.EffectId.ToString(),
			*Option.SourceCardName.ToString(),
			*Option.EffectName.ToString());
	}
	for (const FGuid& CardInstanceId : ChoiceData.EligibleCardInstanceIds)
	{
		Signature += TEXT("|C:") + CardInstanceId.ToString(EGuidFormats::Digits);
	}
	for (const FGuid& CardInstanceId : ChoiceData.VisibleCardInstanceIds)
	{
		Signature += TEXT("|V:") + CardInstanceId.ToString(EGuidFormats::Digits);
	}
	for (const FGuid& CardInstanceId : ChoiceData.PreviouslySelectedCardInstanceIds)
	{
		Signature += TEXT("|P:") + CardInstanceId.ToString(EGuidFormats::Digits);
	}
	for (const FName ZoneId : ChoiceData.EligibleZoneIds)
	{
		Signature += TEXT("|Z:") + ZoneId.ToString();
	}
	return Signature;
}

void ATCG_PlayerController::ForceRefreshPlayerChoiceForAllClients()
{
	if (!HasAuthority() || !GetWorld())
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(It->Get()))
		{
			TCGPlayerController->PushServerPlayerChoicePresentation();
		}
	}
}

void ATCG_PlayerController::ForceRefreshManualActivationForAllClients()
{
	if (!HasAuthority() || !GetWorld())
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(It->Get()))
		{
			TCGPlayerController->LastServerManualActivationSignature = TEXT("<force refresh>");
			TCGPlayerController->PollServerManualActivationOptions();
		}
	}
}

void ATCG_PlayerController::ClientSyncPlayerChoicePresentation_Implementation(
	const FTCGPlayerChoicePresentationData& ChoiceData)
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	// A pending OptionalEffect choice is the first client-visible boundary of a
	// newly constructed chain. It arrives before the player accepts a link and
	// therefore before the next EffectActivation presentation can carry its new
	// ChainSerial. Clear the completed chain here so its badge cannot survive over
	// the new optional-effect/chain-ordering prompt. Choice snapshots sent while
	// the same optional window is being updated must keep already selected links.
	const bool bWasInOptionalChainConstructionWindow =
		ActivePlayerChoice.bIsPending
		&& ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect;
	const bool bOpeningOptionalChainConstructionWindow =
		ChoiceData.bIsPending
		&& ChoiceData.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect
		&& !bWasInOptionalChainConstructionWindow;
	if (bOpeningOptionalChainConstructionWindow
		&& !ActiveChainLinkPresentationEvents.IsEmpty())
	{
		ActiveChainLinkPresentationEvents.Reset();
		RefreshActiveChainLinkPresentations();
	}

	// Reliable refreshes can resend the same unresolved target declaration while
	// the chooser is partway through a local multi-selection. Preserve those
	// unsubmitted clicks only when every identity-bearing field still describes
	// the exact same picker; advancing to Scorchmend's next ordered declaration,
	// for example, changes the eligible set and correctly starts from zero.
	const bool bPreserveTargetSelection =
		ActivePlayerChoice.bIsPending
		&& ChoiceData.bIsPending
		&& ActivePlayerChoice.bViewerIsChooser
		&& ChoiceData.bViewerIsChooser
		&& ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::EffectTarget
		&& ChoiceData.ChoiceKind == ETCGPlayerChoiceKind::EffectTarget
		&& ActivePlayerChoice.ChoosingPlayerIndex == ChoiceData.ChoosingPlayerIndex
		&& ActivePlayerChoice.SourceCardInstanceId == ChoiceData.SourceCardInstanceId
		&& ActivePlayerChoice.EffectId == ChoiceData.EffectId
		&& ActivePlayerChoice.RequiredCount == ChoiceData.RequiredCount
		&& ActivePlayerChoice.EligibleCardInstanceIds
			== ChoiceData.EligibleCardInstanceIds
		&& ActivePlayerChoice.PreviouslySelectedCardInstanceIds
			== ChoiceData.PreviouslySelectedCardInstanceIds;
	TArray<FGuid> PreservedTargetSelections;
	if (bPreserveTargetSelection)
	{
		PreservedTargetSelections = SelectedChoiceCardInstanceIds;
	}

	ActivePlayerChoice = ChoiceData;
	SelectedChoiceCardInstanceIds = MoveTemp(PreservedTargetSelections);
	SelectedChoiceZoneIds.Reset();
	bChoiceAwaitingZoneSelection = false;
	bChoiceSubmissionPending = false;

	if (!ActivePlayerChoice.bIsPending)
	{
		bPlayerChoicePresentationDeferred = false;
		ClearLocalPlayerChoicePresentation();
		RefreshMatchHUDFromGameState();
		return;
	}

	bIsDraggingHandCard = false;
	DestroyHandDragPreview();
	SelectedHandCardInstanceId.Invalidate();
	if (ActivePlayerChoice.bViewerIsChooser
		&& ActivePlayerChoice.SourceCardInstanceId.IsValid())
	{
		InspectedCardInstanceId = ActivePlayerChoice.SourceCardInstanceId;
	}
	// A non-choosing viewer still needs to retain the last public play/effect
	// preview while the other player resolves the resulting choice. Do not clear
	// that public focus merely because private choice context is hidden from them.
	RefreshMatchHUDFromGameState();
	RefreshPlayerChoicePresentation();
}

void ATCG_PlayerController::ClientRecordTargetSelection_Implementation(
	const int32 ActingPlayerIndex,
	const FText& SourceCardName,
	const FText& EffectName,
	const FTCGCardPresentationEvent& TargetEvent)
{
	if (IsLocalPlayerController())
	{
		AppendTargetSelectionActivity(
			ActingPlayerIndex,
			SourceCardName,
			EffectName,
			TargetEvent);
	}
}

void ATCG_PlayerController::ClientPlayEffectTargetConfirmation_Implementation(
	const TArray<FTCGCardPresentationEvent>& TargetEvents,
	const float DurationSeconds)
{
	if (!IsLocalPlayerController() || TargetEvents.IsEmpty())
	{
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (TCGGameState)
	{
		// Authority has not applied the effect yet, so the confirmed targets still
		// occupy these exact public locations. Reconcile once, then start every
		// widget-only cue together rather than serializing them through the card FIFO.
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}

	for (const FTCGCardPresentationEvent& TargetEvent : TargetEvents)
	{
		if (!TargetEvent.CardInstanceId.IsValid()
			|| TargetEvent.bStartFaceDownForViewer
			|| TargetEvent.bEndFaceDownForViewer)
		{
			continue;
		}

		ATCG_CardVisualActor* TargetActor = nullptr;
		if (const TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActor =
			CardVisualActors.Find(TargetEvent.CardInstanceId);
			ExistingActor && ExistingActor->IsValid())
		{
			TargetActor = ExistingActor->Get();
		}
		else if (TCGGameState && TargetEvent.SourceLocation == ETCGCardLocation::Board)
		{
			FTCGCardWidgetData TargetCardData;
			if (BuildCardMovedPresentationData(TargetEvent, TargetCardData))
			{
				TargetActor = GetOrCreateCardVisualActor(TargetCardData);
				if (TargetActor && !TargetEvent.SourceZoneId.IsNone())
				{
					MoveCardVisualActorToStackedFieldZone(
						*TargetActor,
						TargetEvent.SourceZoneId,
						TargetEvent.OwnerPlayerIndex,
						FMath::Max(0, TargetEvent.SourceStackIndex),
						FMath::Max(0, TargetEvent.SourceStackIndex));
				}
			}
		}

		if (TargetActor)
		{
			TargetActor->PlayEffectTargetConfirmationPresentation(
				FMath::Max(0.05f, DurationSeconds),
				TargetEvent.TargetConfirmationTone);
		}
	}
}

void ATCG_PlayerController::ClientSyncManualActivationOptions_Implementation(
	const TArray<FGuid>& EligibleCardInstanceIds)
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	ManualActivationEligibleCardInstanceIds = EligibleCardInstanceIds;
	bManualActivationSubmissionPending = false;
	RefreshMatchHUDFromGameState();
}

bool ATCG_PlayerController::IsLocalPlayerChoosing() const
{
	return ActivePlayerChoice.bIsPending
		&& ActivePlayerChoice.bViewerIsChooser
		&& ActivePlayerChoice.ChoosingPlayerIndex == ResolveLocalPlayerIndex();
}

bool ATCG_PlayerController::IsPresentationBusyForPlayerChoice() const
{
	return bCardPresentationActive
		|| !PendingCardPresentations.IsEmpty()
		|| (MatchHUDWidget
			&& (MatchHUDWidget->HasActiveDrawPresentation()
				|| MatchHUDWidget->HasActiveCardTravelPresentation()));
}

void ATCG_PlayerController::TryPresentDeferredPlayerChoice()
{
	if (!bPlayerChoicePresentationDeferred)
	{
		return;
	}
	if (!ActivePlayerChoice.bIsPending)
	{
		bPlayerChoicePresentationDeferred = false;
		return;
	}
	if (!MatchHUDWidget || IsPresentationBusyForPlayerChoice())
	{
		return;
	}

	bPlayerChoicePresentationDeferred = false;
	RefreshPlayerChoicePresentation();
}

bool ATCG_PlayerController::IsChoiceCardEligible(const FGuid CardInstanceId) const
{
	return IsLocalPlayerChoosing()
		&& CardInstanceId.IsValid()
		&& ActivePlayerChoice.EligibleCardInstanceIds.Contains(CardInstanceId);
}

bool ATCG_PlayerController::IsChoiceZoneEligible(const FName ZoneId) const
{
	if (!IsLocalPlayerChoosing() || ZoneId.IsNone())
	{
		return false;
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone
		&& (!bChoiceAwaitingZoneSelection
			|| SelectedChoiceCardInstanceIds.Num() != 1))
	{
		return false;
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone)
	{
		const FGuid SelectedCardInstanceId = SelectedChoiceCardInstanceIds[0];
		for (int32 PairIndex = 0;
			PairIndex < ActivePlayerChoice.EligiblePairCardInstanceIds.Num();
			++PairIndex)
		{
			if (ActivePlayerChoice.EligiblePairZoneIds.IsValidIndex(PairIndex)
				&& ActivePlayerChoice.EligiblePairCardInstanceIds[PairIndex]
					== SelectedCardInstanceId
				&& ActivePlayerChoice.EligiblePairZoneIds[PairIndex] == ZoneId)
			{
				return true;
			}
		}
		return false;
	}
	return ActivePlayerChoice.EligibleZoneIds.Contains(ZoneId);
}

bool ATCG_PlayerController::IsManualActivationEligible(const FGuid CardInstanceId) const
{
	return !ActivePlayerChoice.bIsPending
		&& !bManualActivationSubmissionPending
		&& CardInstanceId.IsValid()
		&& ManualActivationEligibleCardInstanceIds.Contains(CardInstanceId);
}

bool ATCG_PlayerController::ChoiceUsesCardBrowser() const
{
	if (!IsLocalPlayerChoosing() || bChoiceAwaitingZoneSelection)
	{
		return false;
	}

	switch (ActivePlayerChoice.ChoiceKind)
	{
	case ETCGPlayerChoiceKind::ExtraDeckToHand:
		return true;
	case ETCGPlayerChoiceKind::Mulligan:
	case ETCGPlayerChoiceKind::OptionalEffect:
		return ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::Mulligan
			|| ActivePlayerChoice.bOrderingOptionalEffects;
	case ETCGPlayerChoiceKind::GraveyardToDeck:
	case ETCGPlayerChoiceKind::RevealDeckCard:
	case ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone:
	case ETCGPlayerChoiceKind::GraveyardCardsToHandAndTopDeck:
	case ETCGPlayerChoiceKind::RemoveMaterial:
		return true;
	default:
		break;
	}

	// Any rules choice whose candidates live in a pile must provide a readable
	// card strip. The decision is location-driven so new Graveyard/Banish effects
	// automatically receive usable UI without adding another card-specific case.
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	if (!TCGGameState)
	{
		return false;
	}

	const TArray<FGuid>& CandidateIds =
		ActivePlayerChoice.VisibleCardInstanceIds.IsEmpty()
			? ActivePlayerChoice.EligibleCardInstanceIds
			: ActivePlayerChoice.VisibleCardInstanceIds;
	for (const FGuid& CandidateId : CandidateIds)
	{
		const FTCGCardInstance* Candidate = TCGGameState->FindCardInstance(CandidateId);
		if (!Candidate)
		{
			continue;
		}

		if (Candidate->Location == ETCGCardLocation::Graveyard
			|| Candidate->Location == ETCGCardLocation::Banish
			|| Candidate->Location == ETCGCardLocation::ExtraDeck
			|| Candidate->Location == ETCGCardLocation::Deck)
		{
			return true;
		}
	}

	return false;
}

namespace
{
	FString HumanizeTCGEffectIdentifier(FString Identifier)
	{
		int32 PrefixSeparator = INDEX_NONE;
		if (Identifier.FindChar(TEXT('_'), PrefixSeparator))
		{
			Identifier.RightChopInline(PrefixSeparator + 1);
		}
		Identifier.ReplaceInline(TEXT("_"), TEXT(" "));
		Identifier.ReplaceInline(TEXT("-"), TEXT(" "));

		FString Humanized;
		Humanized.Reserve(Identifier.Len() + 8);
		for (int32 Index = 0; Index < Identifier.Len(); ++Index)
		{
			const TCHAR Character = Identifier[Index];
			if (Index > 0 && FChar::IsUpper(Character)
				&& FChar::IsLower(Identifier[Index - 1]))
			{
				Humanized.AppendChar(TEXT(' '));
			}
			Humanized.AppendChar(Character);
		}
		return Humanized.TrimStartAndEnd();
	}

	FText GetTCGTriggerDisplayText(const ETCGEffectTrigger Trigger)
	{
		if (const UEnum* TriggerEnum = StaticEnum<ETCGEffectTrigger>())
		{
			FString Display = TriggerEnum->GetDisplayNameTextByValue(
				static_cast<int64>(Trigger)).ToString();
			int32 DividerIndex = INDEX_NONE;
			if (Display.FindChar(TEXT('-'), DividerIndex))
			{
				Display.RightChopInline(DividerIndex + 1);
			}
			return FText::FromString(Display.TrimStartAndEnd());
		}
		return NSLOCTEXT("TCGChoiceUI", "GenericTrigger", "Card Effect");
	}

	FText GetTCGPrintedTriggerBadgeFallback(const ETCGEffectTrigger Trigger)
	{
		switch (Trigger)
		{
		case ETCGEffectTrigger::None: return NSLOCTEXT("TCGPrintedEffect", "Passive", "PASSIVE");
		case ETCGEffectTrigger::OnPlay: return NSLOCTEXT("TCGPrintedEffect", "OnPlay", "ON PLAY");
		case ETCGEffectTrigger::OnDestroyed: return NSLOCTEXT("TCGPrintedEffect", "WhenDestroyed", "WHEN DESTROYED");
		case ETCGEffectTrigger::OnSentToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "WhenSentToGraveyard", "WHEN SENT TO THE GRAVEYARD");
		case ETCGEffectTrigger::OnSentFromDeckToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "WhenSentFromDeck", "WHEN SENT FROM DECK");
		case ETCGEffectTrigger::OnSentFromHandToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "WhenSentFromHand", "WHEN SENT FROM HAND");
		case ETCGEffectTrigger::OnSentFromBoardToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "WhenSentFromField", "WHEN SENT FROM THE FIELD");
		case ETCGEffectTrigger::OnSentFromMaterialToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "WhenMaterialSent", "WHEN MATERIAL IS SENT");
		case ETCGEffectTrigger::OnBanished: return NSLOCTEXT("TCGPrintedEffect", "WhenBanished", "WHEN BANISHED");
		case ETCGEffectTrigger::OnBattleStart: return NSLOCTEXT("TCGPrintedEffect", "BattleStart", "BATTLE START");
		case ETCGEffectTrigger::OnBattleEnd: return NSLOCTEXT("TCGPrintedEffect", "BattleEnd", "BATTLE END");
		case ETCGEffectTrigger::OnStackAdded: return NSLOCTEXT("TCGPrintedEffect", "WhenStacked", "WHEN STACKED");
		case ETCGEffectTrigger::OnBecomingTopCard: return NSLOCTEXT("TCGPrintedEffect", "WhenBecomingActive", "WHEN THIS BECOMES ACTIVE");
		case ETCGEffectTrigger::OnAttack: return NSLOCTEXT("TCGPrintedEffect", "OnAttack", "ON ATTACK");
		case ETCGEffectTrigger::OnCardSentToYourGraveyard: return NSLOCTEXT("TCGPrintedEffect", "WhenCardSentToYourGraveyard", "WHEN A CARD ENTERS YOUR GRAVEYARD");
		case ETCGEffectTrigger::OnDestroyedUnitByBattle: return NSLOCTEXT("TCGPrintedEffect", "WhenDestroysByBattle", "WHEN THIS DESTROYS A UNIT IN BATTLE");
		case ETCGEffectTrigger::OnDestroyedByBattle: return NSLOCTEXT("TCGPrintedEffect", "WhenDestroyedByBattle", "WHEN DESTROYED IN BATTLE");
		case ETCGEffectTrigger::OnYourUnitDestroyedByBattle: return NSLOCTEXT("TCGPrintedEffect", "WhenYourUnitDestroyedByBattle", "WHEN YOUR UNIT IS DESTROYED IN BATTLE");
		case ETCGEffectTrigger::OnOpponentAttack: return NSLOCTEXT("TCGPrintedEffect", "WhenOpponentAttacks", "WHEN YOUR OPPONENT ATTACKS");
		case ETCGEffectTrigger::OnOpponentUnitEffectActivatedWhenYourUnitAttacks: return NSLOCTEXT("TCGPrintedEffect", "OpponentRespondsToAttack", "WHEN AN OPPONENT EFFECT ANSWERS YOUR ATTACK");
		case ETCGEffectTrigger::OnYourUnitWouldBeDestroyedByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "WouldDestroyYourUnit", "IF AN EFFECT WOULD DESTROY YOUR UNIT");
		case ETCGEffectTrigger::OnYourUnitDestroyed: return NSLOCTEXT("TCGPrintedEffect", "WhenYourUnitDestroyed", "WHEN YOUR UNIT IS DESTROYED");
		case ETCGEffectTrigger::OnYourUnitWouldLoseMaterialByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "WouldLoseMaterial", "IF YOUR UNIT WOULD LOSE MATERIAL");
		case ETCGEffectTrigger::OnYourUnitDestroyedByOpponentCardEffect: return NSLOCTEXT("TCGPrintedEffect", "OpponentDestroysYourUnit", "WHEN AN OPPONENT EFFECT DESTROYS YOUR UNIT");
		case ETCGEffectTrigger::OnOpponentDrawsByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "OpponentDrawsByEffect", "WHEN YOUR OPPONENT DRAWS BY AN EFFECT");
		case ETCGEffectTrigger::OnYourUnitPlayed: return NSLOCTEXT("TCGPrintedEffect", "WhenYouPlayUnit", "WHEN YOU PLAY A UNIT");
		case ETCGEffectTrigger::OnMaterialOfDestroyedUnit: return NSLOCTEXT("TCGPrintedEffect", "MaterialOfDestroyedUnit", "WHEN THIS UNIT IS DESTROYED");
		case ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "MaterialDestroyedByEffect", "WHEN AN EFFECT DESTROYS THIS UNIT");
		case ETCGEffectTrigger::OnSentFromDeckToGraveyardByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "SentFromDeckByEffect", "WHEN SENT FROM DECK BY AN EFFECT");
		case ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "AnyCardSentFromDeck", "WHEN A CARD IS SENT FROM A DECK");
		case ETCGEffectTrigger::OnSentToGraveyardByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "SentByEffect", "WHEN SENT TO THE GRAVEYARD BY AN EFFECT");
		case ETCGEffectTrigger::OnWouldBeDestroyedByBattle: return NSLOCTEXT("TCGPrintedEffect", "WouldBeDestroyedByBattle", "IF THIS WOULD BE DESTROYED IN BATTLE");
		case ETCGEffectTrigger::OnAnyCardPlayedFromGraveyard: return NSLOCTEXT("TCGPrintedEffect", "AnyPlayedFromGraveyard", "WHEN A CARD IS PLAYED FROM A GRAVEYARD");
		case ETCGEffectTrigger::OnPlayedFromGraveyard: return NSLOCTEXT("TCGPrintedEffect", "PlayedFromGraveyard", "WHEN PLAYED FROM THE GRAVEYARD");
		case ETCGEffectTrigger::OnCardDiscardedByEffect: return NSLOCTEXT("TCGPrintedEffect", "CardDiscardedByEffect", "WHEN A CARD IS DISCARDED BY AN EFFECT");
		case ETCGEffectTrigger::OnEndPhase: return NSLOCTEXT("TCGPrintedEffect", "EndPhase", "END PHASE");
		case ETCGEffectTrigger::OnOpponentEffectActivated: return NSLOCTEXT("TCGPrintedEffect", "OpponentActivates", "WHEN YOUR OPPONENT ACTIVATES AN EFFECT");
		case ETCGEffectTrigger::OnMainPhaseActivated: return NSLOCTEXT("TCGPrintedEffect", "MainPhase", "MAIN PHASE");
		case ETCGEffectTrigger::OnOpponentUnitPlayed: return NSLOCTEXT("TCGPrintedEffect", "OpponentPlaysUnit", "WHEN YOUR OPPONENT PLAYS A UNIT");
		case ETCGEffectTrigger::OnAddedToHandByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "AddedToHandByEffect", "WHEN ADDED TO YOUR HAND BY AN EFFECT");
		case ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "AnyCardSentFromField", "WHEN A CARD IS SENT FROM A FIELD");
		case ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "AnyCardSentFromFieldByEffect", "WHEN AN EFFECT SENDS A CARD FROM A FIELD");
		case ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard: return NSLOCTEXT("TCGPrintedEffect", "Deathwatch", "DEATHWATCH");
		case ETCGEffectTrigger::OnYourCardTargetedByOpponentEffect: return NSLOCTEXT("TCGPrintedEffect", "YourCardTargeted", "WHEN AN OPPONENT EFFECT TARGETS YOUR CARD");
		case ETCGEffectTrigger::OnAnyUnitDestroyedByBattle: return NSLOCTEXT("TCGPrintedEffect", "AnyUnitDestroyedByBattle", "WHEN A UNIT IS DESTROYED IN BATTLE");
		case ETCGEffectTrigger::OnSentFromBoardToGraveyardByCardEffect: return NSLOCTEXT("TCGPrintedEffect", "SentFromFieldByEffect", "WHEN SENT FROM THE FIELD BY AN EFFECT");
		case ETCGEffectTrigger::OnAlliedFireUnitAttacked: return NSLOCTEXT("TCGPrintedEffect", "Reaction", "REACTION");
		case ETCGEffectTrigger::OnAnyUnitDestroyedByBurn: return NSLOCTEXT("TCGPrintedEffect", "Afterburn", "AFTERBURN");
		default: return NSLOCTEXT("TCGPrintedEffect", "Effect", "EFFECT");
		}
	}

	ETCGUIEffectTimingStyle GetTCGPrintedTimingStyle(
		const ETCGEffectTrigger Trigger,
		const bool bPassive)
	{
		if (bPassive || Trigger == ETCGEffectTrigger::None)
		{
			return ETCGUIEffectTimingStyle::Passive;
		}
		if (Trigger == ETCGEffectTrigger::OnPlay)
		{
			return ETCGUIEffectTimingStyle::OnPlay;
		}

		switch (Trigger)
		{
		case ETCGEffectTrigger::OnDestroyed:
		case ETCGEffectTrigger::OnDestroyedUnitByBattle:
		case ETCGEffectTrigger::OnDestroyedByBattle:
		case ETCGEffectTrigger::OnYourUnitDestroyedByBattle:
		case ETCGEffectTrigger::OnYourUnitDestroyed:
		case ETCGEffectTrigger::OnYourUnitDestroyedByOpponentCardEffect:
		case ETCGEffectTrigger::OnMaterialOfDestroyedUnit:
		case ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect:
		case ETCGEffectTrigger::OnAnyUnitDestroyedByBattle:
			return ETCGUIEffectTimingStyle::OnDeath;
		case ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard:
			return ETCGUIEffectTimingStyle::Deathwatch;
		case ETCGEffectTrigger::OnAlliedFireUnitAttacked:
			return ETCGUIEffectTimingStyle::Reaction;
		case ETCGEffectTrigger::OnAnyUnitDestroyedByBurn:
			return ETCGUIEffectTimingStyle::Afterburn;
		default:
			return ETCGUIEffectTimingStyle::Other;
		}
	}

	FString NormalizeTCGPrintedTimingLabel(FString Label)
	{
		Label.TrimStartAndEndInline();
		Label.ReplaceInline(TEXT("this card is "), TEXT(""), ESearchCase::IgnoreCase);
		Label.ReplaceInline(TEXT("this unit is "), TEXT(""), ESearchCase::IgnoreCase);
		Label.ReplaceInline(TEXT("card effect"), TEXT("effect"), ESearchCase::IgnoreCase);
		return Label.ToUpper();
	}

	bool TrySplitTCGPrintedTimingClause(
		const FString& FullRules,
		FString& OutTimingLabel,
		FString& OutBody)
	{
		int32 DividerIndex = INDEX_NONE;
		int32 ColonIndex = INDEX_NONE;
		int32 CommaIndex = INDEX_NONE;
		const bool bHasColon = FullRules.FindChar(TEXT(':'), ColonIndex);
		const bool bHasComma = FullRules.FindChar(TEXT(','), CommaIndex);
		if (bHasColon)
		{
			DividerIndex = ColonIndex;
		}
		else if (bHasComma)
		{
			DividerIndex = CommaIndex;
		}
		else
		{
			return false;
		}

		FString Candidate = FullRules.Left(DividerIndex);
		Candidate.TrimStartAndEndInline();
		const bool bLooksLikeTiming = Candidate.Equals(TEXT("Passive"), ESearchCase::IgnoreCase)
			|| Candidate.Equals(TEXT("Deathwatch"), ESearchCase::IgnoreCase)
			|| Candidate.Equals(TEXT("Reaction"), ESearchCase::IgnoreCase)
			|| Candidate.Equals(TEXT("Afterburn"), ESearchCase::IgnoreCase)
			|| Candidate.StartsWith(TEXT("On "), ESearchCase::IgnoreCase)
			|| Candidate.StartsWith(TEXT("When "), ESearchCase::IgnoreCase)
			|| Candidate.StartsWith(TEXT("At "), ESearchCase::IgnoreCase)
			|| Candidate.StartsWith(TEXT("During "), ESearchCase::IgnoreCase)
			|| Candidate.StartsWith(TEXT("If "), ESearchCase::IgnoreCase);
		if (!bLooksLikeTiming || Candidate.Len() > 96)
		{
			return false;
		}

		OutTimingLabel = NormalizeTCGPrintedTimingLabel(Candidate);
		OutBody = FullRules.Mid(DividerIndex + 1);
		OutBody.TrimStartAndEndInline();
		return !OutTimingLabel.IsEmpty();
	}

	bool IsTCGStandaloneKeywordEffect(const FTCGCardEffectRef* EffectRef)
	{
		return EffectRef
			&& EffectRef->Steps.Num() == 1
			&& (EffectRef->Steps[0].StepType == ETCGEffectStepType::Taunt
				|| EffectRef->Steps[0].StepType == ETCGEffectStepType::Resonate);
	}

	FString GetTCGPrintedActivationCostSentence(const FTCGCardEffectRef& EffectRef)
	{
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.Timing != ETCGEffectStepTiming::ActivationCost)
			{
				continue;
			}

			if (Step.StepType == ETCGEffectStepType::SendUnitToGraveyard)
			{
				if (Step.TargetMode == ETCGEffectTargetMode::SourceCard)
				{
					return TEXT("Send this Unit to the graveyard.");
				}
				if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
				{
					return Step.TargetFilter.bExcludeSourceCard
						|| Step.TargetFilter.bExcludeSourceUnit
							? TEXT("Send 1 other Unit you control to the graveyard.")
							: TEXT("Send 1 Unit you control to the graveyard.");
				}
				if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
				{
					return TEXT("Send it to the graveyard.");
				}
			}
			if (Step.StepType == ETCGEffectStepType::DiscardSource)
			{
				return TEXT("Discard this card.");
			}
			if (Step.StepType == ETCGEffectStepType::DiscardCards && Step.Value > 0)
			{
				if (Step.Value == 1 && (Step.TargetFilter.bExcludeSourceCard
					|| Step.TargetFilter.bExcludeSourceUnit))
				{
					return TEXT("Discard 1 other card.");
				}
				return Step.Value == 1
					? FString::Printf(TEXT("Discard %d card."), Step.Value)
					: FString::Printf(TEXT("Discard %d cards."), Step.Value);
			}
		}
		return FString();
	}

	void PopulateTCGPrintedEffectLine(
		const ETCGEffectTrigger Trigger,
		const FText& FullRulesText,
		const FTCGCardEffectRef* EffectRef,
		FTCGUIEffectLine& OutLine)
	{
		OutLine.EffectText = FullRulesText;
		const bool bStandaloneKeyword = Trigger == ETCGEffectTrigger::None
			&& IsTCGStandaloneKeywordEffect(EffectRef);
		OutLine.bPassive = !bStandaloneKeyword && (Trigger == ETCGEffectTrigger::None
			|| (EffectRef && (EffectRef->bResolveImmediatelyAsPassive
				|| EffectRef->bDisplayAsPassive)));
		OutLine.TimingStyle = GetTCGPrintedTimingStyle(Trigger, OutLine.bPassive);
		FString Body = FullRulesText.ToString();
		Body.ReplaceInline(TEXT("\r"), TEXT(""));
		Body.TrimStartAndEndInline();

		FString TimingLabel;
		FString AuthoredTimingLabel;
		FString AuthoredBody;
		const bool bHasAuthoredTiming = TrySplitTCGPrintedTimingClause(
			Body,
			AuthoredTimingLabel,
			AuthoredBody);
		if (bStandaloneKeyword)
		{
			TimingLabel.Reset();
		}
		else if (bHasAuthoredTiming)
		{
			TimingLabel = AuthoredTimingLabel;
			Body = AuthoredBody;
		}
		else if (OutLine.bPassive)
		{
			// A passive can describe a condition beginning with "When" without being
			// an event trigger. Keep the complete condition in its rules body.
			TimingLabel = TEXT("PASSIVE");
		}
		else
		{
			TimingLabel = GetTCGPrintedTriggerBadgeFallback(Trigger).ToString();
		}
		OutLine.TimingText = FText::FromString(TimingLabel);

		const FString CostSentence = EffectRef
			? GetTCGPrintedActivationCostSentence(*EffectRef)
			: FString();
		const int32 CostIndex = CostSentence.IsEmpty()
			? INDEX_NONE
			: Body.Find(CostSentence, ESearchCase::IgnoreCase, ESearchDir::FromStart);
		if (CostIndex != INDEX_NONE)
		{
			FString Lead = Body.Left(CostIndex);
			FString Outcome = Body.Mid(CostIndex + CostSentence.Len());
			Lead.TrimStartAndEndInline();
			Outcome.TrimStartAndEndInline();
			OutLine.LeadText = FText::FromString(Lead);
			OutLine.CostText = FText::FromString(CostSentence);
			OutLine.OutcomeText = FText::FromString(Outcome);
		}
		else
		{
			OutLine.LeadText = FText::FromString(Body);
		}
	}

	bool DoesTCGRulesSentenceMatchTrigger(
		const FString& Sentence,
		const ETCGEffectTrigger Trigger)
	{
		FString LowerSentence = Sentence;
		LowerSentence.ToLowerInline();

		auto ContainsAll = [&LowerSentence](std::initializer_list<const TCHAR*> Terms)
		{
			for (const TCHAR* Term : Terms)
			{
				if (!LowerSentence.Contains(Term))
				{
					return false;
				}
			}
			return true;
		};

		switch (Trigger)
		{
		case ETCGEffectTrigger::None:
			return LowerSentence.StartsWith(TEXT("this card gains"))
				|| LowerSentence.StartsWith(TEXT("this unit gains"))
				|| LowerSentence.StartsWith(TEXT("gain "));
		case ETCGEffectTrigger::OnPlay:
			return LowerSentence.Contains(TEXT("on play"))
				|| LowerSentence.Contains(TEXT("when played"))
				|| ContainsAll({TEXT("this card"), TEXT("played")});
		case ETCGEffectTrigger::OnDestroyed:
			return ContainsAll({TEXT("this card"), TEXT("destroyed")});
		case ETCGEffectTrigger::OnDestroyedByBattle:
			return ContainsAll({TEXT("this card"), TEXT("destroyed"), TEXT("battle")});
		case ETCGEffectTrigger::OnDestroyedUnitByBattle:
			return ContainsAll({TEXT("destroy"), TEXT("unit"), TEXT("battle")});
		case ETCGEffectTrigger::OnSentToGraveyard:
		case ETCGEffectTrigger::OnSentToGraveyardByCardEffect:
			return ContainsAll({TEXT("this card"), TEXT("sent"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnSentFromDeckToGraveyard:
		case ETCGEffectTrigger::OnSentFromDeckToGraveyardByCardEffect:
			return ContainsAll({TEXT("this card"), TEXT("deck"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnSentFromHandToGraveyard:
			return ContainsAll({TEXT("this card"), TEXT("hand"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnSentFromBoardToGraveyard:
		case ETCGEffectTrigger::OnSentFromBoardToGraveyardByCardEffect:
			return ContainsAll({TEXT("this card"), TEXT("field"), TEXT("graveyard")})
				|| ContainsAll({TEXT("this card"), TEXT("board"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnSentFromMaterialToGraveyard:
		case ETCGEffectTrigger::OnMaterialOfDestroyedUnit:
		case ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect:
			return LowerSentence.Contains(TEXT("material"));
		case ETCGEffectTrigger::OnBanished:
			return LowerSentence.Contains(TEXT("banish"));
		case ETCGEffectTrigger::OnAttack:
			return LowerSentence.Contains(TEXT("declares an attack"))
				|| LowerSentence.Contains(TEXT("when this card attacks"))
				|| LowerSentence.Contains(TEXT("when this unit attacks"));
		case ETCGEffectTrigger::OnCardSentToYourGraveyard:
			return ContainsAll({TEXT("card"), TEXT("sent"), TEXT("your graveyard")});
		case ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard:
			return ContainsAll({TEXT("card"), TEXT("deck"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard:
			return ContainsAll({TEXT("card"), TEXT("field"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect:
			return ContainsAll({TEXT("card"), TEXT("field"), TEXT("graveyard"), TEXT("effect")});
		case ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard:
			return ContainsAll({TEXT("unit"), TEXT("field"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnYourCardTargetedByOpponentEffect:
			return ContainsAll({TEXT("opponent"), TEXT("target"), TEXT("effect")});
		case ETCGEffectTrigger::OnAnyUnitDestroyedByBattle:
			return ContainsAll({TEXT("unit"), TEXT("destroyed"), TEXT("battle")});
		case ETCGEffectTrigger::OnAlliedFireUnitAttacked:
			return LowerSentence.Contains(TEXT("reaction"))
				|| ContainsAll({TEXT("allied"), TEXT("fire"), TEXT("attacked")});
		case ETCGEffectTrigger::OnAnyUnitDestroyedByBurn:
			return LowerSentence.Contains(TEXT("afterburn"))
				|| ContainsAll({TEXT("unit"), TEXT("destroyed"), TEXT("burn")});
		case ETCGEffectTrigger::OnAnyCardPlayedFromGraveyard:
			return ContainsAll({TEXT("card"), TEXT("play"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnPlayedFromGraveyard:
			return ContainsAll({TEXT("this card"), TEXT("play"), TEXT("graveyard")});
		case ETCGEffectTrigger::OnCardDiscardedByEffect:
			return LowerSentence.Contains(TEXT("discard"));
		case ETCGEffectTrigger::OnAddedToHandByCardEffect:
			return ContainsAll({TEXT("this card"), TEXT("added"), TEXT("hand"), TEXT("effect")});
		case ETCGEffectTrigger::OnEndPhase:
			return LowerSentence.Contains(TEXT("end phase"));
		case ETCGEffectTrigger::OnOpponentEffectActivated:
			return ContainsAll({TEXT("opponent"), TEXT("activat"), TEXT("effect")});
		case ETCGEffectTrigger::OnMainPhaseActivated:
			return LowerSentence.Contains(TEXT("main phase"));
		case ETCGEffectTrigger::OnYourUnitPlayed:
			return ContainsAll({TEXT("you"), TEXT("play"), TEXT("unit")});
		case ETCGEffectTrigger::OnOpponentUnitPlayed:
			return ContainsAll({TEXT("opponent"), TEXT("play"), TEXT("unit")});
		default:
			return false;
		}
	}

	TArray<FString> SplitTCGRulesIntoSentences(FString RulesText)
	{
		RulesText.ReplaceInline(TEXT("\r"), TEXT(""));
		FString AuthoredTitle;
		FString Body;
		if (RulesText.Split(TEXT("\n"), &AuthoredTitle, &Body)
			&& AuthoredTitle.TrimStartAndEnd().Len() <= 56)
		{
			RulesText = Body;
		}

		TArray<FString> Sentences;
		FString CurrentSentence;
		for (int32 CharacterIndex = 0; CharacterIndex < RulesText.Len(); ++CharacterIndex)
		{
			const TCHAR Character = RulesText[CharacterIndex];
			CurrentSentence.AppendChar(Character);
			const bool bSentenceTerminator = Character == TEXT('.')
				|| Character == TEXT('!')
				|| Character == TEXT('?');
			const bool bBoundary = bSentenceTerminator
				&& (CharacterIndex + 1 >= RulesText.Len()
					|| FChar::IsWhitespace(RulesText[CharacterIndex + 1]));
			if (bBoundary)
			{
				CurrentSentence.TrimStartAndEndInline();
				if (!CurrentSentence.IsEmpty())
				{
					Sentences.Add(CurrentSentence);
				}
				CurrentSentence.Reset();
			}
		}

		CurrentSentence.TrimStartAndEndInline();
		if (!CurrentSentence.IsEmpty())
		{
			Sentences.Add(CurrentSentence);
		}
		return Sentences;
	}

	FText GetTCGFallbackEffectRulesText(
		const UTCG_CardDefinition& Definition,
		const FTCGCardEffectRef& MatchedEffect)
	{
		if (Definition.Description.IsEmpty())
		{
			return FText::GetEmpty();
		}

		const TArray<FString> Sentences =
			SplitTCGRulesIntoSentences(Definition.Description.ToString());
		if (Sentences.IsEmpty())
		{
			return Definition.Description;
		}
		if (Definition.Effects.Num() <= 1)
		{
			return FText::FromString(FString::Join(Sentences, TEXT(" ")));
		}

		int32 MatchedEffectIndex = Definition.Effects.IndexOfByPredicate(
			[&MatchedEffect](const FTCGCardEffectRef& Candidate)
			{
				return &Candidate == &MatchedEffect;
			});
		if (MatchedEffectIndex == INDEX_NONE)
		{
			MatchedEffectIndex = Definition.Effects.IndexOfByPredicate(
				[&MatchedEffect](const FTCGCardEffectRef& Candidate)
				{
					return Candidate.EffectId == MatchedEffect.EffectId
						&& Candidate.Trigger == MatchedEffect.Trigger;
				});
		}

		int32 StartSentenceIndex = INDEX_NONE;
		for (int32 SentenceIndex = 0; SentenceIndex < Sentences.Num(); ++SentenceIndex)
		{
			if (DoesTCGRulesSentenceMatchTrigger(
				Sentences[SentenceIndex], MatchedEffect.Trigger))
			{
				StartSentenceIndex = SentenceIndex;
				break;
			}
		}
		if (StartSentenceIndex == INDEX_NONE)
		{
			StartSentenceIndex = FMath::Clamp(MatchedEffectIndex, 0, Sentences.Num() - 1);
		}

		int32 EndSentenceIndex = Sentences.Num();
		for (int32 EffectIndex = MatchedEffectIndex + 1;
			EffectIndex >= 0 && EffectIndex < Definition.Effects.Num();
			++EffectIndex)
		{
			for (int32 SentenceIndex = StartSentenceIndex + 1;
				SentenceIndex < Sentences.Num();
				++SentenceIndex)
			{
				if (DoesTCGRulesSentenceMatchTrigger(
					Sentences[SentenceIndex], Definition.Effects[EffectIndex].Trigger))
				{
					EndSentenceIndex = SentenceIndex;
					break;
				}
			}
			if (EndSentenceIndex < Sentences.Num())
			{
				break;
			}
		}

		TArray<FString> EffectSentences;
		for (int32 SentenceIndex = StartSentenceIndex;
			SentenceIndex < EndSentenceIndex;
			++SentenceIndex)
		{
			EffectSentences.Add(Sentences[SentenceIndex]);
		}
		return EffectSentences.IsEmpty()
			? Definition.Description
			: FText::FromString(FString::Join(EffectSentences, TEXT(" ")));
	}

	FTCGOptionalEffectChoiceOptionData BuildTCGOptionalEffectOptionData(
		const ATCG_GameState& GameState,
		const FGuid& OptionId,
		const FGuid& SourceCardInstanceId,
		const FName EffectId,
		const ETCGEffectTrigger Trigger)
	{
		FTCGOptionalEffectChoiceOptionData Result;
		Result.OptionId = OptionId;
		Result.SourceCardInstanceId = SourceCardInstanceId;
		Result.EffectId = EffectId;
		Result.TriggerText = Trigger == ETCGEffectTrigger::None
			? FText::GetEmpty()
			: GetTCGTriggerDisplayText(Trigger);
		Result.TimingStyle = GetTCGPrintedTimingStyle(
			Trigger,
			Trigger == ETCGEffectTrigger::None);

		const FTCGCardInstance* SourceCard =
			GameState.FindCardInstance(SourceCardInstanceId);
		const UTCG_CardDefinition* Definition = SourceCard
			? GameState.FindDebugCardDefinitionById(SourceCard->CardDefinitionId)
			: nullptr;
		if (Definition)
		{
			Result.SourceCardName = Definition->DisplayName.IsEmpty()
				? FText::FromName(Definition->CardDefinitionId)
				: Definition->DisplayName;
			Result.EffectText = Definition->Description;

			const FTCGCardEffectRef* MatchedEffect = nullptr;
			for (const FTCGCardEffectRef& Effect : Definition->Effects)
			{
				const bool bIdMatches = !EffectId.IsNone() && Effect.EffectId == EffectId;
				const bool bTriggerFallbackMatches = EffectId.IsNone()
					&& Effect.Trigger == Trigger;
				if (bIdMatches || bTriggerFallbackMatches)
				{
					MatchedEffect = &Effect;
					break;
				}
			}

			if (MatchedEffect)
			{
				if (!MatchedEffect->DisplayName.IsEmpty())
				{
					Result.EffectName = MatchedEffect->DisplayName;
				}
				Result.EffectText = !MatchedEffect->RulesText.IsEmpty()
					? MatchedEffect->RulesText
					: GetTCGFallbackEffectRulesText(*Definition, *MatchedEffect);
			}
		}
		else if (SourceCard)
		{
			Result.SourceCardName = FText::FromName(SourceCard->CardDefinitionId);
		}

		if (Result.EffectName.IsEmpty() && !EffectId.IsNone())
		{
			Result.EffectName = FText::FromString(
				HumanizeTCGEffectIdentifier(EffectId.ToString()));
		}

		// Several current assets place a short authored effect title on the first
		// line of the card description. Preserve it as the title and avoid repeating
		// that same line in the rules copy.
		if (!Result.EffectText.IsEmpty())
		{
			FString FirstLine;
			FString RemainingText;
			if (Result.EffectText.ToString().Split(
				TEXT("\n"), &FirstLine, &RemainingText)
				&& FirstLine.Len() <= 56)
			{
				if (Result.EffectName.IsEmpty())
				{
					Result.EffectName = FText::FromString(FirstLine.TrimStartAndEnd());
				}
				Result.EffectText = FText::FromString(RemainingText.TrimStartAndEnd());
			}
		}

		if (Result.SourceCardName.IsEmpty())
		{
			Result.SourceCardName = NSLOCTEXT("TCGChoiceUI", "UnknownSourceCard", "Unknown Card");
		}
		if (!Result.TriggerText.IsEmpty()
			&& Result.EffectName.ToString().Equals(
				Result.SourceCardName.ToString(),
				ESearchCase::IgnoreCase))
		{
			// Legacy EffectIds are sometimes just the card name. Repeating
			// "Card / Card" adds no information, so use the exact trigger as
			// the concise effect label while retaining the authored rules below.
			Result.EffectName = Result.TriggerText;
		}
		if (Result.EffectName.IsEmpty())
		{
			Result.EffectName = Result.TriggerText.IsEmpty()
				? NSLOCTEXT("TCGChoiceUI", "GenericEffectName", "Card Effect")
				: Result.TriggerText;
		}
		return Result;
	}
}

void ATCG_PlayerController::DecorateCardDataForChoice(
	FTCGCardWidgetData& InOutCardData) const
{
	const FGuid CardInstanceId = InOutCardData.CardInstanceId;
	InOutCardData.bIsChoiceEligible = IsChoiceCardEligible(CardInstanceId);
	InOutCardData.bIsChoiceSelected =
		SelectedChoiceCardInstanceIds.Contains(CardInstanceId)
		|| ActivePlayerChoice.PreviouslySelectedCardInstanceIds.Contains(
			CardInstanceId);
	InOutCardData.bShowChoiceTargetReticle =
		ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::EffectTarget
		&& InOutCardData.bIsChoiceSelected;
}

void ATCG_PlayerController::BuildChoiceBrowserCards(
	TArray<FTCGCardWidgetData>& OutCards) const
{
	OutCards.Reset();
	if (!GetWorld() || !IsLocalPlayerChoosing())
	{
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	if (!TCGGameState)
	{
		return;
	}

	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect
		&& ActivePlayerChoice.bOrderingOptionalEffects)
	{
		OutCards.Reserve(ActivePlayerChoice.OptionalEffectOptions.Num());
		for (const FTCGOptionalEffectChoiceOptionData& Option : ActivePlayerChoice.OptionalEffectOptions)
		{
			FTCGCardWidgetData CardData;
			if (const FTCGCardInstance* SourceCard =
				TCGGameState->FindCardInstance(Option.SourceCardInstanceId))
			{
				CardData = BuildCardWidgetDataFromCard(
					*TCGGameState,
					*SourceCard,
					OutCards.Num());
			}

			// Option ids are server-authored opaque selection tokens. Reuse the
			// source card's art/stats while keeping each effect independently
			// selectable when one card produced multiple simultaneous effects.
			CardData.CardInstanceId = Option.OptionId;
			CardData.CardName = Option.SourceCardName;
			CardData.HandIndex = OutCards.Num();
			CardData.ZoneLabel = Option.EffectName;
			CardData.bIsFaceDown = false;
			CardData.bIsPlayable = false;
			CardData.bCanOverlay = false;
			CardData.bCanActivate = false;
			CardData.bIsChoiceEligible = Option.OptionId.IsValid();
			CardData.bIsChoiceSelected =
				SelectedChoiceCardInstanceIds.Contains(Option.OptionId);
			CardData.Effects.Reset();
			if (!Option.EffectText.IsEmpty() || !Option.TriggerText.IsEmpty())
			{
				FTCGUIEffectLine EffectLine;
				EffectLine.EffectName = Option.EffectName;
				PopulateTCGPrintedEffectLine(
					ETCGEffectTrigger::None,
					Option.EffectText,
					nullptr,
					EffectLine);
				// Triggerless printed effects are passive, but this temporary card is an
				// effect-ordering choice. Its server-authored trigger remains the truth.
				EffectLine.bPassive = false;
				EffectLine.TimingStyle = Option.TimingStyle;
				if (!Option.TriggerText.IsEmpty()
					&& EffectLine.TimingText.ToString().Equals(TEXT("PASSIVE"), ESearchCase::IgnoreCase))
				{
					EffectLine.TimingText = FText::FromString(
						NormalizeTCGPrintedTimingLabel(Option.TriggerText.ToString()));
				}
				CardData.Effects.Add(MoveTemp(EffectLine));
			}
			OutCards.Add(MoveTemp(CardData));
		}
		return;
	}

	const TArray<FGuid>& DisplayedCardIds = ActivePlayerChoice.VisibleCardInstanceIds.IsEmpty()
		? ActivePlayerChoice.EligibleCardInstanceIds
		: ActivePlayerChoice.VisibleCardInstanceIds;
	OutCards.Reserve(DisplayedCardIds.Num());
	for (const FGuid& CardInstanceId : DisplayedCardIds)
	{
		const FTCGCardInstance* Card = TCGGameState->FindCardInstance(CardInstanceId);
		if (!Card)
		{
			continue;
		}

		FTCGCardWidgetData CardData = BuildCardWidgetDataFromCard(
			*TCGGameState,
			*Card,
			OutCards.Num());
		DecorateCardDataForChoice(CardData);
		OutCards.Add(MoveTemp(CardData));
	}
}

const FTCGOptionalEffectChoiceOptionData*
ATCG_PlayerController::GetSelectedOptionalEffectOption() const
{
	if (!ActivePlayerChoice.bOrderingOptionalEffects
		|| SelectedChoiceCardInstanceIds.Num() != 1)
	{
		return nullptr;
	}

	const FGuid SelectedOptionId = SelectedChoiceCardInstanceIds[0];
	return ActivePlayerChoice.OptionalEffectOptions.FindByPredicate(
		[SelectedOptionId](const FTCGOptionalEffectChoiceOptionData& Option)
		{
			return Option.OptionId == SelectedOptionId;
		});
}

bool ATCG_PlayerController::CanConfirmPlayerChoice() const
{
	if (!IsLocalPlayerChoosing() || bChoiceSubmissionPending)
	{
		return false;
	}

	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect)
	{
		return !ActivePlayerChoice.bOrderingOptionalEffects
			|| GetSelectedOptionalEffectOption() != nullptr;
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::Mulligan)
	{
		// Selecting no cards is the explicit "keep" action. The server still
		// validates every submitted id against the original opening hand.
		return SelectedChoiceCardInstanceIds.Num()
			<= FMath::Max(0, ActivePlayerChoice.RequiredCount);
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlaySourceToEmptyZone)
	{
		return SelectedChoiceZoneIds.Num() == 1
			|| (ActivePlayerChoice.bCanAddToHandInstead
				&& SelectedChoiceZoneIds.IsEmpty());
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone)
	{
		return bChoiceAwaitingZoneSelection
			? SelectedChoiceCardInstanceIds.Num() == 1 && SelectedChoiceZoneIds.Num() == 1
			: SelectedChoiceCardInstanceIds.Num() == 1;
	}

	const int32 MaximumCount = FMath::Max(1, ActivePlayerChoice.RequiredCount);
	const int32 MinimumCount = FMath::Clamp(ActivePlayerChoice.MinimumCount, 1, MaximumCount);
	return SelectedChoiceCardInstanceIds.Num() >= MinimumCount
		&& SelectedChoiceCardInstanceIds.Num() <= MaximumCount;
}

bool ATCG_PlayerController::ShouldAutoConfirmSingleCardSelectionForChoice(
	const FTCGPlayerChoicePresentationData& ChoiceData,
	const TArray<FGuid>& SelectedCardInstanceIds,
	const bool bAwaitingZoneSelection,
	const bool bSubmissionPending)
{
	if (!ChoiceData.bIsPending
		|| !ChoiceData.bViewerIsChooser
		|| ChoiceData.bCanCancel
		|| bAwaitingZoneSelection
		|| bSubmissionPending
		|| ChoiceData.RequiredCount != 1
		|| ChoiceData.MinimumCount != 1
		|| SelectedCardInstanceIds.Num() != 1
		|| !ChoiceData.EligibleCardInstanceIds.Contains(SelectedCardInstanceIds[0]))
	{
		return false;
	}

	// These choices either express an explicit yes/no decision or require a
	// second input after the card click. Submitting them here would remove the
	// player's chance to decline or skip the required destination step.
	switch (ChoiceData.ChoiceKind)
	{
	case ETCGPlayerChoiceKind::None:
	case ETCGPlayerChoiceKind::OptionalEffect:
	case ETCGPlayerChoiceKind::Mulligan:
	case ETCGPlayerChoiceKind::PlaySourceToEmptyZone:
	case ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone:
		return false;
	default:
		return true;
	}
}

FText ATCG_PlayerController::GetPlayerChoiceHeading() const
{
	if (bChoiceSubmissionPending)
	{
		return NSLOCTEXT("TCGChoiceUI", "ChoiceSubmittedHeading", "CHOICE SUBMITTED");
	}

	switch (ActivePlayerChoice.ChoiceKind)
	{
	case ETCGPlayerChoiceKind::ExtraDeckToHand:
		return NSLOCTEXT("TCGChoiceUI", "ExtraDeckHeading", "WARD BROKEN - CHOOSE A CARD");
	case ETCGPlayerChoiceKind::Mulligan:
		return NSLOCTEXT("TCGChoiceUI", "MulliganHeading", "MULLIGAN");
	case ETCGPlayerChoiceKind::OptionalEffect:
		return ActivePlayerChoice.bOrderingOptionalEffects
			? FText::Format(
				NSLOCTEXT("TCGChoiceUI", "OptionalOrderHeading", "SELECT CHAIN LINK {0}"),
				FText::AsNumber(FMath::Max(1, ActivePlayerChoice.NextOptionalChainLink)))
			: NSLOCTEXT("TCGChoiceUI", "OptionalHeading", "OPTIONAL EFFECT");
	case ETCGPlayerChoiceKind::EffectTarget:
		return NSLOCTEXT("TCGChoiceUI", "EffectTargetHeading", "TARGET A CARD");
	case ETCGPlayerChoiceKind::DiscardFromHand:
		return FText::Format(
			NSLOCTEXT("TCGChoiceUI", "DiscardHeading", "DISCARD {0} CARDS"),
			FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)));
	case ETCGPlayerChoiceKind::GraveyardToDeck:
		return NSLOCTEXT("TCGChoiceUI", "GraveDeckHeading", "RETURN FROM GRAVEYARD");
	case ETCGPlayerChoiceKind::HandToTopDeck:
		return NSLOCTEXT("TCGChoiceUI", "HandDeckHeading", "RETURN FROM HAND");
	case ETCGPlayerChoiceKind::PlaySourceToEmptyZone:
		if (ActivePlayerChoice.bCanAddToHandInstead)
		{
			return NSLOCTEXT("TCGChoiceUI", "CardDestinationHeading", "CHOOSE A DESTINATION");
		}
		return NSLOCTEXT("TCGChoiceUI", "SourceZoneHeading", "SELECT AN EMPTY ZONE");
	case ETCGPlayerChoiceKind::AttachSourceToWaterUnit:
		return NSLOCTEXT("TCGChoiceUI", "AttachHeading", "TARGET A WATER UNIT");
	case ETCGPlayerChoiceKind::RevealDeckCard:
		return NSLOCTEXT("TCGChoiceUI", "RevealHeading", "REVEALED CARDS");
	case ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone:
		return bChoiceAwaitingZoneSelection
			? (ActivePlayerChoice.bAllowOccupiedZones
				? NSLOCTEXT("TCGChoiceUI", "GravePlayAnyZoneHeading", "SELECT ITS ZONE")
				: NSLOCTEXT("TCGChoiceUI", "GravePlayZoneHeading", "SELECT ITS EMPTY ZONE"))
			: NSLOCTEXT("TCGChoiceUI", "GravePlayCardHeading", "PLAY FROM GRAVEYARD");
	case ETCGPlayerChoiceKind::GraveyardCardsToHandAndTopDeck:
		return NSLOCTEXT("TCGChoiceUI", "RecoveryHeading", "RECOVER TWO CARDS");
	case ETCGPlayerChoiceKind::RemoveMaterial:
		return NSLOCTEXT("TCGChoiceUI", "RemoveMaterialHeading", "DETACH AN ESSENCE");
	case ETCGPlayerChoiceKind::SwapOpponentUnitZones:
		return NSLOCTEXT("TCGChoiceUI", "SwapHeading", "SWAP OPPONENT UNITS");
	default:
		return NSLOCTEXT("TCGChoiceUI", "GenericHeading", "MAKE A CHOICE");
	}
}

FText ATCG_PlayerController::GetPlayerChoiceInstruction() const
{
	if (bChoiceSubmissionPending)
	{
		return NSLOCTEXT("TCGChoiceUI", "ChoiceSubmittedInstruction", "Waiting for the server to resolve your choice.");
	}

	switch (ActivePlayerChoice.ChoiceKind)
	{
	case ETCGPlayerChoiceKind::ExtraDeckToHand:
		return NSLOCTEXT(
			"TCGChoiceUI",
			"ExtraDeckInstruction",
			"Choose 1 card from your Extra Deck to add to your hand.");
	case ETCGPlayerChoiceKind::Mulligan:
		return NSLOCTEXT(
			"TCGChoiceUI",
			"MulliganInstruction",
			"Select any cards to place on the bottom of your deck. You will draw the same number. Select none to keep your hand. Press Enter to confirm.");
	case ETCGPlayerChoiceKind::OptionalEffect:
		if (ActivePlayerChoice.bOrderingOptionalEffects)
		{
			if (ActivePlayerChoice.bOrderingRequiredEffects)
			{
				return GetSelectedOptionalEffectOption()
					? NSLOCTEXT(
						"TCGChoiceUI",
						"RequiredOrderSelectedInstruction",
						"Add the selected mandatory effect as the next chain link, or select a different effect.")
					: NSLOCTEXT(
						"TCGChoiceUI",
						"RequiredOrderInstruction",
						"Select the next mandatory effect. Every listed effect must be ordered before the chain resolves.");
			}
			return GetSelectedOptionalEffectOption()
				? NSLOCTEXT(
					"TCGChoiceUI",
					"OptionalOrderSelectedInstruction",
					"Add the selected effect as the next chain link, or select a different effect.")
				: NSLOCTEXT(
					"TCGChoiceUI",
					"OptionalOrderInstruction",
					"Select the next optional effect. Finish when you are ready to resolve the chain.");
		}
		return NSLOCTEXT("TCGChoiceUI", "OptionalInstruction", "Activate this optional effect, or decline it.");
	case ETCGPlayerChoiceKind::EffectTarget:
		return FText::Format(
			ChoiceUsesCardBrowser()
				? NSLOCTEXT(
					"TCGChoiceUI",
					"EffectTargetBrowserInstruction",
					"Select {0} eligible card(s) below. The choice submits automatically when complete.")
				: NSLOCTEXT(
					"TCGChoiceUI",
					"EffectTargetInstruction",
					"Select {0} highlighted card(s). Click a selected target again to deselect it."),
			FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)));
	case ETCGPlayerChoiceKind::DiscardFromHand:
		return FText::Format(
			NSLOCTEXT(
				"TCGChoiceUI",
				"DiscardInstruction",
				"Select exactly {0} highlighted cards from your hand, then confirm."),
			FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)));
	case ETCGPlayerChoiceKind::GraveyardToDeck:
		if (ActivePlayerChoice.MinimumCount < ActivePlayerChoice.RequiredCount)
		{
			return ActivePlayerChoice.bDeckDestinationIsTop
				? FText::Format(
					NSLOCTEXT("TCGChoiceUI", "GraveTopUpToInstruction", "Select up to {0} cards to place on top of your deck. Selection order is preserved."),
					FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)))
				: FText::Format(
					NSLOCTEXT("TCGChoiceUI", "GraveBottomUpToInstruction", "Select up to {0} cards to place on the bottom of your deck. Selection order is preserved."),
					FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)));
		}
		return ActivePlayerChoice.bDeckDestinationIsTop
			? NSLOCTEXT("TCGChoiceUI", "GraveTopInstruction", "Select cards to place on top of your deck. Selection order is preserved.")
			: NSLOCTEXT("TCGChoiceUI", "GraveBottomInstruction", "Select cards to place on the bottom of your deck. Selection order is preserved.");
	case ETCGPlayerChoiceKind::HandToTopDeck:
		return NSLOCTEXT("TCGChoiceUI", "HandTopInstruction", "Select the highlighted cards in your hand to place on top of your deck.");
	case ETCGPlayerChoiceKind::PlaySourceToEmptyZone:
		if (ActivePlayerChoice.bCanAddToHandInstead)
		{
			return NSLOCTEXT(
				"TCGChoiceUI",
				"CardDestinationInstruction",
				"Click a highlighted empty zone to play the selected card, or add it to your hand.");
		}
		return NSLOCTEXT("TCGChoiceUI", "SourceZoneInstruction", "Click one highlighted empty field zone to play the card.");
	case ETCGPlayerChoiceKind::AttachSourceToWaterUnit:
		return NSLOCTEXT("TCGChoiceUI", "AttachInstruction", "Target 1 highlighted Water Unit, then confirm.");
	case ETCGPlayerChoiceKind::RevealDeckCard:
		return NSLOCTEXT("TCGChoiceUI", "RevealInstruction", "Select 1 highlighted revealed card, then confirm.");
	case ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone:
		return bChoiceAwaitingZoneSelection
			? (ActivePlayerChoice.bAllowOccupiedZones
				? NSLOCTEXT("TCGChoiceUI", "GravePlayAnyZoneInstruction", "The card is selected. Click a highlighted empty or legal overlay zone to play it.")
				: NSLOCTEXT("TCGChoiceUI", "GravePlayZoneInstruction", "The card is selected. Click a highlighted empty zone to play it."))
			: NSLOCTEXT("TCGChoiceUI", "GravePlayCardInstruction", "Select a highlighted card. You will select its empty zone next.");
	case ETCGPlayerChoiceKind::GraveyardCardsToHandAndTopDeck:
		return NSLOCTEXT("TCGChoiceUI", "RecoveryInstruction", "Select 2 different cards: the first goes to your hand; the second goes on top of your deck.");
	case ETCGPlayerChoiceKind::RemoveMaterial:
		return NSLOCTEXT("TCGChoiceUI", "RemoveMaterialInstruction", "Target 1 Essence beneath that Unit, then confirm.");
	case ETCGPlayerChoiceKind::SwapOpponentUnitZones:
		return NSLOCTEXT("TCGChoiceUI", "SwapInstruction", "Click two highlighted opponent units to swap their zones.");
	default:
		return NSLOCTEXT("TCGChoiceUI", "GenericInstruction", "Select highlighted targets, then confirm.");
	}
}

FText ATCG_PlayerController::GetPlayerChoiceProgress() const
{
	if (bChoiceSubmissionPending)
	{
		return NSLOCTEXT("TCGChoiceUI", "ResolvingProgress", "RESOLVING...");
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::Mulligan)
	{
		return FText::Format(
			NSLOCTEXT("TCGChoiceUI", "MulliganProgress", "SELECTED  {0}/{1}"),
			FText::AsNumber(SelectedChoiceCardInstanceIds.Num()),
			FText::AsNumber(FMath::Max(0, ActivePlayerChoice.RequiredCount)));
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::ExtraDeckToHand)
	{
		return FText::Format(
			NSLOCTEXT("TCGChoiceUI", "ExtraDeckProgress", "SELECTED  {0}/1"),
			FText::AsNumber(SelectedChoiceCardInstanceIds.Num()));
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect)
	{
		if (ActivePlayerChoice.bOrderingOptionalEffects)
		{
			if (const FTCGOptionalEffectChoiceOptionData* SelectedOption =
				GetSelectedOptionalEffectOption())
			{
				return FText::Format(
					NSLOCTEXT("TCGChoiceUI", "OptionalOrderSelectedProgress", "SELECTED  {0} - {1}"),
					SelectedOption->SourceCardName,
					SelectedOption->EffectName);
			}
			return FText::Format(
				ActivePlayerChoice.bOrderingRequiredEffects
					? NSLOCTEXT("TCGChoiceUI", "RequiredOrderProgress", "{0} MANDATORY EFFECTS REMAINING")
					: NSLOCTEXT("TCGChoiceUI", "OptionalOrderProgress", "{0} OPTIONAL EFFECTS REMAINING"),
				FText::AsNumber(FMath::Max(0, ActivePlayerChoice.OptionalEffectsRemaining)));
		}
		return NSLOCTEXT("TCGChoiceUI", "OptionalProgress", "ACTIVATE OR DECLINE");
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlaySourceToEmptyZone
		|| bChoiceAwaitingZoneSelection)
	{
		if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlaySourceToEmptyZone
			&& ActivePlayerChoice.bCanAddToHandInstead)
		{
			return NSLOCTEXT("TCGChoiceUI", "CardDestinationProgress", "PLAY OR ADD TO HAND");
		}
		return FText::Format(
			NSLOCTEXT("TCGChoiceUI", "ZoneProgress", "ZONE  {0}/1"),
			FText::AsNumber(SelectedChoiceZoneIds.Num()));
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::GraveyardCardsToHandAndTopDeck
		&& SelectedChoiceCardInstanceIds.Num() == 1)
	{
		return NSLOCTEXT("TCGChoiceUI", "RecoverySecondProgress", "1/2  -  NOW SELECT THE CARD FOR THE TOP OF YOUR DECK");
	}

	return FText::Format(
		NSLOCTEXT("TCGChoiceUI", "CardProgress", "SELECTED  {0}/{1}"),
		FText::AsNumber(SelectedChoiceCardInstanceIds.Num()),
		FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)));
}

FText ATCG_PlayerController::GetPlayerChoiceConfirmLabel() const
{
	const bool bImmediateZoneChoice =
		(ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlaySourceToEmptyZone
			&& !ActivePlayerChoice.bCanAddToHandInstead)
		|| (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone
			&& bChoiceAwaitingZoneSelection);
	if (bImmediateZoneChoice)
	{
		return FText::GetEmpty();
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::EffectTarget)
	{
		return FText::GetEmpty();
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::Mulligan)
	{
		return SelectedChoiceCardInstanceIds.IsEmpty()
			? NSLOCTEXT("TCGChoiceUI", "KeepOpeningHandChoice", "KEEP HAND  [ENTER]")
			: FText::Format(
				NSLOCTEXT("TCGChoiceUI", "ConfirmMulliganChoice", "REPLACE {0}  [ENTER]"),
				FText::AsNumber(SelectedChoiceCardInstanceIds.Num()));
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::ExtraDeckToHand)
	{
		return NSLOCTEXT("TCGChoiceUI", "TakeExtraDeckCard", "ADD TO HAND");
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect)
	{
		return ActivePlayerChoice.bOrderingOptionalEffects
			? NSLOCTEXT("TCGChoiceUI", "AddChainLinkChoice", "ADD TO CHAIN")
			: NSLOCTEXT("TCGChoiceUI", "ActivateChoice", "ACTIVATE");
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlaySourceToEmptyZone
		&& ActivePlayerChoice.bCanAddToHandInstead)
	{
		return NSLOCTEXT("TCGChoiceUI", "AddSelectedCardToHand", "ADD TO HAND");
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone)
	{
		return NSLOCTEXT("TCGChoiceUI", "ChooseZoneNext", "SELECT ZONE");
	}
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::DiscardFromHand)
	{
		return FText::Format(
			NSLOCTEXT("TCGChoiceUI", "ConfirmDiscardChoice", "DISCARD {0}"),
			FText::AsNumber(FMath::Max(1, ActivePlayerChoice.RequiredCount)));
	}
	return NSLOCTEXT("TCGChoiceUI", "ConfirmChoice", "CONFIRM");
}

FText ATCG_PlayerController::GetPlayerChoiceCancelLabel() const
{
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::OptionalEffect)
	{
		return ActivePlayerChoice.bOrderingOptionalEffects
			? (ActivePlayerChoice.bOrderingRequiredEffects
				? FText::GetEmpty()
				: NSLOCTEXT("TCGChoiceUI", "FinishOptionalChainChoice", "FINISH CHAIN"))
			: NSLOCTEXT("TCGChoiceUI", "DeclineOptionalChoice", "DECLINE");
	}
	return NSLOCTEXT("TCGChoiceUI", "CancelChoice", "CANCEL");
}

void ATCG_PlayerController::RefreshPlayerChoicePresentation()
{
	if (!IsLocalPlayerController() || !MatchHUDWidget)
	{
		return;
	}
	if (ActivityLogWidget)
	{
		// The narrow rail can overlap the modal at smaller logical resolutions.
		// Keep it visible but make the complete rail pass-through for the duration
		// of any mandatory player choice.
		ActivityLogWidget->SetVisibility(ActivePlayerChoice.bIsPending
			? ESlateVisibility::HitTestInvisible
			: ESlateVisibility::SelfHitTestInvisible);
	}
	if (!ActivePlayerChoice.bIsPending)
	{
		bPlayerChoicePresentationDeferred = false;
		MatchHUDWidget->ClearPlayerChoicePresentation();
		return;
	}
	if (IsPresentationBusyForPlayerChoice())
	{
		// Keep the authoritative choice data and input lock immediately, but do not
		// cover the card motion that explains why the choice exists. The panel and
		// browser are reconstructed from ActivePlayerChoice as soon as the FIFO drains.
		bPlayerChoicePresentationDeferred = true;
		MatchHUDWidget->ClearPlayerChoicePresentation();
		return;
	}
	bPlayerChoicePresentationDeferred = false;

	if (!IsLocalPlayerChoosing())
	{
		// A public pile inspection is independent from the hidden chooser's
		// rules prompt. Only clear a stale local choice browser here.
		MatchHUDWidget->ClearChoiceCardBrowser();
		MatchHUDWidget->SetPlayerChoicePresentation(
			true,
			false,
			NSLOCTEXT("TCGChoiceUI", "WaitingHeading", "WAITING FOR PLAYER"),
			FText::GetEmpty(),
			FTCGCardWidgetData(),
			false,
			FText::GetEmpty(),
			FText::GetEmpty(),
			FText::GetEmpty(),
			FText::GetEmpty(),
			FText::GetEmpty(),
			FText::GetEmpty(),
			FText::GetEmpty(),
			false,
			false,
			false);
		return;
	}

	const FTCGOptionalEffectChoiceOptionData* SelectedOptionalEffect =
		GetSelectedOptionalEffectOption();
	const FGuid ChoiceSourceCardInstanceId = SelectedOptionalEffect
		? SelectedOptionalEffect->SourceCardInstanceId
		: ActivePlayerChoice.SourceCardInstanceId;
	FTCGCardWidgetData ChoiceSourceCardData;
	bool bHasChoiceSourceCardData = false;
	if (ChoiceSourceCardInstanceId.IsValid())
	{
		if (const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr)
		{
			if (const FTCGCardInstance* SourceCard =
				TCGGameState->FindCardInstance(ChoiceSourceCardInstanceId))
			{
				ChoiceSourceCardData = BuildCardWidgetDataFromCard(
					*TCGGameState,
					*SourceCard,
					INDEX_NONE);
				bHasChoiceSourceCardData = true;
			}
		}
	}
	const FText SourceCardLabel = SelectedOptionalEffect
		? SelectedOptionalEffect->SourceCardName
		: ActivePlayerChoice.SourceCardName;
	const FText EffectName = SelectedOptionalEffect
		? SelectedOptionalEffect->EffectName
		: ActivePlayerChoice.EffectName;
	const FText EffectText = SelectedOptionalEffect
		? SelectedOptionalEffect->EffectText
		: ActivePlayerChoice.EffectText;
	const FText TriggerText = SelectedOptionalEffect
		? SelectedOptionalEffect->TriggerText
		: ActivePlayerChoice.TriggerText;
	FText SequenceInstruction = TriggerText.IsEmpty()
		? FText::GetEmpty()
		: FText::Format(
			NSLOCTEXT("TCGChoiceUI", "ChoiceTriggerSequence", "TRIGGER - {0}"),
			TriggerText);
	if (ActivePlayerChoice.bOrderingOptionalEffects)
	{
		SequenceInstruction = TriggerText.IsEmpty()
			? FText::Format(
				NSLOCTEXT("TCGChoiceUI", "ChoiceNextChainLink", "NEXT CHAIN LINK {0}"),
				FText::AsNumber(FMath::Max(1, ActivePlayerChoice.NextOptionalChainLink)))
			: FText::Format(
				NSLOCTEXT("TCGChoiceUI", "ChoiceNextChainLinkTrigger", "NEXT CHAIN LINK {0}  |  TRIGGER - {1}"),
				FText::AsNumber(FMath::Max(1, ActivePlayerChoice.NextOptionalChainLink)),
				TriggerText);
	}

	MatchHUDWidget->SetPlayerChoicePresentation(
		true,
		true,
		GetPlayerChoiceHeading(),
		SourceCardLabel,
		ChoiceSourceCardData,
		bHasChoiceSourceCardData,
		EffectName,
		EffectText,
		GetPlayerChoiceInstruction(),
		SequenceInstruction,
		GetPlayerChoiceProgress(),
		GetPlayerChoiceConfirmLabel(),
		GetPlayerChoiceCancelLabel(),
		CanConfirmPlayerChoice(),
		ActivePlayerChoice.bCanCancel && !bChoiceSubmissionPending,
		ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::Mulligan);
	TArray<FGuid> PresentedSelectedCardInstanceIds =
		ActivePlayerChoice.PreviouslySelectedCardInstanceIds;
	for (const FGuid& SelectedCardInstanceId : SelectedChoiceCardInstanceIds)
	{
		PresentedSelectedCardInstanceIds.AddUnique(SelectedCardInstanceId);
	}
	MatchHUDWidget->UpdateChoiceCardPresentation(
		ActivePlayerChoice.EligibleCardInstanceIds,
		PresentedSelectedCardInstanceIds,
		ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::EffectTarget);

	if (ChoiceUsesCardBrowser())
	{
		TArray<FTCGCardWidgetData> BrowserCards;
		BuildChoiceBrowserCards(BrowserCards);
		MatchHUDWidget->OpenChoiceCardBrowser(
			GetPlayerChoiceHeading(),
			BrowserCards,
			PresentedSelectedCardInstanceIds);
	}
	else if (MatchHUDWidget->IsChoiceCardBrowserOpen())
	{
		MatchHUDWidget->ClearChoiceCardBrowser();
	}

	RefreshPlacementHighlights();
	if (const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr)
	{
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}
}

void ATCG_PlayerController::ClearLocalPlayerChoicePresentation()
{
	ActivePlayerChoice = FTCGPlayerChoicePresentationData();
	SelectedChoiceCardInstanceIds.Reset();
	SelectedChoiceZoneIds.Reset();
	bChoiceAwaitingZoneSelection = false;
	bChoiceSubmissionPending = false;
	bPlayerChoicePresentationDeferred = false;
	ClearPlacementHighlights();
	if (MatchHUDWidget)
	{
		MatchHUDWidget->ClearPlayerChoicePresentation();
	}
	if (ActivityLogWidget)
	{
		ActivityLogWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void ATCG_PlayerController::TogglePlayerChoiceCard(const FGuid CardInstanceId)
{
	if (!IsChoiceCardEligible(CardInstanceId) || bChoiceSubmissionPending
		|| bChoiceAwaitingZoneSelection)
	{
		return;
	}

	if (SelectedChoiceCardInstanceIds.Contains(CardInstanceId))
	{
		SelectedChoiceCardInstanceIds.Remove(CardInstanceId);
	}
	else
	{
		const int32 MaximumSelected = FMath::Max(1, ActivePlayerChoice.RequiredCount);
		if (MaximumSelected == 1)
		{
			SelectedChoiceCardInstanceIds.Reset();
		}
		else if (SelectedChoiceCardInstanceIds.Num() >= MaximumSelected)
		{
			return;
		}
		SelectedChoiceCardInstanceIds.Add(CardInstanceId);
	}

	RefreshPlayerChoicePresentation();
	if (CanConfirmPlayerChoice()
		&& ShouldAutoConfirmSingleCardSelectionForChoice(
			ActivePlayerChoice,
			SelectedChoiceCardInstanceIds,
			bChoiceAwaitingZoneSelection,
			bChoiceSubmissionPending))
	{
		HandleHUDChoiceConfirmed();
	}
}

void ATCG_PlayerController::TogglePlayerChoiceZone(const FName ZoneId)
{
	if (!IsChoiceZoneEligible(ZoneId) || bChoiceSubmissionPending)
	{
		return;
	}

	SelectedChoiceZoneIds.Reset();
	SelectedChoiceZoneIds.Add(ZoneId);

	// A zone click is already an unambiguous input. Once any prerequisite card has
	// been chosen, submit the sole zone choice immediately instead of prompting for
	// a redundant second confirmation.
	if (IsResolvingHighlightedZoneChoice())
	{
		HandleHUDChoiceConfirmed();
		return;
	}

	RefreshPlayerChoicePresentation();
}

void ATCG_PlayerController::ApplyFixedBoardCamera()
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	ATCG_BoardCameraPawn* BoardCameraPawn = Cast<ATCG_BoardCameraPawn>(GetPawn());
	if (!BoardCameraPawn)
	{
		return;
	}

	const bool bIsPlayerOne = ResolveLocalPlayerIndex() == 1;
	FRotator CameraRotation = bIsPlayerOne ? Player1CameraRotation : Player0CameraRotation;
	FVector CameraLocation = bIsPlayerOne ? Player1CameraLocation : Player0CameraLocation;

	// BP_TCG_PlayerController predates the player-relative presentation and serializes
	// top-down yaws with the two player sides reversed. Correct only that top-down case
	// here so Player 0's -Y row and Player 1's +Y row are always nearest their camera.
	const float NormalizedPitch = FMath::Abs(FRotator::NormalizeAxis(CameraRotation.Pitch));
	if (bUsePolishedNativeHUD && FMath::IsNearlyEqual(NormalizedPitch, 90.0f, 1.0f))
	{
		CameraRotation.Yaw = bIsPlayerOne ? -90.0f : 90.0f;
	}
	if (bUsePolishedNativeHUD)
	{
		const FVector CameraRight = FRotationMatrix(CameraRotation).GetScaledAxis(EAxis::Y);
		// Keep the projected zone axis aligned with the phase strip. The centered
		// hand layout must not jump if an optional side-rail widget fails to load.
		const float EffectiveRightOffset = FMath::Max(0.0f, DualRailBoardCameraRightOffset);
		CameraLocation -= CameraRight * EffectiveRightOffset;
	}

	BoardCameraPawn->SetBoardCameraTransform(CameraLocation, CameraRotation);
	SetViewTarget(BoardCameraPawn);

	TArray<AActor*> BoardLayoutActors;
	UGameplayStatics::GetAllActorsOfClass(this, ATCG_BoardLayoutActor::StaticClass(), BoardLayoutActors);
	for (AActor* BoardActor : BoardLayoutActors)
	{
		if (ATCG_BoardLayoutActor* BoardLayout = Cast<ATCG_BoardLayoutActor>(BoardActor))
		{
			BoardLayout->ApplyPresentationForLocalPlayer(bIsPlayerOne ? 1 : 0);
		}
	}
}

FTCGCardWidgetData ATCG_PlayerController::FindLocalHandCardDataByHandIndex(const int32 HandIndex) const
{
	if (!MatchHUDWidget)
	{
		return FTCGCardWidgetData();
	}

	const FTCGMatchHUDWidgetData& CurrentHUDData = MatchHUDWidget->GetHUDData();
	for (const FTCGCardWidgetData& CardData : CurrentHUDData.LocalHand.Cards)
	{
		if (CardData.HandIndex == HandIndex)
		{
			return CardData;
		}
	}

	return FTCGCardWidgetData();
}

void ATCG_PlayerController::HandleHUDHandCardSelected(const int32 HandIndex, UObject* SourceObject)
{
	// A rules choice can legitimately suspend battle resolution and still require
	// a hand target. The presentation lock must block ordinary play, not the input
	// the server is explicitly waiting for.
	if (bBattlePresentationActive && !ActivePlayerChoice.bIsPending)
	{
		return;
	}

	const FTCGCardWidgetData SelectedCardData = FindLocalHandCardDataByHandIndex(HandIndex);
	if (ActivePlayerChoice.bIsPending)
	{
		if (IsLocalPlayerChoosing())
		{
			TogglePlayerChoiceCard(SelectedCardData.CardInstanceId);
		}
		return;
	}
	if (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation())
	{
		return;
	}

	SelectedHandCardInstanceId = SelectedCardData.CardInstanceId;
	InspectedCardInstanceId.Invalidate();

	const TArray<FName> ValidZoneIds = GetValidPlacementZoneIdsForSelectedHandCard();
	TCGScreenDebug(this, FString::Printf(
		TEXT("TCG UI: Selected hand index %d valid zones %d local player %d card valid %s"),
		HandIndex,
		ValidZoneIds.Num(),
		ResolveLocalPlayerIndex(),
		SelectedHandCardInstanceId.IsValid() ? TEXT("true") : TEXT("false")),
		ValidZoneIds.Num() > 0 ? FColor::Green : FColor::Red);

	for (const FName ZoneId : ValidZoneIds)
	{
		TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Valid zone %s"), *ZoneId.ToString()), FColor::Yellow);
	}

	RefreshPlacementHighlights();
}

void ATCG_PlayerController::HandleHUDHandCardPressed(const int32 HandIndex, UObject* SourceObject)
{
	if (bBattlePresentationActive
		|| ActivePlayerChoice.bIsPending
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation()))
	{
		return;
	}

	// The hand widget already selects on press before broadcasting this event.
	// Do not select again here, or the log/detail/highlight path fires multiple times.
	bIsDraggingHandCard = SelectedHandCardInstanceId.IsValid();
	bSuppressNextZoneActorClick = false;

	if (bIsDraggingHandCard)
	{
		TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Drag started from hand index %d"), HandIndex), FColor::Cyan);
	}
}

void ATCG_PlayerController::HandleHUDHandCardReleased(const int32 HandIndex, UObject* SourceObject)
{
	if (ActivePlayerChoice.bIsPending)
	{
		return;
	}
	EndHandCardDrag();
}

bool ATCG_PlayerController::CanSelectedHandCardPlayToZone(const FName ZoneId) const
{
	if (ActivePlayerChoice.bIsPending)
	{
		return IsChoiceZoneEligible(ZoneId);
	}
	if (bBattlePresentationActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation())
		|| !SelectedHandCardInstanceId.IsValid()
		|| !GetWorld())
	{
		return false;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	if (!TCGGameState)
	{
		return false;
	}

	return TCGGameState->CanPlayerPlayCardToZone(ResolveLocalPlayerIndex(), SelectedHandCardInstanceId, ZoneId);
}

bool ATCG_PlayerController::IsResolvingHighlightedZoneChoice() const
{
	if (!IsLocalPlayerChoosing() || bChoiceSubmissionPending)
	{
		return false;
	}

	return ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlaySourceToEmptyZone
		|| (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone
			&& bChoiceAwaitingZoneSelection);
}

TArray<FName> ATCG_PlayerController::GetValidPlacementZoneIdsForSelectedHandCard() const
{
	TArray<FName> ValidZoneIds;
	if (ActivePlayerChoice.bIsPending)
	{
		if (IsLocalPlayerChoosing()
			&& ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone
			&& bChoiceAwaitingZoneSelection
			&& SelectedChoiceCardInstanceIds.Num() == 1)
		{
			const FGuid SelectedCardInstanceId = SelectedChoiceCardInstanceIds[0];
			for (int32 PairIndex = 0;
				PairIndex < ActivePlayerChoice.EligiblePairCardInstanceIds.Num();
				++PairIndex)
			{
				if (ActivePlayerChoice.EligiblePairZoneIds.IsValidIndex(PairIndex)
					&& ActivePlayerChoice.EligiblePairCardInstanceIds[PairIndex]
						== SelectedCardInstanceId)
				{
					ValidZoneIds.AddUnique(
						ActivePlayerChoice.EligiblePairZoneIds[PairIndex]);
				}
			}
		}
		else if (IsLocalPlayerChoosing()
			&& ActivePlayerChoice.ChoiceKind != ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone)
		{
			ValidZoneIds = ActivePlayerChoice.EligibleZoneIds;
		}
		return ValidZoneIds;
	}
	if (bBattlePresentationActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation())
		|| !SelectedHandCardInstanceId.IsValid()
		|| !GetWorld())
	{
		return ValidZoneIds;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	if (!TCGGameState)
	{
		return ValidZoneIds;
	}

	const int32 PlayerIndex = ResolveLocalPlayerIndex();
	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
		if (TCGGameState->CanPlayerPlayCardToZone(PlayerIndex, SelectedHandCardInstanceId, ZoneId))
		{
			ValidZoneIds.Add(ZoneId);
		}
	}

	return ValidZoneIds;
}

void ATCG_PlayerController::TryPlaySelectedHandCardToZone(const FName ZoneId)
{
	if (ActivePlayerChoice.bIsPending)
	{
		TogglePlayerChoiceZone(ZoneId);
		return;
	}
	if (bBattlePresentationActive
		|| (MatchHUDWidget && MatchHUDWidget->HasActiveDrawPresentation()))
	{
		return;
	}

	if (!SelectedHandCardInstanceId.IsValid())
	{
		TCGScreenDebug(this, TEXT("TCG UI: Play ignored, no selected hand card"), FColor::Red);
		return;
	}

	if (!CanSelectedHandCardPlayToZone(ZoneId))
	{
		TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Play ignored, invalid zone %s"), *ZoneId.ToString()), FColor::Red);
		return;
	}

	TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Request play to %s"), *ZoneId.ToString()), FColor::Green);
	ServerTryPlaySelectedHandCardToZone(SelectedHandCardInstanceId, ZoneId);
}

void ATCG_PlayerController::HandleCardZoneActorClicked(const FName ZoneId)
{
	// Mouse-up can reach the world actor either side of the captured hand-card
	// release. The drag path owns that gesture in both orderings.
	if (bIsDraggingHandCard)
	{
		return;
	}
	if (bSuppressNextZoneActorClick)
	{
		bSuppressNextZoneActorClick = false;
		return;
	}

	// Explicit rules choices always take priority over ordinary hand placement.
	if (ActivePlayerChoice.bIsPending)
	{
		TogglePlayerChoiceZone(ZoneId);
		return;
	}

	TryPlaySelectedHandCardToZone(ZoneId);
}

void ATCG_PlayerController::HandleCardPileZoneClicked(
	const int32 OwnerPlayerIndex,
	const ETCGCardZoneType ZoneType)
{
	// An unresolved choice pauses gameplay, so public-pile inspection remains safe
	// even when that choice originated during the battle presentation.
	if ((bBattlePresentationActive && !ActivePlayerChoice.bIsPending)
		|| !IsLocalPlayerController() || !MatchHUDWidget || !GetWorld())
	{
		return;
	}

	ETCGCardLocation CardLocation = ETCGCardLocation::None;
	FText PileName;
	switch (ZoneType)
	{
	case ETCGCardZoneType::Graveyard:
		CardLocation = ETCGCardLocation::Graveyard;
		PileName = NSLOCTEXT("TCGPileBrowser", "Graveyard", "GRAVEYARD");
		break;
	case ETCGCardZoneType::Banish:
		CardLocation = ETCGCardLocation::Banish;
		PileName = NSLOCTEXT("TCGPileBrowser", "Banished", "BANISHED CARDS");
		break;
	case ETCGCardZoneType::ExtraDeck:
		// Extra Deck identities are private. The opponent sees only the public count
		// and a face-down pile back on the board.
		if (OwnerPlayerIndex != ResolveLocalPlayerIndex())
		{
			return;
		}
		CardLocation = ETCGCardLocation::ExtraDeck;
		PileName = NSLOCTEXT("TCGPileBrowser", "ExtraDeck", "EXTRA DECK");
		break;
	default:
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	if (!TCGGameState || !TCGGameState->IsValidPlayerIndex(OwnerPlayerIndex))
	{
		return;
	}

	TArray<FTCGCardInstance> PileCards;
	TCGGameState->GetCardsInLocation(OwnerPlayerIndex, CardLocation, PileCards);
	PileCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.LocationIndex > B.LocationIndex;
	});

	TArray<FTCGCardWidgetData> BrowserCards;
	BrowserCards.Reserve(PileCards.Num());
	for (int32 CardIndex = 0; CardIndex < PileCards.Num(); ++CardIndex)
	{
		FTCGCardWidgetData CardData = BuildCardWidgetDataFromCard(*TCGGameState, PileCards[CardIndex], CardIndex);
		CardData.StackCount = PileCards.Num();
		CardData.bIsTopCard = CardIndex == 0;
		BrowserCards.Add(MoveTemp(CardData));
	}

	const bool bLocalPile = OwnerPlayerIndex == ResolveLocalPlayerIndex();
	const FText BrowserTitle = FText::Format(
		NSLOCTEXT("TCGPileBrowser", "OwnedPileTitle", "{0} {1} ({2})"),
		bLocalPile
			? NSLOCTEXT("TCGPileBrowser", "YourPile", "YOUR")
			: NSLOCTEXT("TCGPileBrowser", "OpponentPile", "OPPONENT"),
		PileName,
		FText::AsNumber(PileCards.Num()));

	SelectedHandCardInstanceId.Invalidate();
	InspectedCardInstanceId.Invalidate();
	if (!ActivePlayerChoice.bIsPending)
	{
		ClearPlacementHighlights();
	}
	MatchHUDWidget->ClearSelection();
	MatchHUDWidget->OpenCardBrowser(BrowserTitle, BrowserCards);
}

void ATCG_PlayerController::EndHandCardDrag()
{
if (!bIsDraggingHandCard)
{
return;
}

if (bBattlePresentationActive)
{
	bIsDraggingHandCard = false;
	DestroyHandDragPreview();
	SelectedHandCardInstanceId.Invalidate();
	ClearPlacementHighlights();
	return;
}

bIsDraggingHandCard = false;
FlushPersistentDebugLines(GetWorld());

ATCG_CardVisualActor* ReleasedDragActor = DragPreviewCardActor;
DragPreviewCardActor = nullptr;

if (!SelectedHandCardInstanceId.IsValid())
{
if (ReleasedDragActor)
{
CardVisualActors.Remove(ReleasedDragActor->GetCardData().CardInstanceId);
ReleasedDragActor->Destroy();
}

TCGScreenDebug(this, TEXT("TCG UI: Drag cancelled, card returned to hand"), FColor::Yellow);
return;
}

FName ZoneId = NAME_None;
FString DebugHitName;
if (!ResolveDragDropZoneFromCursor(ZoneId, DebugHitName))
{
if (ReleasedDragActor)
{
CardVisualActors.Remove(ReleasedDragActor->GetCardData().CardInstanceId);
ReleasedDragActor->Destroy();
}

if (const ATCG_GameState* TCGGameState = GetWorld() ? GetWorld()->GetGameState<ATCG_GameState>() : nullptr)
{
SyncCardVisualActorsFromGameState(*TCGGameState);
}

TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Drag cancelled over %s, card returned to hand"), *DebugHitName), FColor::Yellow);
return;
}

TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Drag release play to %s"), *ZoneId.ToString()), FColor::Green);

// The reliable CardMoved presentation owns the complete hand-to-board flight and
// arrival slam. Retire the 3D drag preview now so it cannot duplicate that proxy.
if (ReleasedDragActor)
{
	CardVisualActors.Remove(ReleasedDragActor->GetCardData().CardInstanceId);
	ReleasedDragActor->Destroy();
}

TryPlaySelectedHandCardToZone(ZoneId);

// Local drag/select state must not keep pointing at the placed card.
SelectedHandCardInstanceId.Invalidate();
ClearPlacementHighlights();

bSuppressNextZoneActorClick = true;
	// If this mouse-up produced no world OnClicked callback, do not let a stale
	// suppression flag consume the player's next deliberate effect/zone click.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				bSuppressNextZoneActorClick = false;
			}));
	}
}


bool ATCG_PlayerController::GetProjectedZoneScreenRect(const AActor& ZoneActor, FVector2D& OutMin, FVector2D& OutMax) const
{
FVector Origin = ZoneActor.GetActorLocation();
FVector Extent(100.0f, 70.0f, 8.0f);
ZoneActor.GetActorBounds(true, Origin, Extent);

Extent.X = FMath::Max(Extent.X, 100.0f);
Extent.Y = FMath::Max(Extent.Y, 70.0f);
Extent.Z = FMath::Max(Extent.Z, 8.0f);

bool bProjectedAnyCorner = false;
OutMin = FVector2D(FLT_MAX, FLT_MAX);
OutMax = FVector2D(-FLT_MAX, -FLT_MAX);

for (int32 XSign = -1; XSign <= 1; XSign += 2)
{
for (int32 YSign = -1; YSign <= 1; YSign += 2)
{
for (int32 ZSign = -1; ZSign <= 1; ZSign += 2)
{
const FVector Corner = Origin + FVector(Extent.X * XSign, Extent.Y * YSign, Extent.Z * ZSign);
FVector2D ScreenPoint;
if (ProjectWorldLocationToScreen(Corner, ScreenPoint, true))
{
bProjectedAnyCorner = true;
OutMin.X = FMath::Min(OutMin.X, ScreenPoint.X);
OutMin.Y = FMath::Min(OutMin.Y, ScreenPoint.Y);
OutMax.X = FMath::Max(OutMax.X, ScreenPoint.X);
OutMax.Y = FMath::Max(OutMax.Y, ScreenPoint.Y);
}
}
}
}

return bProjectedAnyCorner;
}

bool ATCG_PlayerController::ResolveDragDropZoneFromCursor(FName& OutZoneId, FString& OutDebugHitName) const
{
OutZoneId = NAME_None;
OutDebugHitName = TEXT("nothing");

float MouseX = 0.0f;
float MouseY = 0.0f;
if (!GetMousePosition(MouseX, MouseY))
{
OutDebugHitName = TEXT("no mouse position");
return false;
}

const FVector2D MouseScreenPosition(MouseX, MouseY);
const TArray<FName> ValidZoneIds = GetValidPlacementZoneIdsForSelectedHandCard();
if (ValidZoneIds.Num() == 0)
{
OutDebugHitName = TEXT("no valid zones");
return false;
}

TArray<AActor*> ZoneActors;
UGameplayStatics::GetAllActorsOfClass(this, ATCG_CardZoneActor::StaticClass(), ZoneActors);

float ClosestAnyDistanceSq = FLT_MAX;
FString ClosestAnyZoneName;
float ClosestInsideDistanceSq = FLT_MAX;
FName ClosestInsideZoneId = NAME_None;
FString ClosestInsideZoneName;

for (AActor* Actor : ZoneActors)
{
const ATCG_CardZoneActor* ZoneActor = Cast<ATCG_CardZoneActor>(Actor);
if (!ZoneActor)
{
continue;
}

const FName CandidateZoneId = ZoneActor->GetGameplayZoneName();
if (!ValidZoneIds.Contains(CandidateZoneId))
{
continue;
}

FVector2D ScreenMin;
FVector2D ScreenMax;
if (!GetProjectedZoneScreenRect(*ZoneActor, ScreenMin, ScreenMax))
{
continue;
}

ScreenMin -= FVector2D(DragDropZoneScreenPadding, DragDropZoneScreenPadding);
ScreenMax += FVector2D(DragDropZoneScreenPadding, DragDropZoneScreenPadding);

const FVector2D ScreenCenter = (ScreenMin + ScreenMax) * 0.5f;
const float DistanceSq = FVector2D::DistSquared(MouseScreenPosition, ScreenCenter);
if (DistanceSq < ClosestAnyDistanceSq)
{
ClosestAnyDistanceSq = DistanceSq;
ClosestAnyZoneName = FString::Printf(TEXT("%s dist %.1f"), *GetNameSafe(ZoneActor), FMath::Sqrt(DistanceSq));
}

const bool bInsideScreenRect =
MouseScreenPosition.X >= ScreenMin.X
&& MouseScreenPosition.X <= ScreenMax.X
&& MouseScreenPosition.Y >= ScreenMin.Y
&& MouseScreenPosition.Y <= ScreenMax.Y;

if (bInsideScreenRect)
{
	if (DistanceSq < ClosestInsideDistanceSq)
	{
		ClosestInsideDistanceSq = DistanceSq;
		ClosestInsideZoneId = CandidateZoneId;
		ClosestInsideZoneName = GetNameSafe(ZoneActor);
	}
}
}

if (!ClosestInsideZoneId.IsNone())
{
	OutZoneId = ClosestInsideZoneId;
	OutDebugHitName = ClosestInsideZoneName;
	return true;
}

OutDebugHitName = ClosestAnyZoneName.IsEmpty()
? FString::Printf(TEXT("screen %.0f %.0f, no projected valid zones"), MouseX, MouseY)
: FString::Printf(TEXT("screen %.0f %.0f, closest %s but outside drop rectangle"), MouseX, MouseY, *ClosestAnyZoneName);
return false;
}

bool ATCG_PlayerController::GetCursorBoardPreviewLocation(FVector& OutPreviewLocation, FName& OutHoveredZoneId) const
{
	OutPreviewLocation = FVector::ZeroVector;
	OutHoveredZoneId = NAME_None;

	if (!GetWorld())
	{
		return false;
	}

	FHitResult HitResult;
	if (GetHitResultUnderCursor(ECC_Visibility, true, HitResult))
	{
		OutPreviewLocation = HitResult.ImpactPoint + FVector(0.0f, 0.0f, DragPreviewHeightOffset);

		if (const ATCG_CardZoneActor* ZoneActor = Cast<ATCG_CardZoneActor>(HitResult.GetActor()))
		{
			OutHoveredZoneId = ZoneActor->GetGameplayZoneName();
		}
		else
		{
			TryResolveZoneIdFromActor(HitResult.GetActor(), OutHoveredZoneId);
		}

		return true;
	}

	FVector WorldOrigin = FVector::ZeroVector;
	FVector WorldDirection = FVector::ForwardVector;
	if (!DeprojectMousePositionToWorld(WorldOrigin, WorldDirection))
	{
		return false;
	}

	if (FMath::IsNearlyZero(WorldDirection.Z))
	{
		return false;
	}

	const float DistanceToBoardPlane = -WorldOrigin.Z / WorldDirection.Z;
	if (DistanceToBoardPlane < 0.0f)
	{
		return false;
	}

	OutPreviewLocation = WorldOrigin + (WorldDirection * DistanceToBoardPlane) + FVector(0.0f, 0.0f, DragPreviewHeightOffset);
	return true;
}

void ATCG_PlayerController::DrawHandCardDragPreview()
{
if (!bDrawDragPreview || !bIsDraggingHandCard || !SelectedHandCardInstanceId.IsValid() || !GetWorld())
{
return;
}

FVector PreviewLocation = FVector::ZeroVector;
FName HoveredZoneId = NAME_None;
if (!GetCursorBoardPreviewLocation(PreviewLocation, HoveredZoneId))
{
return;
}

FName DropZoneId = NAME_None;
FString DropDebugInfo;
const bool bCanDropHere = ResolveDragDropZoneFromCursor(DropZoneId, DropDebugInfo);

if (!DragPreviewCardActor)
{
if (TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActorPtr = CardVisualActors.Find(SelectedHandCardInstanceId))
{
if (ExistingActorPtr->IsValid())
{
DragPreviewCardActor = ExistingActorPtr->Get();
}
}

if (!DragPreviewCardActor && MatchHUDWidget)
{
const FTCGMatchHUDWidgetData& HUDData = MatchHUDWidget->GetHUDData();
for (const FTCGCardWidgetData& HandCardData : HUDData.LocalHand.Cards)
{
if (HandCardData.CardInstanceId == SelectedHandCardInstanceId)
{
DragPreviewCardActor = GetOrCreateCardVisualActor(HandCardData);
break;
}
}
}
}

if (DragPreviewCardActor)
{
DragPreviewCardActor->SetActorLocation(PreviewLocation);
DragPreviewCardActor->SetActorScale3D(FVector(DragCardVisualScale));
DragPreviewCardActor->SetVisualLayerPriority(100);
// Keep the card body portrait. Player 1 needs only a 180-degree reading flip;
// using camera yaw here turns the 130x200 card sideways for top-down cameras.
const float CardYaw = ResolveLocalPlayerIndex() == 1 ? 180.0f : 0.0f;
DragPreviewCardActor->SetActorRotation(FRotator(0.0f, CardYaw, 0.0f));
DragPreviewCardActor->SetPreviewVisualState(bCanDropHere);
}
}

void ATCG_PlayerController::DestroyHandDragPreview()
{
if (DragPreviewCardActor)
{
CardVisualActors.Remove(DragPreviewCardActor->GetCardData().CardInstanceId);
DragPreviewCardActor->Destroy();
DragPreviewCardActor = nullptr;
}
}

bool ATCG_PlayerController::ShouldDeferReplicatedPublicPileMovement(
	const FTCGCardInstance& Card)
{
	if (!Card.CardInstanceId.IsValid()
		|| (Card.Location != ETCGCardLocation::Graveyard
			&& Card.Location != ETCGCardLocation::Banish))
	{
		return false;
	}

	if (ReplicatedMovementDeferredCardIds.Contains(Card.CardInstanceId))
	{
		return true;
	}

	// Once an ordered cue owns the card, its existing ownership guards supersede
	// this pre-RPC bridge. The bridge is needed only in the cross-channel gap.
	if (MovementPresentationOwnedCardIds.Contains(Card.CardInstanceId)
		|| StatPresentationOwnedCardIds.Contains(Card.CardInstanceId))
	{
		return false;
	}

	const TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActor =
		CardVisualActors.Find(Card.CardInstanceId);
	if (!ExistingActor || !ExistingActor->IsValid()
		|| !ExistingActor->Get()->GetCardData().bIsOnBoard)
	{
		return false;
	}

	// The reliable CardMoved cue is always emitted for this public transition.
	// Until it arrives, retain the last visible source transform and widget data;
	// otherwise a preceding Burn/status cue can appear to resurrect the card.
	ReplicatedMovementDeferredCardIds.Add(Card.CardInstanceId);
	return true;
}

void ATCG_PlayerController::SyncCardVisualActorsFromGameState(const ATCG_GameState& TCGGameState)
{
if (!IsLocalPlayerController() || !GetWorld())
{
return;
}

TSet<FGuid> SeenCards;
TSet<FGuid> PresentationOverrideCardIds;
for (const TPair<FName, TArray<FTCGCardPresentationEvent>>& OverrideEntry : ActivePilePresentationOverrides)
{
	for (const FTCGCardPresentationEvent& Event : OverrideEntry.Value)
	{
		if (Event.CardInstanceId.IsValid())
		{
			PresentationOverrideCardIds.Add(Event.CardInstanceId);
		}
	}
}

// Scan every public-pile card before applying the three-card visual cap. A single
// end phase can destroy more than three burning Units, and even the cards hidden
// below that cap must retain their existing board actors until their ordered move
// cues arrive.
for (const FTCGCardInstance& Card : TCGGameState.MatchCards)
{
	if (ShouldDeferReplicatedPublicPileMovement(Card))
	{
		SeenCards.Add(Card.CardInstanceId);
	}
}

// Hand cards are already rendered by UMG. Spawning a second set of world cubes here
// caused the checkerboard blocks and the long merged shadow visible behind the hand.
// World cards are retained for the board and for the public graveyard/banished piles.

for (const FTCGCardInstance& Card : TCGGameState.MatchCards)
{
if (Card.Location != ETCGCardLocation::Board)
{
continue;
}

if (MovementPresentationOwnedCardIds.Contains(Card.CardInstanceId)
	|| StatPresentationOwnedCardIds.Contains(Card.CardInstanceId)
	|| ReplicatedMovementDeferredCardIds.Contains(Card.CardInstanceId))
{
	SeenCards.Add(Card.CardInstanceId);
	continue;
}

// The pre-resolution pile snapshot owns this actor until its activation cue
// finishes. Replicated final state must not pull it onto the board early.
if (PresentationOverrideCardIds.Contains(Card.CardInstanceId))
{
continue;
}

if (Card.CardInstanceId == SelectedHandCardInstanceId && bIsDraggingHandCard)
{
continue;
}

const FTCGCardWidgetData CardData = BuildCardWidgetDataFromCard(TCGGameState, Card, INDEX_NONE);
SeenCards.Add(CardData.CardInstanceId);

ATCG_CardVisualActor* CardActor = GetOrCreateCardVisualActor(CardData);
if (!CardActor || (bIsDraggingHandCard && CardActor == DragPreviewCardActor))
{
continue;
}

if (CardActor->IsPresentationAnimating())
{
	continue;
}

int32 TopStackIndex = Card.StackIndex;
for (const FTCGCardInstance& StackCard : TCGGameState.MatchCards)
{
if (StackCard.Location == ETCGCardLocation::Board && StackCard.ZoneId == Card.ZoneId)
{
TopStackIndex = FMath::Max(TopStackIndex, StackCard.StackIndex);
}
}

MoveCardVisualActorToStackedFieldZone(
*CardActor,
Card.ZoneId,
Card.OwnerPlayerIndex,
Card.StackIndex,
TopStackIndex);
// Authoritative CardMoved FIFO owns the first-arrival slam. Sync is deliberately
// idempotent so replication cannot start the same motion before the proxy lands.
CardActor->SetPlacedVisualState();
}

auto SyncPublicPile = [this, &TCGGameState, &SeenCards, &PresentationOverrideCardIds](
	const int32 OwnerPlayerIndex,
	const ETCGCardLocation Location,
	const ETCGCardZoneType ZoneType)
{
	TArray<FTCGCardInstance> PileCards;
	TCGGameState.GetCardsInLocation(OwnerPlayerIndex, Location, PileCards);
	PileCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.LocationIndex < B.LocationIndex;
	});

	constexpr int32 MaxVisiblePileCards = 3;
	const int32 FirstVisibleIndex = FMath::Max(0, PileCards.Num() - MaxVisiblePileCards);
	const int32 VisibleCardCount = PileCards.Num() - FirstVisibleIndex;
	for (int32 PileIndex = FirstVisibleIndex; PileIndex < PileCards.Num(); ++PileIndex)
	{
		const FTCGCardInstance& Card = PileCards[PileIndex];
		if (ShouldDeferReplicatedPublicPileMovement(Card))
		{
			SeenCards.Add(Card.CardInstanceId);
			continue;
		}
		if (MovementPresentationOwnedCardIds.Contains(Card.CardInstanceId)
			|| StatPresentationOwnedCardIds.Contains(Card.CardInstanceId)
			|| ReplicatedMovementDeferredCardIds.Contains(Card.CardInstanceId))
		{
			SeenCards.Add(Card.CardInstanceId);
			continue;
		}
		if (PresentationOverrideCardIds.Contains(Card.CardInstanceId))
		{
			continue;
		}
		FTCGCardWidgetData CardData = BuildCardWidgetDataFromCard(TCGGameState, Card, INDEX_NONE);
		CardData.StackCount = PileCards.Num();
		CardData.bIsTopCard = PileIndex == PileCards.Num() - 1;
		SeenCards.Add(Card.CardInstanceId);

		ATCG_CardVisualActor* CardActor = GetOrCreateCardVisualActor(CardData);
		if (!CardActor || CardActor->IsPresentationAnimating())
		{
			continue;
		}

		MoveCardVisualActorToPileZone(
			*CardActor,
			OwnerPlayerIndex,
			ZoneType,
			PileIndex - FirstVisibleIndex,
			VisibleCardCount);
		CardActor->SetPlacedVisualState();
	}
};

for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
{
	SyncPublicPile(PlayerIndex, ETCGCardLocation::Graveyard, ETCGCardZoneType::Graveyard);
	SyncPublicPile(PlayerIndex, ETCGCardLocation::Banish, ETCGCardZoneType::Banish);

	auto SyncHiddenPileBack = [this, &TCGGameState, &SeenCards, &PresentationOverrideCardIds](
		const int32 OwnerPlayerIndex,
		const ETCGCardLocation Location,
		const ETCGCardZoneType ZoneType)
	{
		TArray<FTCGCardInstance> HiddenCards;
		TCGGameState.GetCardsInLocation(OwnerPlayerIndex, Location, HiddenCards);
		HiddenCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
		{
			return A.LocationIndex < B.LocationIndex;
		});
		if (HiddenCards.IsEmpty())
		{
			return;
		}

		const FTCGCardInstance& TopCard = HiddenCards[0];
		if (MovementPresentationOwnedCardIds.Contains(TopCard.CardInstanceId)
			|| StatPresentationOwnedCardIds.Contains(TopCard.CardInstanceId)
			|| ReplicatedMovementDeferredCardIds.Contains(TopCard.CardInstanceId))
		{
			SeenCards.Add(TopCard.CardInstanceId);
			return;
		}
		if (PresentationOverrideCardIds.Contains(TopCard.CardInstanceId))
		{
			return;
		}

		FTCGCardWidgetData DeckBackData = BuildCardWidgetDataFromCard(TCGGameState, TopCard, INDEX_NONE);
		DeckBackData.CardDefinitionId = NAME_None;
		DeckBackData.CardName = FText::GetEmpty();
		DeckBackData.Element = NAME_None;
		DeckBackData.Attack = 0;
		DeckBackData.PrintedAttack = 0;
		DeckBackData.Defense = 0;
		DeckBackData.PrintedDefense = 0;
		DeckBackData.Cost = 0;
		DeckBackData.StackCount = HiddenCards.Num();
		DeckBackData.MaterialCount = 0;
		DeckBackData.bIsTopCard = true;
		DeckBackData.bIsFaceDown = true;
		DeckBackData.bIsPlayable = false;
		DeckBackData.bCanOverlay = false;
		DeckBackData.ZoneLabel = FText::GetEmpty();
		DeckBackData.CardArt = nullptr;
		DeckBackData.Effects.Reset();
		DeckBackData.SourceObject = nullptr;
		SeenCards.Add(TopCard.CardInstanceId);

		if (ATCG_CardVisualActor* DeckActor = GetOrCreateCardVisualActor(DeckBackData))
		{
			if (!DeckActor->IsPresentationAnimating())
			{
				MoveCardVisualActorToPileZone(*DeckActor, OwnerPlayerIndex, ZoneType, 0, 1);
				DeckActor->SetPlacedVisualState();
			}
		}
	};

	SyncHiddenPileBack(PlayerIndex, ETCGCardLocation::Deck, ETCGCardZoneType::Deck);
	SyncHiddenPileBack(PlayerIndex, ETCGCardLocation::ExtraDeck, ETCGCardZoneType::ExtraDeck);
}

// Activating graveyard/banished cards are presentation-only pile tops. Never
// change LocationIndex: pile order remains gameplay state. A compact centred fan
// keeps multiple sources grouped while exposing roughly half of each card.
for (const TPair<FName, TArray<FTCGCardPresentationEvent>>& OverrideEntry : ActivePilePresentationOverrides)
{
	const int32 FanCount = OverrideEntry.Value.Num();
	if (FanCount <= 0)
	{
		continue;
	}
	for (int32 FanIndex = 0; FanIndex < FanCount; ++FanIndex)
	{
		const FTCGCardPresentationEvent& Event = OverrideEntry.Value[FanIndex];
		if (Event.CardInstanceId.IsValid()
			&& (MovementPresentationOwnedCardIds.Contains(Event.CardInstanceId)
				|| StatPresentationOwnedCardIds.Contains(Event.CardInstanceId)
				|| ReplicatedMovementDeferredCardIds.Contains(Event.CardInstanceId)))
		{
			SeenCards.Add(Event.CardInstanceId);
			continue;
		}
		if (Event.SourceLocation != ETCGCardLocation::Graveyard
			&& Event.SourceLocation != ETCGCardLocation::Banish)
		{
			continue;
		}

		FTCGCardWidgetData OverrideCardData;
		FTCGCardInstance OverrideSnapshot;
		if (!BuildPresentationCardData(Event, OverrideCardData, OverrideSnapshot))
		{
			continue;
		}

		SeenCards.Add(Event.CardInstanceId);
		if (ATCG_CardVisualActor* OverrideActor = GetOrCreateCardVisualActor(OverrideCardData))
		{
			// Preserve the active lift animation's captured transform. It was placed in
			// this same fan immediately before the animation began.
			if (!OverrideActor->IsPresentationAnimating())
			{
				const ETCGCardZoneType ZoneType = Event.SourceLocation == ETCGCardLocation::Graveyard
					? ETCGCardZoneType::Graveyard
					: ETCGCardZoneType::Banish;
				MoveCardVisualActorToPileChainFan(
					*OverrideActor,
					Event.OwnerPlayerIndex,
					ZoneType,
					FanIndex,
					FanCount);
				OverrideActor->SetPlacedVisualState();
			}
		}
	}
}

// Conservative cleanup: only remove actors for cards that are no longer visible
// and are not the active drag body. This prevents one drag from eating another card.
for (auto It = CardVisualActors.CreateIterator(); It; ++It)
{
const FGuid CardInstanceId = It.Key();
const TWeakObjectPtr<ATCG_CardVisualActor> CardActor = It.Value();

if (SeenCards.Contains(CardInstanceId)
	|| MovementPresentationOwnedCardIds.Contains(CardInstanceId)
	|| StatPresentationOwnedCardIds.Contains(CardInstanceId)
	|| ReplicatedMovementDeferredCardIds.Contains(CardInstanceId)
	|| (bIsDraggingHandCard && DragPreviewCardActor && CardActor.Get() == DragPreviewCardActor)
	|| (CardActor.IsValid() && CardActor->IsPresentationAnimating()))
{
continue;
}

if (CardActor.IsValid())
{
CardActor->Destroy();
}

It.RemoveCurrent();
}

RefreshActiveChainLinkPresentations();
}

ATCG_CardVisualActor* ATCG_PlayerController::GetOrCreateCardVisualActor(const FTCGCardWidgetData& CardData)
{
if (!CardData.CardInstanceId.IsValid() || !GetWorld())
{
return nullptr;
}

if (TWeakObjectPtr<ATCG_CardVisualActor>* ExistingActorPtr = CardVisualActors.Find(CardData.CardInstanceId))
{
if (ExistingActorPtr->IsValid())
{
ATCG_CardVisualActor* ExistingActor = ExistingActorPtr->Get();
ExistingActor->SetCardData(CardData);
ExistingActor->OnClicked.AddUniqueDynamic(this, &ATCG_PlayerController::HandleCardVisualActorClicked);
ExistingActor->OnBeginCursorOver.AddUniqueDynamic(this, &ATCG_PlayerController::HandleCardVisualActorHovered);
ExistingActor->OnPresentationQueueIdle().RemoveAll(this);
ExistingActor->OnPresentationQueueIdle().AddUObject(this, &ATCG_PlayerController::HandleCardVisualPresentationQueueIdle);
return ExistingActor;
}
}

TSubclassOf<ATCG_CardVisualActor> VisualClass = CardVisualActorClass;
if (!VisualClass)
{
VisualClass = ATCG_CardVisualActor::StaticClass();
}

FActorSpawnParameters SpawnParams;
SpawnParams.Owner = this;
SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

ATCG_CardVisualActor* NewActor = GetWorld()->SpawnActor<ATCG_CardVisualActor>(
VisualClass,
FVector::ZeroVector,
FRotator::ZeroRotator,
SpawnParams);

if (NewActor)
{
NewActor->SetCardData(CardData);
NewActor->OnClicked.AddUniqueDynamic(this, &ATCG_PlayerController::HandleCardVisualActorClicked);
NewActor->OnBeginCursorOver.AddUniqueDynamic(this, &ATCG_PlayerController::HandleCardVisualActorHovered);
NewActor->OnPresentationQueueIdle().AddUObject(this, &ATCG_PlayerController::HandleCardVisualPresentationQueueIdle);
CardVisualActors.Add(CardData.CardInstanceId, NewActor);
}

return NewActor;
}

void ATCG_PlayerController::HandleCardVisualPresentationQueueIdle(ATCG_CardVisualActor* CardActor)
{
	(void)CardActor;
	if (UWorld* World = GetWorld())
	{
		// Actor Tick and controller timers can finish on adjacent frames. Reconcile
		// on the next frame so the restored start transform cannot strand a card at
		// its temporary field/pile focus position.
		World->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				ReconcileCardVisualActorsAfterPresentation();
			}));
	}
}

void ATCG_PlayerController::ReconcileCardVisualActorsAfterPresentation()
{
	if (const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr)
	{
		SyncCardVisualActorsFromGameState(*TCGGameState);
	}
}

void ATCG_PlayerController::HandleCardVisualActorClicked(AActor* TouchedActor, const FKey ButtonPressed)
{
	const ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const int32 LocalPlayer = ResolveLocalPlayerIndex();
	const bool bLocalBattleSelectionActive = TCGGameState
		&& TCGGameState->IsAwaitingBattleSelectionForPlayer(LocalPlayer);

	// Attack animation normally owns field input, but attack-triggered effects may
	// suspend it while asking for a highlighted Unit. Let the pending rules choice
	// through so the authoritative resolver can continue.
	if ((bBattlePresentationActive
			&& !ActivePlayerChoice.bIsPending
			&& !bLocalBattleSelectionActive)
		|| bIsDraggingHandCard
		|| ButtonPressed != EKeys::LeftMouseButton
		|| !MatchHUDWidget
		|| !TCGGameState)
	{
		return;
	}
	if (bSuppressNextZoneActorClick)
	{
		// An occupied stack can receive the same post-drag world click as an
		// empty zone actor. Do not inspect it or resolve a freshly opened choice.
		bSuppressNextZoneActorClick = false;
		return;
	}

	const ATCG_CardVisualActor* CardVisualActor = Cast<ATCG_CardVisualActor>(TouchedActor);
	if (!CardVisualActor)
	{
		return;
	}

	const FGuid CardInstanceId = CardVisualActor->GetCardData().CardInstanceId;
	const FTCGCardInstance* Card = TCGGameState->FindCardInstance(CardInstanceId);
	if (!Card)
	{
		return;
	}
	if (ActivePlayerChoice.bIsPending)
	{
		if (IsChoiceCardEligible(CardInstanceId))
		{
			TogglePlayerChoiceCard(CardInstanceId);
		}
		else if (Card->Location == ETCGCardLocation::Graveyard)
		{
			HandleCardPileZoneClicked(Card->OwnerPlayerIndex, ETCGCardZoneType::Graveyard);
		}
		else if (Card->Location == ETCGCardLocation::Banish)
		{
			HandleCardPileZoneClicked(Card->OwnerPlayerIndex, ETCGCardZoneType::Banish);
		}
		else if (Card->Location == ETCGCardLocation::ExtraDeck)
		{
			HandleCardPileZoneClicked(Card->OwnerPlayerIndex, ETCGCardZoneType::ExtraDeck);
		}
		else
		{
			MatchHUDWidget->InspectCard(BuildCardWidgetDataFromCard(
				*TCGGameState,
				*Card,
				INDEX_NONE));
		}
		return;
	}

	if (bLocalBattleSelectionActive)
	{
		const bool bSelectedAttackerCanBeReselected =
			TCGGameState->BattleSelectionStage == ETCGBattleSelectionStage::ChooseTarget
			&& TCGGameState->SelectedBattleAttackerCardInstanceId == CardInstanceId;
		if (TCGGameState->IsCardEligibleForCurrentBattleSelection(LocalPlayer, CardInstanceId)
			|| bSelectedAttackerCanBeReselected)
		{
			// Keep the inspector synchronized while the reliable RPC advances attacker
			// selection to target selection (or commits the attack).
			InspectedCardInstanceId = CardInstanceId;
			MatchHUDWidget->InspectCard(BuildCardWidgetDataFromCard(
				*TCGGameState,
				*Card,
				INDEX_NONE));
			ServerSelectBattleCard(CardInstanceId);
			return;
		}
	}
	if (Card->Location == ETCGCardLocation::Board
		&& SelectedHandCardInstanceId.IsValid()
		&& CanSelectedHandCardPlayToZone(Card->ZoneId))
	{
		// Cards may legally be played on an existing stack. In that case the
		// visible top card receives the click instead of the zone underneath it.
		// Rules choices and battle targeting have already had priority above.
		TryPlaySelectedHandCardToZone(Card->ZoneId);
		return;
	}
	if (Card->Location == ETCGCardLocation::Graveyard)
	{
		HandleCardPileZoneClicked(Card->OwnerPlayerIndex, ETCGCardZoneType::Graveyard);
		return;
	}
	if (Card->Location == ETCGCardLocation::Banish)
	{
		HandleCardPileZoneClicked(Card->OwnerPlayerIndex, ETCGCardZoneType::Banish);
		return;
	}
	if (Card->Location == ETCGCardLocation::ExtraDeck)
	{
		HandleCardPileZoneClicked(Card->OwnerPlayerIndex, ETCGCardZoneType::ExtraDeck);
		return;
	}
	if (Card->Location != ETCGCardLocation::Board)
	{
		return;
	}

	InspectedCardInstanceId = CardInstanceId;
	SelectedHandCardInstanceId.Invalidate();
	bSuppressNextZoneActorClick = false;
	ClearPlacementHighlights();
	MatchHUDWidget->InspectCard(BuildCardWidgetDataFromCard(*TCGGameState, *Card, INDEX_NONE));
}

void ATCG_PlayerController::HandleCardVisualActorHovered(AActor* TouchedActor)
{
	if (bIsDraggingHandCard || !MatchHUDWidget || !GetWorld())
	{
		return;
	}

	const ATCG_CardVisualActor* CardVisualActor = Cast<ATCG_CardVisualActor>(TouchedActor);
	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	if (!CardVisualActor || !TCGGameState)
	{
		return;
	}

	const FTCGCardWidgetData& VisualData = CardVisualActor->GetCardData();
	if (!VisualData.CardInstanceId.IsValid() || VisualData.bIsFaceDown)
	{
		return;
	}

	const FTCGCardInstance* Card = TCGGameState->FindCardInstance(VisualData.CardInstanceId);
	if (!Card
		|| (Card->Location != ETCGCardLocation::Board
			&& Card->Location != ETCGCardLocation::Graveyard
			&& Card->Location != ETCGCardLocation::Banish))
	{
		return;
	}

	// Hover is informational only. Unlike InspectCard, this deliberately leaves a
	// selected hand card, drag operation, highlighted targets, and choice state intact.
	MatchHUDWidget->PreviewCard(BuildCardWidgetDataFromCard(*TCGGameState, *Card, INDEX_NONE));
}

void ATCG_PlayerController::MoveCardVisualActorToHandSlot(ATCG_CardVisualActor& CardActor, const int32 HandIndex) const
{
if (!PlayerCameraManager)
{
return;
}

const FVector CameraLocation = PlayerCameraManager->GetCameraLocation();
const FRotator CameraRotation = PlayerCameraManager->GetCameraRotation();

const FVector Forward = CameraRotation.Vector();
const FVector Right = FRotationMatrix(CameraRotation).GetScaledAxis(EAxis::Y);
const FVector Up = FRotationMatrix(CameraRotation).GetScaledAxis(EAxis::Z);

const FTCGMatchHUDWidgetData* HUDData = MatchHUDWidget ? &MatchHUDWidget->GetHUDData() : nullptr;
const int32 HandCount = HUDData ? HUDData->LocalHand.Cards.Num() : 1;
const float CenteredHandIndex = static_cast<float>(HandIndex) - (static_cast<float>(HandCount - 1) * 0.5f);

const FVector HandLocation =
CameraLocation
+ (Forward * HandVisualDistanceFromCamera)
+ (Right * CenteredHandIndex * HandVisualHorizontalSpacing)
+ (Up * HandVisualVerticalOffset)
+ (Forward * HandIndex * HandVisualDepthSpacing);

CardActor.SetActorLocation(HandLocation);
CardActor.SetActorRotation(FRotator(0.0f, CameraRotation.Yaw, 0.0f));
}

bool ATCG_PlayerController::FindFieldZoneActor(const FName ZoneId, ATCG_CardZoneActor*& OutZoneActor) const
{
OutZoneActor = nullptr;

if (!GetWorld() || ZoneId.IsNone())
{
return false;
}

TArray<AActor*> ZoneActors;
UGameplayStatics::GetAllActorsOfClass(this, ATCG_CardZoneActor::StaticClass(), ZoneActors);

for (AActor* Actor : ZoneActors)
{
ATCG_CardZoneActor* ZoneActor = Cast<ATCG_CardZoneActor>(Actor);
if (ZoneActor && ZoneActor->GetGameplayZoneName() == ZoneId)
{
OutZoneActor = ZoneActor;
return true;
}
}

return false;
}

bool ATCG_PlayerController::FindPileZoneActor(
	const int32 OwnerPlayerIndex,
	const ETCGCardZoneType ZoneType,
	ATCG_CardZoneActor*& OutZoneActor) const
{
	OutZoneActor = nullptr;
	if (!GetWorld())
	{
		return false;
	}

	TArray<AActor*> ZoneActors;
	UGameplayStatics::GetAllActorsOfClass(this, ATCG_CardZoneActor::StaticClass(), ZoneActors);
	for (AActor* Actor : ZoneActors)
	{
		ATCG_CardZoneActor* ZoneActor = Cast<ATCG_CardZoneActor>(Actor);
		if (!ZoneActor)
		{
			continue;
		}

		const FTCGCardZoneId& ZoneId = ZoneActor->GetZoneId();
		if (ZoneId.PlayerIndex == OwnerPlayerIndex && ZoneId.ZoneType == ZoneType)
		{
			OutZoneActor = ZoneActor;
			return true;
		}
	}

	return false;
}

bool ATCG_PlayerController::MoveCardVisualActorToFieldZone(ATCG_CardVisualActor& CardActor, const FName ZoneId) const
{
ATCG_CardZoneActor* ZoneActor = nullptr;
if (!FindFieldZoneActor(ZoneId, ZoneActor) || !ZoneActor)
{
return false;
}

CardActor.SetActorLocation(ZoneActor->GetActorLocation() + FVector(0.0f, 0.0f, FieldVisualHeightOffset));
CardActor.SetActorScale3D(FVector(FieldCardVisualScale));
CardActor.SetVisualLayerPriority(10);
FRotator CardRotation = ZoneActor->GetActorRotation();
CardRotation.Yaw += ResolveLocalPlayerIndex() == 1 ? 180.0f : 0.0f;
CardActor.SetActorRotation(CardRotation);
return true;
}

bool ATCG_PlayerController::MoveCardVisualActorToPileZone(
	ATCG_CardVisualActor& CardActor,
	const int32 OwnerPlayerIndex,
	const ETCGCardZoneType ZoneType,
	const int32 LayerIndex,
	const int32 LayerCount) const
{
	ATCG_CardZoneActor* ZoneActor = nullptr;
	if (!FindPileZoneActor(OwnerPlayerIndex, ZoneType, ZoneActor) || !ZoneActor)
	{
		return false;
	}

	const int32 SafeLayerCount = FMath::Max(1, LayerCount);
	const int32 SafeLayerIndex = FMath::Clamp(LayerIndex, 0, SafeLayerCount - 1);
	const int32 DepthFromTop = SafeLayerCount - 1 - SafeLayerIndex;
	const FVector OwnerOutward = OwnerPlayerIndex == 0
		? -ZoneActor->GetActorRightVector()
		: ZoneActor->GetActorRightVector();
	const FVector PileLocation = ZoneActor->GetActorLocation()
		+ (OwnerOutward * (static_cast<float>(DepthFromTop) * 5.0f))
		+ FVector(0.0f, 0.0f, FieldVisualHeightOffset + (static_cast<float>(SafeLayerIndex) * 0.8f));

	CardActor.SetActorLocation(PileLocation);
	const float CardVisualScale = (ZoneType == ETCGCardZoneType::Deck
		|| ZoneType == ETCGCardZoneType::ExtraDeck)
		? DeckCardVisualScale
		: PileCardVisualScale;
	CardActor.SetActorScale3D(FVector(CardVisualScale));
	CardActor.SetVisualLayerPriority(20 + SafeLayerIndex);
	FRotator CardRotation = ZoneActor->GetActorRotation();
	CardRotation.Yaw += ResolveLocalPlayerIndex() == 1 ? 180.0f : 0.0f;
	CardActor.SetActorRotation(CardRotation);
	return true;
}

bool ATCG_PlayerController::MoveCardVisualActorToPileChainFan(
	ATCG_CardVisualActor& CardActor,
	const int32 OwnerPlayerIndex,
	const ETCGCardZoneType ZoneType,
	const int32 FanIndex,
	const int32 FanCount) const
{
	ATCG_CardZoneActor* ZoneActor = nullptr;
	if (!FindPileZoneActor(OwnerPlayerIndex, ZoneType, ZoneActor) || !ZoneActor)
	{
		return false;
	}

	const int32 SafeFanCount = FMath::Max(1, FanCount);
	const int32 SafeFanIndex = FMath::Clamp(FanIndex, 0, SafeFanCount - 1);
	// Public side piles now sit closer to the field. Anchor a multi-card effect
	// fan on the pile and reveal it toward the nearest viewport edge so even long
	// chains cannot intrude into an outer field column.
	const float OutwardFanIndex = static_cast<float>(SafeFanIndex);
	const AActor* BoardActor = ZoneActor->GetAttachParentActor();
	const FVector BoardCenter = BoardActor ? BoardActor->GetActorLocation() : FVector::ZeroVector;
	const FVector BoardHorizontalAxis = BoardActor
		? BoardActor->GetActorTransform().TransformVectorNoScale(FVector::XAxisVector)
		: FVector::XAxisVector;
	const float FieldFacingSign = FVector::DotProduct(
		ZoneActor->GetActorLocation() - BoardCenter,
		BoardHorizontalAxis) < 0.0f ? -1.0f : 1.0f;
	const FVector LateralDirection = BoardHorizontalAxis * FieldFacingSign;
	const FVector OwnerOutward = OwnerPlayerIndex == 0
		? -ZoneActor->GetActorRightVector()
		: ZoneActor->GetActorRightVector();
	const float OutwardRevealDistance = SafeFanCount > 1 ? 20.0f : 0.0f;
	const FVector FanLocation = ZoneActor->GetActorLocation()
		+ (LateralDirection * (OutwardFanIndex * PileChainCardRevealDistance))
		+ (OwnerOutward * OutwardRevealDistance)
		+ FVector(0.0f, 0.0f, FieldVisualHeightOffset + 3.0f + (SafeFanIndex * 0.45f));

	CardActor.SetActorLocation(FanLocation);
	CardActor.SetActorScale3D(FVector(PileCardVisualScale));
	// Earlier left-hand cards sit over the left edge of later cards, leaving every
	// right-side chain badge exposed while the latest link remains at the open end.
	CardActor.SetVisualLayerPriority(1400 + (SafeFanCount - SafeFanIndex));
	FRotator CardRotation = ZoneActor->GetActorRotation();
	CardRotation.Yaw += ResolveLocalPlayerIndex() == 1 ? 180.0f : 0.0f;
	CardRotation.Yaw += OutwardFanIndex * FieldFacingSign * 2.0f;
	CardActor.SetActorRotation(CardRotation);
	return true;
}

bool ATCG_PlayerController::ResolveStackedFieldCardTransform(
	const FName ZoneId,
	const int32 OwnerPlayerIndex,
	const int32 StackIndex,
	const int32 TopStackIndex,
	FTransform& OutCardTransform) const
{
	ATCG_CardZoneActor* ZoneActor = nullptr;
	if (!FindFieldZoneActor(ZoneId, ZoneActor) || !ZoneActor)
	{
		return false;
	}

	const int32 SafeStackIndex = FMath::Max(0, StackIndex);
	const int32 DepthFromTop = FMath::Max(0, TopStackIndex - SafeStackIndex);
	const FVector OwnerOutward = OwnerPlayerIndex == 0
		? -ZoneActor->GetActorRightVector()
		: ZoneActor->GetActorRightVector();

	// The first material now reveals half as much as the former linear spacing.
	// Each deeper layer adds progressively less distance, so a large stack remains
	// readable without growing into the hand or the center phase strip.
	float StackRevealOffset = 0.0f;
	float NextLayerReveal = FieldStackFirstRevealDistance * FieldCardVisualScale;
	const float SafeRevealDecay = FMath::Clamp(FieldStackRevealDecay, 0.1f, 1.0f);
	for (int32 LayerDepth = 0; LayerDepth < DepthFromTop; ++LayerDepth)
	{
		StackRevealOffset += NextLayerReveal;
		NextLayerReveal *= SafeRevealDecay;
	}

	const FVector CardLocation =
		ZoneActor->GetActorLocation()
		+ (OwnerOutward * StackRevealOffset)
		+ (ZoneActor->GetActorUpVector()
			* (FieldVisualHeightOffset + (static_cast<float>(SafeStackIndex) * 0.35f)));
	FRotator CardRotation = ZoneActor->GetActorRotation();
	CardRotation.Yaw += ResolveLocalPlayerIndex() == 1 ? 180.0f : 0.0f;
	OutCardTransform = FTransform(CardRotation, CardLocation, FVector(FieldCardVisualScale));
	return true;
}

bool ATCG_PlayerController::MoveCardVisualActorToStackedFieldZone(
	ATCG_CardVisualActor& CardActor,
	const FName ZoneId,
	const int32 OwnerPlayerIndex,
	const int32 StackIndex,
	const int32 TopStackIndex) const
{
	FTransform CardTransform;
	if (!ResolveStackedFieldCardTransform(
		ZoneId,
		OwnerPlayerIndex,
		StackIndex,
		TopStackIndex,
		CardTransform))
	{
		return false;
	}

	CardActor.SetActorTransform(CardTransform, false, nullptr, ETeleportType::TeleportPhysics);
	CardActor.SetVisualLayerPriority(10 + FMath::Max(0, StackIndex));
	return true;
}

void ATCG_PlayerController::HandleBoardZoneClick()
{
	if (!SelectedHandCardInstanceId.IsValid() || !IsLocalPlayerController())
	{
		return;
	}

	FHitResult HitResult;
	if (!GetHitResultUnderCursor(ECC_Visibility, true, HitResult))
	{
		TCGScreenDebug(this, TEXT("TCG UI: Zone click found no hit under cursor"), FColor::Red);
		return;
	}

	AActor* HitActor = HitResult.GetActor();
	FName ZoneId = NAME_None;
	if (!TryResolveZoneIdFromActor(HitActor, ZoneId))
	{
		TCGScreenDebug(this, FString::Printf(
			TEXT("TCG UI: Hit actor %s but no ZoneId matched"),
			*GetNameSafe(HitActor)), FColor::Red);
		return;
	}

	TCGScreenDebug(this, FString::Printf(TEXT("TCG UI: Hit zone %s"), *ZoneId.ToString()), FColor::Green);
	TryPlaySelectedHandCardToZone(ZoneId);
}

bool ATCG_PlayerController::TryResolveZoneIdFromActor(const AActor* Actor, FName& OutZoneId) const
{
	if (!Actor)
	{
		return false;
	}

	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
		{
			const FName ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
			if (DoesActorMatchZoneId(Actor, ZoneId))
			{
				OutZoneId = ZoneId;
				return true;
			}
		}
	}

	return false;
}

bool ATCG_PlayerController::DoesActorMatchZoneId(const AActor* Actor, const FName ZoneId) const
{
	if (!Actor || ZoneId.IsNone())
	{
		return false;
	}

	if (Actor->ActorHasTag(ZoneId) || DoesTextMatchTCGZone(Actor->GetName(), ZoneId))
	{
		return true;
	}

	for (const FName ActorTag : Actor->Tags)
	{
		if (DoesTextMatchTCGZone(ActorTag.ToString(), ZoneId))
		{
			return true;
		}
	}

	TArray<UActorComponent*> Components;
	Actor->GetComponents(Components);
	for (const UActorComponent* Component : Components)
	{
		if (!Component)
		{
			continue;
		}

		if (Component->ComponentHasTag(ZoneId) || DoesTextMatchTCGZone(Component->GetName(), ZoneId))
		{
			return true;
		}

		for (const FName ComponentTag : Component->ComponentTags)
		{
			if (DoesTextMatchTCGZone(ComponentTag.ToString(), ZoneId))
			{
				return true;
			}
		}
	}

	return false;
}

void ATCG_PlayerController::RefreshPlacementHighlights()
{
	ClearPlacementHighlights();

	if (!bDrawPlacementDebugHighlights || !GetWorld()
		|| (!SelectedHandCardInstanceId.IsValid() && !IsResolvingHighlightedZoneChoice()))
	{
		return;
	}

	const TArray<FName> ValidZoneIds = GetValidPlacementZoneIdsForSelectedHandCard();
	if (ValidZoneIds.Num() == 0)
	{
		TCGScreenDebug(this, TEXT("TCG UI: No valid zones to highlight"), FColor::Red);
		return;
	}

	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(this, AActor::StaticClass(), AllActors);

	int32 MatchedActorCount = 0;
	int32 HighlightedZoneCount = 0;
	for (const FName ZoneId : ValidZoneIds)
	{
		AActor* BestActor = nullptr;
		FVector BestOrigin = FVector::ZeroVector;
		FVector BestExtent = FVector::ZeroVector;
		float BestScore = -1.0f;
		int32 ZoneMatchCount = 0;

		for (AActor* Actor : AllActors)
		{
			if (!DoesActorMatchZoneId(Actor, ZoneId))
			{
				continue;
			}

			MatchedActorCount++;
			ZoneMatchCount++;

			FVector Origin = Actor->GetActorLocation();
			FVector Extent(80.0f, 80.0f, 10.0f);
			Actor->GetActorBounds(true, Origin, Extent);

			const float Score = Extent.X * Extent.Y;
			TCGScreenDebug(this, FString::Printf(
				TEXT("TCG UI: Match %s actor %s extent %.1f %.1f %.1f score %.1f"),
				*ZoneId.ToString(),
				*GetNameSafe(Actor),
				Extent.X,
				Extent.Y,
				Extent.Z,
				Score), FColor::Cyan);

			if (Score > BestScore)
			{
				BestActor = Actor;
				BestOrigin = Origin;
				BestExtent = Extent;
				BestScore = Score;
			}
		}

		if (BestActor)
		{
			HighlightedZoneCount++;
			BestExtent.X = FMath::Max(BestExtent.X, 60.0f);
			BestExtent.Y = FMath::Max(BestExtent.Y, 60.0f);
			BestExtent.Z = FMath::Max(BestExtent.Z, 8.0f);

			DrawDebugBox(
				GetWorld(),
				BestOrigin,
				BestExtent,
				IsResolvingHighlightedZoneChoice() ? FColor::Cyan : FColor::Yellow,
				true,
				-1.0f,
				0,
				PlacementHighlightLineThickness);

			TCGScreenDebug(this, FString::Printf(
				TEXT("TCG UI: Highlight %s using %s matches %d"),
				*ZoneId.ToString(),
				*GetNameSafe(BestActor),
				ZoneMatchCount), FColor::Green);
		}
	}

	TCGScreenDebug(this, FString::Printf(
		TEXT("TCG UI: Highlight valid zones %d matched actors %d highlighted zones %d"),
		ValidZoneIds.Num(),
		MatchedActorCount,
		HighlightedZoneCount),
		HighlightedZoneCount > 0 ? FColor::Green : FColor::Red);

	if (MatchedActorCount == 0)
	{
		int32 CandidateCount = 0;
		for (const AActor* Actor : AllActors)
		{
			if (!Actor || CandidateCount >= 12)
			{
				continue;
			}

			const FString LowerName = Actor->GetName().ToLower();
			if (LowerName.Contains(TEXT("zone"))
				|| LowerName.Contains(TEXT("field"))
				|| LowerName.Contains(TEXT("slot"))
				|| LowerName.Contains(TEXT("player")))
			{
				CandidateCount++;
				TCGScreenDebug(this, FString::Printf(
					TEXT("TCG UI: Candidate zone actor %s"),
					*GetNameSafe(Actor)), FColor::Cyan);
			}
		}
	}
}

void ATCG_PlayerController::ClearPlacementHighlights()
{
	if (GetWorld())
	{
		FlushPersistentDebugLines(GetWorld());
	}
}

void ATCG_PlayerController::HandleHUDChoiceCardToggled(const FGuid CardInstanceId)
{
	TogglePlayerChoiceCard(CardInstanceId);
}

void ATCG_PlayerController::HandleHUDChoiceConfirmed()
{
	const bool bCanConfirm = CanConfirmPlayerChoice();
	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::Mulligan)
	{
		UE_LOG(LogTemp, Display,
			TEXT("TCG UI: Local mulligan confirmation received CanConfirm=%s SubmissionPending=%s Selected=%d"),
			bCanConfirm ? TEXT("true") : TEXT("false"),
			bChoiceSubmissionPending ? TEXT("true") : TEXT("false"),
			SelectedChoiceCardInstanceIds.Num());
	}
	if (!bCanConfirm)
	{
		return;
	}

	if (ActivePlayerChoice.ChoiceKind == ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone
		&& !bChoiceAwaitingZoneSelection)
	{
		bChoiceAwaitingZoneSelection = true;
		SelectedChoiceZoneIds.Reset();
		if (MatchHUDWidget && MatchHUDWidget->IsChoiceCardBrowserOpen())
		{
			MatchHUDWidget->ClearChoiceCardBrowser();
		}
		RefreshPlayerChoicePresentation();
		return;
	}

	bChoiceSubmissionPending = true;
	RefreshPlayerChoicePresentation();
	ServerSubmitPlayerChoice(
		ActivePlayerChoice.ChoiceKind,
		SelectedChoiceCardInstanceIds,
		SelectedChoiceZoneIds,
		false);
}

void ATCG_PlayerController::HandleHUDChoiceCancelled()
{
	if (!IsLocalPlayerChoosing() || bChoiceSubmissionPending
		|| !ActivePlayerChoice.bCanCancel)
	{
		return;
	}

	bChoiceSubmissionPending = true;
	RefreshPlayerChoicePresentation();
	ServerSubmitPlayerChoice(
		ActivePlayerChoice.ChoiceKind,
		SelectedChoiceCardInstanceIds,
		SelectedChoiceZoneIds,
		true);
}

void ATCG_PlayerController::HandleHUDManualActivationRequested()
{
	if (!InspectedCardInstanceId.IsValid()
		|| !IsManualActivationEligible(InspectedCardInstanceId))
	{
		return;
	}

	bManualActivationSubmissionPending = true;
	if (MatchHUDWidget)
	{
		MatchHUDWidget->SetManualActivationAction(true, false);
	}
	ServerActivateMainPhaseCardEffect(InspectedCardInstanceId);
}

void ATCG_PlayerController::HandleHUDEndTurnRequested()
{
	if (!MatchHUDWidget || !GetWorld())
	{
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld()->GetGameState<ATCG_GameState>();
	const int32 RequestingPlayerIndex = ResolveLocalPlayerIndex();
	if (!TCGGameState || !TCGGameState->CanPlayerEndTurn(RequestingPlayerIndex))
	{
		RefreshMatchHUDFromGameState();
		return;
	}

	bIsDraggingHandCard = false;
	DestroyHandDragPreview();
	SelectedHandCardInstanceId.Invalidate();
	ClearPlacementHighlights();
	MatchHUDWidget->SetEndTurnAction(true, false);
	ServerEndPlayerTurn();
}

void ATCG_PlayerController::ServerRequestStartMatchWithSavedDeck_Implementation(
	const TArray<FName>& MainDeckCardIds,
	const TArray<FName>& ExtraDeckCardIds)
{
	ATCG_GameMode* TCGGameMode = GetWorld()
		? GetWorld()->GetAuthGameMode<ATCG_GameMode>()
		: nullptr;
	FString FailureReason;
	if (!TCGGameMode
		|| !TCGGameMode->RequestStartMatchWithSavedDeck(
			this,
			MainDeckCardIds,
			ExtraDeckCardIds,
			FailureReason))
	{
		if (FailureReason.IsEmpty())
		{
			FailureReason = TEXT("The server could not start the match.");
		}

		// Another seated player may have started the match while this reliable
		// request was already in flight. Joining the committed match is the only
		// valid result; reopening an unusable menu would strand this client.
		const ATCG_GameState* TCGGameState = GetWorld()
			? GetWorld()->GetGameState<ATCG_GameState>()
			: nullptr;
		const ATCG_PlayerState* TCGPlayerState = GetPlayerState<ATCG_PlayerState>();
		if (TCGGameState
			&& TCGGameState->CurrentPhase != ETCGMatchPhase::WaitingForPlayers
			&& TCGPlayerState
			&& TCGGameState->IsValidPlayerIndex(TCGPlayerState->PlayerIndex))
		{
			ClientEnterMatchFromSavedDeck();
			return;
		}
		ClientRejectSavedDeckStart(FailureReason);
		return;
	}
}

void ATCG_PlayerController::ServerTryPlaySelectedHandCardToZone_Implementation(const FGuid CardInstanceId, const FName ZoneId)
{
	ATCG_GameState* TCGGameState = GetWorld() ? GetWorld()->GetGameState<ATCG_GameState>() : nullptr;
	if (!TCGGameState)
	{
		return;
	}

	const FTCGCardInstance* Card = TCGGameState->FindCardInstance(CardInstanceId);
	if (!Card)
	{
		ClientRefreshMatchHUD();
		return;
	}

	// Inspection is allowed for either board, but placement must always be authorized
	// against the controller's server-owned PlayerState. Never trust a submitted GUID
	// to choose which player the caller is allowed to act for.
	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	if (!RequestingPlayerState
		|| !TCGGameState->IsValidPlayerIndex(RequestingPlayerState->PlayerIndex)
		|| Card->OwnerPlayerIndex != RequestingPlayerState->PlayerIndex)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG UI: Placement rejected for non-owned card ControllerPlayer=%d CardOwner=%d"),
			RequestingPlayerState ? RequestingPlayerState->PlayerIndex : INDEX_NONE,
			Card->OwnerPlayerIndex);
		ClientRefreshMatchHUD();
		return;
	}

	const int32 PlayerIndex = RequestingPlayerState->PlayerIndex;
	if (!TCGGameState->PlayerPlayCardToZone(PlayerIndex, CardInstanceId, ZoneId, true))
	{
		ClientRefreshMatchHUD();
		return;
	}

	TCGGameState->ForceNetUpdate();

	UE_LOG(LogTemp, Warning, TEXT("TCG UI: Placement summary after play: %s"), *BuildPlacementSummaryLog(*TCGGameState));

	SelectedHandCardInstanceId.Invalidate();
	ClearPlacementHighlights();
	RefreshAllLocalMatchHUDs();
}

void ATCG_PlayerController::ServerSelectBattleCard_Implementation(const FGuid CardInstanceId)
{
	ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	if (!TCGGameState
		|| !RequestingPlayerState
		|| !TCGGameState->IsValidPlayerIndex(RequestingPlayerState->PlayerIndex))
	{
		ClientRefreshMatchHUD();
		return;
	}

	const int32 PlayerIndex = RequestingPlayerState->PlayerIndex;
	if (!TCGGameState->SubmitBattleCardSelection(PlayerIndex, CardInstanceId))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG UI: Battle card selection rejected Player=%d Stage=%d Card=%s"),
			PlayerIndex,
			static_cast<int32>(TCGGameState->BattleSelectionStage),
			*CardInstanceId.ToString(EGuidFormats::Digits));
		ClientRefreshMatchHUD();
		return;
	}

	TCGGameState->ForceNetUpdate();
	RefreshAllLocalMatchHUDs();
}

void ATCG_PlayerController::ServerEndPlayerTurn_Implementation()
{
	ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	if (!TCGGameState
		|| !RequestingPlayerState
		|| !TCGGameState->IsValidPlayerIndex(RequestingPlayerState->PlayerIndex))
	{
		ClientRefreshMatchHUD();
		return;
	}

	const int32 PlayerIndex = RequestingPlayerState->PlayerIndex;
	if (!TCGGameState->CanPlayerEndTurn(PlayerIndex)
		|| !TCGGameState->EndPlayerTurn(PlayerIndex))
	{
		ClientRefreshMatchHUD();
		return;
	}

	TCGGameState->ForceNetUpdate();
	RefreshAllLocalMatchHUDs();
}

void ATCG_PlayerController::ServerNotifyWardBreakPresentationStarted_Implementation(
	const int32 PresentationSerial)
{
	if (ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr)
	{
		TCGGameState->NotifyWardBreakPresentationStarted(this, PresentationSerial);
	}
}

void ATCG_PlayerController::ServerSubmitPlayerChoice_Implementation(
	const ETCGPlayerChoiceKind ChoiceKind,
	const TArray<FGuid>& SelectedCardInstanceIds,
	const TArray<FName>& SelectedZoneIds,
	const bool bDecline)
{
	ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	if (ChoiceKind == ETCGPlayerChoiceKind::Mulligan)
	{
		UE_LOG(LogTemp, Display,
			TEXT("TCG UI: Server received mulligan confirmation Player=%d Cards=%d Zones=%d Decline=%s"),
			RequestingPlayerState ? RequestingPlayerState->PlayerIndex : INDEX_NONE,
			SelectedCardInstanceIds.Num(),
			SelectedZoneIds.Num(),
			bDecline ? TEXT("true") : TEXT("false"));
	}
	if (!TCGGameState || !RequestingPlayerState
		|| !TCGGameState->IsValidPlayerIndex(RequestingPlayerState->PlayerIndex))
	{
		ForceRefreshPlayerChoiceForAllClients();
		return;
	}

	const int32 PlayerIndex = RequestingPlayerState->PlayerIndex;
	bool bAccepted = false;
	switch (ChoiceKind)
	{
	case ETCGPlayerChoiceKind::ExtraDeckToHand:
		if (!bDecline && SelectedCardInstanceIds.Num() == 1)
		{
			bAccepted = TCGGameState->SubmitExtraDeckToHandChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0]);
		}
		break;
	case ETCGPlayerChoiceKind::Mulligan:
		if (!bDecline)
		{
			bAccepted = TCGGameState->SubmitPendingMulliganChoice(
				PlayerIndex,
				SelectedCardInstanceIds);
		}
		break;
	case ETCGPlayerChoiceKind::OptionalEffect:
		if (TCGGameState->PendingOptionalEffectChoice.bOrderingMultipleEffects)
		{
			const FGuid OptionId = !bDecline && SelectedCardInstanceIds.Num() == 1
				? SelectedCardInstanceIds[0]
				: FGuid();
			bAccepted = TCGGameState->SubmitPendingOptionalEffectOrderChoice(
				PlayerIndex,
				OptionId,
				bDecline);
		}
		else
		{
			bAccepted = TCGGameState->SubmitPendingOptionalEffectChoice(PlayerIndex, !bDecline);
		}
		break;
	case ETCGPlayerChoiceKind::EffectTarget:
		if (bDecline)
		{
			bAccepted = TCGGameState->CancelPendingEffectTargetChoice(PlayerIndex);
		}
		else if (SelectedCardInstanceIds.Num()
			== FMath::Max(1, TCGGameState->PendingEffectTargetChoice.RequiredCount))
		{
			bAccepted = TCGGameState->SubmitPendingEffectTargetChoices(
				PlayerIndex,
				SelectedCardInstanceIds);
		}
		break;
	case ETCGPlayerChoiceKind::DiscardFromHand:
		if (!bDecline)
		{
			bAccepted = TCGGameState->SubmitPendingDiscardChoice(
				PlayerIndex,
				SelectedCardInstanceIds);
		}
		break;
	case ETCGPlayerChoiceKind::GraveyardToDeck:
		if (!bDecline)
		{
			bAccepted = TCGGameState->SubmitPendingGraveyardToDeckChoice(
				PlayerIndex,
				SelectedCardInstanceIds);
		}
		break;
	case ETCGPlayerChoiceKind::HandToTopDeck:
		if (!bDecline)
		{
			bAccepted = TCGGameState->SubmitPendingHandToTopDeckChoice(
				PlayerIndex,
				SelectedCardInstanceIds);
		}
		break;
	case ETCGPlayerChoiceKind::PlaySourceToEmptyZone:
		if (!bDecline
			&& (SelectedZoneIds.Num() == 1
				|| (TCGGameState->PendingPlayToEmptyZoneChoice.bCanAddToHandInstead
					&& SelectedZoneIds.IsEmpty())))
		{
			bAccepted = TCGGameState->SubmitPendingPlayToEmptyZoneChoice(
				PlayerIndex,
				SelectedZoneIds.Num() == 1 ? SelectedZoneIds[0] : NAME_None);
		}
		break;
	case ETCGPlayerChoiceKind::AttachSourceToWaterUnit:
		if (!bDecline && SelectedCardInstanceIds.Num() == 1)
		{
			bAccepted = TCGGameState->SubmitPendingAttachSourceToWaterUnitChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0]);
		}
		break;
	case ETCGPlayerChoiceKind::RevealDeckCard:
		if (!bDecline && SelectedCardInstanceIds.Num() == 1)
		{
			bAccepted = TCGGameState->SubmitPendingRevealDeckChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0]);
		}
		break;
	case ETCGPlayerChoiceKind::PlayGraveyardCardToEmptyZone:
		if (bDecline)
		{
			bAccepted = TCGGameState->CancelPendingPlayGraveyardCardToEmptyZoneChoice(PlayerIndex);
		}
		else if (SelectedCardInstanceIds.Num() == 1 && SelectedZoneIds.Num() == 1)
		{
			bAccepted = TCGGameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0],
				SelectedZoneIds[0]);
		}
		break;
	case ETCGPlayerChoiceKind::GraveyardCardsToHandAndTopDeck:
		if (!bDecline && SelectedCardInstanceIds.Num() == 2
			&& SelectedCardInstanceIds[0] != SelectedCardInstanceIds[1])
		{
			bAccepted = TCGGameState->SubmitPendingGraveyardCardsToHandAndTopDeckChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0],
				SelectedCardInstanceIds[1]);
		}
		break;
	case ETCGPlayerChoiceKind::RemoveMaterial:
		if (!bDecline && SelectedCardInstanceIds.Num() == 1)
		{
			bAccepted = TCGGameState->SubmitPendingRemoveMaterialChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0]);
		}
		break;
	case ETCGPlayerChoiceKind::SwapOpponentUnitZones:
		if (!bDecline && SelectedCardInstanceIds.Num() == 2
			&& SelectedCardInstanceIds[0] != SelectedCardInstanceIds[1])
		{
			bAccepted = TCGGameState->SubmitPendingSwapOpponentUnitZonesChoice(
				PlayerIndex,
				SelectedCardInstanceIds[0],
				SelectedCardInstanceIds[1]);
		}
		break;
	default:
		break;
	}

	if (bAccepted)
	{
		TCGGameState->ForceNetUpdate();
		RefreshAllLocalMatchHUDs();
	}
	else
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG UI: Server rejected player choice Kind=%d Player=%d Cards=%d Zones=%d Decline=%s"),
			static_cast<int32>(ChoiceKind),
			PlayerIndex,
			SelectedCardInstanceIds.Num(),
			SelectedZoneIds.Num(),
			bDecline ? TEXT("true") : TEXT("false"));
	}

	// Force both chooser and observer to see a synchronous clear, follow-up choice,
	// or retry state even when the next choice has the same public signature.
	ForceRefreshPlayerChoiceForAllClients();
	ForceRefreshManualActivationForAllClients();
}

void ATCG_PlayerController::ServerActivateMainPhaseCardEffect_Implementation(
	const FGuid CardInstanceId)
{
	ATCG_GameState* TCGGameState = GetWorld()
		? GetWorld()->GetGameState<ATCG_GameState>()
		: nullptr;
	const ATCG_PlayerState* RequestingPlayerState = GetPlayerState<ATCG_PlayerState>();
	bool bActivated = false;
	if (TCGGameState && RequestingPlayerState
		&& TCGGameState->IsValidPlayerIndex(RequestingPlayerState->PlayerIndex)
		&& TCGGameState->CanActivateMainPhaseCardEffect(
			RequestingPlayerState->PlayerIndex,
			CardInstanceId))
	{
		bActivated = TCGGameState->ActivateMainPhaseCardEffect(
			RequestingPlayerState->PlayerIndex,
			CardInstanceId);
	}

	if (!bActivated)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG UI: Manual effect activation rejected Player=%d Card=%s"),
			RequestingPlayerState ? RequestingPlayerState->PlayerIndex : INDEX_NONE,
			*CardInstanceId.ToString(EGuidFormats::Digits));
	}
	else
	{
		TCGGameState->ForceNetUpdate();
		RefreshAllLocalMatchHUDs();
	}

	ForceRefreshPlayerChoiceForAllClients();
	ForceRefreshManualActivationForAllClients();
}

FString ATCG_PlayerController::BuildPlacementSummaryLog(const ATCG_GameState& TCGGameState) const
{
	int32 HandCounts[2] = { 0, 0 };
	int32 DeckCounts[2] = { 0, 0 };
	int32 BoardCounts[2] = { 0, 0 };

	for (const FTCGCardInstance& Card : TCGGameState.MatchCards)
	{
		if (!TCGGameState.IsValidPlayerIndex(Card.OwnerPlayerIndex))
		{
			continue;
		}

		switch (Card.Location)
		{
		case ETCGCardLocation::Hand:
			HandCounts[Card.OwnerPlayerIndex]++;
			break;
		case ETCGCardLocation::Deck:
			DeckCounts[Card.OwnerPlayerIndex]++;
			break;
		case ETCGCardLocation::Board:
			BoardCounts[Card.OwnerPlayerIndex]++;
			break;
		default:
			break;
		}
	}

	return FString::Printf(
		TEXT("P0 Hand=%d Deck=%d Board=%d | P1 Hand=%d Deck=%d Board=%d"),
		HandCounts[0],
		DeckCounts[0],
		BoardCounts[0],
		HandCounts[1],
		DeckCounts[1],
		BoardCounts[1]);
}

void ATCG_PlayerController::ClientRefreshMatchHUD_Implementation()
{
	SelectedHandCardInstanceId.Invalidate();
	ClearPlacementHighlights();
	RefreshMatchHUDFromGameState();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			RefreshMatchHUDFromGameState();
		}));

		FTimerHandle DelayedHUDRefreshHandle;
		World->GetTimerManager().SetTimer(DelayedHUDRefreshHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			RefreshMatchHUDFromGameState();
		}), 0.10f, false);
	}
}

void ATCG_PlayerController::RefreshAllLocalMatchHUDs()
{
	if (!GetWorld())
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(It->Get());
		if (!TCGPlayerController)
		{
			continue;
		}

		TCGPlayerController->ClientRefreshMatchHUD();
	}
}

void ATCG_PlayerController::RefreshMatchHUDFromGameState()
{
	if (!IsLocalPlayerController() || !MatchHUDWidget)
	{
		return;
	}
	if (bCardPresentationActive || !PendingCardPresentations.IsEmpty())
	{
		bDeferredHUDRefreshDuringCardPresentation = true;
		return;
	}

	const ATCG_GameState* TCGGameState = GetWorld() ? GetWorld()->GetGameState<ATCG_GameState>() : nullptr;
	if (!TCGGameState)
	{
		return;
	}

	TryDispatchPendingDrawPresentations();
	const FTCGMatchHUDWidgetData NewHUDData = BuildHUDDataFromGameState(
		*TCGGameState,
		ResolveLocalPlayerIndex());
	QueueOpeningDrawFallbackIfNeeded(*TCGGameState, NewHUDData);
	SetMatchHUDData(NewHUDData);
	const int32 ResolvedLocalPlayerIndex = ResolveLocalPlayerIndex();
	// Keep the control visible throughout the live Main Phase so the opponent's
	// turn has a clear, muted state instead of making the button disappear.
	const bool bShowEndTurn = TCGGameState->CurrentPhase == ETCGMatchPhase::Placement
		&& !TCGGameState->IsMatchOver();
	MatchHUDWidget->SetEndTurnAction(
		bShowEndTurn,
		bShowEndTurn && TCGGameState->CanPlayerEndTurn(ResolvedLocalPlayerIndex));
	AppendPhaseActivityIfChanged(NewHUDData);

	bool bRestoredCardPreview = false;
	if (InspectedCardInstanceId.IsValid())
	{
		const FTCGCardInstance* InspectedCard = TCGGameState->FindCardInstance(InspectedCardInstanceId);
		if (InspectedCard)
		{
			FTCGCardWidgetData RefreshedCardData = BuildCardWidgetDataFromCard(
				*TCGGameState,
				*InspectedCard,
				INDEX_NONE);
			MatchHUDWidget->InspectCard(RefreshedCardData);
			bRestoredCardPreview = true;
			if (bHasLastPublicCardPreview
				&& LastPublicCardPreviewData.CardInstanceId == InspectedCardInstanceId)
			{
				LastPublicCardPreviewData = MoveTemp(RefreshedCardData);
			}
		}
		else
		{
			InspectedCardInstanceId.Invalidate();
		}
	}

	// Presentation RPCs are intentionally self-contained because they can arrive
	// before the matching replicated card snapshot. They also represent a public
	// focus shared by both players, so retain that preview after the one-second
	// motion/chain cleanup rather than leaving the detail rail empty. An open pile
	// browser owns the rail while the player is manually inspecting it.
	if (!bRestoredCardPreview
		&& bHasLastPublicCardPreview
		&& !MatchHUDWidget->IsCardBrowserOpen())
	{
		MatchHUDWidget->InspectCard(LastPublicCardPreviewData);
	}

	SyncCardVisualActorsFromGameState(*TCGGameState);
}

FTCGMatchHUDWidgetData ATCG_PlayerController::BuildHUDDataFromGameState(const ATCG_GameState& TCGGameState, int32 ForPlayerIndex) const
{
	FTCGMatchHUDWidgetData Data;

	const bool bHasGameplaySeat = TCGGameState.IsValidPlayerIndex(ForPlayerIndex);
	// Keep a deterministic public board orientation for spectators, but never
	// populate the private local-hand payload without an assigned gameplay seat.
	const int32 LocalIndex = bHasGameplaySeat ? ForPlayerIndex : 0;
	const int32 OpponentIndex = 1 - LocalIndex;

	TArray<FTCGCardInstance> LocalHandCards;
	if (bHasGameplaySeat)
	{
		TCGGameState.GetCardsInHand(LocalIndex, LocalHandCards);
	}

	Data.LocalHand.Cards.Reserve(LocalHandCards.Num());
	for (int32 HandIndex = 0; HandIndex < LocalHandCards.Num(); ++HandIndex)
	{
		Data.LocalHand.Cards.Add(BuildCardWidgetDataFromCard(TCGGameState, LocalHandCards[HandIndex], HandIndex));
	}
	Data.LocalHand.SelectedHandIndex = INDEX_NONE;

	TArray<FTCGCardInstance> LocalDeckCards;
	TArray<FTCGCardInstance> LocalExtraDeckCards;
	TArray<FTCGCardInstance> LocalGraveyardCards;
	TArray<FTCGCardInstance> LocalBanishedCards;
	TArray<FTCGCardInstance> OpponentHandCards;
	TArray<FTCGCardInstance> OpponentDeckCards;
	TArray<FTCGCardInstance> OpponentExtraDeckCards;
	TArray<FTCGCardInstance> OpponentGraveyardCards;
	TArray<FTCGCardInstance> OpponentBanishedCards;

	TCGGameState.GetCardsInDeck(LocalIndex, LocalDeckCards);
	TCGGameState.GetCardsInLocation(LocalIndex, ETCGCardLocation::ExtraDeck, LocalExtraDeckCards);
	TCGGameState.GetCardsInLocation(LocalIndex, ETCGCardLocation::Graveyard, LocalGraveyardCards);
	TCGGameState.GetCardsInLocation(LocalIndex, ETCGCardLocation::Banish, LocalBanishedCards);
	TCGGameState.GetCardsInHand(OpponentIndex, OpponentHandCards);
	TCGGameState.GetCardsInDeck(OpponentIndex, OpponentDeckCards);
	TCGGameState.GetCardsInLocation(OpponentIndex, ETCGCardLocation::ExtraDeck, OpponentExtraDeckCards);
	TCGGameState.GetCardsInLocation(OpponentIndex, ETCGCardLocation::Graveyard, OpponentGraveyardCards);
	TCGGameState.GetCardsInLocation(OpponentIndex, ETCGCardLocation::Banish, OpponentBanishedCards);

	Data.LocalDeckCount = LocalDeckCards.Num();
	Data.LocalExtraDeckCount = LocalExtraDeckCards.Num();
	Data.LocalGraveyardCount = LocalGraveyardCards.Num();
	Data.LocalBanishedCount = LocalBanishedCards.Num();
	Data.LocalAether = TCGGameState.GetCurrentAether(LocalIndex);
	Data.LocalMaximumAether = TCGGameState.GetMaximumAether(LocalIndex);
	Data.LocalWard = TCGGameState.GetCurrentWard(LocalIndex);
	Data.LocalMaximumWard = TCGGameState.GetMaximumWard(LocalIndex);
	Data.OpponentHandCount = OpponentHandCards.Num();
	Data.OpponentDeckCount = OpponentDeckCards.Num();
	Data.OpponentExtraDeckCount = OpponentExtraDeckCards.Num();
	Data.OpponentGraveyardCount = OpponentGraveyardCards.Num();
	Data.OpponentBanishedCount = OpponentBanishedCards.Num();
	Data.OpponentAether = TCGGameState.GetCurrentAether(OpponentIndex);
	Data.OpponentMaximumAether = TCGGameState.GetMaximumAether(OpponentIndex);
	Data.OpponentWard = TCGGameState.GetCurrentWard(OpponentIndex);
	Data.OpponentMaximumWard = TCGGameState.GetMaximumWard(OpponentIndex);

	Data.MatchPhase = TCGGameState.CurrentPhase;
	Data.RoundNumber = TCGGameState.RoundNumber;
	Data.TurnNumber = TCGGameState.TurnNumber;
	// Retained in the UI payload only for Blueprint compatibility. Live matches
	// have no maximum round and no round count is presented to players.
	Data.MaxRoundNumber = 0;
	Data.MaxPlacementStepCount = FMath::Max(1, TCGGameState.GetMaxPlacementStepCount());
	Data.PlacementStepNumber = FMath::Clamp(
		TCGGameState.PlacementStepIndex + 1,
		1,
		Data.MaxPlacementStepCount);

	switch (TCGGameState.CurrentPhase)
	{
	case ETCGMatchPhase::RoundStart:
		Data.PhaseText = NSLOCTEXT("TCGMatchHUD", "DrawPhase", "DRAW");
		break;
	case ETCGMatchPhase::Placement:
	case ETCGMatchPhase::Battle:
		Data.PhaseText = NSLOCTEXT("TCGMatchHUD", "MainPhase", "MAIN");
		break;
	case ETCGMatchPhase::RoundEnd:
		Data.PhaseText = NSLOCTEXT("TCGMatchHUD", "EndPhase", "END");
		break;
	case ETCGMatchPhase::GameOver:
		Data.PhaseText = NSLOCTEXT("TCGMatchHUD", "GameOverPhase", "GAME OVER");
		break;
	case ETCGMatchPhase::WaitingForPlayers:
	default:
		Data.PhaseText = NSLOCTEXT("TCGMatchHUD", "SetupPhase", "SETUP");
		break;
	}

	if (!bHasGameplaySeat)
	{
		Data.TurnPlayerText = TCGGameState.CurrentPhase == ETCGMatchPhase::GameOver
			? NSLOCTEXT("TCGMatchHUD", "SpectatorMatchComplete", "MATCH COMPLETE")
			: NSLOCTEXT("TCGMatchHUD", "SpectatorView", "SPECTATING");
	}
	else if (TCGGameState.CurrentPhase == ETCGMatchPhase::GameOver)
	{
		if (TCGGameState.MatchResult == ETCGMatchResult::Draw)
		{
			Data.TurnPlayerText = NSLOCTEXT("TCGMatchHUD", "MatchDraw", "DRAW");
		}
		else
		{
			const bool bLocalPlayerWon =
				(TCGGameState.MatchResult == ETCGMatchResult::Player0Wins && LocalIndex == 0)
				|| (TCGGameState.MatchResult == ETCGMatchResult::Player1Wins && LocalIndex == 1);
			Data.TurnPlayerText = bLocalPlayerWon
				? NSLOCTEXT("TCGMatchHUD", "MatchVictory", "VICTORY")
				: NSLOCTEXT("TCGMatchHUD", "MatchDefeat", "DEFEAT");
		}
	}
	else if (TCGGameState.CurrentTurnPlayerIndex == INDEX_NONE)
	{
		Data.TurnPlayerText = NSLOCTEXT("TCGMatchHUD", "WaitingTurn", "WAITING");
	}
	else if (TCGGameState.CurrentTurnPlayerIndex == LocalIndex)
	{
		Data.TurnPlayerText = NSLOCTEXT("TCGMatchHUD", "YourTurn", "YOUR TURN");
	}
	else
	{
		Data.TurnPlayerText = NSLOCTEXT("TCGMatchHUD", "OpponentTurn", "OPPONENT TURN");
	}

	Data.bLocalHandActionable = bHasGameplaySeat
		&& TCGGameState.RoundNumber > 0
		&& TCGGameState.CurrentPhase == ETCGMatchPhase::Placement
		&& TCGGameState.CurrentTurnPlayerIndex == LocalIndex
		&& TCGGameState.CanPlayerActInCurrentPhase(LocalIndex);
	Data.bIsLocalTurn = bHasGameplaySeat
		&& TCGGameState.CurrentPhase == ETCGMatchPhase::Placement
		&& TCGGameState.CurrentTurnPlayerIndex == LocalIndex
		&& !TCGGameState.IsMatchOver();

	// Compose the client-facing attention state from replicated/public legality.
	// The authority helper uses the same rules and is covered directly by tests,
	// while these snapshots avoid relying on non-replicated per-turn usage sets.
	const bool bHasLegalCardPlay = Data.LocalHand.Cards.ContainsByPredicate(
		[](const FTCGCardWidgetData& CardData)
		{
			return CardData.bIsPlayable;
		});
	const bool bHasLegalAttack =
		TCGGameState.IsAwaitingBattleSelectionForPlayer(LocalIndex)
		&& !TCGGameState.BattleEligibleCardInstanceIds.IsEmpty();
	const bool bHasManualActivation = !ManualActivationEligibleCardInstanceIds.IsEmpty();
	Data.bShouldEmphasizeEndTurn = bHasGameplaySeat
		&& TCGGameState.CanPlayerEndTurn(LocalIndex)
		&& !bHasLegalCardPlay
		&& !bHasLegalAttack
		&& !bHasManualActivation;

	return Data;
}

FTCGCardWidgetData ATCG_PlayerController::BuildCardWidgetDataFromCard(const ATCG_GameState& TCGGameState, const FTCGCardInstance& Card, int32 HandIndex) const
{
	FTCGCardWidgetData CardData;
	CardData.CardInstanceId = Card.CardInstanceId;
	CardData.CardDefinitionId = Card.CardDefinitionId;

	const UTCG_CardDefinition* CardDefinition = TCGGameState.FindDebugCardDefinitionById(Card.CardDefinitionId);
	CardData.CardName = CardDefinition && !CardDefinition->DisplayName.IsEmpty()
		? CardDefinition->DisplayName
		: FText::FromName(Card.CardDefinitionId);
	CardData.CardArt = CardDefinition
		? LoadTCGCardArtworkCached(CardDefinition->CardArt)
		: nullptr;
	if (!CardData.CardArt)
	{
		CardData.CardArt = ResolveTCGCardArtwork(Card.CardDefinitionId, Card.Element);
	}
	CardData.Attack = TCGGameState.GetFinalAttack(Card.CardInstanceId);
	CardData.PrintedAttack = CardDefinition
		? CardDefinition->BaseAttack
		: Card.BaseAttack;
	CardData.Defense = Card.BaseDefense;
	CardData.PrintedDefense = CardDefinition
		? (CardDefinition->BaseDefense > 0
			? CardDefinition->BaseDefense
			: FMath::Max(1, CardDefinition->BaseAttack))
		: Card.BaseDefense;
	// Lifecycle serials remain visible across the board-to-graveyard transition so
	// status presentation can observe the one-shot Deathmark activation.
	CardData.DeathmarkAppliedSerial = FMath::Max(0, Card.DeathmarkAppliedSerial);
	CardData.DeathmarkActivatedSerial = FMath::Max(0, Card.DeathmarkActivatedSerial);
	CardData.CurseAppliedSerial = FMath::Max(0, Card.CurseAppliedSerial);
	CardData.CurseActivatedSerial = FMath::Max(0, Card.CurseActivatedSerial);
	// Runtime statuses exist only while the Unit is active on the field. The
	// replicated card instance keeps its last values long enough for death
	// processing, but pile previews must never present those values as printed
	// effects on an unrelated card.
	if (Card.Location == ETCGCardLocation::Board)
	{
		CardData.BurnRemainingTurns = FMath::Max(0, Card.BurnRemainingTurns);
		CardData.BurnDamagePerTick = Card.BurnDamagePerTick > 0
			? Card.BurnDamagePerTick
			: 1;
		CardData.BurnTickSerial = FMath::Max(0, Card.BurnTickSerial);
		CardData.BurnAppliedSerial = FMath::Max(0, Card.BurnAppliedSerial);
		CardData.LastBurnTickDamage = FMath::Max(0, Card.LastBurnTickDamage);
		CardData.BurnStacks.Reserve(Card.BurnStacks.Num());
		for (const FTCGBurnStack& BurnStack : Card.BurnStacks)
		{
			if (BurnStack.RemainingTurns <= 0
				|| (BurnStack.DamagePerTick <= 0
					&& BurnStack.AuthoredDamagePerTick <= 0))
			{
				continue;
			}
			FTCGBurnStatusStackData& UIStack = CardData.BurnStacks.AddDefaulted_GetRef();
			UIStack.DamagePerTick = BurnStack.DamagePerTick > 0
				? BurnStack.DamagePerTick
				: FMath::Max(1, BurnStack.AuthoredDamagePerTick);
			UIStack.RemainingTurns = BurnStack.RemainingTurns;
		}
		CardData.GrantedBurnAdjacentAlliesOnDeathTurns = FMath::Max(
			0,
			Card.GrantedBurnAdjacentAlliesOnDeathTurns);
		CardData.bCursed = Card.bCursed;
		CardData.GrantedDeathwatchAttackBonus = Card.GrantedDeathwatchAttackBonus;
		CardData.GrantedDeathwatchDefenseBonus = Card.GrantedDeathwatchDefenseBonus;
	}
	CardData.Cost = Card.Cost;
	CardData.Element = GetCardElementName(Card.Element);
	CardData.HandIndex = HandIndex;
	TArray<FTCGCardInstance> StackCards;
	if (Card.Location == ETCGCardLocation::Board && !Card.ZoneId.IsNone())
	{
		TCGGameState.GetCardsInZone(Card.ZoneId, StackCards);
	}
	CardData.StackCount = FMath::Max(1, StackCards.Num());
	CardData.MaterialCount = TCGGameState.GetCardsUnderneathCount(Card.CardInstanceId);
	CardData.bIsTopCard = true;
	CardData.bIsOnBoard = Card.Location == ETCGCardLocation::Board;
	for (const FTCGCardInstance& StackCard : StackCards)
	{
		if (StackCard.StackIndex > Card.StackIndex)
		{
			CardData.bIsTopCard = false;
			break;
		}
	}
	if (!CardData.bIsTopCard)
	{
		// CURSE and granted DEATHWATCH are active-Unit presentation, never
		// printed rules on material cards beneath the visible stack top.
		CardData.bCursed = false;
		CardData.GrantedDeathwatchAttackBonus = 0;
		CardData.GrantedDeathwatchDefenseBonus = 0;
	}
	if (Card.Location == ETCGCardLocation::Board && CardData.bIsTopCard)
	{
		CardData.Defense = Card.CurrentDefense;
	}
	CardData.bIsPlayable = false;
	CardData.bCanOverlay = false;

	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(Card.OwnerPlayerIndex, FieldIndex);
		if (TCGGameState.CanPlayerPlayCardToZone(Card.OwnerPlayerIndex, Card.CardInstanceId, ZoneId))
		{
			CardData.bIsPlayable = true;
			FGuid ExistingStackId;
			CardData.bCanOverlay |= TCGGameState.FindStackIdInZone(
				ZoneId,
				ExistingStackId);
		}
	}
	switch (Card.Location)
	{
	case ETCGCardLocation::Deck:
		CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Deck", "Deck");
		break;
	case ETCGCardLocation::ExtraDeck:
		CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "ExtraDeck", "Extra Deck");
		break;
	case ETCGCardLocation::Hand:
		CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Hand", "Hand");
		break;
	case ETCGCardLocation::Board:
		CardData.ZoneLabel = Card.ZoneId.IsNone()
			? NSLOCTEXT("TCGCardLocation", "Board", "Field")
			: FText::FromName(Card.ZoneId);
		break;
	case ETCGCardLocation::Graveyard:
		CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Graveyard", "Graveyard");
		break;
	case ETCGCardLocation::Banish:
		CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Banish", "Banishment");
		break;
	default:
		CardData.ZoneLabel = NSLOCTEXT("TCGCardLocation", "Unassigned", "Unassigned");
		break;
	}

	if (CardDefinition)
	{
		for (const FTCGCardEffectRef& EffectRef : CardDefinition->Effects)
		{
			FTCGUIEffectLine EffectLine;
			EffectLine.EffectName = EffectRef.DisplayName;
			const FText FullRulesText = !EffectRef.RulesText.IsEmpty()
				? EffectRef.RulesText
				: GetTCGFallbackEffectRulesText(*CardDefinition, EffectRef);
			PopulateTCGPrintedEffectLine(
				EffectRef.Trigger,
				FullRulesText,
				&EffectRef,
				EffectLine);
			CardData.Effects.Add(EffectLine);
		}
	}
	if (CardData.bIsOnBoard && CardData.bIsTopCard
		&& (CardData.GrantedDeathwatchAttackBonus != 0
			|| CardData.GrantedDeathwatchDefenseBonus != 0))
	{
		const FString GrantedStats = FString::Printf(
			TEXT("%+d/%+d"),
			CardData.GrantedDeathwatchAttackBonus,
			CardData.GrantedDeathwatchDefenseBonus);
		FTCGUIEffectLine& RuntimeDeathwatch = CardData.Effects.AddDefaulted_GetRef();
		RuntimeDeathwatch.EffectName = NSLOCTEXT(
			"TCGCardRuntimeEffect",
			"GrantedDeathwatchName",
			"Granted Deathwatch");
		RuntimeDeathwatch.EffectText = FText::Format(
			NSLOCTEXT(
				"TCGCardRuntimeEffect",
				"GrantedDeathwatchRules",
				"DEATHWATCH: This Unit gains {0}."),
			FText::FromString(GrantedStats));
		RuntimeDeathwatch.TimingText = NSLOCTEXT(
			"TCGCardRuntimeEffect",
			"GrantedDeathwatchTiming",
			"DEATHWATCH");
		RuntimeDeathwatch.TimingStyle = ETCGUIEffectTimingStyle::Deathwatch;
		RuntimeDeathwatch.LeadText = FText::Format(
			NSLOCTEXT(
				"TCGCardRuntimeEffect",
				"GrantedDeathwatchBody",
				"This Unit gains {0}."),
			FText::FromString(GrantedStats));
	}
	CardData.bCanActivate = IsManualActivationEligible(Card.CardInstanceId);

	if (ActivePlayerChoice.bIsPending)
	{
		// A rules choice temporarily owns input. Do not mix ordinary placement glow
		// with the single gold candidate language used by the choice UI.
		CardData.bIsPlayable = false;
		CardData.bCanActivate = false;
		DecorateCardDataForChoice(CardData);
	}
	else if ((TCGGameState.CurrentPhase == ETCGMatchPhase::Placement
			|| TCGGameState.CurrentPhase == ETCGMatchPhase::Battle)
		&& TCGGameState.BattleSelectionStage != ETCGBattleSelectionStage::None
		&& Card.Location == ETCGCardLocation::Board)
	{
		const int32 LocalIndex = ResolveLocalPlayerIndex();
		const bool bLocalPlayerChoosing =
			TCGGameState.IsAwaitingBattleSelectionForPlayer(LocalIndex);
		const bool bSelectedAttacker =
			TCGGameState.BattleSelectionStage == ETCGBattleSelectionStage::ChooseTarget
			&& TCGGameState.SelectedBattleAttackerCardInstanceId == Card.CardInstanceId;

		// Attack selection is non-modal during Main Phase. Decorate only public
		// board cards so hand playability and manual effects remain usable while
		// the player freely interleaves plays, effects, and attacks.
		CardData.bIsChoiceEligible = bLocalPlayerChoosing
			&& TCGGameState.BattleEligibleCardInstanceIds.Contains(Card.CardInstanceId);
		// The attacker remains visibly committed while legal targets pulse. This is
		// public board state; clicking it again cancels target selection without
		// consuming that Unit's optional attack.
		CardData.bIsChoiceSelected = bSelectedAttacker;
	}

	return CardData;
}

FName ATCG_PlayerController::GetCardElementName(ETCGCardElement Element) const
{
	switch (Element)
	{
	case ETCGCardElement::Fire:
		return FName(TEXT("Fire"));
	case ETCGCardElement::Wind:
		return FName(TEXT("Wind"));
	case ETCGCardElement::Earth:
		return FName(TEXT("Earth"));
	case ETCGCardElement::Water:
		return FName(TEXT("Water"));
	case ETCGCardElement::Light:
		return FName(TEXT("Light"));
	case ETCGCardElement::Dark:
		return FName(TEXT("Dark"));
	default:
		return NAME_None;
	}
}

void ATCG_PlayerController::PushDebugHUDData()
{
	if (!IsLocalPlayerController() || !MatchHUDWidget)
	{
		return;
	}

	FTCGMatchHUDWidgetData Data;

	FTCGCardWidgetData FireCard;
	FireCard.CardName = FText::FromString(TEXT("Fire Cub"));
	FireCard.Attack = 2;
	FireCard.PrintedAttack = 2;
	FireCard.Defense = 2;
	FireCard.PrintedDefense = 2;
	FireCard.Element = FName(TEXT("Fire"));
	FireCard.HandIndex = 0;
	FireCard.bIsPlayable = true;

	FTCGCardWidgetData WindCard;
	WindCard.CardName = FText::FromString(TEXT("Wind Sprite"));
	WindCard.Attack = 1;
	WindCard.PrintedAttack = 1;
	WindCard.Defense = 1;
	WindCard.PrintedDefense = 1;
	WindCard.Element = FName(TEXT("Wind"));
	WindCard.HandIndex = 1;
	WindCard.bIsPlayable = true;

	FTCGCardWidgetData EarthCard;
	EarthCard.CardName = FText::FromString(TEXT("Earth Golem"));
	EarthCard.Attack = 4;
	EarthCard.PrintedAttack = 4;
	EarthCard.Defense = 4;
	EarthCard.PrintedDefense = 4;
	EarthCard.Element = FName(TEXT("Earth"));
	EarthCard.HandIndex = 2;
	EarthCard.bIsPlayable = true;

	Data.LocalHand.Cards = { FireCard, WindCard, EarthCard };
	Data.LocalHand.SelectedHandIndex = INDEX_NONE;
	Data.OpponentHandCount = 4;
	Data.PhaseText = FText::FromString(TEXT("Debug UI"));
	Data.TurnPlayerText = FText::FromString(TEXT("Local Player"));

	SetMatchHUDData(Data);
}
