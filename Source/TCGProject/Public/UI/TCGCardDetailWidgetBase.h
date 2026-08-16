#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/TCGUIDataTypes.h"
#include "TCGCardDetailWidgetBase.generated.h"

class UPanelWidget;
class UBorder;
class UImage;
class UTextBlock;
class UVerticalBox;
class UTCGCardWidgetBase;

UCLASS(Blueprintable)
class TCGPROJECT_API UTCGCardDetailWidgetBase : public UUserWidget
{
GENERATED_BODY()

public:
UFUNCTION(BlueprintCallable, Category="TCG|UI|Card Detail")
void SetCardData(const FTCGCardWidgetData& InCardData);

UFUNCTION(BlueprintCallable, Category="TCG|UI|Card Detail")
void ClearCardData();

UFUNCTION(BlueprintPure, Category="TCG|UI|Card Detail")
bool HasCardData() const { return bHasCardData; }

UFUNCTION(BlueprintPure, Category="TCG|UI|Card Detail")
const FTCGCardWidgetData& GetCardData() const { return CardData; }

protected:
virtual TSharedRef<SWidget> RebuildWidget() override;
virtual void NativeConstruct() override;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Card Detail")
FTCGCardWidgetData CardData;

UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TCG|UI|Card Detail")
bool bHasCardData = false;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> CardName_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> Attack_Text = nullptr;

/** Optional separate DEF text. Existing detail Blueprints use Attack_Text as a combined stat line. */
UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> Defense_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> Cost_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> Element_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> Zone_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UTextBlock> MaterialCount_Text = nullptr;

UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional), Category="TCG|UI|Card Detail")
TObjectPtr<UPanelWidget> EffectText_VerticalBox = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeFrame_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeArt_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UImage> NativeArtwork_Image = nullptr;

/** Read-only, enlarged copy of the same complete face used by hand and field cards. */
UPROPERTY(Transient)
TObjectPtr<UTCGCardWidgetBase> NativePreviewCard_Widget = nullptr;

UPROPERTY(Transient)
TObjectPtr<UBorder> NativeEffectPanel_Border = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeArtMonogram_Text = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeEmptyHint_Text = nullptr;

/** Active field statuses are displayed separately from the card's printed effects. */
UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeRuntimeStatus_Text = nullptr;

/** Native, hoverable status rows. Blueprint layouts continue to use NativeRuntimeStatus_Text. */
UPROPERTY(Transient)
TObjectPtr<UVerticalBox> NativeRuntimeStatus_Box = nullptr;

UPROPERTY(Transient)
TObjectPtr<UTextBlock> NativeRuntimeStatusLabel_Text = nullptr;

bool bUsingNativeLayout = false;

void RefreshCardDataText();
void RefreshNativeDetailStyle();

UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Card Detail")
void BP_OnCardDataChanged();

UFUNCTION(BlueprintImplementableEvent, Category="TCG|UI|Card Detail")
void BP_OnCardDataCleared();
};
