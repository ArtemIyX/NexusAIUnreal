#include "Goap/Data/Structs/GoapPreparation.h"

#include "Goap/GoapWorkspace.h"
#include "Data/Structs/GoapNode.h"
#include "GoapPreparationInternal.h"
#include <bit>

namespace Nexus::GOAP
{
EGoapPreparationStatus FGoapWorkspace::MeasurePreparation(
	std::size_t NodeCapacity, const FGoapPreparationLimits& Limits, FGoapPreparationCapacity& Out) noexcept
{
	if (!GoapPreparationDetail::ValidLimits(Limits))
	{
		return EGoapPreparationStatus::InvalidConfiguration;
	}
	if (NodeCapacity > Limits.MaxNodes)
	{
		return EGoapPreparationStatus::CapacityExceeded;
	}
	const auto HashCapacity = NodeCapacity == 0 ? 0 : std::bit_ceil(2 * NodeCapacity);
	const auto VisitedCapacity = GetVisitedCapacity(NodeCapacity, HashCapacity);
	FGoapPreparationCapacity Capacity;
	Capacity.ReservedBytes = sizeof(FGoapWorkspace);
	if (!GoapPreparationDetail::Charge<FNode>(NodeCapacity, Capacity) ||
		!GoapPreparationDetail::Charge<FIndex>(NodeCapacity, Capacity) ||
		!GoapPreparationDetail::Charge<FIndex>(VisitedCapacity, Capacity))
	{
		return EGoapPreparationStatus::CapacityExceeded;
	}
	Capacity.ColdPeakBytes = Capacity.ReservedBytes - sizeof(FGoapWorkspace);
	if (Capacity.ReservedBytes > Limits.MaxPreparedBytes || Capacity.ColdPeakBytes > Limits.MaxColdPeakBytes)
	{
		return EGoapPreparationStatus::CapacityExceeded;
	}
	Out = Capacity;
	return EGoapPreparationStatus::Ready;
}
}
