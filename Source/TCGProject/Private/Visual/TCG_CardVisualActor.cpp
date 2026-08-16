#include "Visual/TCG_CardVisualActor.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/StaticMesh.h"
#include "GameState/TCG_PresentationConstants.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "UI/TCGCardWidgetBase.h"

namespace
{
const FLinearColor CardInk(0.045f, 0.06f, 0.095f, 1.0f);
const FLinearColor CardPaper(0.96f, 0.93f, 0.86f, 1.0f);
const FLinearColor CardVisualEffectInk(0.88f, 0.90f, 0.92f, 1.0f);
const FName CardFaceScreenLayerName(TEXT("TCGCardFaces"));
const FName CardFacePresentationScreenLayerName(TEXT("TCGCardFacesPresentation"));
constexpr int32 CardFaceScreenLayerZOrder = -100;
constexpr int32 CardFacePresentationScreenLayerZOrder = 1;

FLinearColor GetWorldCardAccent(const FName Element)
{
	const FString ElementName = Element.ToString();
	if (ElementName.Equals(TEXT("Fire"), ESearchCase::IgnoreCase)) return FLinearColor(0.90f, 0.24f, 0.18f, 1.0f);
	if (ElementName.Equals(TEXT("Water"), ESearchCase::IgnoreCase)) return FLinearColor(0.08f, 0.54f, 0.72f, 1.0f);
	if (ElementName.Equals(TEXT("Wind"), ESearchCase::IgnoreCase)) return FLinearColor(0.16f, 0.66f, 0.49f, 1.0f);
	if (ElementName.Equals(TEXT("Earth"), ESearchCase::IgnoreCase)) return FLinearColor(0.67f, 0.43f, 0.16f, 1.0f);
	if (ElementName.Equals(TEXT("Light"), ESearchCase::IgnoreCase)) return FLinearColor(0.82f, 0.64f, 0.20f, 1.0f);
	if (ElementName.Equals(TEXT("Dark"), ESearchCase::IgnoreCase)) return FLinearColor(0.42f, 0.24f, 0.60f, 1.0f);
	return FLinearColor(0.26f, 0.46f, 0.58f, 1.0f);
}

FLinearColor GetWorldCardFrameColor(const FName Element)
{
	const FString ElementName = Element.ToString();
	if (ElementName.Equals(TEXT("Fire"), ESearchCase::IgnoreCase)) return FLinearColor(0.66f, 0.12f, 0.10f, 1.0f);
	if (ElementName.Equals(TEXT("Water"), ESearchCase::IgnoreCase)) return FLinearColor(0.06f, 0.31f, 0.56f, 1.0f);
	if (ElementName.Equals(TEXT("Wind"), ESearchCase::IgnoreCase)) return FLinearColor(0.08f, 0.39f, 0.23f, 1.0f);
	if (ElementName.Equals(TEXT("Earth"), ESearchCase::IgnoreCase)) return FLinearColor(0.43f, 0.25f, 0.10f, 1.0f);
	if (ElementName.Equals(TEXT("Light"), ESearchCase::IgnoreCase)) return FLinearColor(0.90f, 0.78f, 0.48f, 1.0f);
	if (ElementName.Equals(TEXT("Dark"), ESearchCase::IgnoreCase)) return CardInk;
	return CardInk;
}

void ConfigureFlatMesh(UStaticMeshComponent& Mesh)
{
	Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh.SetGenerateOverlapEvents(false);
	Mesh.SetCastShadow(false);
	Mesh.SetReceivesDecals(false);
	Mesh.SetAffectDistanceFieldLighting(false);
}

void ConfigureCardText(UTextRenderComponent& Text, const float WorldSize)
{
	Text.SetHorizontalAlignment(EHTA_Center);
	Text.SetVerticalAlignment(EVRTA_TextCenter);
	Text.SetWorldSize(WorldSize);
	Text.SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Text.SetCastShadow(false);
	Text.SetReceivesDecals(false);
	Text.SetRelativeRotation(FRotator(90.0f, 0.0f, 0.0f));
}

FString MakeWorldEffectPreview(const FTCGCardWidgetData& CardData)
{
	FString Preview = TEXT("NO PRINTED EFFECT");
	if (CardData.Effects.Num() > 0 && !CardData.Effects[0].EffectText.IsEmpty())
	{
		Preview = CardData.Effects[0].EffectText.ToString();
	}

	Preview.ReplaceInline(TEXT("\r"), TEXT(" "));
	Preview.ReplaceInline(TEXT("\n"), TEXT(" "));
	Preview = Preview.TrimStartAndEnd();

	constexpr int32 CharactersPerLine = 25;
	constexpr int32 MaxLines = 4;
	TArray<FString> Lines;
	while (!Preview.IsEmpty() && Lines.Num() < MaxLines)
	{
		if (Preview.Len() <= CharactersPerLine)
		{
			Lines.Add(Preview);
			Preview.Empty();
			break;
		}

		int32 BreakIndex = INDEX_NONE;
		for (int32 Index = CharactersPerLine; Index > 0; --Index)
		{
			if (FChar::IsWhitespace(Preview[Index]))
			{
				BreakIndex = Index;
				break;
			}
		}
		if (BreakIndex == INDEX_NONE)
		{
			BreakIndex = CharactersPerLine;
		}

		Lines.Add(Preview.Left(BreakIndex).TrimEnd());
		Preview = Preview.Mid(BreakIndex).TrimStart();
	}

	if (!Preview.IsEmpty() && Lines.Num() > 0)
	{
		FString& LastLine = Lines.Last();
		LastLine = LastLine.Left(FMath::Max(0, CharactersPerLine - 3)).TrimEnd() + TEXT("...");
	}

	return FString::Join(Lines, TEXT("\n"));
}
}

