#pragma once

#include "Goap/GoapCondition.h"
#include "Goap/GoapLimits.h"
#include "Goap/GoapTypes.h"

#include <span>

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
