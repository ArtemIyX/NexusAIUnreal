#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Scheduler/SchedulerLimits.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Nexus::Scheduler
{
bool FScheduler::IsRequestValid(const FSchedulerRequest& Request, const FSchedulerTick Tick) noexcept
{
	return Request.WorkId != 0 && Request.GlobalCost != 0 && Request.SliceCost != 0
		&& Request.WorkClass <= ESchedulerWorkClass::Background
		&& Request.DispatchKind <= ESchedulerDispatchKind::ExplicitEvent
		&& (!Request.FirstEligibleTick || *Request.FirstEligibleTick <= Tick);
}

bool FScheduler::DoRangesOverlap(
	const std::span<const std::byte> First, const std::span<const std::byte> Second) noexcept
{
	if (First.empty() || Second.empty())
	{
		return false;
	}
	const std::uintptr_t FirstStart = reinterpret_cast<std::uintptr_t>(First.data());
	const std::uintptr_t SecondStart = reinterpret_cast<std::uintptr_t>(Second.data());
	return FirstStart <= SecondStart ? SecondStart - FirstStart < First.size()
									 : FirstStart - SecondStart < Second.size();
}

bool FScheduler::HasOutputOverlap(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output) noexcept
{
	const std::span<const std::byte> DecisionBytes = std::as_bytes(Output.Decisions);
	const std::span<const std::byte> SummaryBytes = std::as_bytes(Output.SliceSummaries);
	const std::array<std::span<const std::byte>, 4> InputRegions{std::as_bytes(Input.Requests),
		std::as_bytes(Input.Budget.SliceBudgets), std::as_bytes(std::span{&Input, 1}),
		std::as_bytes(std::span{&Output, 1})};
	for (const std::span<const std::byte>& Region : InputRegions)
	{
		if (FScheduler::DoRangesOverlap(Region, DecisionBytes) || FScheduler::DoRangesOverlap(Region, SummaryBytes))
		{
			return true;
		}
	}
	return FScheduler::DoRangesOverlap(DecisionBytes, SummaryBytes);
}

ESchedulerStatus FScheduler::ValidateTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output) const
{
	if (!bIsInitialized)
	{
		return ESchedulerStatus::Uninitialized;
	}
	if (State.LastSuccessfulTick && Input.Tick <= *State.LastSuccessfulTick)
	{
		return ESchedulerStatus::TickNotIncreasing;
	}
	if (Input.Requests.size() > MaxRequests)
	{
		return ESchedulerStatus::RequestLimitExceeded;
	}
	if (Output.Decisions.size() < Input.Requests.size() || Output.SliceSummaries.size() < Slices.size())
	{
		return ESchedulerStatus::InsufficientOutput;
	}
	if (FScheduler::HasOutputOverlap(Input, Output))
	{
		return ESchedulerStatus::OverlappingStorage;
	}
	if (Input.Pressure && Input.Pressure->Capacity == 0)
	{
		return ESchedulerStatus::InvalidPressure;
	}
	const ESchedulerStatus BudgetStatus = ValidateBudgets(Input);
	if (BudgetStatus != ESchedulerStatus::Success)
	{
		return BudgetStatus;
	}
	return ValidateRequests(Input);
}

ESchedulerStatus FScheduler::ValidateRequests(const FSchedulerTickInput& Input) const
{
	std::vector<FSchedulerWorkId> WorkIds;
	WorkIds.reserve(Input.Requests.size());
	for (const FSchedulerRequest& Request : Input.Requests)
	{
		if (!FScheduler::IsRequestValid(Request, Input.Tick))
		{
			return ESchedulerStatus::InvalidRequest;
		}
		if (FindSliceIndex(Request.SliceId) == Slices.size())
		{
			return ESchedulerStatus::UnknownSlice;
		}
		WorkIds.push_back(Request.WorkId);
	}
	std::sort(WorkIds.begin(), WorkIds.end());
	if (std::adjacent_find(WorkIds.begin(), WorkIds.end()) != WorkIds.end())
	{
		return ESchedulerStatus::DuplicateWorkId;
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::ValidateBudgets(const FSchedulerTickInput& Input) const
{
	const std::span<const FSchedulerSliceBudget> SliceBudgets = Input.Budget.SliceBudgets;
	if (SliceBudgets.size() != Slices.size())
	{
		return ESchedulerStatus::InvalidBudgets;
	}
	std::array<bool, FSchedulerLimits::MaxSlices> Seen{};
	for (const FSchedulerSliceBudget& Budget : SliceBudgets)
	{
		const std::size_t Index = FindSliceIndex(Budget.SliceId);
		if (Index == Slices.size() || Seen[Index])
		{
			return ESchedulerStatus::InvalidBudgets;
		}
		Seen[Index] = true;
	}
	return ESchedulerStatus::Success;
}
}