ATCG_CardVisualActor::ATCG_CardVisualActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FlatMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	CardBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CardBody"));
	CardBody->SetupAttachment(SceneRoot);
	ConfigureFlatMesh(*CardBody);
	CardBody->SetRelativeScale3D(CardBodyScale);

	CardFacePanel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CardFacePanel"));
	CardFacePanel->SetupAttachment(SceneRoot);
	ConfigureFlatMesh(*CardFacePanel);
	CardFacePanel->SetRelativeLocation(FVector(0.0f, 0.0f, 3.0f));
	CardFacePanel->SetRelativeScale3D(FVector(1.30f, 1.90f, 0.018f));

	CardHeaderBand = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CardHeaderBand"));
	CardHeaderBand->SetupAttachment(SceneRoot);
	ConfigureFlatMesh(*CardHeaderBand);
	CardHeaderBand->SetRelativeLocation(FVector(0.0f, 79.0f, 5.0f));
	CardHeaderBand->SetRelativeScale3D(FVector(1.24f, 0.25f, 0.012f));
	CardHeaderBand->SetVisibility(false);
	CardHeaderBand->SetHiddenInGame(true);

	CardAccentStrip = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CardAccentStrip"));
	CardAccentStrip->SetupAttachment(SceneRoot);
	ConfigureFlatMesh(*CardAccentStrip);
	CardAccentStrip->SetRelativeLocation(FVector(0.0f, 64.0f, 5.0f));
	CardAccentStrip->SetRelativeScale3D(FVector(1.24f, 0.035f, 0.012f));

	CardEffectPanel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CardEffectPanel"));
	CardEffectPanel->SetupAttachment(SceneRoot);
	ConfigureFlatMesh(*CardEffectPanel);
	CardEffectPanel->SetRelativeLocation(FVector(0.0f, -64.0f, 5.0f));
	CardEffectPanel->SetRelativeScale3D(FVector(1.22f, 0.58f, 0.012f));

	if (CubeMesh.Succeeded())
	{
		CardBody->SetStaticMesh(CubeMesh.Object);
		CardFacePanel->SetStaticMesh(CubeMesh.Object);
		CardHeaderBand->SetStaticMesh(CubeMesh.Object);
		CardAccentStrip->SetStaticMesh(CubeMesh.Object);
		CardEffectPanel->SetStaticMesh(CubeMesh.Object);
	}
	if (FlatMaterial.Succeeded())
	{
		CardBody->SetMaterial(0, FlatMaterial.Object);
		CardFacePanel->SetMaterial(0, FlatMaterial.Object);
		CardHeaderBand->SetMaterial(0, FlatMaterial.Object);
		CardAccentStrip->SetMaterial(0, FlatMaterial.Object);
		CardEffectPanel->SetMaterial(0, FlatMaterial.Object);
	}

	CardFace = CreateDefaultSubobject<UWidgetComponent>(TEXT("CardFace"));
	CardFace->SetupAttachment(SceneRoot);
	CardFace->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CardFace->SetGenerateOverlapEvents(false);
	CardFace->SetCastShadow(false);
	CardFace->SetReceivesDecals(false);
	CardFace->SetAffectDistanceFieldLighting(false);
	// A world-space widget is routed through scene exposure and ACES tonemapping,
	// which measurably darkens the same artwork used by the screen-space hand. The
	// face is therefore projected by Slate while CardBody remains in the world for
	// hit testing and all gameplay/presentation transforms.
	CardFace->SetWidgetSpace(EWidgetSpace::Screen);
	CardFace->SetInitialSharedLayerName(CardFaceScreenLayerName);
	CardFace->SetInitialLayerZOrder(CardFaceScreenLayerZOrder);
	CardFace->SetWidgetClass(UTCGCardWidgetBase::StaticClass());
	CardFace->SetBackgroundColor(FLinearColor::Transparent);
	CardFace->SetTintColorAndOpacity(FLinearColor::White);
	CardFace->SetOpacityFromTexture(1.0f);
	CardFace->SetDrawSize(ScreenFaceSizeAtFieldScale);
	CardFace->SetTwoSided(true);
	CardFace->SetRelativeLocation(CardFaceLocalLocation);
	CardFace->SetRelativeRotation(CardFaceLocalRotation);
	CardFace->SetRelativeScale3D(CardFaceLocalScale);

	CardNameText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("CardNameText"));
	CardNameText->SetupAttachment(SceneRoot);
	ConfigureCardText(*CardNameText, 8.0f);
	CardNameText->SetRelativeLocation(FVector(0.0f, 79.0f, 7.0f));
	CardNameText->SetTextRenderColor(CardInk.ToFColor(true));
	CardNameText->SetHorizSpacingAdjust(-1.5f);

	AttackLabelText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("AttackLabelText"));
	AttackLabelText->SetupAttachment(SceneRoot);
	ConfigureCardText(*AttackLabelText, 5.0f);
	AttackLabelText->SetRelativeLocation(FVector(-35.0f, -27.0f, 7.0f));
	AttackLabelText->SetTextRenderColor(FColor(40, 44, 52));
	AttackLabelText->SetText(NSLOCTEXT("TCGWorldCard", "AttackLabel", "ATK"));

	AttackText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("AttackText"));
	AttackText->SetupAttachment(SceneRoot);
	ConfigureCardText(*AttackText, 10.0f);
	AttackText->SetRelativeLocation(FVector(-18.0f, -27.0f, 7.0f));
	AttackText->SetTextRenderColor(FColor(25, 29, 37));

	DefenseLabelText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DefenseLabelText"));
	DefenseLabelText->SetupAttachment(SceneRoot);
	ConfigureCardText(*DefenseLabelText, 5.0f);
	DefenseLabelText->SetRelativeLocation(FVector(17.0f, -27.0f, 7.0f));
	DefenseLabelText->SetTextRenderColor(FColor(40, 44, 52));
	DefenseLabelText->SetText(NSLOCTEXT("TCGWorldCard", "DefenseLabel", "DEF"));

	DefenseText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DefenseText"));
	DefenseText->SetupAttachment(SceneRoot);
	ConfigureCardText(*DefenseText, 10.0f);
	DefenseText->SetRelativeLocation(FVector(36.0f, -27.0f, 7.0f));
	DefenseText->SetTextRenderColor(FColor(25, 29, 37));

	ElementText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ElementText"));
	ElementText->SetupAttachment(SceneRoot);
	ConfigureCardText(*ElementText, 10.0f);
	ElementText->SetRelativeLocation(FVector(0.0f, 55.0f, 7.0f));
	ElementText->SetTextRenderColor(FColor(35, 39, 48));

	EffectText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("EffectText"));
	EffectText->SetupAttachment(SceneRoot);
	ConfigureCardText(*EffectText, 7.0f);
	EffectText->SetHorizontalAlignment(EHTA_Left);
	EffectText->SetVerticalAlignment(EVRTA_TextTop);
	EffectText->SetRelativeLocation(FVector(-55.0f, -38.0f, 7.0f));
	EffectText->SetTextRenderColor(CardVisualEffectInk.ToFColor(true));
	EffectText->SetHorizSpacingAdjust(-0.5f);
}

