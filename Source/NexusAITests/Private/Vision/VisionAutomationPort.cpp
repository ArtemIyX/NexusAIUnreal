#include "VisionAutomationPort.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <algorithm>

namespace Nexus::Vision::Tests
{
FVisionAutomationPort::FVisionAutomationPort(const std::size_t RayCapacity)
	: Results(RayCapacity)
{
}

EVisionSubmitStatus FVisionAutomationPort::Submit(
	const FVisionSequence NewTicket, const std::span<const FVisionRayRequest> Requests) noexcept
{
	if (Ticket != 0 || Requests.size() > Results.size())
	{
		return EVisionSubmitStatus::Backpressure;
	}
	Ticket = NewTicket;
	Count = Requests.size();
	bIsCancelled = false;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const FVisionRayRequest& Ray = Requests[Count - Index - 1];
		Results[Index] = {
			Ray.Sequence, Ray.Point == EVisionPoint::Head ? EVisionRayOutcome::Blocked : EVisionRayOutcome::Clear};
	}
	return EVisionSubmitStatus::Accepted;
}

FVisionPoll FVisionAutomationPort::Poll(
	const FVisionSequence Expected, const std::span<FVisionRayResult> Destination) noexcept
{
	if (Ticket != Expected || Expected == 0)
	{
		return {};
	}
	Ticket = 0;
	if (bIsCancelled || Destination.size() < Count)
	{
		return {EVisionPollStatus::Cancelled, 0};
	}
	std::copy_n(Results.begin(), Count, Destination.begin());
	return {EVisionPollStatus::Complete, Count};
}

void FVisionAutomationPort::RequestCancel(const FVisionSequence Expected) noexcept
{
	bIsCancelled |= Ticket == Expected;
}
}
#endif
