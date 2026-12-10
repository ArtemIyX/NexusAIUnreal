#pragma once

#include "Vision/Data/Structs/VisionPoll.h"
#include "Vision/Data/Structs/VisionRayRequest.h"
#include "Vision/Data/Structs/VisionRayResult.h"
#include "Vision/Data/Enums/VisionSubmitStatus.h"
#include <span>

namespace Nexus::Vision
{
class IVisionRayPort
{
public:
	virtual ~IVisionRayPort() = default;

	// Copy accepted requests before returning. Pending operations own no caller memory.
	// Segment endpoints and tolerance are in metres. Only masked occluders strictly before To minus
	// the tolerance block a ray. Filter observer and target owners. Starting inside another solid
	// blocks immediately. Non-finite or degenerate segments fail.
	// Bind a port to one core at a time. Ticket IDs are unique among its outstanding submissions.
	[[nodiscard]] virtual EVisionSubmitStatus Submit(
		FVisionSequence Ticket, std::span<const FVisionRayRequest> Requests) noexcept = 0;
	// Copy at most Results.size() entries. Complete and Cancelled are terminal acknowledgements.
	// A terminal result releases the adapter's ticket before returning.
	[[nodiscard]] virtual FVisionPoll Poll(FVisionSequence Ticket, std::span<FVisionRayResult> Results) noexcept = 0;
	// An idempotent request. The core retains its slot until Poll acknowledges the ticket.
	virtual void RequestCancel(FVisionSequence Ticket) noexcept = 0;
};
}
