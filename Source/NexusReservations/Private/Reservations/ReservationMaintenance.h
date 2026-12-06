#pragma once

#include "Reservations/Data/Structs/ReservationOwner.h"

#include <span>

namespace Nexus::Reservations
{
class FReservationStorage;

class FReservationMaintenance
{
public:
	static void Expire(FReservationStorage& Storage, FReservationTick Tick) noexcept;
	static void RemoveOwners(
		FReservationStorage& Storage, std::span<const FReservationOwner> Owners, bool bIsAudit) noexcept;
};
}
