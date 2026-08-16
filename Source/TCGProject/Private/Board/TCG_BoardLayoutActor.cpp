#include "Board/TCG_BoardLayoutActor.h"

#include "Board/TCG_CardZoneActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameState/TCG_GameState.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "PlayerController/TCG_PlayerController.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
float GetCenteredSlotOffset(const int32 SlotIndex, const int32 SlotCount, const float SlotSpacing)
{
	return (static_cast<float>(SlotIndex) - (static_cast<float>(SlotCount - 1) * 0.5f)) * SlotSpacing;
}

FTCGCardZoneId MakePresetZoneId(
	const FName BoardId,
	const int32 PlayerIndex,
	const ETCGCardZoneType ZoneType,
	const int32 ZoneIndex,
	const TCHAR* ZoneName)
{
	FTCGCardZoneId ZoneId;
	ZoneId.BoardId = BoardId;
	ZoneId.PlayerIndex = PlayerIndex;
	ZoneId.ZoneType = ZoneType;
	ZoneId.ZoneIndex = ZoneIndex;
	ZoneId.ZoneName = ZoneName;

	return ZoneId;
}

void ConfigurePlaymatMesh(UStaticMeshComponent& Mesh)
{
	Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh.SetGenerateOverlapEvents(false);
	Mesh.SetCastShadow(false);
	Mesh.SetReceivesDecals(false);
	Mesh.SetAffectDistanceFieldLighting(false);
}
}

ATCG_BoardLayoutActor::ATCG_BoardLayoutActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FlatMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	BoardBackdrop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoardBackdrop"));
	BoardBackdrop->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*BoardBackdrop);

	LocalPlaySurface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LocalPlaySurface"));
	LocalPlaySurface->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*LocalPlaySurface);

	OpponentPlaySurface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OpponentPlaySurface"));
	OpponentPlaySurface->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*OpponentPlaySurface);

	CenterRibbon = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterRibbon"));
	CenterRibbon->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterRibbon);

	LocalAccentBand = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LocalAccentBand"));
	LocalAccentBand->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*LocalAccentBand);

	OpponentAccentBand = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OpponentAccentBand"));
	OpponentAccentBand->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*OpponentAccentBand);

	CenterMedallionOuter = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterMedallionOuter"));
	CenterMedallionOuter->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterMedallionOuter);

	CenterMedallionInner = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterMedallionInner"));
	CenterMedallionInner->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterMedallionInner);

	CenterCompassVertical = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterCompassVertical"));
	CenterCompassVertical->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterCompassVertical);

	CenterCompassHorizontal = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterCompassHorizontal"));
	CenterCompassHorizontal->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterCompassHorizontal);

	CenterCompassDiagonalA = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterCompassDiagonalA"));
	CenterCompassDiagonalA->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterCompassDiagonalA);

	CenterCompassDiagonalB = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterCompassDiagonalB"));
	CenterCompassDiagonalB->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterCompassDiagonalB);

	CenterRibbonInner = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterRibbonInner"));
	CenterRibbonInner->SetupAttachment(SceneRoot);
	ConfigurePlaymatMesh(*CenterRibbonInner);

	PlayerZeroTurnOutlineTop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerZeroTurnOutlineTop"));
	PlayerZeroTurnOutlineBottom = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerZeroTurnOutlineBottom"));
	PlayerZeroTurnOutlineLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerZeroTurnOutlineLeft"));
	PlayerZeroTurnOutlineRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerZeroTurnOutlineRight"));
	PlayerOneTurnOutlineTop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerOneTurnOutlineTop"));
	PlayerOneTurnOutlineBottom = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerOneTurnOutlineBottom"));
	PlayerOneTurnOutlineLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerOneTurnOutlineLeft"));
	PlayerOneTurnOutlineRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerOneTurnOutlineRight"));
	const TArray<UStaticMeshComponent*> TurnOutlineMeshes = {
		PlayerZeroTurnOutlineTop,
		PlayerZeroTurnOutlineBottom,
		PlayerZeroTurnOutlineLeft,
		PlayerZeroTurnOutlineRight,
		PlayerOneTurnOutlineTop,
		PlayerOneTurnOutlineBottom,
		PlayerOneTurnOutlineLeft,
		PlayerOneTurnOutlineRight
	};
	for (UStaticMeshComponent* TurnOutlineMesh : TurnOutlineMeshes)
	{
		TurnOutlineMesh->SetupAttachment(SceneRoot);
		ConfigurePlaymatMesh(*TurnOutlineMesh);
		TurnOutlineMesh->SetVisibility(false);
		TurnOutlineMesh->SetHiddenInGame(true);
	}

	if (CubeMesh.Succeeded())
	{
		BoardBackdrop->SetStaticMesh(CubeMesh.Object);
		LocalPlaySurface->SetStaticMesh(CubeMesh.Object);
		OpponentPlaySurface->SetStaticMesh(CubeMesh.Object);
		CenterRibbon->SetStaticMesh(CubeMesh.Object);
		LocalAccentBand->SetStaticMesh(CubeMesh.Object);
		OpponentAccentBand->SetStaticMesh(CubeMesh.Object);
		CenterCompassVertical->SetStaticMesh(CubeMesh.Object);
		CenterCompassHorizontal->SetStaticMesh(CubeMesh.Object);
		CenterCompassDiagonalA->SetStaticMesh(CubeMesh.Object);
		CenterCompassDiagonalB->SetStaticMesh(CubeMesh.Object);
		CenterRibbonInner->SetStaticMesh(CubeMesh.Object);
		for (UStaticMeshComponent* TurnOutlineMesh : TurnOutlineMeshes)
		{
			TurnOutlineMesh->SetStaticMesh(CubeMesh.Object);
		}
	}
	if (CylinderMesh.Succeeded())
	{
		CenterMedallionOuter->SetStaticMesh(CylinderMesh.Object);
		CenterMedallionInner->SetStaticMesh(CylinderMesh.Object);
	}
	if (FlatMaterial.Succeeded())
	{
		BoardBackdrop->SetMaterial(0, FlatMaterial.Object);
		LocalPlaySurface->SetMaterial(0, FlatMaterial.Object);
		OpponentPlaySurface->SetMaterial(0, FlatMaterial.Object);
		CenterRibbon->SetMaterial(0, FlatMaterial.Object);
		LocalAccentBand->SetMaterial(0, FlatMaterial.Object);
		OpponentAccentBand->SetMaterial(0, FlatMaterial.Object);
		CenterMedallionOuter->SetMaterial(0, FlatMaterial.Object);
		CenterMedallionInner->SetMaterial(0, FlatMaterial.Object);
		CenterCompassVertical->SetMaterial(0, FlatMaterial.Object);
		CenterCompassHorizontal->SetMaterial(0, FlatMaterial.Object);
		CenterCompassDiagonalA->SetMaterial(0, FlatMaterial.Object);
		CenterCompassDiagonalB->SetMaterial(0, FlatMaterial.Object);
		CenterRibbonInner->SetMaterial(0, FlatMaterial.Object);
		for (UStaticMeshComponent* TurnOutlineMesh : TurnOutlineMeshes)
		{
			TurnOutlineMesh->SetMaterial(0, FlatMaterial.Object);
		}
	}
}

