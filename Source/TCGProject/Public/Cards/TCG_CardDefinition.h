#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Cards/TCG_CardTypes.h"
#include "TCG_CardDefinition.generated.h"

class UTexture2D;

/**
 * Static card data.
 *
 * This is the card template.
 * Runtime match data belongs in FTCGCardInstance, not here.
 */
UCLASS(BlueprintType)
class TCGPROJECT_API UTCG_CardDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// Stable ID used by decks, save data, and match instances.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	FName CardDefinitionId = NAME_None;

	// Name shown to the player.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	FText DisplayName;

	// Full-art image displayed by card widgets and the board-card visual.
	// A soft reference keeps card art out of memory until a visible card requests it.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card", meta = (DisplayThumbnail = "true"))
	TSoftObjectPtr<UTexture2D> CardArt;

	// Card element: Fire, Wind, Earth, Water, Light, or Dark.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	ETCGCardElement Element = ETCGCardElement::Fire;

	// Broad rules-facing category. Existing cards default to Unit.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	ETCGCardKind CardKind = ETCGCardKind::Unit;

	// Reusable deck-building/rules metadata (for example: Zombie).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	TArray<FName> Traits;

	// Base ATK printed on the card. Essence grants no inherent ATK; final ATK is
	// BaseAttack plus the currently applicable effect modifiers.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	int32 BaseAttack = 0;

	// Base DEF printed on the card. A value of 0 keeps existing card assets
	// backward-compatible by using max(1, BaseAttack) as their base DEF.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card", meta = (ClampMin = "0", UIMin = "0"))
	int32 BaseDefense = 0;

	// Printed placement Cost. A card may start a Unit in an empty field zone or
	// become the active card over a same-element card of any lower printed Cost.
	// In the latter case, the active card underneath contributes its Cost toward
	// the Aether payment.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card", meta = (ClampMin = "0", UIMin = "0"))
	int32 Cost = 0;

	// Text shown on the card.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Card")
	FText Description;

	// Reusable trigger-and-step effect definitions authored per card.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Effects")
	TArray<FTCGCardEffectRef> Effects;
};
