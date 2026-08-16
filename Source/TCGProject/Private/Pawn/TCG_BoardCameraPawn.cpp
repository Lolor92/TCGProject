#include "Pawn/TCG_BoardCameraPawn.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"

ATCG_BoardCameraPawn::ATCG_BoardCameraPawn()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("BoardCamera"));
	CameraComponent->SetupAttachment(SceneRoot);
	CameraComponent->bUsePawnControlRotation = false;
	ApplyPresentationProjection();
}

void ATCG_BoardCameraPawn::BeginPlay()
{
	Super::BeginPlay();
	ApplyPresentationProjection();
}

void ATCG_BoardCameraPawn::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPresentationProjection();
}

void ATCG_BoardCameraPawn::SetBoardCameraTransform(const FVector& NewLocation, const FRotator& NewRotation)
{
	SetActorLocationAndRotation(NewLocation, NewRotation);
}

void ATCG_BoardCameraPawn::ApplyPresentationProjection()
{
	if (!CameraComponent)
	{
		return;
	}

	CameraComponent->SetProjectionMode(bUseOrthographicPresentation
		? ECameraProjectionMode::Orthographic
		: ECameraProjectionMode::Perspective);
	CameraComponent->SetOrthoWidth(PresentationOrthoWidth);
	CameraComponent->SetAutoCalculateOrthoPlanes(true);
	CameraComponent->SetConstraintAspectRatio(false);
}
