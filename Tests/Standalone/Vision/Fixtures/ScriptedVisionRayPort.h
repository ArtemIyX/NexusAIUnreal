#pragma once

#include "ScriptedRayBatch.h"
#include "ScriptedRayRule.h"
#include "VisionBox.h"
#include "Vision/VisionRayPort.h"

#include <vector>

namespace Nexus::Vision::Tests
{
class FScriptedVisionRayPort final : public IVisionRayPort
{
public:
	[[nodiscard]] bool Prepare(std::size_t Tickets, std::size_t RaysPerBatch);
	void SetRule(const FScriptedRayRule& Rule) noexcept { CurrentRule = Rule; }
	void SetScene(std::span<const FVisionBox> Boxes) noexcept { Scene = Boxes; }
	void SetSubmitStatus(EVisionSubmitStatus Status) noexcept { SubmitStatus = Status; }

	[[nodiscard]] EVisionSubmitStatus Submit(
		FVisionSequence Ticket, std::span<const FVisionRayRequest> Requests) noexcept override;
	[[nodiscard]] FVisionPoll Poll(FVisionSequence Ticket, std::span<FVisionRayResult> Results) noexcept override;
	void RequestCancel(FVisionSequence Ticket) noexcept override;

	[[nodiscard]] std::span<const FVisionRayRequest> GetLastRequests() const noexcept;
	[[nodiscard]] std::size_t GetCancelCalls() const noexcept { return CancelCalls; }

private:
	[[nodiscard]] std::size_t Find(FVisionSequence Ticket) const noexcept;
	void Script(std::size_t Index, std::span<const FVisionRayRequest> Requests) noexcept;

	FScriptedRayRule CurrentRule{};
	std::span<const FVisionBox> Scene{};
	EVisionSubmitStatus SubmitStatus = EVisionSubmitStatus::Accepted;
	std::vector<FScriptedRayBatch> Batches;
	std::vector<FVisionRayResult> Results;
	std::vector<FVisionRayRequest> LastRequests;
	std::size_t LastCount = 0;
	std::size_t CancelCalls = 0;
};
}
