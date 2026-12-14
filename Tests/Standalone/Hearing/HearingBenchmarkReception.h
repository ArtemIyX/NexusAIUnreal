#pragma once

#include "HearingBenchmarkReceptionCounts.h"
#include "HearingBenchmarkReceptionSignature.h"
#include "HearingBenchmarkRelease.h"
#include "HearingReadyQueue.h"
#include "Hearing/Data/Structs/HearingReceptionSnapshot.h"

#include <span>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingBenchmarkReception
{
public:
	void Prepare(FHearingCount Capacity);
	void BeginFrame() noexcept;
	[[nodiscard]] bool Enqueue(
		std::span<const FHearingWork> Work, std::span<const FHearingPropagationResult> Results) noexcept;
	[[nodiscard]] bool Drain(FHearingTimeUs DispatchAvailableUs, const FHearingListenerSnapshot& Listeners) noexcept;
	void SelectSnapshots() noexcept;
	void Evaluate() noexcept;
	[[nodiscard]] bool VerifySchedule(FHearingTimeUs DispatchAvailableUs, std::uint64_t Produced) const noexcept;
	void Accumulate(FHearingBenchmarkReceptionCounts& Totals) const noexcept;
	[[nodiscard]] FHearingBenchmarkReceptionSignature GetSignature(std::size_t Index) const noexcept;
	[[nodiscard]] std::size_t GetReadyCount() const noexcept { return ReadyCount; }
	[[nodiscard]] FHearingCount GetQueueCapacity() const noexcept { return Capacity; }
	[[nodiscard]] std::size_t GetConfiguredQueueBytes() const noexcept;
	[[nodiscard]] std::size_t GetScratchBytes() const noexcept;

private:
	// Covers the fixture's longest 410 m path at 60 Hz with headroom.
	static constexpr std::size_t MaxReleaseTicks = 128;

	[[nodiscard]] static bool IsOrdered(const FHearingArrival& Earlier, const FHearingArrival& Later) noexcept;
	[[nodiscard]] static FHearingReceptionSnapshot MakeSnapshot(
		const FHearingListenerKey& Listener, const FHearingBenchmarkRelease& Release) noexcept;

	FHearingReadyQueue Queue;
	FHearingCount Capacity = 0;
	std::vector<FHearingArrival> Arrivals;
	std::vector<FHearingBenchmarkRelease> Batches;
	std::vector<FHearingReceptionSnapshot> Snapshots;
	std::vector<FHearingReceptionResult> Results;
	std::size_t ReadyCount = 0;
	std::size_t Pushed = 0;
	std::size_t Releases = 0;
	std::size_t Stale = 0;
	bool bIsEnqueued = false;
};
}
