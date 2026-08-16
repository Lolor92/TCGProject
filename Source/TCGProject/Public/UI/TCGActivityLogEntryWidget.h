#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGActivityLogEntryWidget.generated.h"

class UBorder;
class UButton;
class UHorizontalBox;
class UImage;
class USizeBox;
class UTextBlock;
class UVerticalBox;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FTCGActivityLogEntryClickedSignature,
	int32,
	EntryId);

/** One compact, clickable row in the right-side match activity history. */
UCLASS()
class TCGPROJECT_API UTCGActivityLogEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="TCG|UI|Activity Log")
	void SetEntryData(const FTCGActivityLogEntryData& InEntryData);

	UFUNCTION(BlueprintCallable, Category="TCG|UI|Activity Log")
	void SetEntryActive(bool bInActive);

	UFUNCTION(BlueprintPure, Category="TCG|UI|Activity Log")
	const FTCGActivityLogEntryData& GetEntryData() const { return EntryData; }

	UPROPERTY(BlueprintAssignable, Category="TCG|UI|Activity Log")
	FTCGActivityLogEntryClickedSignature OnEntryClicked;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> NativeRoot_SizeBox = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UButton> NativeRoot_Button = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeOuter_Border = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeInner_Border = nullptr;

	/** Slim event-kind rail that makes the history read as one continuous timeline. */
	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeAccent_Border = nullptr;

	/** Dedicated compact phase/turn separator. */
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> NativePhase_Container = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativePhaseTitle_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativePhaseTurn_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativePhaseDetail_Text = nullptr;

	/** Standard event row used for plays, effects, draws, battles, and results. */
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> NativeEvent_Container = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> NativeThumbnail_Container = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeThumbnail_Frame = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UImage> NativeThumbnail_Image = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeThumbnailFallback_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeEyebrow_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeTitle_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeAction_Text = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NativeDetail_Text = nullptr;

	/** Optional compact strip of public cards/card backs, primarily for draws. */
	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> NativeCardStrip = nullptr;

	UFUNCTION()
	void HandleRootClicked();

private:
	void RefreshEntryPresentation();
	void RefreshCardStrip();

	UPROPERTY(Transient)
	FTCGActivityLogEntryData EntryData;

	float ActivePulseSeconds = 0.0f;
};
