#include "Board/TCG_CardZoneActor.h"

#include "Board/TCG_BoardLayoutActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameState/TCG_GameState.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "PlayerController/TCG_PlayerController.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
FString ZoneTypeToString(const ETCGCardZoneType ZoneType)
{
	switch (ZoneType)
	{
	case ETCGCardZoneType::Deck:
		return TEXT("Deck");
	case ETCGCardZoneType::Hand:
		return TEXT("Hand");
	case ETCGCardZoneType::Graveyard:
		return TEXT("Graveyard");
	case ETCGCardZoneType::Banish:
		return TEXT("Banish");
	case ETCGCardZoneType::ExtraDeck:
		return TEXT("Extra");
	case ETCGCardZoneType::Field:
		return TEXT("Zone");
	case ETCGCardZoneType::Custom:
		return TEXT("Custom");
	default:
		return TEXT("Zone");
	}
}

bool IsNamedPileZone(const ETCGCardZoneType ZoneType)
{
	return ZoneType == ETCGCardZoneType::Deck
		|| ZoneType == ETCGCardZoneType::ExtraDeck
		|| ZoneType == ETCGCardZoneType::Graveyard
		|| ZoneType == ETCGCardZoneType::Banish;
}

FLinearColor GetZoneFrameColor(
	const FTCGCardZoneId& ZoneId,
	const bool bHighlighted,
	const float HighlightPulse = 1.0f)
{
	if (bHighlighted)
	{
		return FLinearColor::LerpUsingHSV(
			FLinearColor(0.91f, 0.56f, 0.11f, 1.0f),
			FLinearColor(1.0f, 0.88f, 0.34f, 1.0f),
			FMath::Clamp(HighlightPulse, 0.0f, 1.0f));
	}

	return FLinearColor(0.43f, 0.31f, 0.19f, 1.0f);
}

FLinearColor GetZoneFillColor(const FTCGCardZoneId& ZoneId)
{
	if (ZoneId.ZoneType == ETCGCardZoneType::Hand)
	{
		return ZoneId.PlayerIndex == 0
			? FLinearColor(0.90f, 0.87f, 0.81f, 1.0f)
			: FLinearColor(0.82f, 0.81f, 0.86f, 1.0f);
	}

	if (ZoneId.ZoneType == ETCGCardZoneType::Field)
	{
		return ZoneId.PlayerIndex == 0
			? FLinearColor(0.91f, 0.76f, 0.57f, 1.0f)
			: FLinearColor(0.85f, 0.70f, 0.53f, 1.0f);
	}

	return ZoneId.PlayerIndex == 0
		? FLinearColor(0.78f, 0.65f, 0.49f, 1.0f)
		: FLinearColor(0.74f, 0.61f, 0.47f, 1.0f);
}

FLinearColor GetZoneInsetColor(const bool bHighlighted, const float HighlightPulse)
{
	return bHighlighted
		? FLinearColor::LerpUsingHSV(
			FLinearColor(0.96f, 0.68f, 0.18f, 1.0f),
			FLinearColor(1.0f, 0.94f, 0.58f, 1.0f),
			FMath::Clamp(HighlightPulse, 0.0f, 1.0f))
		: FLinearColor(0.72f, 0.53f, 0.29f, 1.0f);
}

FLinearColor GetZoneMotifColor()
{
	return FLinearColor(0.55f, 0.40f, 0.24f, 1.0f);
}

void ConfigureZoneMesh(UStaticMeshComponent& Mesh)
{
	Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh.SetGenerateOverlapEvents(false);
	Mesh.SetCastShadow(false);
	Mesh.SetReceivesDecals(false);
	Mesh.SetAffectDistanceFieldLighting(false);
}
}

