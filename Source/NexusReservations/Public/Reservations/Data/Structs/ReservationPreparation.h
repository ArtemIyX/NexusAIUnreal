#pragma once
#include <cstddef>
namespace Nexus::Reservations
{
struct FReservationPreparation
{
	// One table facade, storage object and retained buffer capacities; allocator bookkeeping is excluded.
	std::size_t ReservedBytes = 0;
	// Candidate heap plus temporary sorted definitions. Existing facade, old table and caller input are excluded.
	std::size_t ColdPeakBytes = 0;
	std::size_t AllocationCount = 0;
	bool operator==(const FReservationPreparation&) const = default;
};
} // namespace Nexus::Reservations
