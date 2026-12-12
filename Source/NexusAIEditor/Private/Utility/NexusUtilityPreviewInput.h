#pragma once

#include "Utility/NexusUtilityDecisionFixture.h"
#include "NexusUtilityPreviewInput.generated.h"

UCLASS(Transient)
class UNexusUtilityPreviewInput : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Preview")
	FNexusUtilityDecisionFixture Input;
};
