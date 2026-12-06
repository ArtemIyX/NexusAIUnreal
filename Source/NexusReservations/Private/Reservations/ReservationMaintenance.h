#pragma once

#include "ReservationOwnerIndex.h"

#include <span>

namespace Nexus::Reservations
{
class FReservationStorage;

class FReservationMaintenance
{
public:
	static void RemoveOwners(
		FReservationStorage& Storage, std::span<const FReservationOwner> Owners, bool bIsAudit) noexcept;

private:
	template <bool bIndexed>
	static void RemoveMatchingOwners(FReservationStorage& Storage, std::span<const FReservationOwner> Owners,
		FReservationOwnerIndex::FMatch Match, bool bIsAudit) noexcept;
};
}
