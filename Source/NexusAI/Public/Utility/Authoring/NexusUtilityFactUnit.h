#pragma once

#include "CoreMinimal.h"
#include "NexusUtilityFactUnit.generated.h"

UENUM()
enum class ENexusUtilityFactUnit : uint8
{
	Unitless = 0,
	Fraction = 1,
	Count = 2,
	Seconds = 3,
	Metres = 4,
};