void ATCG_CardVisualActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (CardBody)
	{
		CardBody->SetRelativeScale3D(CardBodyScale);
	}

	if (CardFace)
	{
		CardFace->SetWidgetSpace(EWidgetSpace::Screen);
		if (!CardFace->GetWidgetClass())
		{
			CardFace->SetWidgetClass(UTCGCardWidgetBase::StaticClass());
		}
		CardFace->SetBackgroundColor(FLinearColor::Transparent);
		CardFace->SetTintColorAndOpacity(FLinearColor::White);
		CardFace->SetOpacityFromTexture(1.0f);
		CardFace->SetRelativeLocation(CardFaceLocalLocation);
		CardFace->SetRelativeRotation(CardFaceLocalRotation);
		CardFace->SetRelativeScale3D(CardFaceLocalScale);
		RefreshScreenFaceSize();
		CardFace->InitWidget();
	}

	RefreshPresentationVisibility();
	ApplyCardDataToFaceWidget();
	ApplyCardDataStyle();
}

void ATCG_CardVisualActor::BeginPlay()
{
	Super::BeginPlay();
	SetActorTickEnabled(false);
	if (CardFace)
	{
		CardFace->InitWidget();
		RefreshScreenFaceSize();
	}
	RefreshPresentationVisibility();
	ApplyCardDataToFaceWidget();
	ApplyCardDataStyle();
}

