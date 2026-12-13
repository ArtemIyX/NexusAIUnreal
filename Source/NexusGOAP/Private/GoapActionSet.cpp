#include "Goap/GoapActionSet.h"

#include "Goap/GoapPlanner.h"
#include "GoapPreparationInternal.h"
#include <algorithm>

namespace Nexus::GOAP
{
FGoapActionSet::FGoapActionSet() noexcept = default;
FGoapActionSet::~FGoapActionSet() noexcept = default;

FGoapPreparationDiagnostic FGoapActionSet::MeasurePreparation(
	FGoapFactMask AllowedFacts, std::span<const FGoapAction> Actions,
	const FGoapPreparationLimits& Limits, FGoapPreparationCapacity& Out) noexcept
{
	if (!GoapPreparationDetail::ValidLimits(Limits))
	{
		return {EGoapPreparationStatus::InvalidConfiguration};
	}
	if (Actions.size() > Limits.MaxActions)
	{
		return {EGoapPreparationStatus::CapacityExceeded};
	}
	FGoapPreparationCapacity Capacity;
	Capacity.ReservedBytes = sizeof(FGoapActionSet);
	if (!GoapPreparationDetail::Charge<FGoapAction>(Actions.size(), Capacity))
	{
		return {EGoapPreparationStatus::CapacityExceeded};
	}
	Capacity.ColdPeakBytes = Capacity.ReservedBytes - sizeof(FGoapActionSet);
	if (Capacity.ReservedBytes > Limits.MaxPreparedBytes || Capacity.ColdPeakBytes > Limits.MaxColdPeakBytes)
	{
		return {EGoapPreparationStatus::CapacityExceeded};
	}
	FGoapRequest Request;
	Request.AllowedFacts = AllowedFacts;
	Request.Actions = Actions;
	bool bUniformCost = false;
	FGoapFactMask WrittenFacts = 0;
	const auto Result = FGoapPlanner::Validate(Request, bUniformCost, WrittenFacts);
	if (Result.Status == EGoapStatus::InvalidRequest)
	{
		return {EGoapPreparationStatus::InvalidActions, Result.ValidationReason, Result.InvalidActionIndex};
	}
	Out = Capacity;
	return {};
}
FGoapPreparationDiagnostic FGoapActionSet::Prepare(
	FGoapFactMask InAllowedFacts, std::span<const FGoapAction> InActions,
	const FGoapPreparationLimits& Limits) noexcept
{
	if (bPrepared)
	{
		return {EGoapPreparationStatus::AlreadyPrepared};
	}
	FGoapPreparationCapacity Capacity;
	const auto Diagnostic = MeasurePreparation(InAllowedFacts, InActions, Limits, Capacity);
	if (Diagnostic.Status != EGoapPreparationStatus::Ready)
	{
		return Diagnostic;
	}
	RuntimeSupport::FBuffer<FGoapAction> Candidate;
	if (!InActions.empty() && !Candidate.TryResize(InActions.size()))
	{
		return {EGoapPreparationStatus::AllocationFailure};
	}
	if (!InActions.empty())
	{
		std::copy(InActions.begin(), InActions.end(), Candidate.begin());
	}
	Actions.swap(Candidate);
	AllowedFacts = InAllowedFacts;
	bPrepared = true;
	return {};
}
std::size_t FGoapActionSet::GetStorageBytes() const noexcept
{
	return sizeof(FGoapActionSet) + Actions.capacity() * sizeof(FGoapAction);
}
}