void ATCG_BoardLayoutActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RefreshTurnFieldPulse(DeltaSeconds);
}

void ATCG_BoardLayoutActor::BeginPlay()
{
	Super::BeginPlay();
	UpdatePresentationSurface();

	if (bAutoRegisterZonesOnBeginPlay)
	{
		RefreshZoneRegistry();
	}
	else
	{
		PruneOutOfRangeFieldZones();
	}
	EnsureRuntimeFieldZones();

	ApplyCompactRuntimeFieldLayout();
	ApplyRuntimePilePresentationLayout();
}

void ATCG_BoardLayoutActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdatePresentationSurface();
}

void ATCG_BoardLayoutActor::UpdatePresentationSurface()
{
	if (!BoardBackdrop || !LocalPlaySurface || !OpponentPlaySurface || !CenterRibbon
		|| !LocalAccentBand || !OpponentAccentBand || !CenterMedallionOuter
		|| !CenterMedallionInner || !CenterCompassVertical || !CenterCompassHorizontal
		|| !CenterCompassDiagonalA || !CenterCompassDiagonalB || !CenterRibbonInner)
	{
		return;
	}

	const TArray<UStaticMeshComponent*> PresentationMeshes = {
		BoardBackdrop,
		LocalPlaySurface,
		OpponentPlaySurface,
		CenterRibbon,
		LocalAccentBand,
		OpponentAccentBand,
		CenterMedallionOuter,
		CenterMedallionInner,
		CenterCompassVertical,
		CenterCompassHorizontal,
		CenterCompassDiagonalA,
		CenterCompassDiagonalB,
		CenterRibbonInner
	};
	for (UStaticMeshComponent* Mesh : PresentationMeshes)
	{
		Mesh->SetVisibility(bUseFlatPlaymatPresentation, true);
		Mesh->SetHiddenInGame(!bUseFlatPlaymatPresentation, true);
	}

	FVector2D EffectiveBackdropSize = BackdropSize;
	FVector2D EffectivePlayerSurfaceSize = PlayerSurfaceSize;
	if (bFillViewportPresentation)
	{
		EffectiveBackdropSize.X = FMath::Max(EffectiveBackdropSize.X, MinimumViewportBackdropSize.X);
		EffectiveBackdropSize.Y = FMath::Max(EffectiveBackdropSize.Y, MinimumViewportBackdropSize.Y);
		EffectivePlayerSurfaceSize.X = FMath::Max(EffectivePlayerSurfaceSize.X, MinimumViewportPlayerSurfaceSize.X);
		EffectivePlayerSurfaceSize.Y = FMath::Max(EffectivePlayerSurfaceSize.Y, MinimumViewportPlayerSurfaceSize.Y);
	}

	BoardBackdrop->SetRelativeLocation(FVector(0.0f, 0.0f, 0.05f));
	BoardBackdrop->SetRelativeScale3D(FVector(EffectiveBackdropSize.X / 100.0f, EffectiveBackdropSize.Y / 100.0f, 0.004f));
	BoardBackdrop->SetColorParameterValueOnMaterials(TEXT("Color"), PlaymatBackdropColor);

	const float SurfaceCenterOffset = (EffectivePlayerSurfaceSize.Y * 0.5f) + 10.0f;
	LocalPlaySurface->SetRelativeLocation(FVector(0.0f, -SurfaceCenterOffset, 0.35f));
	LocalPlaySurface->SetRelativeScale3D(FVector(EffectivePlayerSurfaceSize.X / 100.0f, EffectivePlayerSurfaceSize.Y / 100.0f, 0.003f));
	const bool bViewerIsPlayerOne = PresentationViewerPlayerIndex == 1;
	LocalPlaySurface->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		bViewerIsPlayerOne ? FarPlaySurfaceColor : NearPlaySurfaceColor);

	OpponentPlaySurface->SetRelativeLocation(FVector(0.0f, SurfaceCenterOffset, 0.35f));
	OpponentPlaySurface->SetRelativeScale3D(FVector(EffectivePlayerSurfaceSize.X / 100.0f, EffectivePlayerSurfaceSize.Y / 100.0f, 0.003f));
	OpponentPlaySurface->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		bViewerIsPlayerOne ? NearPlaySurfaceColor : FarPlaySurfaceColor);

	// Large, very low-contrast geometry replaces a texture dependency while still
	// giving the playmat a layered parchment-watermark read from either seat.
	CenterMedallionOuter->SetRelativeLocation(FVector(0.0f, 0.0f, 0.51f));
	CenterMedallionOuter->SetRelativeScale3D(FVector(18.5f, 18.5f, 0.0014f));
	CenterMedallionOuter->SetColorParameterValueOnMaterials(TEXT("Color"), PlaymatWatermarkOuterColor);

	CenterMedallionInner->SetRelativeLocation(FVector(0.0f, 0.0f, 0.59f));
	CenterMedallionInner->SetRelativeScale3D(FVector(14.0f, 14.0f, 0.0012f));
	CenterMedallionInner->SetColorParameterValueOnMaterials(TEXT("Color"), PlaymatWatermarkInnerColor);

	const TArray<UStaticMeshComponent*> CompassLines = {
		CenterCompassVertical,
		CenterCompassHorizontal,
		CenterCompassDiagonalA,
		CenterCompassDiagonalB
	};
	for (UStaticMeshComponent* CompassLine : CompassLines)
	{
		CompassLine->SetRelativeLocation(FVector(0.0f, 0.0f, 0.70f));
		CompassLine->SetRelativeScale3D(FVector(9.8f, 0.055f, 0.0013f));
		CompassLine->SetColorParameterValueOnMaterials(TEXT("Color"), PlaymatOrnamentColor);
	}
	CenterCompassVertical->SetRelativeRotation(FRotator(0.0f, 90.0f, 0.0f));
	CenterCompassHorizontal->SetRelativeRotation(FRotator::ZeroRotator);
	CenterCompassDiagonalA->SetRelativeRotation(FRotator(0.0f, 45.0f, 0.0f));
	CenterCompassDiagonalB->SetRelativeRotation(FRotator(0.0f, -45.0f, 0.0f));

	CenterRibbon->SetRelativeLocation(FVector(0.0f, 0.0f, 0.72f));
	CenterRibbon->SetRelativeScale3D(FVector(EffectivePlayerSurfaceSize.X / 100.0f, 0.22f, 0.0025f));
	CenterRibbon->SetColorParameterValueOnMaterials(TEXT("Color"), PlaymatGoldAccentColor);

	CenterRibbonInner->SetRelativeLocation(FVector(0.0f, 0.0f, 0.84f));
	CenterRibbonInner->SetRelativeScale3D(FVector(EffectivePlayerSurfaceSize.X / 100.0f, 0.055f, 0.0015f));
	CenterRibbonInner->SetColorParameterValueOnMaterials(TEXT("Color"), PlaymatNavyRuleColor);

	LocalAccentBand->SetRelativeLocation(FVector(0.0f, -840.0f, 0.62f));
	LocalAccentBand->SetRelativeRotation(FRotator::ZeroRotator);
	LocalAccentBand->SetRelativeScale3D(FVector(EffectivePlayerSurfaceSize.X / 100.0f, 0.075f, 0.0018f));
	LocalAccentBand->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		bViewerIsPlayerOne ? PlaymatMutedAccentColor : PlaymatGoldAccentColor);

	OpponentAccentBand->SetRelativeLocation(FVector(0.0f, 840.0f, 0.62f));
	OpponentAccentBand->SetRelativeRotation(FRotator::ZeroRotator);
	OpponentAccentBand->SetRelativeScale3D(FVector(EffectivePlayerSurfaceSize.X / 100.0f, 0.075f, 0.0018f));
	OpponentAccentBand->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		bViewerIsPlayerOne ? PlaymatGoldAccentColor : PlaymatMutedAccentColor);

	ConfigureTurnFieldOutlineGeometry();
}

