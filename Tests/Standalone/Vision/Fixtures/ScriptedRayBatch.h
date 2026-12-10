#pragma once

#include "Vision/VisionTypes.h"

namespace Nexus::Vision::Tests
{
struct FScriptedRayBatch
{
	FVisionSequence Ticket = 0;
	std::size_t Count = 0;
	std::size_t DelayPolls = 0;
	std::size_t CancelPolls = 0;
	bool bIsCancelling = false;
	bool bHasInvalidPoll = false;
};
}
