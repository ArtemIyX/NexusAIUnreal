#pragma once

#include "CoreMinimal.h"
#include "NexusUtilitySelectionMode.generated.h"

UENUM()
enum class ENexusUtilitySelectionMode : uint8
{
	Best = 0,
	WeightedTopN = 1,
};
