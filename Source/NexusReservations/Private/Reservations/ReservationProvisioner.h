#pragma once

#include "Reservations/Data/Enums/ReservationStatus.h"
#include "Reservations/Data/ReservationTypes.h"

#include <span>

namespace Nexus::Reservations
{
class FReservationStorage;
struct FReservationConfig;
struct FReservationResourceDefinition;

class FReservationProvisioner
{
public:
	[[nodiscard]] static EReservationStatus Prepare(const FReservationConfig& Config,
		std::span<const FReservationResourceDefinition> Definitions, FReservationStorage& OutStorage);

private:
	[[nodiscard]] static EReservationStatus CountSlots(const FReservationConfig& Config,
		std::span<const FReservationResourceDefinition> Definitions, FReservationSlotIndex& OutTotal) noexcept;
	[[nodiscard]] static bool FitsStorage(std::size_t Resources, FReservationSlotIndex Slots) noexcept;
};
}