ATCG_CardZoneActor::ATCG_CardZoneActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(true);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	DebugBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("DebugBounds"));
	DebugBounds->SetupAttachment(SceneRoot);
	DebugBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	DebugBounds->SetCollisionObjectType(ECC_WorldDynamic);
	DebugBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	DebugBounds->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	DebugBounds->SetGenerateOverlapEvents(false);
	DebugBounds->SetHiddenInGame(!bShowDebugShapeInGame);
	DebugBounds->bDrawOnlyIfSelected = false;

	ZoneLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ZoneLabel"));
	ZoneLabel->SetupAttachment(SceneRoot);
	ZoneLabel->SetHorizontalAlignment(EHTA_Center);
	ZoneLabel->SetVerticalAlignment(EVRTA_TextCenter);
	ZoneLabel->SetWorldSize(24.0f);
	ZoneLabel->SetHiddenInGame(!bShowDebugShapeInGame || !bShowLabel);
	ZoneLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ZoneLabel->SetCastShadow(false);
	ZoneLabel->SetReceivesDecals(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FlatMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	ZoneFrame = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneFrame"));
	ZoneFrame->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneFrame);

	ZoneFill = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneFill"));
	ZoneFill->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneFill);

	ZoneInnerFrame = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneInnerFrame"));
	ZoneInnerFrame->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneInnerFrame);

	ZoneLabelPlate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneLabelPlate"));
	ZoneLabelPlate->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneLabelPlate);

	ZoneMotifVertical = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneMotifVertical"));
	ZoneMotifVertical->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneMotifVertical);

	ZoneMotifHorizontal = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneMotifHorizontal"));
	ZoneMotifHorizontal->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneMotifHorizontal);

	ZoneMotifDiagonalA = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneMotifDiagonalA"));
	ZoneMotifDiagonalA->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneMotifDiagonalA);

	ZoneMotifDiagonalB = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ZoneMotifDiagonalB"));
	ZoneMotifDiagonalB->SetupAttachment(SceneRoot);
	ConfigureZoneMesh(*ZoneMotifDiagonalB);

	if (CubeMesh.Succeeded())
	{
		ZoneFrame->SetStaticMesh(CubeMesh.Object);
		ZoneFill->SetStaticMesh(CubeMesh.Object);
		ZoneInnerFrame->SetStaticMesh(CubeMesh.Object);
		ZoneLabelPlate->SetStaticMesh(CubeMesh.Object);
		ZoneMotifVertical->SetStaticMesh(CubeMesh.Object);
		ZoneMotifHorizontal->SetStaticMesh(CubeMesh.Object);
		ZoneMotifDiagonalA->SetStaticMesh(CubeMesh.Object);
		ZoneMotifDiagonalB->SetStaticMesh(CubeMesh.Object);
	}
	if (FlatMaterial.Succeeded())
	{
		ZoneFrame->SetMaterial(0, FlatMaterial.Object);
		ZoneFill->SetMaterial(0, FlatMaterial.Object);
		ZoneInnerFrame->SetMaterial(0, FlatMaterial.Object);
		ZoneLabelPlate->SetMaterial(0, FlatMaterial.Object);
		ZoneMotifVertical->SetMaterial(0, FlatMaterial.Object);
		ZoneMotifHorizontal->SetMaterial(0, FlatMaterial.Object);
		ZoneMotifDiagonalA->SetMaterial(0, FlatMaterial.Object);
		ZoneMotifDiagonalB->SetMaterial(0, FlatMaterial.Object);
	}
}

void ATCG_CardZoneActor::BeginPlay()
{
	Super::BeginPlay();

	OnClicked.AddUniqueDynamic(this, &ATCG_CardZoneActor::HandleZoneClicked);
	RefreshPlacementHighlight();
	OrientLabelForLocalViewer();
}

void ATCG_CardZoneActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bPlacementHighlightActive)
	{
		PlacementHighlightPulseTime += DeltaSeconds;
		UpdatePresentationVisuals();
	}

	PlacementHighlightRefreshAccumulator += DeltaSeconds;
	if (PlacementHighlightRefreshAccumulator < PlacementHighlightRefreshInterval)
	{
		return;
	}

	PlacementHighlightRefreshAccumulator = 0.0f;
	RefreshPlacementHighlight();
	OrientLabelForLocalViewer();
}

void ATCG_CardZoneActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPlacementAnchorAttachment();
	UpdateVisuals();
}

void ATCG_CardZoneActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ATCG_CardZoneActor, ZoneId);
	DOREPLIFETIME(ATCG_CardZoneActor, CustomLabel);
	DOREPLIFETIME(ATCG_CardZoneActor, DebugBoxExtent);
}

void ATCG_CardZoneActor::OnRep_DebugBoxExtent()
{
	UpdateVisuals();
}

FName ATCG_CardZoneActor::GetGameplayZoneName() const
{
	if (ZoneId.ZoneType == ETCGCardZoneType::Field)
	{
		return ATCG_GameState::GetFieldZoneId(ZoneId.PlayerIndex, ZoneId.ZoneIndex);
	}

	return ZoneId.ZoneName;
}

