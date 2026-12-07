#include "Scheduler/Scheduler.h"
#include "SchedulerOrdering.h"
#include "SchedulerSimd.h"
#include "SchedulerTickPlan.h"
#include "SchedulerValidationLanes.h"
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

ESchedulerStatus FScheduler::ValidateTick(
	const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output, FSchedulerTickPlan& Plan) const
{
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
	const ESchedulerStatus BudgetStatus = ValidateBudgets(Input, Plan);
	if (BudgetStatus != ESchedulerStatus::Success)
	{
		return BudgetStatus;
	}
	const ESchedulerStatus RequestStatus = ValidateRequests(Input, Plan);
	return RequestStatus == ESchedulerStatus::Success ? PrepareWorkOrder(Input, Plan) : RequestStatus;
}

ESchedulerStatus FScheduler::ResolveRequest(
	const FSchedulerRequest& Request, const bool bIsValid, FSchedulerTickPlan& Plan) const
{
	if (!bIsValid)
	{
		return ESchedulerStatus::InvalidRequest;
	}
	const std::size_t Index = FindSliceIndex(Request.SliceId);
	if (Index == Slices.size())
	{
		return ESchedulerStatus::UnknownSlice;
	}
	Plan.RequestSlices.push_back(static_cast<std::uint16_t>(Index));
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::ValidateRequests(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	Plan.RequestSlices.reserve(Input.Requests.size());
	const ESchedulerBackend Filter = FilterBackend();
	const FSchedulerSimd::FInvalidMask Check = FSchedulerSimd::SelectValidation(Filter);
	const FSchedulerCount Width = FSchedulerSimd::LaneCount(Filter);
	std::size_t Read = 0;
	if (Check != nullptr)
	{
		for (; Read + Width <= Input.Requests.size(); Read += Width)
		{
			FSchedulerValidationLanes Lanes;
			for (FSchedulerCount Lane = 0; Lane < Width; ++Lane)
			{
				const FSchedulerRequest& Request = Input.Requests[Read + Lane];
				Lanes.WorkIds[Lane] = Request.WorkId;
				Lanes.GlobalCosts[Lane] = Request.GlobalCost;
				Lanes.SliceCosts[Lane] = Request.SliceCost;
				Lanes.WorkClasses[Lane] = static_cast<std::uint8_t>(Request.WorkClass);
				Lanes.DispatchKinds[Lane] = static_cast<std::uint8_t>(Request.DispatchKind);
				Lanes.BacklogTicks[Lane] = Request.FirstEligibleTick.value_or(0);
			}
			const FSchedulerLaneMask Invalid = Check(Lanes, Input.Tick);
			for (FSchedulerCount Lane = 0; Lane < Width; ++Lane)
			{
				const FSchedulerRequest& Request = Input.Requests[Read + Lane];
				const ESchedulerStatus Status = ResolveRequest(Request, (Invalid & (1U << Lane)) == 0, Plan);
				if (Status != ESchedulerStatus::Success)
				{
					return Status;
				}
			}
		}
	}
	for (; Read < Input.Requests.size(); ++Read)
	{
		const FSchedulerRequest& Request = Input.Requests[Read];
		const ESchedulerStatus Status = ResolveRequest(Request, FScheduler::IsRequestValid(Request, Input.Tick), Plan);
		if (Status != ESchedulerStatus::Success)
		{
			return Status;
		}
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::PrepareWorkOrder(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	FSchedulerWorkId Previous = 0;
	for (const FSchedulerRequest& Request : Input.Requests)
	{
		if (Request.WorkId == Previous)
		{
			return ESchedulerStatus::DuplicateWorkId;
		}
		if (Request.WorkId < Previous)
		{
			return PrepareUnorderedWorkOrder(Input, Plan);
		}
		Previous = Request.WorkId;
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::PrepareUnorderedWorkOrder(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	FSchedulerWorkId Lowest = Input.Requests.front().WorkId;
	FSchedulerWorkId Highest = Lowest;
	for (const FSchedulerRequest& Request : Input.Requests.subspan(1))
	{
		Lowest = (std::min)(Lowest, Request.WorkId);
		Highest = (std::max)(Highest, Request.WorkId);
	}
	constexpr FSchedulerWorkId DenseSpanFactor = 2;
	const FSchedulerWorkId MaxSlots = static_cast<FSchedulerWorkId>(Input.Requests.size()) * DenseSpanFactor;
	const FSchedulerWorkId Distance = Highest - Lowest;
	// Compare before adding one so the table bound holds even at the unsigned ID limit.
	if (Distance < MaxSlots)
	{
		return FScheduler::PrepareDenseWorkOrder(Input, Lowest, static_cast<FSchedulerCount>(Distance + 1), Plan);
	}

	Plan.WorkOrder.reserve(Input.Requests.size());
	for (FSchedulerCount Index = 0; Index < Input.Requests.size(); ++Index)
	{
		Plan.WorkOrder.push_back({Input.Requests[Index].WorkId, Index});
	}
	FSchedulerOrdering::SortIds(Plan.WorkOrder, Plan.IdSortScratch, SortBackend(Plan.WorkOrder.size(), bUseSimdIdSort));
	for (std::size_t Index = 1; Index < Plan.WorkOrder.size(); ++Index)
	{
		if (Plan.WorkOrder[Index - 1].WorkId == Plan.WorkOrder[Index].WorkId)
		{
			return ESchedulerStatus::DuplicateWorkId;
		}
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::PrepareDenseWorkOrder(const FSchedulerTickInput& Input, const FSchedulerWorkId Lowest,
	const FSchedulerCount SlotCount, FSchedulerTickPlan& Plan)
{
	Plan.DenseWorkOrder.resize(SlotCount);
	for (FSchedulerCount Index = 0; Index < Input.Requests.size(); ++Index)
	{
		const FSchedulerWorkId Offset = Input.Requests[Index].WorkId - Lowest;
		FSchedulerCount& Slot = Plan.DenseWorkOrder[static_cast<std::size_t>(Offset)];
		if (Slot != 0)
		{
			return ESchedulerStatus::DuplicateWorkId;
		}
		Slot = Index + 1;
	}
	if (SlotCount != Input.Requests.size())
	{
		static_cast<void>(std::erase(Plan.DenseWorkOrder, FSchedulerCount{0}));
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::ValidateBudgets(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	const std::span<const FSchedulerSliceBudget> SliceBudgets = Input.Budget.SliceBudgets;
	if (SliceBudgets.size() != Slices.size())
	{
		return ESchedulerStatus::InvalidBudgets;
	}
	Plan.SliceSummaries.resize(Slices.size());
	std::array<bool, FSchedulerLimits::MaxSlices> Seen{};
	for (const FSchedulerSliceBudget& Budget : SliceBudgets)
	{
		const std::size_t Index = FindSliceIndex(Budget.SliceId);
		if (Index == Slices.size() || Seen[Index])
		{
			return ESchedulerStatus::InvalidBudgets;
		}
		Seen[Index] = true;
		Plan.SliceSummaries[Index] = {Budget.SliceId, Budget.Capacity, 0};
	}
	return ESchedulerStatus::Success;
}
}
