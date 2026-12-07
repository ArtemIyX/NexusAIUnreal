#include "SchedulerEligibility.h"
#include "Scheduler/Scheduler.h"
#include "SchedulerEligibilityLanes.h"
#include "SchedulerOrdering.h"
#include "SchedulerSimd.h"
#include "SchedulerTickPlan.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"

#include <cstddef>
#include <cstdint>

namespace Nexus::Scheduler
{
class FSchedulerEligibilityRules final
{
public:
	[[nodiscard]] static bool IsProtected(const FSchedulerRequest& Request, const FSchedulerSliceTick& Slice) noexcept
	{
		return Slice.bIsProtected || Request.WorkClass == ESchedulerWorkClass::Emergency;
	}

	[[nodiscard]] static bool SkipsCadence(const FSchedulerRequest& Request) noexcept
	{
		return Request.DispatchKind == ESchedulerDispatchKind::ExplicitEvent || Request.FirstEligibleTick.has_value();
	}

	[[nodiscard]] static FSchedulerEligibilityLanes Gather(const FSchedulerTickInput& Input,
		const FSchedulerTickPlan& Plan, FSchedulerCount Start, FSchedulerCount Width) noexcept;
};

FSchedulerEligibilityLanes FSchedulerEligibilityRules::Gather(const FSchedulerTickInput& Input,
	const FSchedulerTickPlan& Plan, const FSchedulerCount Start, const FSchedulerCount Width) noexcept
{
	FSchedulerEligibilityLanes Batch{};
	for (FSchedulerCount Lane = 0; Lane < Width; ++Lane)
	{
		const FSchedulerCount Index = Start + Lane;
		const FSchedulerRequest& Request = Input.Requests[Index];
		const std::size_t SliceIndex = Plan.RequestSlices[Index];
		const FSchedulerSliceTick& Slice = Plan.SliceFacts[SliceIndex];
		const bool bIsProtected = FSchedulerEligibilityRules::IsProtected(Request, Slice);
		const FSchedulerCadenceParams& Cadence = bIsProtected ? Slice.Base : Slice.Optional;
		const FSchedulerOwnerId Key = Request.OwnerId ^ Slice.Salt;
		const bool bIsDue = FSchedulerEligibilityRules::SkipsCadence(Request)
						 || (!Cadence.bIsPowerOfTwo && Key % Cadence.Period == Cadence.Remainder);
		Batch.OwnerKeys[Lane] = Key;
		Batch.PeriodMasks[Lane] = Cadence.Mask;
		Batch.TickRemainders[Lane] = Cadence.Remainder;
		Batch.GlobalCosts[Lane] = Request.GlobalCost;
		Batch.SliceCosts[Lane] = Request.SliceCost;
		Batch.SliceCapacities[Lane] = Plan.SliceSummaries[SliceIndex].Capacity;
		Batch.HasFastCadence |= static_cast<FSchedulerLaneMask>(Cadence.bIsPowerOfTwo) << Lane;
		Batch.ForceDue |= static_cast<FSchedulerLaneMask>(bIsDue) << Lane;
		Batch.Protected |= static_cast<FSchedulerLaneMask>(bIsProtected) << Lane;
		Batch.Enabled |= static_cast<FSchedulerLaneMask>(bIsProtected || Slice.bIsOptionalEnabled) << Lane;
	}
	return Batch;
}

FSchedulerEligibility FScheduler::Classify(const FSchedulerRequest& Request, const FSchedulerSliceTick& Slice,
	const FSchedulerBudgetUnits GlobalCapacity, const FSchedulerBudgetUnits SliceCapacity) noexcept
{
	const bool bIsProtected = FSchedulerEligibilityRules::IsProtected(Request, Slice);
	const FSchedulerCadenceParams& Cadence = bIsProtected ? Slice.Base : Slice.Optional;
	const FSchedulerOwnerId Key = Request.OwnerId ^ Slice.Salt;
	const bool bIsDue = FSchedulerEligibilityRules::SkipsCadence(Request)
					 || (Cadence.bIsPowerOfTwo ? Key & Cadence.Mask : Key % Cadence.Period) == Cadence.Remainder;
	return {bIsDue, bIsProtected, bIsProtected || Slice.bIsOptionalEnabled,
		Request.GlobalCost <= GlobalCapacity && Request.SliceCost <= SliceCapacity};
}

void FScheduler::PrepareCandidates(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	Plan.Decisions.reserve(Input.Requests.size());
	Plan.Candidates.reserve(Input.Requests.size());
	Plan.bAreDecisionsCanonical = bIsAutomaticSort && Input.Requests.size() >= FSchedulerOrdering::CanonicalSortMinimum;
	if (Plan.bAreDecisionsCanonical)
	{
		if (!Plan.DenseWorkOrder.empty())
		{
			for (const FSchedulerCount Encoded : Plan.DenseWorkOrder)
			{
				PrepareOneCandidate(Input, Encoded - 1, Plan);
			}
			return;
		}
		if (!Plan.WorkOrder.empty())
		{
			for (const FSchedulerIdOrder& Order : Plan.WorkOrder)
			{
				PrepareOneCandidate(Input, Order.InputIndex, Plan);
			}
			return;
		}
	}

	const ESchedulerBackend Filter = FilterBackend();
	const FSchedulerSimd::FEligibilityMasks ClassifyBatch = FSchedulerSimd::SelectEligibility(Filter);
	const FSchedulerCount Width = FSchedulerSimd::LaneCount(Filter);
	FSchedulerCount Read = 0;
	if (ClassifyBatch != nullptr)
	{
		for (; Read + Width <= Input.Requests.size(); Read += Width)
		{
			const FSchedulerEligibilityLanes Batch = FSchedulerEligibilityRules::Gather(Input, Plan, Read, Width);
			const FSchedulerEligibilityMasks Masks = ClassifyBatch(Batch, Plan.GlobalCapacity);
			for (FSchedulerCount Lane = 0; Lane < Width; ++Lane)
			{
				const FSchedulerLaneMask Bit = 1U << Lane;
				const FSchedulerEligibility Eligibility{(Masks.Due & Bit) != 0, (Batch.Protected & Bit) != 0,
					(Batch.Enabled & Bit) != 0, (Masks.Fits & Bit) != 0};
				EmitCandidate(Input.Requests[Read + Lane], Read + Lane, Eligibility, Plan);
			}
		}
	}
	for (; Read < Input.Requests.size(); ++Read)
	{
		PrepareOneCandidate(Input, Read, Plan);
	}
}

void FScheduler::PrepareOneCandidate(
	const FSchedulerTickInput& Input, const FSchedulerCount Index, FSchedulerTickPlan& Plan) const
{
	const std::size_t SliceIndex = Plan.RequestSlices[Index];
	const FSchedulerRequest& Request = Input.Requests[Index];
	const FSchedulerEligibility Eligibility = FScheduler::Classify(
		Request, Plan.SliceFacts[SliceIndex], Plan.GlobalCapacity, Plan.SliceSummaries[SliceIndex].Capacity);
	EmitCandidate(Request, Index, Eligibility, Plan);
}

void FScheduler::EmitCandidate(const FSchedulerRequest& Request, const FSchedulerCount InputIndex,
	const FSchedulerEligibility& Eligibility, FSchedulerTickPlan& Plan) const
{
	const FSchedulerCount DecisionIndex = static_cast<FSchedulerCount>(Plan.Decisions.size());
	if (!Eligibility.bIsDue)
	{
		Plan.Decisions.push_back({Request.WorkId});
		return;
	}
	const FSchedulerTick FirstEligible = Request.FirstEligibleTick.value_or(Plan.Tick);
	if (!Eligibility.bIsEnabled)
	{
		Plan.Decisions.push_back({Request.WorkId, ESchedulerDisposition::PolicyDeferred, FirstEligible});
		return;
	}

	const bool bHasShortfall = Eligibility.bIsProtected && !Eligibility.bCanFitInitially;
	const ESchedulerDisposition Pending =
		bHasShortfall ? ESchedulerDisposition::ProtectedBudgetShortfall : ESchedulerDisposition::BudgetDeferred;
	Plan.Decisions.push_back({Request.WorkId, Pending, FirstEligible});
	if (!Eligibility.bCanFitInitially)
	{
		// Capacity only decreases, so these requests cannot enter the eventual run set.
		Plan.Result.bHasProtectedShortfall |= bHasShortfall;
		return;
	}

	const bool bIsAged = !Eligibility.bIsProtected && Request.FirstEligibleTick
					  && Plan.Tick - *Request.FirstEligibleTick >= AgingWaitTicks;
	const std::uint32_t Group = Eligibility.bIsProtected
								  ? FSchedulerCandidate::ProtectedGroup
								  : (bIsAged ? FSchedulerCandidate::AgedGroup : FSchedulerCandidate::RegularGroup);
	constexpr std::uint32_t PrioritySign = 1U << (FSchedulerCandidate::PriorityBits - 1);
	const std::uint32_t DescendingPriority = ~(static_cast<std::uint32_t>(Request.BasePriority) ^ PrioritySign);
	const std::uint64_t PackedRank =
		(static_cast<std::uint64_t>(Group) << FSchedulerCandidate::GroupShift)
		| (static_cast<std::uint64_t>(Request.WorkClass) << FSchedulerCandidate::PriorityBits) | DescendingPriority;
	Plan.Candidates.push_back(
		{Request.WorkId, bIsAged ? *Request.FirstEligibleTick : 0, PackedRank, InputIndex, DecisionIndex});
}
}
