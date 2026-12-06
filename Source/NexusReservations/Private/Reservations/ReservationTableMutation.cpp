#include "Reservations/ReservationTable.h"

#include "ReservationChange.h"
#include "ReservationStateMachine.h"
#include "ReservationStorage.h"
#include "ReservationValidation.h"

#include <limits>

namespace Nexus::Reservations
{
EReservationStatus FReservationTable::TryClaim(
	const FReservationClaimRequest& Request, FReservationHandle& OutHandle) noexcept
{
	const EReservationStatus Phase = CheckMutation(Request.Worker);
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	FReservationTick Deadline = 0;
	if (!FReservationValidation::IsValidKey(Request.Key) || !FReservationValidation::IsValidOwner(Request.Owner)
		|| !ComputeDeadline(Request.LeaseTicks, Deadline))
	{
		return EReservationStatus::InvalidInput;
	}
	const FReservationResourceIndex Resource = FindResource(Request.Key);
	if (Resource == FReservationLimits::InvalidResourceIndex)
	{
		return EReservationStatus::UnknownResource;
	}
	const FReservationChangeResult Result = FReservationStateMachine::Apply(Storage->Edit(Resource),
		{EReservationChangeKind::Claim, Request.Owner, Deadline, Request.Priority}, Storage->GetClock());
	if (Result.Status == EReservationStatus::Acquired || Result.Status == EReservationStatus::AlreadyOwned)
	{
		OutHandle = {Storage->Config.Incarnation, Resource, Result.SlotIndex, Result.Generation};
	}
	return Result.Status;
}

EReservationStatus FReservationTable::Renew(const FReservationRenewRequest& Request) noexcept
{
	const EReservationStatus Phase = CheckMutation(Request.Worker);
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	FReservationTick Deadline = 0;
	if (!FReservationValidation::IsValidOwner(Request.Owner) || !ComputeDeadline(Request.LeaseTicks, Deadline))
	{
		return EReservationStatus::InvalidInput;
	}
	if (!HasValidHandle(Request.Handle))
	{
		return EReservationStatus::StaleHandle;
	}
	return FReservationStateMachine::Apply(Storage->Edit(Request.Handle.ResourceIndex),
		{EReservationChangeKind::Renew, Request.Owner, Deadline, 0, Request.Handle.SlotIndex,
			Request.Handle.Generation},
		Storage->GetClock())
		.Status;
}

EReservationStatus FReservationTable::Release(const FReservationReleaseRequest& Request) noexcept
{
	const EReservationStatus Phase = CheckMutation(Request.Worker);
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	if (!FReservationValidation::IsValidOwner(Request.Owner))
	{
		return EReservationStatus::InvalidInput;
	}
	if (!HasValidHandle(Request.Handle))
	{
		return EReservationStatus::StaleHandle;
	}
	return FReservationStateMachine::Apply(Storage->Edit(Request.Handle.ResourceIndex),
		{EReservationChangeKind::Release, Request.Owner, 0, 0, Request.Handle.SlotIndex, Request.Handle.Generation},
		Storage->GetClock())
		.Status;
}

EReservationStatus FReservationTable::CheckMutation(const FReservationWorker& Worker) const noexcept
{
	if (Storage == nullptr)
	{
		return EReservationStatus::NotInitialized;
	}
	return Worker == FReservationWorker{} ? EReservationStatus::Success : EReservationStatus::WrongPhase;
}

bool FReservationTable::ComputeDeadline(const FReservationTick LeaseTicks, FReservationTick& OutDeadline) const noexcept
{
	const FReservationTick Current = Storage->CurrentTick;
	if (LeaseTicks == 0 || LeaseTicks > Storage->Config.MaxLeaseTicks
		|| LeaseTicks > std::numeric_limits<FReservationTick>::max() - Current)
	{
		return false;
	}
	OutDeadline = Current + LeaseTicks;
	return true;
}

bool FReservationTable::HasValidHandle(const FReservationHandle& Handle) const noexcept
{
	return Handle.Incarnation == Storage->Config.Incarnation && Handle.Generation != 0
		&& Handle.ResourceIndex < Storage->Records.size()
		&& Handle.SlotIndex < Storage->Records[Handle.ResourceIndex].Capacity;
}
}
