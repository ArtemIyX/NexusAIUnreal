#pragma once

#include "CoreMinimal.h"
#include "NexusUtilityGateMode.generated.h"

UENUM()
enum class ENexusUtilityGateMode : uint8
{
	Always = 0,
	All = 1,
	Any = 2,
};
