#pragma once

#include "Reservations/Data/Enums/ReservationStatus.h"
#include "Reservations/Data/ReservationTypes.h"

#include <span>

namespace Nexus::Reservations
{
class FReservationStorage;
struct FReservationConfig;
struct FReservationResourceDefinition;
struct FReservationStorageSizes;

class FReservationProvisioner
{
public:
	[[nodiscard]] static EReservationStatus Prepare(const FReservationConfig& Config,
		std::span<const FReservationResourceDefinition> Definitions, FReservationStorage& OutStorage);

private:
	[[nodiscard]] static EReservationStatus CountSlots(const FReservationConfig& Config,
		std::span<const FReservationResourceDefinition> Definitions, FReservationSlotIndex& OutTotal) noexcept;
	[[nodiscard]] static bool ComputeSizes(const FReservationConfig& Config, std::size_t Resources,
		FReservationSlotIndex StableSlots, FReservationStorageSizes& OutSizes) noexcept;
	[[nodiscard]] static bool FitsStorage(const FReservationStorageSizes& Sizes) noexcept;
	[[nodiscard]] static bool ReserveBytes(std::size_t Count, std::size_t ItemSize, std::size_t& Budget) noexcept;
	static void ProvisionWorkers(FReservationStorage& Storage, const FReservationStorageSizes& Sizes);
};
}