void ATCG_CardVisualActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsPresentationAnimating())
	{
		RefreshChainPresentationScreenDepth();
		SetActorTickEnabled(bChainPresentationScreenDepthActive);
		return;
	}

	PresentationElapsedSeconds += FMath::Max(DeltaSeconds, 0.0f);
	float Timeline = FMath::Clamp(
		PresentationElapsedSeconds / FMath::Max(PresentationDurationSeconds, KINDA_SMALL_NUMBER),
		0.0f,
		1.0f);
	if (PresentationMode == EPresentationMode::Attack
		&& bHoldAttackAtImpact
		&& Timeline >= TCGPresentationTiming::BattleImpactNormalizedTime)
	{
		Timeline = TCGPresentationTiming::BattleImpactNormalizedTime;
		PresentationElapsedSeconds = PresentationDurationSeconds * Timeline;
	}

	if (PresentationMode == EPresentationMode::Attack)
	{
		const FVector StartLocation = PresentationStartTransform.GetLocation();
		const FRotator StartRotation = PresentationStartTransform.Rotator();
		constexpr float ClashLiftDistance = 34.0f;
		const FVector RaisedStartLocation = StartLocation + (FVector::UpVector * ClashLiftDistance);
		const FVector RaisedClashLocation = PresentationPeakLocation + (FVector::UpVector * (ClashLiftDistance * 0.72f));

		FVector NewLocation = StartLocation;
		FRotator NewRotation = StartRotation;
		float ScaleMultiplier = 1.0f;
		float ClashFocusAmount = 0.0f;

		// The attacker rises, turns toward the planted defender, rushes to the
		// defender-relative impact point, then settles after resolution.
		if (Timeline < 0.20f)
		{
			const float Blend = FMath::SmoothStep(0.0f, 1.0f, Timeline / 0.20f);
			NewLocation = FMath::Lerp(StartLocation, RaisedStartLocation, Blend);
			const float YawDelta = FMath::FindDeltaAngleDegrees(StartRotation.Yaw, PresentationFacingRotation.Yaw);
			NewRotation.Yaw += YawDelta * Blend;
			ScaleMultiplier = FMath::Lerp(1.0f, 1.045f, Blend);
			if (bPresentationEffectCue)
			{
				ClashFocusAmount = 0.35f * Blend;
			}
		}
		else if (Timeline < 0.48f)
		{
			const float Blend = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.20f) / 0.28f);
			NewLocation = FMath::Lerp(RaisedStartLocation, RaisedClashLocation, Blend);
			NewRotation = PresentationFacingRotation;
			ScaleMultiplier = FMath::Lerp(1.045f, 1.075f, Blend);
			ClashFocusAmount = FMath::Lerp(bPresentationEffectCue ? 0.35f : 0.0f, 0.58f, Blend);
		}
		else if (Timeline < 0.60f)
		{
			const float ImpactAlpha = (Timeline - 0.48f) / 0.12f;
			const float RecoilWave = FMath::Sin(ImpactAlpha * PI);
			NewLocation = RaisedClashLocation - (PresentationDirection * (8.0f * RecoilWave));
			NewRotation = PresentationFacingRotation;
			ScaleMultiplier = 1.075f + (0.055f * FMath::Sin((1.0f - ImpactAlpha) * HALF_PI));
			ClashFocusAmount = FMath::Lerp(1.0f, 0.46f, ImpactAlpha);
		}
		else if (Timeline < 0.86f)
		{
			const float Blend = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.60f) / 0.26f);
			NewLocation = FMath::Lerp(RaisedClashLocation, StartLocation, Blend);
			NewRotation = PresentationFacingRotation;
			ScaleMultiplier = FMath::Lerp(1.075f, 1.0f, Blend);
			ClashFocusAmount = FMath::Lerp(0.46f, 0.0f, Blend);
		}
		else
		{
			const float Blend = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.86f) / 0.14f);
			const float YawDelta = FMath::FindDeltaAngleDegrees(PresentationFacingRotation.Yaw, StartRotation.Yaw);
			NewRotation = PresentationFacingRotation;
			NewRotation.Yaw += YawDelta * Blend;
		}

		SetActorLocationAndRotation(NewLocation, NewRotation, false, nullptr, ETeleportType::TeleportPhysics);
		SetScreenFaceRotation(FMath::FindDeltaAngleDegrees(
			PresentationStartTransform.Rotator().Yaw,
			NewRotation.Yaw));

		SetActorScale3D(PresentationStartScale * ScaleMultiplier);
		SetEffectActivationFocusAmount(ClashFocusAmount);
		RefreshScreenFaceSize();
	}
	else if (PresentationMode == EPresentationMode::DefenderImpact)
	{
		float RecoilAmount = 0.0f;
		float ScaleMultiplier = 1.0f;

		if (Timeline >= 0.38f && Timeline < 0.52f)
		{
			const float Blend = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.38f) / 0.14f);
			RecoilAmount = 10.0f * Blend;
			ScaleMultiplier = FMath::Lerp(1.0f, 1.04f, Blend);
		}
		else if (Timeline >= 0.52f && Timeline < 0.62f)
		{
			RecoilAmount = 10.0f;
			ScaleMultiplier = 1.04f;
		}
		else if (Timeline >= 0.62f && Timeline < 0.85f)
		{
			const float Blend = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.62f) / 0.23f);
			RecoilAmount = FMath::Lerp(10.0f, 0.0f, Blend);
			ScaleMultiplier = FMath::Lerp(1.04f, 1.0f, Blend);
		}

		SetActorLocation(
			PresentationStartTransform.GetLocation() + (PresentationDirection * RecoilAmount),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
		SetActorRotation(PresentationStartTransform.Rotator(), ETeleportType::TeleportPhysics);
		SetActorScale3D(PresentationStartScale * ScaleMultiplier);
		SetScreenFaceRotation(0.0f);
		RefreshScreenFaceSize();
	}
	else if (PresentationMode == EPresentationMode::Death)
	{
		const float EffectiveShakeDuration = FMath::Min(
			TCGPresentationTiming::DeathShakeDurationSeconds,
			PresentationDurationSeconds);
		const float ShakeTimeline = FMath::Clamp(
			PresentationElapsedSeconds
				/ FMath::Max(EffectiveShakeDuration, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		const float OverlayAmount = FMath::SmoothStep(
			0.0f,
			1.0f,
			ShakeTimeline);
		const FVector StartLocation = PresentationStartTransform.GetLocation();
		const FVector LocalHorizontal = PresentationStartTransform.GetUnitAxis(EAxis::X);
		float ShakeOffset = 0.0f;
		float FaceShakeAngle = 0.0f;
		if (PresentationElapsedSeconds < EffectiveShakeDuration)
		{
			// One-and-a-half broad oscillations read as a warning impact without the
			// high-frequency buzzing of the old full-duration vibration.
			const float ShakeWave = FMath::Sin(ShakeTimeline * 3.0f * PI);
			const float ShakeEnvelope = FMath::Sin(ShakeTimeline * PI);
			ShakeOffset = ShakeWave * ShakeEnvelope * 7.0f;
			FaceShakeAngle = ShakeWave * ShakeEnvelope * 1.8f;
		}

		// The physical card is perfectly still after the first 0.1 seconds. Only the
		// presentation overlay remains visible until graveyard travel begins.
		SetActorLocation(
			StartLocation + (LocalHorizontal * ShakeOffset),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
		SetActorRotation(PresentationStartTransform.Rotator(), ETeleportType::TeleportPhysics);
		SetActorScale3D(PresentationStartScale);
		SetScreenFaceRotation(
			PresentationStartScreenFaceRotationDegrees + FaceShakeAngle);
		SetDeathPresentationAmount(OverlayAmount);
		RefreshScreenFaceSize();
	}
	else if (PresentationMode == EPresentationMode::PlacementSlam)
	{
		const FVector FinalLocation = PresentationStartTransform.GetLocation();
		const FVector DropAxis = PresentationStartTransform.GetUnitAxis(EAxis::Z);
		FVector NewLocation = FinalLocation;
		float ScaleMultiplier = 1.0f;
		float FaceAngle = 0.0f;
		float ImpactFocusAmount = 0.0f;

		// The first beat accelerates toward the table. A very small squash and
		// rebound sells the impact without delaying interaction for the player.
		if (Timeline < 0.68f)
		{
			const float DropAlpha = Timeline / 0.68f;
			const float AcceleratedAlpha = DropAlpha * DropAlpha * DropAlpha;
			NewLocation = FinalLocation + (DropAxis * FMath::Lerp(
				TCGPresentationMotion::PlacementSlamStartHeight,
				0.0f,
				AcceleratedAlpha));
			ScaleMultiplier = FMath::Lerp(
				TCGPresentationMotion::PlacementSlamPeakScale,
				0.965f,
				AcceleratedAlpha);
			FaceAngle = FMath::Lerp(
				TCGPresentationMotion::PlacementSlamStartFaceAngleDegrees,
				0.0f,
				AcceleratedAlpha);
		}
		else if (Timeline < 0.82f)
		{
			const float ImpactAlpha = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.68f) / 0.14f);
			// A restrained rebound and gold flash make the landing read as a
			// deliberate play without covering the surrounding zones.
			NewLocation = FinalLocation
				+ (DropAxis * (FMath::Sin(ImpactAlpha * PI) * 6.0f));
			ScaleMultiplier = FMath::Lerp(0.965f, 1.025f, ImpactAlpha);
			FaceAngle = FMath::Sin(ImpactAlpha * PI) * 1.5f;
			ImpactFocusAmount = FMath::Sin(ImpactAlpha * PI) * 0.78f;
		}
		else
		{
			const float SettleAlpha = FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.82f) / 0.18f);
			ScaleMultiplier = FMath::Lerp(1.025f, 1.0f, SettleAlpha);
			ImpactFocusAmount = FMath::Lerp(0.32f, 0.0f, SettleAlpha);
		}

		SetActorLocation(NewLocation, false, nullptr, ETeleportType::TeleportPhysics);
		SetActorRotation(PresentationStartTransform.Rotator(), ETeleportType::TeleportPhysics);
		SetActorScale3D(PresentationStartScale * ScaleMultiplier);
		SetScreenFaceRotation(FaceAngle);
		SetEffectActivationFocusAmount(ImpactFocusAmount);
		RefreshScreenFaceSize();
	}
	else if (PresentationMode == EPresentationMode::EffectActivation)
	{
		float FocusAmount = 1.0f;
		if (Timeline < 0.42f)
		{
			FocusAmount = FMath::SmoothStep(0.0f, 1.0f, Timeline / 0.42f);
		}
		else if (Timeline > 0.58f)
		{
			FocusAmount = 1.0f - FMath::SmoothStep(0.0f, 1.0f, (Timeline - 0.58f) / 0.42f);
		}

		SetActorLocation(
			PresentationStartTransform.GetLocation()
				+ (FVector::UpVector * PresentationEffectLiftDistance * FocusAmount),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
		SetActorRotation(PresentationStartTransform.Rotator(), ETeleportType::TeleportPhysics);
		SetActorScale3D(PresentationStartScale * FMath::Lerp(
			1.0f,
			PresentationEffectPeakScaleMultiplier,
			FocusAmount));
		SetScreenFaceRotation(0.0f);
		SetEffectActivationFocusAmount(FocusAmount);
		RefreshScreenFaceSize();
	}

	RefreshChainPresentationScreenDepth();

	if (Timeline >= 1.0f)
	{
		FinishPresentation();
	}
}

