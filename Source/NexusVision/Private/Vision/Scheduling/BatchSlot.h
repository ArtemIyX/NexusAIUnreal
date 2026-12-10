#pragma once

#include "Vision/VisionTypes.h"
#include <cstddef>

namespace Nexus::Vision
{
struct FBatchSlot
{
	FVisionSequence Ticket = 0;
	FVisionTimeUs ExpiresUs = 0;
	std::size_t Count = 0;
	bool bIsCancelling = false;
};
}
