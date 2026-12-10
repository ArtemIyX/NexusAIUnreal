#pragma once

#include "Vision/Data/Enums/VisionRayOutcome.h"

#include <cstddef>

namespace Nexus::Vision::Tests
{
struct FScriptedRayRule
{
	std::size_t DelayPolls = 0;
	std::size_t CancelPolls = 0;
	EVisionRayOutcome Outcome = EVisionRayOutcome::Clear;
	bool bUsesScene = false;
	bool bIsReversed = false;
	bool bOmitsTail = false;
	bool bDuplicatesFirst = false;
	bool bHasInvalidPoll = false;
};
}
