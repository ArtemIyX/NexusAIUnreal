#include "ReservationProvisioner.h"
#include "ReservationOwnerIndex.h"
#include "ReservationStorage.h"
#include "ReservationStorageSizes.h"
#include "ReservationValidation.h"
#include "Reservations/ReservationTable.h"
#include <algorithm>
#include <atomic>
#include <limits>

namespace Nexus::Reservations
{
namespace ReservationPreparation
{
template <class T> bool Charge(std::size_t Count, FReservationPreparation& Out) noexcept
{
	const auto Max = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (Max - Out.ReservedBytes) / sizeof(T))
	{
		return false;
	}
	Out.ReservedBytes += Count * sizeof(T);
	Out.AllocationCount += Count != 0;
	return true;
}
} // namespace ReservationPreparation
EReservationStatus FReservationProvisioner::Measure(const FReservationConfig& Config,
													std::span<const FReservationResourceDefinition> Definitions,
													FReservationPreparation& Out) noexcept
{
	FReservationSlotIndex TotalSlots = 0;
	const auto Validation = CountSlots(Config, Definitions, TotalSlots);
	if (Validation != EReservationStatus::Success)
	{
		return Validation;
	}
	FReservationStorageSizes Sizes;
	if (!ComputeSizes(Config, Definitions.size(), TotalSlots, Sizes))
	{
		return EReservationStatus::UnsupportedConfiguration;
	}
	FReservationPreparation Candidate;
	Candidate.ReservedBytes = sizeof(FReservationTable) + sizeof(FReservationStorage);
	Candidate.AllocationCount = 1;
	using ReservationPreparation::Charge;
	if (!Charge<FReservationKey>(Sizes.Keys, Candidate) || !Charge<FReservationRecord>(Sizes.Records, Candidate) ||
		!Charge<FReservationSlot>(Sizes.Slots, Candidate) || !Charge<FReservationWorkerArena>(Sizes.Workers, Candidate) ||
		!Charge<FReservationStorage::FPublishedIndex>(Sizes.AtomicIndices, Candidate) ||
		!Charge<FReservationSlotIndex>(Sizes.WheelBuckets, Candidate) || !Charge<FReservationExpiryEntry>(Sizes.WheelSlots, Candidate) ||
		!Charge<FReservationOwnerBucket>(Sizes.OwnerBuckets, Candidate))
	{
		return EReservationStatus::UnsupportedConfiguration;
	}
	const auto Max = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	Candidate.ColdPeakBytes = Candidate.ReservedBytes - sizeof(FReservationTable);
	if (Definitions.size() > RuntimeSupport::FBuffer<FReservationResourceDefinition>::max_size() ||
		Definitions.size() > (Max - Candidate.ColdPeakBytes) / sizeof(FReservationResourceDefinition))
	{
		return EReservationStatus::UnsupportedConfiguration;
	}
	Candidate.ColdPeakBytes += Definitions.size() * sizeof(FReservationResourceDefinition);
	Candidate.AllocationCount += !Definitions.empty();
	if (Candidate.ReservedBytes > Config.MaxReservedBytes)
	{
		return EReservationStatus::ByteCapacity;
	}
	Out = Candidate;
	return EReservationStatus::Success;
}
EReservationStatus FReservationProvisioner::Prepare(const FReservationConfig& Config,
													const std::span<const FReservationResourceDefinition> Definitions,
													FReservationStorage& OutStorage) noexcept
{
	FReservationSlotIndex TotalSlots = 0;
	static_cast<void>(CountSlots(Config, Definitions, TotalSlots));
	FReservationStorageSizes Sizes;
	static_cast<void>(ComputeSizes(Config, Definitions.size(), TotalSlots, Sizes));
	RuntimeSupport::FBuffer<FReservationResourceDefinition> Sorted;
	if (!Sorted.TryResize(Definitions.size()))
	{
		return EReservationStatus::AllocationFailure;
	}
	if (!Sorted.empty())
	{
		std::copy(Definitions.begin(), Definitions.end(), Sorted.begin());
		std::sort(Sorted.begin(), Sorted.end(), FReservationValidation::LessDefinition);
		for (std::size_t I = 1; I < Sorted.size(); ++I)
		{
			if (FReservationValidation::AreDuplicateDefinitions(Sorted[I - 1], Sorted[I]))
			{
				return EReservationStatus::InvalidInput;
			}
		}
	}
	if (!OutStorage.Keys.TryResize(Sizes.Keys) || !OutStorage.Records.TryResize(Sizes.Records) ||
		!OutStorage.Slots.TryResize(Sizes.Slots) || !OutStorage.Published.TryResize(Sizes.AtomicIndices) ||
		!OutStorage.Workers.TryResize(Sizes.Workers) || !OutStorage.ExpiryHeads.TryResize(Sizes.WheelBuckets) ||
		!OutStorage.ExpiryEntries.TryResize(Sizes.WheelSlots) || !OutStorage.OwnerBuckets.TryResize(Sizes.OwnerBuckets))
	{
		return EReservationStatus::AllocationFailure;
	}
	std::fill(OutStorage.ExpiryHeads.begin(), OutStorage.ExpiryHeads.end(), FReservationLimits::InvalidSlotIndex);
	OutStorage.Config = Config;
	OutStorage.StableSlotCount = TotalSlots;
	FReservationSlotIndex FirstSlot = 0;
	for (std::size_t I = 0; I < Sorted.size(); ++I)
	{
		const auto& Definition = Sorted[I];
		OutStorage.Keys[I] = Definition.Key;
		OutStorage.Records[I] = {FirstSlot, Definition.Capacity};
		FirstSlot += Definition.Capacity;
	}
	ProvisionWorkers(OutStorage, Sizes);
	return EReservationStatus::Success;
}
EReservationStatus FReservationProvisioner::CountSlots(const FReservationConfig& Config,
													   const std::span<const FReservationResourceDefinition> Definitions,
													   FReservationSlotIndex& OutTotal) noexcept
{
	if (Definitions.size() > Config.MaxResources)
	{
		return EReservationStatus::InvalidInput;
	}
	FReservationSlotIndex Total = 0;
	for (const FReservationResourceDefinition& Definition : Definitions)
	{
		if (!FReservationValidation::IsValidKey(Definition.Key) || Definition.Capacity == 0 ||
			Definition.Capacity > Config.MaxSlotsPerResource || Definition.Capacity > Config.MaxTotalSlots - Total)
		{
			return EReservationStatus::InvalidInput;
		}
		Total += Definition.Capacity;
	}
	OutTotal = Total;
	return EReservationStatus::Success;
}
bool FReservationProvisioner::ComputeSizes(const FReservationConfig& Config, std::size_t Resources, FReservationSlotIndex StableSlots,
										   FReservationStorageSizes& OutSizes) noexcept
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
	const bool bUsesOwnerIndex =
		Config.OwnerLookup != EReservationOwnerLookup::Linear &&
		(Config.OwnerLookup != EReservationOwnerLookup::Auto || StableSlots >= FReservationOwnerIndex::MinAutomaticSlots);
	const auto OwnerBuckets = bUsesOwnerIndex ? FReservationOwnerIndex::BucketCount(StableSlots) : 0;
	OutSizes = {Resources,
				static_cast<std::size_t>(Records),
				static_cast<std::size_t>(Slots),
				Workers,
				bIsParallel ? Resources : 0,
				Config.ExpiryWheelSize,
				StableSlots,
				OwnerBuckets};
	return true;
}
void FReservationProvisioner::ProvisionWorkers(FReservationStorage& Storage, const FReservationStorageSizes& Sizes) noexcept
{
	for (FReservationResourceIndex Resource = 0; Resource < Sizes.AtomicIndices; ++Resource)
	{
		Storage.Published[Resource].store(Resource, std::memory_order_relaxed);
	}
	const auto ScratchSize = Storage.Config.ScratchSlotsPerWorker;
	FReservationResourceIndex FirstRecord = static_cast<FReservationResourceIndex>(Sizes.Keys);
	auto FirstSlot = Storage.StableSlotCount;
	for (std::size_t I = 0; I < Storage.Workers.size(); ++I)
	{
		auto& Arena = Storage.Workers[I];
		Arena.FirstRecord = FirstRecord;
		Arena.FirstSlot = FirstSlot;
		FirstRecord += ScratchSize;
		FirstSlot += ScratchSize;
	}
}
} // namespace Nexus::Reservations
