#pragma once

#include "CoreMinimal.h"
#include "NexusUtilityGateComparison.generated.h"

UENUM()
enum class ENexusUtilityGateComparison : uint8
{
	Equal = 0,
	NotEqual = 1,
	Less = 2,
	LessEqual = 3,
	Greater = 4,
	GreaterEqual = 5,
};
