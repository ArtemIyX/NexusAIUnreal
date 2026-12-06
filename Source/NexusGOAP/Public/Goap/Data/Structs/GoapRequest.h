#pragma once

#include "Goap/Data/Structs/GoapCondition.h"
#include "Goap/Data/Structs/GoapLimits.h"
#include "Goap/GoapTypes.h"

#include <span>

namespace Nexus::GOAP
{
struct FGoapAction;

struct FGoapRequest
{
	FGoapFactMask AllowedFacts = 0;
	FGoapFactMask InitialState = 0;
	FGoapCondition Goal;
	// Keep definitions alive and immutable throughout Plan. IDs must strictly ascend.
	std::span<const FGoapAction> Actions;
	FGoapLimits Limits;
};
}