void ATCG_BoardLayoutActor::ApplyPresentationForLocalPlayer(const int32 LocalPlayerIndex)
{
	PresentationViewerPlayerIndex = LocalPlayerIndex == 1 ? 1 : 0;
	UpdatePresentationSurface();
}

void ATCG_BoardLayoutActor::PlayWardBreakFieldPulse(
	const int32 PlayerIndex,
	const float DurationSeconds)
{
	if (PlayerIndex < 0 || PlayerIndex > 1)
	{
		return;
	}

	// Ward damage is the strongest board-wide cue. Clear the currently rendered
	// gold flourish without discarding its state; it will resume after this pulse.
	ApplyTurnFieldPulseVisuals(0.0f);
	ActiveWardBreakPulsePlayerIndex = PlayerIndex;
	WardBreakFieldPulseElapsedSeconds = 0.0f;
	WardBreakFieldPulseDurationSeconds = FMath::Max(0.05f, DurationSeconds);
	ApplyWardBreakFieldPulseVisuals(0.0f);
}

void ATCG_BoardLayoutActor::RefreshTurnFieldPulse(const float DeltaSeconds)
{
	if (ActiveWardBreakPulsePlayerIndex != INDEX_NONE)
	{
		WardBreakFieldPulseElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);
		const float NormalizedTime = FMath::Clamp(
			WardBreakFieldPulseElapsedSeconds
				/ FMath::Max(0.05f, WardBreakFieldPulseDurationSeconds),
			0.0f,
			1.0f);
		if (NormalizedTime < 1.0f)
		{
			// One smooth crest: the damaged half brightens, holds a readable peak,
			// then returns cleanly to its viewer-relative playmat color.
			const float PulseAlpha = FMath::Pow(
				FMath::Max(0.0f, FMath::Sin(UE_PI * NormalizedTime)),
				0.82f);
			ApplyWardBreakFieldPulseVisuals(PulseAlpha);
			return;
		}

		ApplyWardBreakFieldPulseVisuals(0.0f);
		ActiveWardBreakPulsePlayerIndex = INDEX_NONE;
		WardBreakFieldPulseElapsedSeconds = 0.0f;
		WardBreakFieldPulseDurationSeconds = 1.5f;
		// Do not return: a pending Extra Deck choice or turn flourish can resume
		// immediately, without one blank presentation frame between the two cues.
	}

	const ATCG_GameState* TCGGameState = GetWorld()
		? Cast<ATCG_GameState>(GetWorld()->GetGameState())
		: nullptr;
	if (TCGGameState
		&& TCGGameState->RoundNumber > 0
		&& TCGGameState->CurrentPhase == ETCGMatchPhase::Placement
		&& TCGGameState->CurrentTurnPlayerIndex >= 0
		&& TCGGameState->CurrentTurnPlayerIndex <= 1
		&& !TCGGameState->IsPlacementPhaseComplete()
		&& TCGGameState->GetPlacementStepPlayer() == TCGGameState->CurrentTurnPlayerIndex)
	{
		const bool bIsNewPlacementTurn =
			LastTurnPulseRoundNumber != TCGGameState->RoundNumber
			|| LastTurnPulsePlacementStepIndex != TCGGameState->PlacementStepIndex
			|| LastTurnPulsePlayerIndex != TCGGameState->CurrentTurnPlayerIndex;
		if (bIsNewPlacementTurn)
		{
			BeginTurnFieldPulse(
				TCGGameState->CurrentTurnPlayerIndex,
				TCGGameState->RoundNumber,
				TCGGameState->PlacementStepIndex);
		}
	}

	// Every client receives a sanitized copy of the active choice. Reuse that
	// public chooser identity to keep the same player's whole board half pulsing
	// for as long as gameplay is waiting, without exposing any private candidates.
	const ATCG_PlayerController* LocalPlayerController = GetWorld()
		? Cast<ATCG_PlayerController>(GetWorld()->GetFirstPlayerController())
		: nullptr;
	int32 PendingChoicePlayerIndex = LocalPlayerController
		? LocalPlayerController->GetPendingChoicePlayerIndex()
		: INDEX_NONE;
	if (PendingChoicePlayerIndex == 0 || PendingChoicePlayerIndex == 1)
	{
		if (ActiveChoicePulsePlayerIndex != PendingChoicePlayerIndex)
		{
			ActiveChoicePulsePlayerIndex = PendingChoicePlayerIndex;
			WaitingChoiceFieldPulseElapsedSeconds = 0.0f;

			// A persistent choice cue supersedes the short turn-start flourish.
			// Remembered turn keys remain intact, so it will not restart afterward.
			ActiveTurnPulsePlayerIndex = INDEX_NONE;
			TurnFieldPulseElapsedSeconds = 0.0f;
		}

		WaitingChoiceFieldPulseElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);
		const float PulsePeriod = FMath::Max(0.5f, WaitingChoiceFieldPulsePeriod);
		const float NormalizedTime = FMath::Fmod(
			WaitingChoiceFieldPulseElapsedSeconds,
			PulsePeriod) / PulsePeriod;
		const float SmoothPulse = 0.5f - (0.5f * FMath::Cos(2.0f * UE_PI * NormalizedTime));
		const float PulseAlpha = FMath::Lerp(0.16f, 0.88f, SmoothPulse);
		ApplyTurnFieldPulseVisuals(PulseAlpha);
		return;
	}

	if (ActiveChoicePulsePlayerIndex != INDEX_NONE)
	{
		ActiveChoicePulsePlayerIndex = INDEX_NONE;
		WaitingChoiceFieldPulseElapsedSeconds = 0.0f;
		ApplyTurnFieldPulseVisuals(0.0f);
	}

	if (ActiveTurnPulsePlayerIndex == INDEX_NONE)
	{
		return;
	}

	TurnFieldPulseElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);
	const float PulseDuration = FMath::Max(0.4f, TurnFieldPulseDuration);
	const float NormalizedTime = FMath::Clamp(TurnFieldPulseElapsedSeconds / PulseDuration, 0.0f, 1.0f);
	if (NormalizedTime >= 1.0f)
	{
		ApplyTurnFieldPulseVisuals(0.0f);
		ActiveTurnPulsePlayerIndex = INDEX_NONE;
		return;
	}

	// Squaring one full sine wave produces exactly two soft peaks while still
	// starting, separating, and ending at zero without a hard visual cut.
	const float Sine = FMath::Sin(2.0f * UE_PI * NormalizedTime);
	const float PulseAlpha = FMath::Pow(FMath::Abs(Sine), 1.20f);
	ApplyTurnFieldPulseVisuals(PulseAlpha);
}

