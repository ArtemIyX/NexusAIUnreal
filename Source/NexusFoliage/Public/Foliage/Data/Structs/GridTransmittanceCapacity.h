#pragma once
#include <cstddef>

namespace Nexus::Foliage
{
struct FGridTransmittanceCapacity
{
	std::size_t ReservedBytes = 0, AllocationCount = 0;
	bool operator==(const FGridTransmittanceCapacity&) const = default;
};
}
