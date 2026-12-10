#pragma once

#include "Vision/VisionRayPort.h"

#include <vector>

namespace Nexus::Vision::Tests
{
class FVisionAutomationPort final : public IVisionRayPort
{
public:
	explicit FVisionAutomationPort(std::size_t RayCapacity);
	[[nodiscard]] EVisionSubmitStatus Submit(
		FVisionSequence NewTicket, std::span<const FVisionRayRequest> Requests) noexcept override;
	[[nodiscard]] FVisionPoll Poll(FVisionSequence Expected, std::span<FVisionRayResult> Destination) noexcept override;
	void RequestCancel(FVisionSequence Expected) noexcept override;

private:
	std::vector<FVisionRayResult> Results;
	FVisionSequence Ticket = 0;
	std::size_t Count = 0;
	bool bIsCancelled = false;
};
}
