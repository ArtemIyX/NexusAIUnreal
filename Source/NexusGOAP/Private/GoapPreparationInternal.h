#pragma once

#include "Goap/Data/Structs/GoapPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <limits>

namespace Nexus::GOAP::GoapPreparationDetail
{
inline bool ValidLimits(const FGoapPreparationLimits& Limits) noexcept
{
	return Limits.MaxNodes <= FGoapLimits::MaxSupportedNodes && Limits.MaxActions <= FGoapLimits::MaxActions &&
		Limits.MaxPreparedBytes != 0 && Limits.MaxColdPeakBytes != 0;
}
template <typename T> bool Charge(std::size_t Count, FGoapPreparationCapacity& Capacity) noexcept
{
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (Maximum - Capacity.ReservedBytes) / sizeof(T))
	{
		return false;
	}
	Capacity.ReservedBytes += Count * sizeof(T);
	Capacity.AllocationCount += Count != 0;
	return true;
}
}
