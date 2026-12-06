#include "Reservations/ReservationTable.h"

#include "ReservationOwnerIndex.h"
#include "ReservationProvisioner.h"
#include "ReservationStorage.h"
#include "ReservationValidation.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace Nexus::Reservations
{
FReservationTable::FReservationTable() = default;
FReservationTable::~FReservationTable() = default;

EReservationStatus FReservationTable::Initialize(
	const FReservationConfig& Config, const std::span<const FReservationResourceDefinition> Definitions)
{
	if (Storage != nullptr && Storage->bIsWorkerPhase)
	{
		return EReservationStatus::WrongPhase;
	}
	if (Config.Incarnation == 0 || (Storage != nullptr && Storage->Config.Incarnation == Config.Incarnation))
	{
		return EReservationStatus::InvalidInput;
	}
	if (!FReservationValidation::IsSupportedConfig(Config) || !FReservationOwnerIndex::IsSupported(Config.OwnerLookup))
	{
		return EReservationStatus::UnsupportedConfiguration;
	}
	std::unique_ptr<FReservationStorage> Pending = std::make_unique<FReservationStorage>();
	const EReservationStatus Status = FReservationProvisioner::Prepare(Config, Definitions, *Pending);
	if (Status == EReservationStatus::Success)
	{
		Storage = std::move(Pending);
	}
	return Status;
}

FReservationResourceIndex FReservationTable::FindResource(const FReservationKey& Key) const noexcept
{
	const std::vector<FReservationKey>& Keys = Storage->Keys;
	const std::vector<FReservationKey>::const_iterator Found =
		std::lower_bound(Keys.begin(), Keys.end(), Key, FReservationValidation::LessKey);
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
	return sizeof(*this) + sizeof(FReservationStorage) + Storage->Keys.capacity() * sizeof(FReservationKey)
		 + Storage->Records.capacity() * sizeof(FReservationRecord)
		 + Storage->Slots.capacity() * sizeof(FReservationSlot)
		 + Storage->Workers.capacity() * sizeof(FReservationWorkerArena)
		 + Storage->ExpiryHeads.capacity() * sizeof(FReservationSlotIndex)
		 + Storage->ExpiryEntries.capacity() * sizeof(FReservationExpiryEntry)
		 + Storage->OwnerBuckets.capacity() * sizeof(FReservationOwnerBucket)
		 + (Storage->Published == nullptr ? 0 : Storage->Keys.size() * sizeof(FReservationStorage::FPublishedIndex));
}
}
