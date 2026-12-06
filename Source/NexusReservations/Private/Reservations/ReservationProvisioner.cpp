#include "ReservationProvisioner.h"

#include "ReservationOwnerIndex.h"
#include "ReservationStorage.h"
#include "ReservationStorageSizes.h"
#include "ReservationValidation.h"
#include "Reservations/ReservationTable.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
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
	FReservationStorageSizes Sizes;
	if (!ComputeSizes(Config, Definitions.size(), TotalSlots, Sizes) || !FitsStorage(Sizes))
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

	OutStorage.Keys.reserve(Sizes.Keys);
	OutStorage.Records.reserve(Sizes.Records);
	OutStorage.Slots.resize(Sizes.Slots);
	OutStorage.ExpiryHeads.resize(Sizes.WheelBuckets, FReservationLimits::InvalidSlotIndex);
	OutStorage.ExpiryEntries.resize(Sizes.WheelSlots);
	OutStorage.OwnerBuckets.resize(Sizes.OwnerBuckets);
	OutStorage.Config = Config;
	OutStorage.StableSlotCount = TotalSlots;
	FReservationSlotIndex FirstSlot = 0;
	for (const FReservationResourceDefinition& Definition : Sorted)
	{
		OutStorage.Keys.push_back(Definition.Key);
		OutStorage.Records.push_back({FirstSlot, Definition.Capacity});
		FirstSlot += Definition.Capacity;
	}
	OutStorage.Records.resize(Sizes.Records);
	ProvisionWorkers(OutStorage, Sizes);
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

bool FReservationProvisioner::ComputeSizes(const FReservationConfig& Config, const std::size_t Resources,
	const FReservationSlotIndex StableSlots, FReservationStorageSizes& OutSizes) noexcept
{
	const bool bIsParallel = Config.Mode == EReservationMode::Parallel;
	const FReservationWorkerIndex Workers = bIsParallel ? Config.WorkerCount : 0;
	const std::uint64_t ScratchSlots = static_cast<std::uint64_t>(Workers) * Config.ScratchSlotsPerWorker;
	const std::uint64_t Records = Resources + ScratchSlots;
	const std::uint64_t Slots = StableSlots + ScratchSlots;
	if (Records >= FReservationLimits::InvalidResourceIndex || Slots >= FReservationLimits::InvalidSlotIndex)
	{
		return false;
	}
	const bool bUsesOwnerIndex = Config.OwnerLookup != EReservationOwnerLookup::Linear
							  && (Config.OwnerLookup != EReservationOwnerLookup::Auto
								  || StableSlots >= FReservationOwnerIndex::MinAutomaticSlots);
	const std::size_t OwnerBuckets = bUsesOwnerIndex ? FReservationOwnerIndex::BucketCount(StableSlots) : 0;
	OutSizes = {Resources, static_cast<std::size_t>(Records), static_cast<std::size_t>(Slots), Workers,
		bIsParallel ? Resources : 0, Config.ExpiryWheelSize, StableSlots, OwnerBuckets};
	return true;
}

bool FReservationProvisioner::FitsStorage(const FReservationStorageSizes& Sizes) noexcept
{
	if (Sizes.Keys > std::vector<FReservationResourceDefinition>{}.max_size()
		|| Sizes.Keys > std::vector<FReservationKey>{}.max_size()
		|| Sizes.Records > std::vector<FReservationRecord>{}.max_size()
		|| Sizes.Slots > std::vector<FReservationSlot>{}.max_size()
		|| Sizes.Workers > std::vector<FReservationWorkerArena>{}.max_size()
		|| Sizes.WheelBuckets > std::vector<FReservationSlotIndex>{}.max_size()
		|| Sizes.WheelSlots > std::vector<FReservationExpiryEntry>{}.max_size()
		|| Sizes.OwnerBuckets > std::vector<FReservationOwnerBucket>{}.max_size())
	{
		return false;
	}
	constexpr std::size_t FixedBytes = sizeof(FReservationTable) + sizeof(FReservationStorage);
	std::size_t Budget = std::numeric_limits<std::size_t>::max() - FixedBytes;
	return ReserveBytes(Sizes.Keys, sizeof(FReservationKey) + sizeof(FReservationResourceDefinition), Budget)
		&& ReserveBytes(Sizes.Records, sizeof(FReservationRecord), Budget)
		&& ReserveBytes(Sizes.Slots, sizeof(FReservationSlot), Budget)
		&& ReserveBytes(Sizes.Workers, sizeof(FReservationWorkerArena), Budget)
		&& ReserveBytes(Sizes.AtomicIndices, sizeof(FReservationStorage::FPublishedIndex), Budget)
		&& ReserveBytes(Sizes.WheelBuckets, sizeof(FReservationSlotIndex), Budget)
		&& ReserveBytes(Sizes.WheelSlots, sizeof(FReservationExpiryEntry), Budget)
		&& ReserveBytes(Sizes.OwnerBuckets, sizeof(FReservationOwnerBucket), Budget);
}

bool FReservationProvisioner::ReserveBytes(
	const std::size_t Count, const std::size_t ItemSize, std::size_t& Budget) noexcept
{
	if (Count > Budget / ItemSize)
	{
		return false;
	}
	Budget -= Count * ItemSize;
	return true;
}

void FReservationProvisioner::ProvisionWorkers(FReservationStorage& Storage, const FReservationStorageSizes& Sizes)
{
	if (Sizes.AtomicIndices != 0)
	{
		Storage.Published = std::make_unique<FReservationStorage::FPublishedIndex[]>(Sizes.AtomicIndices);
		for (FReservationResourceIndex Resource = 0; Resource < Sizes.AtomicIndices; ++Resource)
		{
			Storage.Published[Resource].store(Resource, std::memory_order_relaxed);
		}
	}

	Storage.Workers.resize(Sizes.Workers);
	const FReservationSlotIndex ScratchSize = Storage.Config.ScratchSlotsPerWorker;
	FReservationResourceIndex FirstRecord = static_cast<FReservationResourceIndex>(Sizes.Keys);
	FReservationSlotIndex FirstSlot = Storage.StableSlotCount;
	for (FReservationWorkerArena& Arena : Storage.Workers)
	{
		Arena.FirstRecord = FirstRecord;
		Arena.FirstSlot = FirstSlot;
		// A candidate consumes at least one slot, so a descriptor per scratch slot bounds the record count.
		FirstRecord += ScratchSize;
		FirstSlot += ScratchSize;
	}
}
}