void ATCG_BoardLayoutActor::BeginTurnFieldPulse(
	const int32 PlayerIndex,
	const int32 RoundNumber,
	const int32 PlacementStepIndex)
{
	LastTurnPulseRoundNumber = RoundNumber;
	LastTurnPulsePlacementStepIndex = PlacementStepIndex;
	LastTurnPulsePlayerIndex = PlayerIndex;
	ActiveTurnPulsePlayerIndex = PlayerIndex;
	TurnFieldPulseElapsedSeconds = 0.0f;
	ApplyTurnFieldPulseVisuals(0.0f);
}

void ATCG_BoardLayoutActor::ApplyTurnFieldPulseVisuals(const float PulseAlpha)
{
	const float ClampedAlpha = FMath::Clamp(PulseAlpha, 0.0f, 1.0f);
	const int32 PulsePlayerIndex = ActiveChoicePulsePlayerIndex != INDEX_NONE
		? ActiveChoicePulsePlayerIndex
		: ActiveTurnPulsePlayerIndex;
	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone)
		{
			continue;
		}

		const FTCGCardZoneId& ZoneId = Zone->GetZoneId();
		const bool bIncludedZone = ZoneId.ZoneType == ETCGCardZoneType::Field
			|| ZoneId.ZoneType == ETCGCardZoneType::Deck
			|| ZoneId.ZoneType == ETCGCardZoneType::ExtraDeck
			|| ZoneId.ZoneType == ETCGCardZoneType::Graveyard
			|| ZoneId.ZoneType == ETCGCardZoneType::Banish;
		const bool bBelongsToActivePlayer = bIncludedZone
			&& ZoneId.PlayerIndex == PulsePlayerIndex;
		Zone->SetTurnFieldPulseAlpha(bBelongsToActivePlayer ? ClampedAlpha : 0.0f);
	}

	const TArray<UStaticMeshComponent*> PlayerZeroMeshes = {
		PlayerZeroTurnOutlineTop,
		PlayerZeroTurnOutlineBottom,
		PlayerZeroTurnOutlineLeft,
		PlayerZeroTurnOutlineRight
	};
	const TArray<UStaticMeshComponent*> PlayerOneMeshes = {
		PlayerOneTurnOutlineTop,
		PlayerOneTurnOutlineBottom,
		PlayerOneTurnOutlineLeft,
		PlayerOneTurnOutlineRight
	};
	const FLinearColor OutlineColor = FLinearColor::LerpUsingHSV(
		FLinearColor(0.56f, 0.39f, 0.16f, 1.0f),
		FLinearColor(1.0f, 0.84f, 0.26f, 1.0f),
		ClampedAlpha);
	const bool bShowPlayerZero = bUseFlatPlaymatPresentation
		&& PulsePlayerIndex == 0
		&& ClampedAlpha > 0.01f;
	const bool bShowPlayerOne = bUseFlatPlaymatPresentation
		&& PulsePlayerIndex == 1
		&& ClampedAlpha > 0.01f;
	for (UStaticMeshComponent* OutlineMesh : PlayerZeroMeshes)
	{
		if (!OutlineMesh)
		{
			continue;
		}
		OutlineMesh->SetColorParameterValueOnMaterials(TEXT("Color"), OutlineColor);
		OutlineMesh->SetVisibility(bShowPlayerZero, true);
		OutlineMesh->SetHiddenInGame(!bShowPlayerZero, true);
	}
	for (UStaticMeshComponent* OutlineMesh : PlayerOneMeshes)
	{
		if (!OutlineMesh)
		{
			continue;
		}
		OutlineMesh->SetColorParameterValueOnMaterials(TEXT("Color"), OutlineColor);
		OutlineMesh->SetVisibility(bShowPlayerOne, true);
		OutlineMesh->SetHiddenInGame(!bShowPlayerOne, true);
	}
}

void ATCG_BoardLayoutActor::ApplyWardBreakFieldPulseVisuals(const float PulseAlpha)
{
	const float ClampedAlpha = FMath::Clamp(PulseAlpha, 0.0f, 1.0f);
	const bool bViewerIsPlayerOne = PresentationViewerPlayerIndex == 1;
	const FLinearColor PlayerZeroBaseColor = bViewerIsPlayerOne
		? FarPlaySurfaceColor
		: NearPlaySurfaceColor;
	const FLinearColor PlayerOneBaseColor = bViewerIsPlayerOne
		? NearPlaySurfaceColor
		: FarPlaySurfaceColor;

	if (LocalPlaySurface)
	{
		const FLinearColor SurfaceColor = ActiveWardBreakPulsePlayerIndex == 0
			? FLinearColor::LerpUsingHSV(
				PlayerZeroBaseColor,
				WardBreakFieldPulseColor,
				ClampedAlpha)
			: PlayerZeroBaseColor;
		LocalPlaySurface->SetColorParameterValueOnMaterials(TEXT("Color"), SurfaceColor);
	}
	if (OpponentPlaySurface)
	{
		const FLinearColor SurfaceColor = ActiveWardBreakPulsePlayerIndex == 1
			? FLinearColor::LerpUsingHSV(
				PlayerOneBaseColor,
				WardBreakFieldPulseColor,
				ClampedAlpha)
			: PlayerOneBaseColor;
		OpponentPlaySurface->SetColorParameterValueOnMaterials(TEXT("Color"), SurfaceColor);
	}

	const TArray<UStaticMeshComponent*> PlayerZeroMeshes = {
		PlayerZeroTurnOutlineTop,
		PlayerZeroTurnOutlineBottom,
		PlayerZeroTurnOutlineLeft,
		PlayerZeroTurnOutlineRight
	};
	const TArray<UStaticMeshComponent*> PlayerOneMeshes = {
		PlayerOneTurnOutlineTop,
		PlayerOneTurnOutlineBottom,
		PlayerOneTurnOutlineLeft,
		PlayerOneTurnOutlineRight
	};
	const FLinearColor OutlineColor = FLinearColor::LerpUsingHSV(
		FLinearColor(0.35f, 0.015f, 0.01f, 1.0f),
		WardBreakFieldPulseColor,
		ClampedAlpha);
	const bool bShowPlayerZero = bUseFlatPlaymatPresentation
		&& ActiveWardBreakPulsePlayerIndex == 0
		&& ClampedAlpha > 0.01f;
	const bool bShowPlayerOne = bUseFlatPlaymatPresentation
		&& ActiveWardBreakPulsePlayerIndex == 1
		&& ClampedAlpha > 0.01f;

	for (UStaticMeshComponent* OutlineMesh : PlayerZeroMeshes)
	{
		if (OutlineMesh)
		{
			OutlineMesh->SetColorParameterValueOnMaterials(TEXT("Color"), OutlineColor);
			OutlineMesh->SetVisibility(bShowPlayerZero, true);
			OutlineMesh->SetHiddenInGame(!bShowPlayerZero, true);
		}
	}
	for (UStaticMeshComponent* OutlineMesh : PlayerOneMeshes)
	{
		if (OutlineMesh)
		{
			OutlineMesh->SetColorParameterValueOnMaterials(TEXT("Color"), OutlineColor);
			OutlineMesh->SetVisibility(bShowPlayerOne, true);
			OutlineMesh->SetHiddenInGame(!bShowPlayerOne, true);
		}
	}
}

