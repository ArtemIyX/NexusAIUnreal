#pragma once

#include "CoreMinimal.h"
#include "NexusUtilityFactSource.generated.h"

UENUM()
enum class ENexusUtilityFactSource : uint8
{
	OwnBody = 0,
	SanitizedTarget = 1,
	Personality = 2,
};