FText ATCG_CardZoneActor::GetResolvedLabel() const
{
	if (!CustomLabel.IsEmpty())
	{
		return CustomLabel;
	}

	if (!ZoneId.ZoneName.IsNone())
	{
		return FText::FromName(ZoneId.ZoneName);
	}

	const FString ZoneText = ZoneTypeToString(ZoneId.ZoneType);
	if (ZoneId.ZoneType == ETCGCardZoneType::Field || ZoneId.ZoneType == ETCGCardZoneType::Custom)
	{
		return FText::FromString(FString::Printf(TEXT("%s %d"), *ZoneText, ZoneId.ZoneIndex + 1));
	}

	return FText::FromString(ZoneText);
}

void ATCG_CardZoneActor::ConfigureZone(
	const FTCGCardZoneId& NewZoneId,
	const FText& NewCustomLabel,
	const FVector& NewDebugBoxExtent,
	const FRotator& NewDebugVisualRotation,
	const FColor& NewDebugColor,
	const bool bNewShowDebugShapeInGame)
{
	ZoneId = NewZoneId;
	CustomLabel = NewCustomLabel;
	DebugBoxExtent = NewDebugBoxExtent;
	DebugVisualRotation = NewDebugVisualRotation;
	DebugColor = NewDebugColor;
	bShowDebugShapeInGame = bNewShowDebugShapeInGame;

	UpdateVisuals();
	RefreshPlacementHighlight();
}

void ATCG_CardZoneActor::SetPlacementAnchor(ATCG_BoardLayoutActor* NewPlacementAnchor)
{
	PlacementAnchor = NewPlacementAnchor;
	ApplyPlacementAnchorAttachment();
}

void ATCG_CardZoneActor::CapturePlacementFromCurrentTransform()
{
	ApplyPlacementAnchorAttachment();

	const FTransform AnchorTransform = PlacementAnchor
		? PlacementAnchor->GetActorTransform()
		: FTransform::Identity;

	SavedAnchorRelativeTransform = GetActorTransform().GetRelativeTransform(AnchorTransform);
}

void ATCG_CardZoneActor::RestorePlacementToSavedTransform()
{
	ApplyPlacementAnchorAttachment();

	if (PlacementAnchor)
	{
		SetActorRelativeTransform(SavedAnchorRelativeTransform);
		return;
	}

	const FTransform AnchorTransform = PlacementAnchor
		? PlacementAnchor->GetActorTransform()
		: FTransform::Identity;

	SetActorTransform(SavedAnchorRelativeTransform * AnchorTransform);
}

