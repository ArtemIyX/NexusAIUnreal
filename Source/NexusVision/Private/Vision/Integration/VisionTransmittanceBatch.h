#pragma once

#include "Vision/VisionTypes.h"
#include <cstddef>

namespace Nexus::Vision
{
struct FVisionTransmittanceBatch
{
	FVisionSequence Ticket = 0;
	std::uint64_t Revision = 0;
	std::size_t Count = 0;
	std::size_t SolidCount = 0;
	std::size_t MediaCount = 0;
	bool bIsSolidPending = false;
	bool bIsMediaPending = false;
	bool bIsSolidCancelRequested = false;
	bool bIsMediaCancelRequested = false;
	bool bIsSolidCancelled = false;
	bool bHasClearSolid = false;
	bool bIsMediaSaturated = false;
	bool bIsCancelling = false;
};
}
