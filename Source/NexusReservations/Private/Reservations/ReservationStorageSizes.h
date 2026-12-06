#pragma once

#include <cstddef>

namespace Nexus::Reservations
{
struct FReservationStorageSizes
{
	std::size_t Keys = 0;
	std::size_t Records = 0;
	std::size_t Slots = 0;
	std::size_t Workers = 0;
	std::size_t AtomicIndices = 0;
	std::size_t WheelBuckets = 0;
	std::size_t WheelSlots = 0;
	std::size_t OwnerBuckets = 0;
};
}