void ATCG_CardVisualActor::PlayAttackPresentation(
	const FVector TargetWorldLocation,
	const float DurationSeconds,
	const bool bEffectCue)
{
	BeginPresentation(EPresentationMode::Attack, DurationSeconds);
	SetPresentationScreenLayer(true);
	bHoldAttackAtImpact = true;
	bPresentationEffectCue = bEffectCue;

	FVector ToTarget = TargetWorldLocation - PresentationStartTransform.GetLocation();
	ToTarget.Z = 0.0f;
	const float TargetDistance = ToTarget.Size();
	PresentationDirection = ToTarget.GetSafeNormal();
	if (PresentationDirection.IsNearlyZero())
	{
		PresentationDirection = PresentationStartTransform.GetUnitAxis(EAxis::Y);
		PresentationDirection.Z = 0.0f;
		PresentationDirection.Normalize();
	}

	PresentationFacingRotation = PresentationStartTransform.Rotator();
	PresentationFacingRotation.Yaw = PresentationDirection.Rotation().Yaw - 90.0f;
	// The defender remains planted. Stop at one fixed defender-relative gap so
	// attacks from distant columns land just as close as attacks from aligned zones.
	const float AttackTravelDistance = FMath::Max(
		0.0f,
		TargetDistance - TCGPresentationTiming::BattleAttackImpactStopDistance);
	PresentationPeakLocation = PresentationStartTransform.GetLocation()
		+ (PresentationDirection * AttackTravelDistance);
	SetVisualLayerPriority(950);
}

void ATCG_CardVisualActor::ReleaseAttackImpactPresentation()
{
	if (PresentationMode == EPresentationMode::Attack)
	{
		bHoldAttackAtImpact = false;
		SetActorTickEnabled(true);
	}
}

void ATCG_CardVisualActor::PlayDefenderImpactPresentation(
	const FVector AttackerWorldLocation,
	const float DurationSeconds)
{
	BeginPresentation(EPresentationMode::DefenderImpact, DurationSeconds);

	PresentationDirection = PresentationStartTransform.GetLocation() - AttackerWorldLocation;
	PresentationDirection.Z = 0.0f;
	PresentationDirection = PresentationDirection.GetSafeNormal();
	if (PresentationDirection.IsNearlyZero())
	{
		PresentationDirection = -PresentationStartTransform.GetUnitAxis(EAxis::Y);
		PresentationDirection.Z = 0.0f;
		PresentationDirection.Normalize();
	}
}

void ATCG_CardVisualActor::PlayDeathPresentation(const float DurationSeconds)
{
	BeginPresentation(EPresentationMode::Death, DurationSeconds);
	SetPresentationScreenLayer(true);
	SetVisualLayerPriority(1000);
	SetDeathPresentationAmount(0.0f);
}

void ATCG_CardVisualActor::PlayDeathPresentationFromCurrentTransform(
	const float DurationSeconds)
{
	const FTransform ImpactTransform = GetActorTransform();
	const FVector ImpactScale = GetActorScale3D();
	const float ImpactScreenFaceRotationDegrees = CurrentScreenFaceRotationDegrees;
	if (IsPresentationAnimating())
	{
		FinishPresentation(false, false);
	}
	SetActorTransform(ImpactTransform, false, nullptr, ETeleportType::TeleportPhysics);
	SetActorScale3D(ImpactScale);
	SetScreenFaceRotation(ImpactScreenFaceRotationDegrees);
	PlayDeathPresentation(DurationSeconds);
}

void ATCG_CardVisualActor::PlayPlacementSlamPresentation(const float DurationSeconds)
{
	BeginPresentation(EPresentationMode::PlacementSlam, DurationSeconds);

	// Apply the first frame immediately so a newly replicated card never flashes
	// at its resting transform before the drop begins.
	SetActorLocation(
		PresentationStartTransform.GetLocation()
			+ (PresentationStartTransform.GetUnitAxis(EAxis::Z)
				* TCGPresentationMotion::PlacementSlamStartHeight),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);
	SetActorScale3D(
		PresentationStartScale * TCGPresentationMotion::PlacementSlamPeakScale);
	SetScreenFaceRotation(
		TCGPresentationMotion::PlacementSlamStartFaceAngleDegrees);
	RefreshScreenFaceSize();
}

void ATCG_CardVisualActor::PlayEffectActivationPresentation(
	const float DurationSeconds,
	const float LiftDistance,
	const float PeakScaleMultiplier)
{
	FQueuedEffectActivationPresentation Request;
	Request.DurationSeconds = FMath::Max(DurationSeconds, 0.05f);
	Request.LiftDistance = FMath::Max(LiftDistance, 0.0f);
	Request.PeakScaleMultiplier = FMath::Max(PeakScaleMultiplier, 1.0f);

	if (IsPresentationAnimating())
	{
		QueuedEffectActivationPresentations.Add(Request);
		return;
	}

	StartEffectActivationPresentation(Request);
}

