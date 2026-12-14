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
struct FReservationPreparation;

class FReservationProvisioner
{
public:
	[[nodiscard]] static EReservationStatus Measure(const FReservationConfig& Config,
													std::span<const FReservationResourceDefinition> Definitions,
													FReservationPreparation& Out) noexcept;
	// Config and Definitions must have passed Measure before allocating the candidate storage.
	[[nodiscard]] static EReservationStatus Prepare(const FReservationConfig& Config,
													std::span<const FReservationResourceDefinition> Definitions,
													FReservationStorage& OutStorage) noexcept;

private:
	[[nodiscard]] static EReservationStatus CountSlots(const FReservationConfig& Config,
													   std::span<const FReservationResourceDefinition> Definitions,
													   FReservationSlotIndex& OutTotal) noexcept;
	[[nodiscard]] static bool ComputeSizes(const FReservationConfig& Config, std::size_t Resources, FReservationSlotIndex StableSlots,
										   FReservationStorageSizes& OutSizes) noexcept;
	static void ProvisionWorkers(FReservationStorage& Storage, const FReservationStorageSizes& Sizes) noexcept;
};
} // namespace Nexus::Reservations
