#pragma once

#include "CoreMinimal.h"
#include "NexusUtilityTargetBinding.generated.h"

UENUM()
enum class ENexusUtilityTargetBinding : uint8
{
	None = 0,
	SanitizedTarget = 1,
};