void ATCG_CardVisualActor::PlayEffectTargetConfirmationPresentation(
	const float DurationSeconds,
	const ETCGEffectTargetConfirmationTone Tone)
{
	if (!CardFace)
	{
		return;
	}
	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}
	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(
		CardFace->GetUserWidgetObject()))
	{
		CardWidget->PlayEffectTargetConfirmationPresentation(DurationSeconds, Tone);
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::PlayDeathmarkStatusImpactPresentation()
{
	if (!CardFace)
	{
		return;
	}
	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}
	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->PlayDeathmarkStatusImpactPresentation();
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::PlayBurnStatusImpactPresentation(const int32 Damage)
{
	if (!CardFace)
	{
		return;
	}
	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}
	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->PlayBurnStatusImpactPresentation(Damage);
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::PlayDefenseStatChangePresentation(
	const int32 NewDefense,
	const bool bIncreased)
{
	CardData.Defense = FMath::Max(0, NewDefense);
	if (!CardFace)
	{
		return;
	}
	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}
	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->PlayDefenseStatChangePresentation(CardData.Defense, bIncreased);
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::SetChainLinkPresentation(
	const int32 ChainSerial,
	const int32 ChainIndex,
	const bool bIsLatestChainLink)
{
	FTCGChainLinkBadgePresentation Presentation;
	Presentation.ChainSerial = ChainSerial;
	Presentation.ChainIndex = ChainIndex;
	Presentation.bIsLatestChainLink = bIsLatestChainLink;
	TArray<FTCGChainLinkBadgePresentation> Presentations;
	Presentations.Add(Presentation);
	SetChainLinkPresentations(Presentations);
}

void ATCG_CardVisualActor::SetChainLinkPresentations(
	const TArray<FTCGChainLinkBadgePresentation>& Presentations)
{
	if (!CardFace)
	{
		return;
	}
	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}
	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->SetChainLinkPresentations(Presentations);
		CardFace->RequestRenderUpdate();
	}
	// A badge routed to the visible top card is already unobstructed. Do not apply
	// the camera-depth escape used by genuinely buried faces; on a perspective board
	// that unnecessary displacement can make an overlaid Unit appear to slide aside.
	bChainPresentationScreenDepthActive =
		!Presentations.IsEmpty() && !CardData.bIsTopCard;
	RefreshChainPresentationScreenDepth();
	if (bChainPresentationScreenDepthActive)
	{
		SetActorTickEnabled(true);
	}
}

void ATCG_CardVisualActor::ClearChainLinkPresentation()
{
	if (!CardFace)
	{
		return;
	}
	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->ClearChainLinkPresentation();
		CardFace->RequestRenderUpdate();
	}
	bChainPresentationScreenDepthActive = false;
	RefreshChainPresentationScreenDepth();
	if (!IsPresentationAnimating())
	{
		SetActorTickEnabled(false);
	}
}

void ATCG_CardVisualActor::StartEffectActivationPresentation(
	const FQueuedEffectActivationPresentation& Request)
{
	BeginPresentation(EPresentationMode::EffectActivation, Request.DurationSeconds);
	PresentationEffectLiftDistance = Request.LiftDistance;
	PresentationEffectPeakScaleMultiplier = Request.PeakScaleMultiplier;
	SetVisualLayerPriority(1000);
	SetEffectActivationFocusAmount(0.0f);
}

