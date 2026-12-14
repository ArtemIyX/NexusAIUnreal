#pragma once

#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerState.h"

#include <cstddef>
#include <cstdint>
#include <tuple>
#include <vector>

namespace Nexus::Scheduler
{
struct FSchedulerDecision;
struct FSchedulerRequest;
struct FSchedulerTickInput;
}

namespace Nexus::Scheduler::Tests
{
struct FSchedulerReferencePlan;

class FSchedulerReferenceModel final
{
public:
	explicit FSchedulerReferenceModel(const FSchedulerConfig& InConfig);

	[[nodiscard]] FSchedulerReferencePlan Evaluate(const FSchedulerTickInput& Input);

private:
	using FPending = std::vector<const FSchedulerRequest*>;
	using FRank = std::tuple<unsigned, FSchedulerTick, unsigned, std::int64_t, FSchedulerWorkId>;

	[[nodiscard]] FRank Rank(const FSchedulerRequest& Request, FSchedulerTick Tick) const;
	[[nodiscard]] std::size_t PickNext(const FPending& Pending, FSchedulerTick Tick) const;
	[[nodiscard]] const FSchedulerSliceDefinition& Lookup(FSchedulerSliceId SliceId) const;
	[[nodiscard]] bool IsProtected(const FSchedulerRequest& Request) const;
	[[nodiscard]] FSchedulerDecision Classify(const FSchedulerRequest& Request, FSchedulerTick Tick) const;
	void TryDispatch(
		const FSchedulerRequest& Request, FSchedulerBudgetUnits Capacity, FSchedulerReferencePlan& Plan) const;
	void UpdateLevel(const FSchedulerTickInput& Input);

	const FSchedulerConfig Config;
	FSchedulerState State{};
};
}
