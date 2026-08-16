#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "TCG_BoardCameraPawn.generated.h"

class UCameraComponent;
class USceneComponent;

UCLASS()
class TCGPROJECT_API ATCG_BoardCameraPawn : public APawn
{
	GENERATED_BODY()

public:
	ATCG_BoardCameraPawn();
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;

	UFUNCTION(BlueprintCallable, Category="TCG|Camera")
	void SetBoardCameraTransform(const FVector& NewLocation, const FRotator& NewRotation);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="TCG|Camera")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="TCG|Camera")
	TObjectPtr<UCameraComponent> CameraComponent = nullptr;

	/** Removes perspective distortion so the board reads like a purpose-built digital tabletop. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Camera")
	bool bUseOrthographicPresentation = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|Camera", meta=(ClampMin="100.0"))
	float PresentationOrthoWidth = 2300.0f;

private:
	void ApplyPresentationProjection();
};