void ATCG_CardZoneActor::ApplyPlacementAnchorAttachment()
{
	if (PlacementAnchor)
	{
		if (GetAttachParentActor() != PlacementAnchor)
		{
			AttachToActor(PlacementAnchor, FAttachmentTransformRules::KeepWorldTransform);
		}

		return;
	}

	if (GetAttachParentActor())
	{
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
}

void ATCG_CardZoneActor::UpdateVisuals()
{
	DebugBounds->SetBoxExtent(DebugBoxExtent);
	DebugBounds->SetRelativeRotation(DebugVisualRotation);
	// The hand is rendered and interacted with entirely through UMG. Its legacy
	// world-space area is unused, so it must not intercept board clicks.
	DebugBounds->SetCollisionEnabled(
		ZoneId.ZoneType == ETCGCardZoneType::Hand
			? ECollisionEnabled::NoCollision
			: ECollisionEnabled::QueryOnly);
	DebugBounds->ShapeColor = bPlacementHighlightActive
		? (bEffectChoiceHighlightActive ? EffectChoiceHighlightColor : PlacementHighlightColor)
		: DebugColor;
	DebugBounds->SetHiddenInGame(bUsePresentationVisualsInGame || (!bShowDebugShapeInGame && !bPlacementHighlightActive));

	const FText PresentationLabel = ZoneId.ZoneType == ETCGCardZoneType::Field
		? FText::FromString(FString::Printf(TEXT("FIELD %d"), ZoneId.ZoneIndex + 1))
		: FText::FromString(ZoneTypeToString(ZoneId.ZoneType).ToUpper());
	ZoneLabel->SetText(bUsePresentationVisualsInGame ? PresentationLabel : GetResolvedLabel());
	const FLinearColor LabelLinearColor(0.22f, 0.23f, 0.17f, 1.0f);
	ZoneLabel->SetTextRenderColor(LabelLinearColor.ToFColorSRGB());
	const float LabelY = ZoneId.PlayerIndex == 0
		? -(DebugBoxExtent.Y - 22.0f)
		: DebugBoxExtent.Y - 22.0f;
	ZoneLabel->SetRelativeLocation(FVector(0.0, LabelY, DebugBoxExtent.Z + LabelHeightOffset + 4.0f));
	ZoneLabel->SetRelativeRotation(DebugVisualRotation + FRotator(90.0, 0.0, 0.0));
	ZoneLabel->SetRelativeScale3D(FVector(bUsePresentationVisualsInGame ? 0.68f : LabelScale));
	const bool bShowResolvedLabel = bShowLabel
		&& (bUsePresentationVisualsInGame
			? IsNamedPileZone(ZoneId.ZoneType)
			: ZoneId.ZoneType != ETCGCardZoneType::Hand);
	ZoneLabel->SetVisibility(bShowResolvedLabel);
	ZoneLabel->SetHiddenInGame((!bUsePresentationVisualsInGame && !bShowDebugShapeInGame && !bPlacementHighlightActive) || !bShowResolvedLabel);

	UpdatePresentationVisuals();
}

void ATCG_CardZoneActor::UpdatePresentationVisuals()
{
	if (!ZoneFrame || !ZoneFill || !ZoneInnerFrame || !ZoneLabelPlate
		|| !ZoneMotifVertical || !ZoneMotifHorizontal
		|| !ZoneMotifDiagonalA || !ZoneMotifDiagonalB)
	{
		return;
	}

	// Hands are represented by the UMG tray. Keeping the old 900x200 world footprint
	// would recreate the large empty rectangle that dominated the original board.
	const bool bShow = bUsePresentationVisualsInGame && ZoneId.ZoneType != ETCGCardZoneType::Hand;
	const TArray<UStaticMeshComponent*> SlotLayers = {
		ZoneFrame,
		ZoneInnerFrame,
		ZoneFill,
		ZoneMotifVertical,
		ZoneMotifHorizontal,
		ZoneMotifDiagonalA,
		ZoneMotifDiagonalB
	};
	for (UStaticMeshComponent* SlotLayer : SlotLayers)
	{
		SlotLayer->SetVisibility(bShow, true);
		SlotLayer->SetHiddenInGame(!bShow, true);
	}

	const bool bShowLabelPlate = bShow && IsNamedPileZone(ZoneId.ZoneType) && bShowLabel;
	ZoneLabelPlate->SetVisibility(bShowLabelPlate, true);
	ZoneLabelPlate->SetHiddenInGame(!bShowLabelPlate, true);

	const float EffectivePulseSpeed = PlacementGlowPulseSpeed
		* (bEffectChoiceHighlightActive ? EffectChoiceGlowPulseSpeedMultiplier : 1.0f);
	const float HighlightPulse = bPlacementHighlightActive
		? 0.5f + (0.5f * FMath::Sin(PlacementHighlightPulseTime * EffectivePulseSpeed))
		: 0.0f;
	const float PlacementExpansion = bPlacementHighlightActive
		? PlacementGlowExpansion * (0.35f + (0.65f * HighlightPulse))
		: 0.0f;
	const float TurnFieldExpansion = TurnFieldGlowExpansion * TurnFieldPulseAlpha;
	const float GlowExpansion = FMath::Max(PlacementExpansion, TurnFieldExpansion);
	const float BezelX = FMath::Max(2.0f, DebugBoxExtent.X - (PresentationBorderWidth * 0.55f));
	const float BezelY = FMath::Max(2.0f, DebugBoxExtent.Y - (PresentationBorderWidth * 0.55f));
	const float InnerX = FMath::Max(2.0f, DebugBoxExtent.X - (PresentationBorderWidth * 1.55f));
	const float InnerY = FMath::Max(2.0f, DebugBoxExtent.Y - (PresentationBorderWidth * 1.55f));
	ZoneFrame->SetRelativeLocation(FVector(0.0f, 0.0f, 0.8f));
	ZoneFrame->SetRelativeRotation(DebugVisualRotation);
	ZoneFrame->SetRelativeScale3D(FVector(
		((DebugBoxExtent.X + GlowExpansion) * 2.0f) / 100.0f,
		((DebugBoxExtent.Y + GlowExpansion) * 2.0f) / 100.0f,
		0.018f));

	ZoneInnerFrame->SetRelativeLocation(FVector(0.0f, 0.0f, 1.75f));
	ZoneInnerFrame->SetRelativeRotation(DebugVisualRotation);
	ZoneInnerFrame->SetRelativeScale3D(FVector(
		(BezelX * 2.0f) / 100.0f,
		(BezelY * 2.0f) / 100.0f,
		0.010f));

	ZoneFill->SetRelativeLocation(FVector(0.0f, 0.0f, 2.3f));
	ZoneFill->SetRelativeRotation(DebugVisualRotation);
	ZoneFill->SetRelativeScale3D(FVector(
		(InnerX * 2.0f) / 100.0f,
		(InnerY * 2.0f) / 100.0f,
		0.006f));

	const float MotifHalfLength = FMath::Min(InnerX, InnerY) * 0.24f;
	const TArray<UStaticMeshComponent*> MotifRays = {
		ZoneMotifVertical,
		ZoneMotifHorizontal,
		ZoneMotifDiagonalA,
		ZoneMotifDiagonalB
	};
	for (UStaticMeshComponent* MotifRay : MotifRays)
	{
		MotifRay->SetRelativeLocation(FVector(0.0f, 0.0f, 2.66f));
		MotifRay->SetRelativeScale3D(FVector((MotifHalfLength * 2.0f) / 100.0f, 0.025f, 0.002f));
	}
	ZoneMotifVertical->SetRelativeRotation(DebugVisualRotation + FRotator(0.0f, 90.0f, 0.0f));
	ZoneMotifHorizontal->SetRelativeRotation(DebugVisualRotation);
	ZoneMotifDiagonalA->SetRelativeRotation(DebugVisualRotation + FRotator(0.0f, 45.0f, 0.0f));
	ZoneMotifDiagonalB->SetRelativeRotation(DebugVisualRotation + FRotator(0.0f, -45.0f, 0.0f));

	const float DefaultLabelY = ZoneId.PlayerIndex == 0
		? -(DebugBoxExtent.Y - 22.0f)
		: DebugBoxExtent.Y - 22.0f;
	ZoneLabelPlate->SetRelativeLocation(FVector(0.0f, DefaultLabelY, 2.66f));
	ZoneLabelPlate->SetRelativeRotation(DebugVisualRotation);
	ZoneLabelPlate->SetRelativeScale3D(FVector(
		FMath::Max(0.6f, (DebugBoxExtent.X * 1.30f) / 100.0f),
		0.34f,
		0.002f));

	const FLinearColor DefaultFrameColor = GetZoneFrameColor(ZoneId, false);
	const FLinearColor TurnFrameColor = FLinearColor::LerpUsingHSV(
		DefaultFrameColor,
		FLinearColor(1.0f, 0.82f, 0.24f, 1.0f),
		TurnFieldPulseAlpha);
	ZoneFrame->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		bPlacementHighlightActive
			? (bEffectChoiceHighlightActive
				? FLinearColor::LerpUsingHSV(
					FLinearColor(0.08f, 0.46f, 0.67f, 1.0f),
					FLinearColor(0.36f, 0.91f, 1.0f, 1.0f),
					HighlightPulse)
				: GetZoneFrameColor(ZoneId, true, HighlightPulse))
			: TurnFrameColor);
	ZoneFill->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		GetZoneFillColor(ZoneId));
	const FLinearColor DefaultInsetColor = GetZoneInsetColor(false, 0.0f);
	const FLinearColor TurnInsetColor = FLinearColor::LerpUsingHSV(
		DefaultInsetColor,
		FLinearColor(1.0f, 0.91f, 0.48f, 1.0f),
		TurnFieldPulseAlpha);
	ZoneInnerFrame->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		bPlacementHighlightActive
			? (bEffectChoiceHighlightActive
				? FLinearColor::LerpUsingHSV(
					FLinearColor(0.22f, 0.67f, 0.82f, 1.0f),
					FLinearColor(0.70f, 0.97f, 1.0f, 1.0f),
					HighlightPulse)
				: GetZoneInsetColor(true, HighlightPulse))
			: TurnInsetColor);
	ZoneLabelPlate->SetColorParameterValueOnMaterials(
		TEXT("Color"),
		FLinearColor(0.73f, 0.61f, 0.47f, 1.0f));
	const FLinearColor MotifColor = GetZoneMotifColor();
	for (UStaticMeshComponent* MotifRay : MotifRays)
	{
		MotifRay->SetColorParameterValueOnMaterials(TEXT("Color"), MotifColor);
	}
}

