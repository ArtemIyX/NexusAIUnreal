#include "Reservations/ReservationTable.h"

#include "ReservationOwnerIndex.h"
#include "ReservationProvisioner.h"
#include "ReservationStorage.h"
#include "ReservationValidation.h"

#include <algorithm>
#include <utility>

namespace Nexus::Reservations
{
FReservationTable::FReservationTable() noexcept = default;
FReservationTable::~FReservationTable() noexcept = default;

EReservationStatus FReservationTable::MeasurePreparation(const FReservationConfig& Config,
														 std::span<const FReservationResourceDefinition> Definitions,
														 FReservationPreparation& OutPreparation) noexcept
{
	if (Config.Incarnation == 0)
	{
		return EReservationStatus::InvalidInput;
	}
	if (!FReservationValidation::IsSupportedConfig(Config) || !FReservationOwnerIndex::IsSupported(Config.OwnerLookup))
	{
		return EReservationStatus::UnsupportedConfiguration;
	}
	return FReservationProvisioner::Measure(Config, Definitions, OutPreparation);
}

EReservationStatus FReservationTable::Initialize(const FReservationConfig& Config,
												 const std::span<const FReservationResourceDefinition> Definitions) noexcept
{
	if (Storage != nullptr && Storage->bIsWorkerPhase)
	{
		return EReservationStatus::WrongPhase;
	}
	if (Config.Incarnation == 0 || (Storage != nullptr && Storage->Config.Incarnation == Config.Incarnation))
	{
		return EReservationStatus::InvalidInput;
	}
	FReservationPreparation Capacity;
	const auto Measured = MeasurePreparation(Config, Definitions, Capacity);
	if (Measured != EReservationStatus::Success)
	{
		return Measured;
	}

	auto Pending = RuntimeSupport::TryMakeUnique<FReservationStorage>();
	if (!Pending)
	{
		return EReservationStatus::AllocationFailure;
	}
	const EReservationStatus Status = FReservationProvisioner::Prepare(Config, Definitions, *Pending);
	if (Status == EReservationStatus::Success)
	{
		Storage = std::move(Pending);
	}
	return Status;
}

FReservationResourceIndex FReservationTable::FindResource(const FReservationKey& Key) const noexcept
{
	const auto& Keys = Storage->Keys;
	if (Keys.empty())
	{
		return FReservationLimits::InvalidResourceIndex;
	}
	const auto Found = std::lower_bound(Keys.begin(), Keys.end(), Key, FReservationValidation::LessKey);
	return Found != Keys.end() && *Found == Key ? static_cast<FReservationResourceIndex>(Found - Keys.begin())
												: FReservationLimits::InvalidResourceIndex;
}

FReservationTick FReservationTable::GetCurrentTick() const noexcept
{
	return Storage == nullptr ? 0 : Storage->CurrentTick;
}

FReservationResourceIndex FReservationTable::GetResourceCount() const noexcept
{
	return Storage == nullptr ? 0 : static_cast<FReservationResourceIndex>(Storage->Keys.size());
}

FReservationSlotIndex FReservationTable::GetSlotCount() const noexcept
{
	return Storage == nullptr ? 0 : Storage->StableSlotCount;
}

std::size_t FReservationTable::GetEstimatedStorageBytes() const noexcept
{
	if (Storage == nullptr)
	{
		return sizeof(*this);
	}
	return sizeof(*this) + sizeof(FReservationStorage) + Storage->Keys.capacity() * sizeof(FReservationKey) +
		   Storage->Records.capacity() * sizeof(FReservationRecord) + Storage->Slots.capacity() * sizeof(FReservationSlot) +
		   Storage->Workers.capacity() * sizeof(FReservationWorkerArena) + Storage->ExpiryHeads.capacity() * sizeof(FReservationSlotIndex) +
		   Storage->ExpiryEntries.capacity() * sizeof(FReservationExpiryEntry) +
		   Storage->OwnerBuckets.capacity() * sizeof(FReservationOwnerBucket) +
		   Storage->Published.capacity() * sizeof(FReservationStorage::FPublishedIndex);
}
} // namespace Nexus::Reservations