void ATCG_CardVisualActor::SetEffectActivationFocusAmount(const float NormalizedAmount)
{
	if (!CardFace)
	{
		return;
	}

	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}

	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		// The actor owns world lift/scale. Its screen-space face only supplies the
		// matching gold halo, avoiding a doubled 25% scale.
		CardWidget->SetEffectActivationPresentationAmount(NormalizedAmount, false);
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::SetDeathPresentationAmount(const float NormalizedAmount)
{
	if (!CardFace)
	{
		return;
	}

	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}

	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(
		CardFace->GetUserWidgetObject()))
	{
		CardWidget->SetDeathPresentationAmount(NormalizedAmount);
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::CancelPresentation()
{
	QueuedEffectActivationPresentations.Reset();
	if (!IsPresentationAnimating())
	{
		SetEffectActivationFocusAmount(0.0f);
		SetDeathPresentationAmount(0.0f);
		return;
	}

	FinishPresentation(false, true);
}

bool ATCG_CardVisualActor::IsPresentationAnimating() const
{
	return PresentationMode != EPresentationMode::None;
}

float ATCG_CardVisualActor::GetRemainingPresentationDurationSeconds() const
{
	float RemainingSeconds = IsPresentationAnimating()
		? FMath::Max(0.0f, PresentationDurationSeconds - PresentationElapsedSeconds)
		: 0.0f;

	for (const FQueuedEffectActivationPresentation& Request : QueuedEffectActivationPresentations)
	{
		RemainingSeconds += FMath::Max(Request.DurationSeconds, 0.05f);
	}

	return RemainingSeconds;
}

void ATCG_CardVisualActor::BeginPresentation(const EPresentationMode InMode, const float DurationSeconds)
{
	if (IsPresentationAnimating())
	{
		// Preserve any already queued effect beats while an explicitly requested
		// gameplay motion replaces the current presentation.
		FinishPresentation(false, false);
	}

	PresentationMode = InMode;
	PresentationStartTransform = GetActorTransform();
	PresentationStartScale = GetActorScale3D();
	PresentationStartScreenFaceRotationDegrees = CurrentScreenFaceRotationDegrees;
	PresentationDirection = FVector::ZeroVector;
	PresentationPeakLocation = PresentationStartTransform.GetLocation();
	PresentationFacingRotation = PresentationStartTransform.Rotator();
	PresentationElapsedSeconds = 0.0f;
	PresentationDurationSeconds = FMath::Max(DurationSeconds, 0.05f);
	bPresentationEffectCue = false;
	PresentationStartVisualLayerPriority = CurrentVisualLayerPriority;

	SetInspectionCollisionEnabled(false);
	SetActorTickEnabled(true);
}

void ATCG_CardVisualActor::FinishPresentation(
	const bool bStartPendingEffectActivation,
	const bool bBroadcastQueueIdle)
{
	const bool bFinishingDeathPresentation =
		PresentationMode == EPresentationMode::Death;
	const float FinishedScreenFaceRotationDegrees =
		bFinishingDeathPresentation
			? PresentationStartScreenFaceRotationDegrees
			: 0.0f;
	SetActorTransform(PresentationStartTransform, false, nullptr, ETeleportType::TeleportPhysics);
	SetActorScale3D(PresentationStartScale);
	SetScreenFaceRotation(FinishedScreenFaceRotationDegrees);
	SetEffectActivationFocusAmount(0.0f);
	SetDeathPresentationAmount(0.0f);
	SetVisualLayerPriority(PresentationStartVisualLayerPriority);
	RefreshScreenFaceSize();
	PresentationMode = EPresentationMode::None;
	PresentationElapsedSeconds = 0.0f;
	bPresentationEffectCue = false;
	bHoldAttackAtImpact = false;
	SetActorTickEnabled(bChainPresentationScreenDepthActive);
	SetPlacedVisualState();
	SetPresentationScreenLayer(false);
	if (bFinishingDeathPresentation)
	{
		// The reliable Board -> Graveyard travel cue takes ownership next. Keep the
		// fractured card at its impact angle until that proxy hides the world actor.
		SetScreenFaceRotation(FinishedScreenFaceRotationDegrees);
	}
	RefreshChainPresentationScreenDepth();

	if (bStartPendingEffectActivation && !QueuedEffectActivationPresentations.IsEmpty())
	{
		const FQueuedEffectActivationPresentation NextRequest = QueuedEffectActivationPresentations[0];
		QueuedEffectActivationPresentations.RemoveAt(0);
		StartEffectActivationPresentation(NextRequest);
		return;
	}

	if (bBroadcastQueueIdle && QueuedEffectActivationPresentations.IsEmpty())
	{
		PresentationQueueIdleEvent.Broadcast(this);
	}
}

void ATCG_CardVisualActor::SetCardData(const FTCGCardWidgetData& InCardData)
{
	CardData = InCardData;
	ApplyCardDataToFaceWidget();
	ApplyCardDataStyle();
}

void ATCG_CardVisualActor::SetPreviewVisualState(const bool bCanDropHere)
{
	SetInspectionCollisionEnabled(false);
	RefreshScreenFaceSize();
	ApplyTint(bCanDropHere ? ValidDropTint : InvalidDropTint);
}

void ATCG_CardVisualActor::SetPlacedVisualState()
{
	SetInspectionCollisionEnabled(!IsPresentationAnimating());
	RefreshScreenFaceSize();
	SetScreenFaceRotation(0.0f);
	ApplyCardDataStyle();
}

void ATCG_CardVisualActor::SetVisualLayerPriority(const int32 Priority)
{
	CurrentVisualLayerPriority = Priority;
	if (CardFace)
	{
		CardFace->SetTranslucentSortPriority(Priority);
	}
}

void ATCG_CardVisualActor::SetPresentationScreenLayer(
	const bool bUsePresentationLayer)
{
	if (!CardFace || bUsingPresentationScreenLayer == bUsePresentationLayer)
	{
		return;
	}

	bUsingPresentationScreenLayer = bUsePresentationLayer;
	UUserWidget* ExistingFaceWidget = CardFace->GetUserWidgetObject();
	if (ExistingFaceWidget)
	{
		// SetWidget(nullptr) removes the face from its current shared Slate layer.
		// Reusing the same widget preserves all card/status presentation state.
		CardFace->SetWidget(nullptr);
	}

	CardFace->SetInitialSharedLayerName(
		bUsePresentationLayer
			? CardFacePresentationScreenLayerName
			: CardFaceScreenLayerName);
	CardFace->SetInitialLayerZOrder(
		bUsePresentationLayer
			? CardFacePresentationScreenLayerZOrder
			: CardFaceScreenLayerZOrder);

	if (ExistingFaceWidget)
	{
		CardFace->SetWidget(ExistingFaceWidget);
	}
}

void ATCG_CardVisualActor::SetInspectionCollisionEnabled(const bool bEnabled)
{
	if (!CardBody)
	{
		return;
	}

	CardBody->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	CardBody->SetCollisionResponseToAllChannels(ECR_Ignore);
	CardBody->SetCollisionResponseToChannel(ECC_Visibility, bEnabled ? ECR_Block : ECR_Ignore);
}

void ATCG_CardVisualActor::ApplyCardDataToFaceWidget()
{
	if (!CardFace)
	{
		return;
	}

	if (!CardFace->GetUserWidgetObject())
	{
		CardFace->InitWidget();
	}

	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		// Clear both UWidget multipliers as well as the component multiplier. A widget
		// can otherwise remain washed out even after the component tint is restored.
		CardWidget->SetIsEnabled(true);
		CardWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
		CardWidget->SetColorAndOpacity(FLinearColor::White);
		CardWidget->SetRenderOpacity(1.0f);
		CardWidget->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		CardWidget->SetCardData(CardData);
		CardFace->RequestRenderUpdate();
	}
}

void ATCG_CardVisualActor::ApplyTint(const FLinearColor& Tint)
{
	if (CardBody)
	{
		CardBody->SetColorParameterValueOnMaterials(TEXT("Color"), Tint);
	}

	if (CardFace && CardFace->GetWidgetClass())
	{
		// Keep the artwork readable while giving the drag card a clear valid/invalid cue.
		const FLinearColor FaceTint = FMath::Lerp(FLinearColor::White, Tint, 0.28f);
		CardFace->SetTintColorAndOpacity(FaceTint);
		if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
		{
			// Component material tinting does not apply in screen space.
			CardWidget->SetColorAndOpacity(FaceTint);
		}
	}
}

