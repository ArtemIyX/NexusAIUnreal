#pragma once

#include "SchedulerBenchmarkTick.h"
#include "SchedulerBenchmarkWorkload.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerDecision.h"

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <vector>

namespace Nexus::Scheduler::Tests
{
class FSchedulerBenchmarkInputs final
{
public:
	FSchedulerBenchmarkInputs(ESchedulerBenchmarkWorkload InWorkload, FSchedulerCount InRequestCount);

	[[nodiscard]] bool Prepare(bool bIsShuffled);
	[[nodiscard]] FSchedulerConfig MakeConfig() const noexcept;
	[[nodiscard]] std::span<const FSchedulerBenchmarkTick> ReadHistory() const noexcept { return History; }

private:
	static constexpr std::uint32_t Seed = 0xA108B3U;
	static constexpr FSchedulerTick TickCount = 96;
	static constexpr FSchedulerTick AgingWait = 5;
	static constexpr FSchedulerLevel LevelCount = 3;

	[[nodiscard]] std::vector<FSchedulerRequest> MakeRequests() const;
	[[nodiscard]] FSchedulerBenchmarkTick MakeTick(
		FSchedulerTick Tick, const std::vector<FSchedulerRequest>& Requests) const;
	[[nodiscard]] static std::uint32_t Roll(std::mt19937& Random, std::uint32_t Bound);
	[[nodiscard]] static std::optional<FSchedulerPressure> SamplePressure(FSchedulerTick Tick) noexcept;
	[[nodiscard]] static bool KeepBacklog(FSchedulerTick Tick, std::span<const FSchedulerDecision> Decisions,
		std::vector<FSchedulerRequest>& Requests, bool& bHasAged);
	static void AddInterrupts(FSchedulerBenchmarkTick& Frame) noexcept;

	const ESchedulerBenchmarkWorkload Workload;
	const FSchedulerCount RequestCount;
	std::array<FSchedulerSliceDefinition, FSchedulerBenchmarkTick::SliceCount> Slices{};
	std::vector<FSchedulerBenchmarkTick> History;
};
}