void ATCG_BoardLayoutActor::ConfigureTurnFieldOutlineGeometry()
{
	FVector2D EffectivePlayerSurfaceSize = PlayerSurfaceSize;
	if (bFillViewportPresentation)
	{
		EffectivePlayerSurfaceSize.X = FMath::Max(
			EffectivePlayerSurfaceSize.X,
			MinimumViewportPlayerSurfaceSize.X);
	}

	const float OutlineWidth = EffectivePlayerSurfaceSize.X;
	const float OutlineDepth = FMath::Max(100.0f, TurnFieldOutlineDepth);
	const float Thickness = FMath::Max(1.0f, TurnFieldOutlineThickness);
	const float OutlineZ = 3.05f;
	const FVector HorizontalScale(OutlineWidth / 100.0f, Thickness / 100.0f, 0.002f);
	const FVector VerticalScale(Thickness / 100.0f, OutlineDepth / 100.0f, 0.002f);

	if (PlayerZeroTurnOutlineTop && PlayerZeroTurnOutlineBottom
		&& PlayerZeroTurnOutlineLeft && PlayerZeroTurnOutlineRight)
	{
		PlayerZeroTurnOutlineTop->SetRelativeLocation(FVector(0.0f, 0.0f, OutlineZ));
		PlayerZeroTurnOutlineBottom->SetRelativeLocation(FVector(0.0f, -OutlineDepth, OutlineZ));
		PlayerZeroTurnOutlineLeft->SetRelativeLocation(FVector(-OutlineWidth * 0.5f, -OutlineDepth * 0.5f, OutlineZ));
		PlayerZeroTurnOutlineRight->SetRelativeLocation(FVector(OutlineWidth * 0.5f, -OutlineDepth * 0.5f, OutlineZ));
		PlayerZeroTurnOutlineTop->SetRelativeScale3D(HorizontalScale);
		PlayerZeroTurnOutlineBottom->SetRelativeScale3D(HorizontalScale);
		PlayerZeroTurnOutlineLeft->SetRelativeScale3D(VerticalScale);
		PlayerZeroTurnOutlineRight->SetRelativeScale3D(VerticalScale);
	}

	if (PlayerOneTurnOutlineTop && PlayerOneTurnOutlineBottom
		&& PlayerOneTurnOutlineLeft && PlayerOneTurnOutlineRight)
	{
		PlayerOneTurnOutlineTop->SetRelativeLocation(FVector(0.0f, OutlineDepth, OutlineZ));
		PlayerOneTurnOutlineBottom->SetRelativeLocation(FVector(0.0f, 0.0f, OutlineZ));
		PlayerOneTurnOutlineLeft->SetRelativeLocation(FVector(-OutlineWidth * 0.5f, OutlineDepth * 0.5f, OutlineZ));
		PlayerOneTurnOutlineRight->SetRelativeLocation(FVector(OutlineWidth * 0.5f, OutlineDepth * 0.5f, OutlineZ));
		PlayerOneTurnOutlineTop->SetRelativeScale3D(HorizontalScale);
		PlayerOneTurnOutlineBottom->SetRelativeScale3D(HorizontalScale);
		PlayerOneTurnOutlineLeft->SetRelativeScale3D(VerticalScale);
		PlayerOneTurnOutlineRight->SetRelativeScale3D(VerticalScale);
	}
}

void ATCG_BoardLayoutActor::ApplyCompactRuntimeFieldLayout()
{
	if (!bUseCompactRuntimeFieldLayout || RegisteredZones.Num() == 0)
	{
		return;
	}

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone || Zone->GetZoneId().ZoneType != ETCGCardZoneType::Field)
		{
			continue;
		}

		const FTCGCardZoneId& ZoneId = Zone->GetZoneId();
		if (ZoneId.ZoneIndex < 0 || ZoneId.ZoneIndex >= ATCG_GameState::FieldZoneCount)
		{
			continue;
		}

		const int32 ZoneIndex = ZoneId.ZoneIndex;
		const int32 ColumnIndex = ZoneIndex % ATCG_GameState::FieldZoneColumnCount;
		// Both players number zones from their own seat. Mirror Player 1's columns
		// so opposing indices remain physically aligned across the center divider.
		const int32 LeftToRightColumnIndex = ZoneId.PlayerIndex == 0
			? ATCG_GameState::FieldZoneColumnCount - ColumnIndex - 1
			: ColumnIndex;
		const float OwnerRowSign = ZoneId.PlayerIndex == 0 ? -1.0f : 1.0f;
		FVector BoardRelativeLocation = GetActorTransform().InverseTransformPosition(Zone->GetActorLocation());
		BoardRelativeLocation.X = GetCenteredSlotOffset(
			LeftToRightColumnIndex,
			ATCG_GameState::FieldZoneColumnCount,
			CompactFieldSlotSpacing);
		BoardRelativeLocation.Y = OwnerRowSign * CompactFieldRowOffset;
		Zone->SetActorLocation(GetActorTransform().TransformPosition(BoardRelativeLocation));
		Zone->SetRuntimeFootprintHalfExtent(CompactFieldZoneHalfExtent);
	}
}

