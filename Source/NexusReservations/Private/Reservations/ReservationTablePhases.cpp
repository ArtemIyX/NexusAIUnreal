#include "Reservations/ReservationTable.h"

#include "ReservationExpiryWheel.h"
#include "ReservationMaintenance.h"
#include "ReservationPublisher.h"
#include "ReservationStorage.h"
#include "ReservationValidation.h"

#include <algorithm>
#include <limits>

namespace Nexus::Reservations
{
EReservationStatus FReservationTable::BeginTick(
	const FReservationTick Tick, const std::span<const FReservationOwner> InvalidatedOwners) noexcept
{
	const EReservationStatus Phase = CheckQuiescence();
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	if (Tick < Storage->CurrentTick
		|| !std::all_of(InvalidatedOwners.begin(), InvalidatedOwners.end(), FReservationValidation::IsValidOwner))
	{
		return EReservationStatus::InvalidInput;
	}
	if (!InvalidatedOwners.empty())
	{
		FReservationMaintenance::RemoveOwners(*Storage, InvalidatedOwners, false);
	}
	FReservationExpiryWheel::Advance(*Storage, Tick);
	Storage->CurrentTick = Tick;
	return EReservationStatus::Success;
}

EReservationStatus FReservationTable::AuditOwners(const std::span<const FReservationOwner> ActiveOwners) noexcept
{
	const EReservationStatus Phase = CheckQuiescence();
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	if (!std::all_of(ActiveOwners.begin(), ActiveOwners.end(), FReservationValidation::IsValidOwner))
	{
		return EReservationStatus::InvalidInput;
	}
	FReservationMaintenance::RemoveOwners(*Storage, ActiveOwners, true);
	return EReservationStatus::Success;
}

EReservationStatus FReservationTable::BeginWorkerPhase(const std::span<FReservationWorker> OutWorkers) noexcept
{
	const EReservationStatus Status = CheckQuiescence();
	if (Status != EReservationStatus::Success)
	{
		return Status;
	}
	if (OutWorkers.size() < Storage->Workers.size())
	{
		return EReservationStatus::InsufficientOutput;
	}
	if (Storage->Phase == std::numeric_limits<FReservationPhase>::max())
	{
		return EReservationStatus::GenerationExhausted;
	}
	++Storage->Phase;
	for (FReservationWorkerIndex Index = 0; Index < Storage->Workers.size(); ++Index)
	{
		Storage->Workers[Index].Stats = {};
		OutWorkers[Index] = {Storage->Config.Incarnation, Storage->Phase, Index};
	}
	Storage->bIsWorkerPhase = true;
	return EReservationStatus::Success;
}

EReservationStatus FReservationTable::EndWorkerPhase() noexcept
{
	if (Storage == nullptr)
	{
		return EReservationStatus::NotInitialized;
	}
	if (!Storage->bIsWorkerPhase)
	{
		return EReservationStatus::WrongPhase;
	}
	if (Storage->Config.Mode == EReservationMode::Parallel)
	{
		FReservationPublisher::Reconcile(*Storage);
	}
	Storage->bIsWorkerPhase = false;
	return EReservationStatus::Success;
}

EReservationStatus FReservationTable::CheckQuiescence() const noexcept
{
	if (Storage == nullptr)
	{
		return EReservationStatus::NotInitialized;
	}
	return Storage->bIsWorkerPhase ? EReservationStatus::WrongPhase : EReservationStatus::Success;
}
}
