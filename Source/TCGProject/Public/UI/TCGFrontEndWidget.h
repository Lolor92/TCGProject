#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TCGFrontEndWidget.generated.h"

class UButton;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTCGFrontEndActionSignature);

/**
 * Controller-agnostic opening screen for the local TCG front end.
 *
 * The owning controller decides how Play starts a match and how the deck builder
 * is presented. This widget only owns presentation and broadcasts intent.
 */
UCLASS(Blueprintable)
class TCGPROJECT_API UTCGFrontEndWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Updates the short saved-deck/validation message shown above the actions. */
	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Front End")
	void SetSavedDeckStatus(FText InStatusMessage);

	/** Enables Play only when the controller has a complete, usable saved deck. */
	UFUNCTION(BlueprintCallable, Category = "TCG|UI|Front End")
	void SetPlayEnabled(bool bInPlayEnabled);

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Front End")
	bool IsPlayEnabled() const { return bPlayEnabled; }

	UFUNCTION(BlueprintPure, Category = "TCG|UI|Front End")
	FText GetSavedDeckStatus() const { return SavedDeckStatus; }

	UPROPERTY(BlueprintAssignable, Category = "TCG|UI|Front End")
	FTCGFrontEndActionSignature OnPlayRequested;

	UPROPERTY(BlueprintAssignable, Category = "TCG|UI|Front End")
	FTCGFrontEndActionSignature OnDeckBuilderRequested;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UButton> NativePlayButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeDeckBuilderButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeStatusText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativePlayHintText = nullptr;

	UPROPERTY(EditAnywhere, Category = "TCG|UI|Front End")
	FText SavedDeckStatus;

	UPROPERTY(EditAnywhere, Category = "TCG|UI|Front End")
	bool bPlayEnabled = false;

	bool bUsingNativeLayout = false;

	void RefreshPresentation();

	UFUNCTION()
	void HandlePlayClicked();

	UFUNCTION()
	void HandleDeckBuilderClicked();
};