void ATCG_BoardLayoutActor::EnsureRuntimeFieldZones()
{
	if (!HasAuthority() || !GetWorld())
	{
		return;
	}

	PruneOutOfRangeFieldZones();

	const FRotator ZoneRotation = FRotator::ZeroRotator;
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		const FColor PlayerColor = PlayerIndex == 0
			? PresetPlayerOneColor
			: PresetPlayerTwoColor;
		for (int32 ZoneIndex = 0; ZoneIndex < ATCG_GameState::FieldZoneCount; ++ZoneIndex)
		{
			bool bAlreadyExists = false;
			for (ATCG_CardZoneActor* ExistingZone : RegisteredZones)
			{
				if (!ExistingZone)
				{
					continue;
				}
				const FTCGCardZoneId& ExistingZoneId = ExistingZone->GetZoneId();
				if (ExistingZoneId.PlayerIndex == PlayerIndex
					&& ExistingZoneId.ZoneType == ETCGCardZoneType::Field
					&& ExistingZoneId.ZoneIndex == ZoneIndex)
				{
					bAlreadyExists = true;
					break;
				}
			}

			if (bAlreadyExists)
			{
				continue;
			}

			const int32 DisplayZoneNumber = ZoneIndex + 1;
			const TCHAR* PlayerPrefix = PlayerIndex == 0 ? TEXT("P1") : TEXT("P2");
			CreateOrUpdatePresetZone(
				MakePresetZoneId(
					BoardId,
					PlayerIndex,
					ETCGCardZoneType::Field,
					ZoneIndex,
					*FString::Printf(TEXT("%s_Field_%d"), PlayerPrefix, DisplayZoneNumber)),
				FText::FromString(FString::Printf(TEXT("%s Zone %d"), PlayerPrefix, DisplayZoneNumber)),
				FTransform(ZoneRotation, FVector::ZeroVector),
				PresetZoneExtent,
				PlayerColor);
		}

		bool bHasExtraDeckZone = false;
		for (ATCG_CardZoneActor* ExistingZone : RegisteredZones)
		{
			if (ExistingZone
				&& ExistingZone->GetZoneId().PlayerIndex == PlayerIndex
				&& ExistingZone->GetZoneId().ZoneType == ETCGCardZoneType::ExtraDeck)
			{
				bHasExtraDeckZone = true;
				break;
			}
		}
		if (!bHasExtraDeckZone)
		{
			const TCHAR* PlayerPrefix = PlayerIndex == 0 ? TEXT("P1") : TEXT("P2");
			CreateOrUpdatePresetZone(
				MakePresetZoneId(
					BoardId,
					PlayerIndex,
					ETCGCardZoneType::ExtraDeck,
					0,
					*FString::Printf(TEXT("%s_ExtraDeck"), PlayerPrefix)),
				FText::FromString(FString::Printf(TEXT("%s Extra Deck"), PlayerPrefix)),
				FTransform(ZoneRotation, FVector::ZeroVector),
				FVector(RuntimeDeckZoneHalfExtent.X, RuntimeDeckZoneHalfExtent.Y, PresetZoneExtent.Z),
				PlayerColor);
		}
	}

	RefreshZoneRegistry();
}

void ATCG_BoardLayoutActor::ApplyRuntimePilePresentationLayout()
{
	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone)
		{
			continue;
		}

		const FTCGCardZoneId& ZoneId = Zone->GetZoneId();
		const bool bIsPileZone = ZoneId.ZoneType == ETCGCardZoneType::Deck
			|| ZoneId.ZoneType == ETCGCardZoneType::ExtraDeck
			|| ZoneId.ZoneType == ETCGCardZoneType::Graveyard
			|| ZoneId.ZoneType == ETCGCardZoneType::Banish;
		if (!bIsPileZone)
		{
			continue;
		}

		// Keep the graveyard directly inward from its deck, with enough edge-to-edge
		// clearance that the enlarged cards never overlap. Banish stays on the
		// opposite side and shares the graveyard's inner row.
		const float OwnerRowSign = ZoneId.PlayerIndex == 0 ? -1.0f : 1.0f;
		const float PrimarySideSign = ZoneId.PlayerIndex == 0 ? -1.0f : 1.0f;
		const float InnerPileRowOffset = FMath::Max(
			1.0f,
			RuntimePileSharedRowOffset
				- RuntimeDeckZoneHalfExtent.Y
				- RuntimePileZoneHalfExtent.Y
				- RuntimePileVerticalGap);
		FVector BoardRelativeLocation = GetActorTransform().InverseTransformPosition(Zone->GetActorLocation());
		switch (ZoneId.ZoneType)
		{
		case ETCGCardZoneType::Deck:
			BoardRelativeLocation.X = PrimarySideSign * RuntimePileColumnOffset;
			BoardRelativeLocation.Y = OwnerRowSign * RuntimePileSharedRowOffset;
			break;
		case ETCGCardZoneType::ExtraDeck:
			BoardRelativeLocation.X = -PrimarySideSign * RuntimePileColumnOffset;
			BoardRelativeLocation.Y = OwnerRowSign * RuntimePileSharedRowOffset;
			break;
		case ETCGCardZoneType::Graveyard:
			BoardRelativeLocation.X = PrimarySideSign * RuntimePileColumnOffset;
			BoardRelativeLocation.Y = OwnerRowSign * InnerPileRowOffset;
			break;
		case ETCGCardZoneType::Banish:
			BoardRelativeLocation.X = -PrimarySideSign * RuntimePileColumnOffset;
			BoardRelativeLocation.Y = OwnerRowSign * InnerPileRowOffset;
			break;
		default:
			break;
		}
		Zone->SetActorLocation(GetActorTransform().TransformPosition(BoardRelativeLocation));
		const FVector2D RuntimeHalfExtent = ZoneId.ZoneType == ETCGCardZoneType::Deck
			|| ZoneId.ZoneType == ETCGCardZoneType::ExtraDeck
			? RuntimeDeckZoneHalfExtent
			: RuntimePileZoneHalfExtent;
		Zone->SetRuntimeFootprintHalfExtent(RuntimeHalfExtent);
	}
}

void ATCG_BoardLayoutActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ATCG_BoardLayoutActor, BoardId);
}

void ATCG_BoardLayoutActor::RefreshZoneRegistry()
{
	RegisteredZones.Reset();

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<ATCG_CardZoneActor> It(World); It; ++It)
	{
		ATCG_CardZoneActor* Zone = *It;
		if (Zone && Zone->GetZoneId().BoardId == BoardId)
		{
			RegisteredZones.Add(Zone);
		}
	}

	PruneOutOfRangeFieldZones();
}

void ATCG_BoardLayoutActor::PruneOutOfRangeFieldZones()
{
	TArray<TObjectPtr<ATCG_CardZoneActor>> SupportedZones;
	SupportedZones.Reserve(RegisteredZones.Num());

	bool bCanDestroyActors = HasAuthority();
#if WITH_EDITOR
	bCanDestroyActors = bCanDestroyActors || (GetWorld() && !GetWorld()->IsGameWorld());
#endif

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone)
		{
			continue;
		}

		const FTCGCardZoneId& ZoneId = Zone->GetZoneId();
		const bool bUnsupportedFieldZone = ZoneId.BoardId == BoardId
			&& ZoneId.ZoneType == ETCGCardZoneType::Field
			&& (ZoneId.PlayerIndex < 0
				|| ZoneId.PlayerIndex > 1
				|| ZoneId.ZoneIndex < 0
				|| ZoneId.ZoneIndex >= ATCG_GameState::FieldZoneCount);
		if (!bUnsupportedFieldZone)
		{
			SupportedZones.Add(Zone);
			continue;
		}

		// Clients can see level actors before the server's destruction replicates.
		// Disable them immediately so an obsolete zone can never intercept a click.
		Zone->SetTurnFieldPulseAlpha(0.0f);
		Zone->SetActorEnableCollision(false);
		Zone->SetActorHiddenInGame(true);
		if (bCanDestroyActors)
		{
#if WITH_EDITOR
			if (GetWorld() && !GetWorld()->IsGameWorld())
			{
				Zone->Modify();
			}
#endif
			Zone->Destroy();
		}
	}

	RegisteredZones = MoveTemp(SupportedZones);
}

