#pragma once

#include "CoreMinimal.h"
#include "Components/RichTextBlockDecorator.h"
#include "TCGEffectBadgeDecorator.generated.h"

/**
 * Inline pill used by printed card rules. The rich-text tags remain presentation
 * only; authoritative card rules continue to live in FTCGCardEffectRef::RulesText.
 */
UCLASS()
class TCGPROJECT_API UTCGEffectBadgeDecorator : public URichTextBlockDecorator
{
	GENERATED_BODY()

public:
	virtual TSharedPtr<ITextDecorator> CreateDecorator(URichTextBlock* InOwner) override;
};
