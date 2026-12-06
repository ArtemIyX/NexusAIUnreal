#pragma once

#include "Hfsm/HfsmLimits.h"

struct FHfsmCandidate
{
	std::size_t Next = 0;
	std::size_t End = 0;
	std::size_t SourceDepth = 0;
	FHfsmTransitionId Transition = FHfsmLimits::InvalidId;
	FHfsmStateId CompletingState = FHfsmLimits::InvalidId;
};