void ATCG_CardVisualActor::ApplyCardDataStyle()
{
	const FLinearColor Accent = GetWorldCardAccent(CardData.Element);
	const FLinearColor FrameColor = GetWorldCardFrameColor(CardData.Element);
	if (CardBody)
	{
		CardBody->SetColorParameterValueOnMaterials(TEXT("Color"), FrameColor);
	}
	ResetPlacedFaceColorState();
	if (CardFacePanel)
	{
		CardFacePanel->SetColorParameterValueOnMaterials(TEXT("Color"), FLinearColor::LerpUsingHSV(Accent, CardPaper, 0.80f));
	}
	if (CardHeaderBand)
	{
		CardHeaderBand->SetVisibility(false);
		CardHeaderBand->SetHiddenInGame(true);
	}
	if (CardAccentStrip)
	{
		CardAccentStrip->SetColorParameterValueOnMaterials(TEXT("Color"), Accent);
	}
	if (CardEffectPanel)
	{
		// A quiet charcoal/face blend reads like translucent smoked glass without
		// requiring a dedicated translucent material or introducing a second border.
		const FLinearColor FaceTint = FLinearColor::LerpUsingHSV(Accent, CardPaper, 0.80f);
		CardEffectPanel->SetColorParameterValueOnMaterials(
			TEXT("Color"),
			FLinearColor::LerpUsingHSV(CardInk, FaceTint, 0.30f));
	}
	if (CardNameText)
	{
		FString DisplayName = CardData.CardName.IsEmpty() ? FString() : CardData.CardName.ToString();
		if (DisplayName.Len() > 24)
		{
			DisplayName = DisplayName.Left(21) + TEXT("...");
		}
		CardNameText->SetText(FText::FromString(DisplayName));
		CardNameText->SetTextRenderColor(CardInk.ToFColor(true));
	}
	if (AttackText)
	{
		AttackText->SetText(FText::AsNumber(CardData.Attack));
	}
	if (DefenseText)
	{
		DefenseText->SetText(FText::AsNumber(CardData.Defense));
	}
	if (ElementText)
	{
		ElementText->SetText(CardData.Element.IsNone() ? FText::GetEmpty() : FText::FromName(CardData.Element));
		ElementText->SetTextRenderColor(Accent.ToFColor(true));
	}
	if (EffectText)
	{
		EffectText->SetText(FText::FromString(MakeWorldEffectPreview(CardData)));
	}
}

void ATCG_CardVisualActor::ResetPlacedFaceColorState()
{
	if (!CardFace)
	{
		return;
	}

	CardFace->SetWidgetSpace(EWidgetSpace::Screen);
	CardFace->SetBackgroundColor(FLinearColor::Transparent);
	CardFace->SetTintColorAndOpacity(FLinearColor::White);
	CardFace->SetOpacityFromTexture(1.0f);

	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->SetIsEnabled(true);
		CardWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
		CardWidget->SetColorAndOpacity(FLinearColor::White);
		CardWidget->SetRenderOpacity(1.0f);
	}

	CardFace->RequestRenderUpdate();
}

void ATCG_CardVisualActor::RefreshScreenFaceSize()
{
	if (!CardFace)
	{
		return;
	}

	const FVector ActorScale = GetActorScale3D().GetAbs();
	const float UniformActorScale = FMath::Max3(ActorScale.X, ActorScale.Y, ActorScale.Z);
	const float SizeRatio = UniformActorScale / FMath::Max(ScreenFaceReferenceActorScale, 0.01f);
	CardFace->SetDrawSize(FVector2D(
		FMath::Max(1.0f, ScreenFaceSizeAtFieldScale.X * SizeRatio),
		FMath::Max(1.0f, ScreenFaceSizeAtFieldScale.Y * SizeRatio)));
}

void ATCG_CardVisualActor::RefreshChainPresentationScreenDepth()
{
	if (!CardFace)
	{
		return;
	}

	if (!bChainPresentationScreenDepthActive || ChainPresentationScreenDepthBoost <= 0.0f)
	{
		CardFace->SetRelativeLocation(CardFaceLocalLocation);
		return;
	}

	const APlayerController* ViewingController = Cast<APlayerController>(GetOwner());
	if (!ViewingController)
	{
		ViewingController = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	}
	if (!ViewingController)
	{
		CardFace->SetRelativeLocation(CardFaceLocalLocation);
		return;
	}

	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	ViewingController->GetPlayerViewPoint(CameraLocation, CameraRotation);
	const FVector BaseFaceWorldLocation = GetActorTransform().TransformPosition(CardFaceLocalLocation);
	const FVector TowardCamera = (CameraLocation - BaseFaceWorldLocation).GetSafeNormal();
	CardFace->SetWorldLocation(
		BaseFaceWorldLocation + (TowardCamera * ChainPresentationScreenDepthBoost));
}

void ATCG_CardVisualActor::SetScreenFaceRotation(const float AngleDegrees)
{
	CurrentScreenFaceRotationDegrees = AngleDegrees;
	if (!CardFace)
	{
		return;
	}

	if (UTCGCardWidgetBase* CardWidget = Cast<UTCGCardWidgetBase>(CardFace->GetUserWidgetObject()))
	{
		CardWidget->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		CardWidget->SetRenderTransformAngle(AngleDegrees);
	}
}

void ATCG_CardVisualActor::RefreshPresentationVisibility()
{
	const bool bUseWidgetPresentation = CardFace && CardFace->GetWidgetClass() != nullptr;

	if (CardFace)
	{
		CardFace->SetVisibility(bUseWidgetPresentation, true);
		CardFace->SetHiddenInGame(!bUseWidgetPresentation, true);
	}

	// CardBody remains the visibility-channel trace target even while it is not rendered.
	if (CardBody)
	{
		CardBody->SetVisibility(!bUseWidgetPresentation, false);
		CardBody->SetHiddenInGame(bUseWidgetPresentation, false);
	}

	auto SetLegacyVisualVisible = [bUseWidgetPresentation](UPrimitiveComponent* Component)
	{
		if (!Component)
		{
			return;
		}

		Component->SetVisibility(!bUseWidgetPresentation, false);
		Component->SetHiddenInGame(bUseWidgetPresentation, false);
	};

	SetLegacyVisualVisible(CardFacePanel);
	SetLegacyVisualVisible(CardAccentStrip);
	SetLegacyVisualVisible(CardEffectPanel);
	SetLegacyVisualVisible(CardNameText);
	SetLegacyVisualVisible(AttackLabelText);
	SetLegacyVisualVisible(AttackText);
	SetLegacyVisualVisible(DefenseLabelText);
	SetLegacyVisualVisible(DefenseText);
	SetLegacyVisualVisible(ElementText);
	SetLegacyVisualVisible(EffectText);

	// The obsolete opaque name band stays hidden in both presentation paths.
	if (CardHeaderBand)
	{
		CardHeaderBand->SetVisibility(false, false);
		CardHeaderBand->SetHiddenInGame(true, false);
	}
}