void ATCG_BoardLayoutActor::CreateOrUpdateTwoPlayerReferencePreset()
{
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		UE_LOG(LogTemp, Warning, TEXT("CreateOrUpdateTwoPlayerReferencePreset must be run on a board actor placed in a level."));
		return;
	}

	Modify();
	RefreshZoneRegistry();
	RemoveLegacyPresetHandPreviewSlots();
	PresetFieldZoneCount = ATCG_GameState::FieldZoneCount;

	const FRotator ZoneRotation = FRotator::ZeroRotator;
	const int32 PlayerOneIndex = 0;
	const int32 PlayerTwoIndex = 1;
	const FVector PresetDeckExtent(
		RuntimeDeckZoneHalfExtent.X,
		RuntimeDeckZoneHalfExtent.Y,
		PresetZoneExtent.Z);
	const FVector PresetExtraDeckExtent = PresetDeckExtent;
	const FVector PresetPileExtent(
		RuntimePileZoneHalfExtent.X,
		RuntimePileZoneHalfExtent.Y,
		PresetZoneExtent.Z);
	const float PresetInnerPileRowOffset = FMath::Max(
		1.0f,
		PresetPileSharedRowOffset
			- PresetDeckExtent.Y
			- PresetPileExtent.Y
			- PresetPileVerticalGap);

	const int32 FieldZoneCount = ATCG_GameState::FieldZoneCount;
	for (int32 ZoneIndex = 0; ZoneIndex < FieldZoneCount; ++ZoneIndex)
	{
		const int32 ColumnIndex = ZoneIndex % ATCG_GameState::FieldZoneColumnCount;
		const int32 PlayerOneColumnIndex =
			ATCG_GameState::FieldZoneColumnCount - ColumnIndex - 1;
		const float PlayerOneX = GetCenteredSlotOffset(
			PlayerOneColumnIndex,
			ATCG_GameState::FieldZoneColumnCount,
			PresetSlotSpacing);
		const float PlayerTwoX = GetCenteredSlotOffset(
			ColumnIndex,
			ATCG_GameState::FieldZoneColumnCount,
			PresetSlotSpacing);
		const int32 DisplayZoneNumber = ZoneIndex + 1;

		CreateOrUpdatePresetZone(
			MakePresetZoneId(BoardId, PlayerTwoIndex, ETCGCardZoneType::Field, ZoneIndex, *FString::Printf(TEXT("P2_Field_%d"), DisplayZoneNumber)),
			FText::FromString(FString::Printf(TEXT("P2 Zone %d"), DisplayZoneNumber)),
			FTransform(ZoneRotation, FVector(PlayerTwoX, PresetFieldRowOffset, 0.0f)),
			PresetZoneExtent,
			PresetPlayerTwoColor);

		CreateOrUpdatePresetZone(
			MakePresetZoneId(BoardId, PlayerOneIndex, ETCGCardZoneType::Field, ZoneIndex, *FString::Printf(TEXT("P1_Field_%d"), DisplayZoneNumber)),
			FText::FromString(FString::Printf(TEXT("P1 Zone %d"), DisplayZoneNumber)),
			FTransform(ZoneRotation, FVector(PlayerOneX, -PresetFieldRowOffset, 0.0f)),
			PresetZoneExtent,
			PresetPlayerOneColor);
	}

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerTwoIndex, ETCGCardZoneType::Hand, 0, TEXT("P2_Hand")),
		FText::FromString(TEXT("P2 Hand")),
		FTransform(ZoneRotation, FVector(0.0f, PresetHandRowOffset, 0.0f)),
		PresetHandAreaExtent,
		PresetPlayerTwoColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerOneIndex, ETCGCardZoneType::Hand, 0, TEXT("P1_Hand")),
		FText::FromString(TEXT("P1 Hand")),
		FTransform(ZoneRotation, FVector(0.0f, -PresetHandRowOffset, 0.0f)),
		PresetHandAreaExtent,
		PresetPlayerOneColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerTwoIndex, ETCGCardZoneType::Deck, 0, TEXT("P2_Deck")),
		FText::FromString(TEXT("P2 Deck")),
		FTransform(ZoneRotation, FVector(PresetSidePileColumnOffset, PresetPileSharedRowOffset, 0.0f)),
		PresetDeckExtent,
		PresetPlayerTwoColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerTwoIndex, ETCGCardZoneType::ExtraDeck, 0, TEXT("P2_ExtraDeck")),
		FText::FromString(TEXT("P2 Extra Deck")),
		FTransform(ZoneRotation, FVector(-PresetSidePileColumnOffset, PresetPileSharedRowOffset, 0.0f)),
		PresetExtraDeckExtent,
		PresetPlayerTwoColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerTwoIndex, ETCGCardZoneType::Graveyard, 0, TEXT("P2_Graveyard")),
		FText::FromString(TEXT("P2 Graveyard")),
		FTransform(ZoneRotation, FVector(PresetSidePileColumnOffset, PresetInnerPileRowOffset, 0.0f)),
		PresetPileExtent,
		PresetPlayerTwoColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerOneIndex, ETCGCardZoneType::Banish, 0, TEXT("P1_Banish")),
		FText::FromString(TEXT("P1 Banish")),
		FTransform(ZoneRotation, FVector(PresetSidePileColumnOffset, -PresetInnerPileRowOffset, 0.0f)),
		PresetPileExtent,
		PresetPlayerOneColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerTwoIndex, ETCGCardZoneType::Banish, 0, TEXT("P2_Banish")),
		FText::FromString(TEXT("P2 Banish")),
		FTransform(ZoneRotation, FVector(-PresetSidePileColumnOffset, PresetInnerPileRowOffset, 0.0f)),
		PresetPileExtent,
		PresetPlayerTwoColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerOneIndex, ETCGCardZoneType::Graveyard, 0, TEXT("P1_Graveyard")),
		FText::FromString(TEXT("P1 Graveyard")),
		FTransform(ZoneRotation, FVector(-PresetSidePileColumnOffset, -PresetInnerPileRowOffset, 0.0f)),
		PresetPileExtent,
		PresetPlayerOneColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerOneIndex, ETCGCardZoneType::Deck, 0, TEXT("P1_Deck")),
		FText::FromString(TEXT("P1 Deck")),
		FTransform(ZoneRotation, FVector(-PresetSidePileColumnOffset, -PresetPileSharedRowOffset, 0.0f)),
		PresetDeckExtent,
		PresetPlayerOneColor);

	CreateOrUpdatePresetZone(
		MakePresetZoneId(BoardId, PlayerOneIndex, ETCGCardZoneType::ExtraDeck, 0, TEXT("P1_ExtraDeck")),
		FText::FromString(TEXT("P1 Extra Deck")),
		FTransform(ZoneRotation, FVector(PresetSidePileColumnOffset, -PresetPileSharedRowOffset, 0.0f)),
		PresetExtraDeckExtent,
		PresetPlayerOneColor);

	CaptureAllZonePlacements();
}

