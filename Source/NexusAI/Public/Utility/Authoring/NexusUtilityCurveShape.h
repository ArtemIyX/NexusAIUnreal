#pragma once

#include "CoreMinimal.h"
#include "NexusUtilityCurveShape.generated.h"

UENUM()
enum class ENexusUtilityCurveShape : uint8
{
	Linear = 0,
	Inverse = 1,
	Custom = 2,
};