void ATCG_CardZoneActor::OrientLabelForLocalViewer()
{
	if (!ZoneLabel || !GetWorld())
	{
		return;
	}

	const APlayerController* LocalController = GetWorld()->GetFirstPlayerController();
	const APlayerCameraManager* CameraManager = LocalController ? LocalController->PlayerCameraManager : nullptr;
	if (!CameraManager)
	{
		return;
	}

	const float ScreenTopSign = CameraManager->GetCameraRotation().Vector().Y >= 0.0f ? 1.0f : -1.0f;
	const float LabelY = ScreenTopSign * (DebugBoxExtent.Y - 22.0f);
	FVector LabelLocation = ZoneLabel->GetRelativeLocation();
	LabelLocation.Y = LabelY;
	ZoneLabel->SetRelativeLocation(LabelLocation);
	if (ZoneLabelPlate)
	{
		FVector PlateLocation = ZoneLabelPlate->GetRelativeLocation();
		PlateLocation.Y = LabelY;
		ZoneLabelPlate->SetRelativeLocation(PlateLocation);
	}

	ZoneLabel->SetWorldRotation(FRotator(90.0f, CameraManager->GetCameraRotation().Yaw, 0.0f));
}

void ATCG_CardZoneActor::RefreshPlacementHighlight()
{
	if (ZoneId.ZoneType != ETCGCardZoneType::Field || !GetWorld())
	{
		SetPlacementHighlightActive(false);
		return;
	}

	ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(GetWorld()->GetFirstPlayerController());
	if (!TCGPlayerController)
	{
		SetPlacementHighlightActive(false);
		return;
	}

	const bool bEffectChoice = TCGPlayerController->IsResolvingHighlightedZoneChoice();
	if (!TCGPlayerController->HasSelectedHandCard() && !bEffectChoice)
	{
		SetPlacementHighlightActive(false);
		return;
	}

	SetPlacementHighlightActive(
		TCGPlayerController->CanSelectedHandCardPlayToZone(GetGameplayZoneName()),
		bEffectChoice);
}

