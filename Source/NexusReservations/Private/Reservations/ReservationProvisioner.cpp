#include "ReservationProvisioner.h"

#include "ReservationStorage.h"
#include "ReservationValidation.h"
#include "Reservations/ReservationTable.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace Nexus::Reservations
{
EReservationStatus FReservationProvisioner::Prepare(const FReservationConfig& Config,
	const std::span<const FReservationResourceDefinition> Definitions, FReservationStorage& OutStorage)
{
	FReservationSlotIndex TotalSlots = 0;
	const EReservationStatus Validation = CountSlots(Config, Definitions, TotalSlots);
	if (Validation != EReservationStatus::Success)
	{
		return Validation;
	}
	if (!FitsStorage(Definitions.size(), TotalSlots))
	{
		return EReservationStatus::UnsupportedConfiguration;
	}

	std::vector<FReservationResourceDefinition> Sorted(Definitions.begin(), Definitions.end());
	std::sort(Sorted.begin(), Sorted.end(), FReservationValidation::LessDefinition);
	if (std::adjacent_find(Sorted.begin(), Sorted.end(), FReservationValidation::AreDuplicateDefinitions)
		!= Sorted.end())
	{
		return EReservationStatus::InvalidInput;
	}

	OutStorage.Keys.reserve(Definitions.size());
	OutStorage.Records.reserve(Definitions.size());
	OutStorage.Slots.resize(TotalSlots);
	OutStorage.Config = Config;
	FReservationSlotIndex FirstSlot = 0;
	for (const FReservationResourceDefinition& Definition : Sorted)
	{
		OutStorage.Keys.push_back(Definition.Key);
		OutStorage.Records.push_back({FirstSlot, Definition.Capacity});
		FirstSlot += Definition.Capacity;
	}
	return EReservationStatus::Success;
}

EReservationStatus FReservationProvisioner::CountSlots(const FReservationConfig& Config,
	const std::span<const FReservationResourceDefinition> Definitions, FReservationSlotIndex& OutTotal) noexcept
{
	if (Definitions.size() > Config.MaxResources)
	{
		return EReservationStatus::InvalidInput;
	}
	FReservationSlotIndex Total = 0;
	for (const FReservationResourceDefinition& Definition : Definitions)
	{
		if (!FReservationValidation::IsValidKey(Definition.Key) || Definition.Capacity == 0
			|| Definition.Capacity > Config.MaxSlotsPerResource || Definition.Capacity > Config.MaxTotalSlots - Total)
		{
			return EReservationStatus::InvalidInput;
		}
		Total += Definition.Capacity;
	}
	OutTotal = Total;
	return EReservationStatus::Success;
}

bool FReservationProvisioner::FitsStorage(const std::size_t Resources, const FReservationSlotIndex Slots) noexcept
{
	if (Resources > std::vector<FReservationResourceDefinition>{}.max_size()
		|| Resources > std::vector<FReservationKey>{}.max_size()
		|| Resources > std::vector<FReservationRecord>{}.max_size()
		|| Slots > std::vector<FReservationSlot>{}.max_size())
	{
		return false;
	}
	constexpr std::size_t FixedBytes = sizeof(FReservationTable) + sizeof(FReservationStorage);
	constexpr std::size_t BytesPerResource = sizeof(FReservationKey) + sizeof(FReservationRecord);
	constexpr std::size_t Budget = std::numeric_limits<std::size_t>::max() - FixedBytes;
	return Resources <= Budget / BytesPerResource
		&& Slots <= (Budget - Resources * BytesPerResource) / sizeof(FReservationSlot);
}
}
