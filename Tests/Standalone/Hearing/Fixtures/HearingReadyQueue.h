#pragma once

#include "HearingArrival.h"
#include "HearingArrivalStats.h"
#include "HearingFixtureStatus.h"
#include "HearingWork.h"

#include <span>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingListenerSnapshot;

class FHearingReadyQueue
{
public:
	void Prepare(FHearingCount Capacity);
	[[nodiscard]] EHearingFixtureStatus Push(
		std::span<const FHearingWork> Work, std::span<const FHearingPropagationResult> Results) noexcept;
	[[nodiscard]] EHearingFixtureStatus Release(FHearingTimeUs Now, const FHearingListenerSnapshot& Current,
		std::span<FHearingArrival> Output, FHearingArrivalStats& Stats) noexcept;
	[[nodiscard]] std::size_t GetSize() const noexcept { return Pending.size(); }
	[[nodiscard]] std::uint64_t GetOverflowGroups() const noexcept { return OverflowGroups; }

private:
	[[nodiscard]] static bool IsEarlier(const FHearingArrival& Left, const FHearingArrival& Right) noexcept;

	std::vector<FHearingArrival> Pending;
	FHearingCount Capacity = 0;
	std::uint64_t OverflowGroups = 0;
};
}