void ATCG_CardZoneActor::SetPlacementHighlightActive(
	const bool bActive,
	const bool bEffectChoice)
{
	const bool bNewEffectChoiceHighlight = bActive && bEffectChoice;
	if (bPlacementHighlightActive == bActive
		&& bEffectChoiceHighlightActive == bNewEffectChoiceHighlight)
	{
		return;
	}

	bPlacementHighlightActive = bActive;
	bEffectChoiceHighlightActive = bNewEffectChoiceHighlight;
	PlacementHighlightPulseTime = 0.0f;
	UpdateVisuals();
}

void ATCG_CardZoneActor::SetRuntimeFootprintHalfExtent(const FVector2D NewHalfExtent)
{
	DebugBoxExtent.X = FMath::Max(1.0, static_cast<double>(NewHalfExtent.X));
	DebugBoxExtent.Y = FMath::Max(1.0, static_cast<double>(NewHalfExtent.Y));
	UpdateVisuals();
}

void ATCG_CardZoneActor::SetTurnFieldPulseAlpha(const float PulseAlpha)
{
	const float ClampedAlpha = FMath::Clamp(PulseAlpha, 0.0f, 1.0f);
	if (FMath::IsNearlyEqual(TurnFieldPulseAlpha, ClampedAlpha, KINDA_SMALL_NUMBER))
	{
		return;
	}

	TurnFieldPulseAlpha = ClampedAlpha;
	UpdatePresentationVisuals();
}

void ATCG_CardZoneActor::HandleZoneClicked(AActor* TouchedActor, FKey ButtonPressed)
{
	if (ButtonPressed != EKeys::LeftMouseButton || !GetWorld())
	{
		return;
	}

	ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(GetWorld()->GetFirstPlayerController());
	if (!TCGPlayerController)
	{
		return;
	}

	if (ZoneId.ZoneType == ETCGCardZoneType::Field)
	{
		TCGPlayerController->HandleCardZoneActorClicked(GetGameplayZoneName());
	}
	else if (ZoneId.ZoneType == ETCGCardZoneType::Graveyard
		|| ZoneId.ZoneType == ETCGCardZoneType::Banish
		|| ZoneId.ZoneType == ETCGCardZoneType::ExtraDeck)
	{
		TCGPlayerController->HandleCardPileZoneClicked(ZoneId.PlayerIndex, ZoneId.ZoneType);
	}
}
