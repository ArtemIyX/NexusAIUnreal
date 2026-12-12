#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"
#include "NexusSpatialQueryKind.generated.h"

UENUM()
enum class ENexusSpatialQueryKind : uint8
{
	FindCover,
	FindFiringPosition,
};
