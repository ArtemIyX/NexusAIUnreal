#pragma once

#include "Htn/Data/Structs/HtnCompound.h"
#include "Htn/Data/Structs/HtnMethod.h"
#include "Htn/Data/Structs/HtnPrimitive.h"
#include "Htn/Data/Structs/HtnTaskRef.h"
#include "Htn/HtnTypes.h"
#include <span>

namespace Nexus::HTN
{
struct FHtnDomainDefinition
{
	FHtnFactMask AllowedFacts = 0;
	std::span<const FHtnPrimitive> Primitives;
	std::span<const FHtnCompound> Compounds;
	std::span<const FHtnMethod> Methods;
	std::span<const FHtnTaskRef> Subtasks;
};
}