void ATCG_BoardLayoutActor::AssignThisAsAnchorForZones()
{
	RefreshZoneRegistry();

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (Zone)
		{
			Zone->SetPlacementAnchor(this);
		}
	}
}

void ATCG_BoardLayoutActor::CaptureAllZonePlacements()
{
	AssignThisAsAnchorForZones();

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (Zone)
		{
			Zone->CapturePlacementFromCurrentTransform();
		}
	}
}

void ATCG_BoardLayoutActor::RestoreAllZonePlacements()
{
	AssignThisAsAnchorForZones();

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (Zone)
		{
			Zone->RestorePlacementToSavedTransform();
		}
	}
}

TArray<ATCG_CardZoneActor*> ATCG_BoardLayoutActor::GetRegisteredZones() const
{
	TArray<ATCG_CardZoneActor*> Zones;
	Zones.Reserve(RegisteredZones.Num());

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (Zone)
		{
			Zones.Add(Zone);
		}
	}

	return Zones;
}

ATCG_CardZoneActor* ATCG_BoardLayoutActor::FindZone(const FTCGCardZoneId& ZoneId) const
{
	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (Zone && Zone->GetZoneId().Matches(ZoneId))
		{
			return Zone;
		}
	}

	return nullptr;
}

void ATCG_BoardLayoutActor::RemoveLegacyPresetHandPreviewSlots()
{
	TArray<TObjectPtr<ATCG_CardZoneActor>> ZonesToKeep;
	ZonesToKeep.Reserve(RegisteredZones.Num());

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone)
		{
			continue;
		}

		const FTCGCardZoneId& ZoneId = Zone->GetZoneId();
		const FString ZoneName = ZoneId.ZoneName.ToString();
		const bool bIsLegacyGeneratedHandSlot =
			ZoneId.BoardId == BoardId
			&& ZoneId.ZoneType == ETCGCardZoneType::Hand
			&& ZoneName.StartsWith(TEXT("P"))
			&& ZoneName.Contains(TEXT("_Hand_"));

		if (bIsLegacyGeneratedHandSlot)
		{
			Zone->Modify();
			Zone->Destroy();
			continue;
		}

		ZonesToKeep.Add(Zone);
	}

	RegisteredZones = ZonesToKeep;
}

void ATCG_BoardLayoutActor::RemoveDuplicateZonesForId(const FTCGCardZoneId& ZoneId, ATCG_CardZoneActor* ZoneToKeep)
{
	TArray<TObjectPtr<ATCG_CardZoneActor>> ZonesToKeep;
	ZonesToKeep.Reserve(RegisteredZones.Num());

	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone)
		{
			continue;
		}

		const FTCGCardZoneId& ExistingZoneId = Zone->GetZoneId();
		const bool bIsSamePresetZone =
			ExistingZoneId.BoardId == ZoneId.BoardId
			&& ExistingZoneId.PlayerIndex == ZoneId.PlayerIndex
			&& ExistingZoneId.ZoneType == ZoneId.ZoneType
			&& ExistingZoneId.ZoneIndex == ZoneId.ZoneIndex
			&& (ZoneId.ZoneType == ETCGCardZoneType::Field
				|| ExistingZoneId.ZoneName == ZoneId.ZoneName);

		if (bIsSamePresetZone && Zone != ZoneToKeep)
		{
			Zone->Modify();
			Zone->Destroy();
			continue;
		}

		ZonesToKeep.Add(Zone);
	}

	RegisteredZones = ZonesToKeep;
}

ATCG_CardZoneActor* ATCG_BoardLayoutActor::FindExactRegisteredZone(const FTCGCardZoneId& ZoneId) const
{
	for (ATCG_CardZoneActor* Zone : RegisteredZones)
	{
		if (!Zone)
		{
			continue;
		}

		const FTCGCardZoneId& ExistingZoneId = Zone->GetZoneId();
		if (ExistingZoneId.BoardId == ZoneId.BoardId
			&& ExistingZoneId.PlayerIndex == ZoneId.PlayerIndex
			&& ExistingZoneId.ZoneType == ZoneId.ZoneType
			&& ExistingZoneId.ZoneIndex == ZoneId.ZoneIndex
			&& (ZoneId.ZoneType == ETCGCardZoneType::Field
				|| ExistingZoneId.ZoneName == ZoneId.ZoneName))
		{
			return Zone;
		}
	}

	return nullptr;
}

ATCG_CardZoneActor* ATCG_BoardLayoutActor::CreateOrUpdatePresetZone(
	const FTCGCardZoneId& ZoneId,
	const FText& Label,
	const FTransform& AnchorRelativeTransform,
	const FVector& DebugExtent,
	const FColor& DebugColor)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	ATCG_CardZoneActor* Zone = FindExactRegisteredZone(ZoneId);
	if (!Zone)
	{
		const FString ActorName = FString::Printf(TEXT("%s_%s"), *BoardId.ToString(), *ZoneId.ZoneName.ToString());

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.Name = MakeUniqueObjectName(World, ATCG_CardZoneActor::StaticClass(), FName(*ActorName));
		// Presets are often re-run while iterating in the editor. Requested avoids an editor fatal if an older actor already owns the name.
		SpawnParameters.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
		SpawnParameters.Owner = this;
		SpawnParameters.OverrideLevel = GetLevel();
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		Zone = World->SpawnActor<ATCG_CardZoneActor>(
			ATCG_CardZoneActor::StaticClass(),
			AnchorRelativeTransform * GetActorTransform(),
			SpawnParameters);

		if (Zone)
		{
			Zone->SetFlags(RF_Transactional);
			RegisteredZones.AddUnique(Zone);
		}
	}

	if (!Zone)
	{
		return nullptr;
	}

	Zone->Modify();
	Zone->ConfigureZone(ZoneId, Label, DebugExtent, FRotator::ZeroRotator, DebugColor, bPresetShowDebugShapesInGame);
#if WITH_EDITOR
	Zone->SetActorLabel(Label.ToString());
#endif
	Zone->SetPlacementAnchor(this);
	Zone->SetActorRelativeTransform(AnchorRelativeTransform);
	Zone->CapturePlacementFromCurrentTransform();
	RemoveDuplicateZonesForId(ZoneId, Zone);

	return Zone;
}
