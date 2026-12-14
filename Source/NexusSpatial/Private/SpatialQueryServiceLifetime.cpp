#include "SpatialQueryServiceState.h"
#include "SpatialTrace.h"
#include "SpatialQueryJobData.h"
#include <algorithm>
#include <limits>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialQueryServiceState::PrepareJobs() noexcept
{
	for (FSpatialQueryServiceSlot& Slot : Slots)
	{
		const ESpatialStatus Prepared = Slot.Job.Prepare();
		if (Prepared != ESpatialStatus::Ready)
		{
			return Prepared;
		}
	}
	return ESpatialStatus::Ready;
}

bool FSpatialQueryServiceState::CanUse(const INavQuery& InNav, const IPhysicsQuery& InPhysics) const noexcept
{
	return !bIsStopping && &Nav == &InNav && &Physics == &InPhysics;
}

bool FSpatialQueryServiceState::HasRevision(const FSpatialRevision& Revision) const noexcept
{
	return Revision.IsValid() && WorldKey == Revision.Key.World && std::ranges::find(Revisions, Revision) != Revisions.end();
}

void FSpatialQueryServiceState::Fence(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryFence);
	for (FSpatialQueryServiceSlot& Slot : Slots)
	{
		if (Slot.Requester != 0 && Slot.Revision.Key == Key && (!Current || Slot.Revision != *Current))
		{
			Slot.bIsStale = true;
		}
	}
}

ESpatialStatus FSpatialQueryServiceState::FindRevisionSlot(const FSpatialTileKey& Key,
	const FSpatialRevision* Current, std::size_t& Out) const noexcept
{
	if (bIsTicking || !Key.IsValid() || (Current && (!Current->IsValid() || Current->Key != Key)))
	{
		return ESpatialStatus::InvalidInput;
	}
	if (bIsStopping)
	{
		return ESpatialStatus::Unavailable;
	}
	if (WorldKey != 0 && Key.World != WorldKey)
	{
		return ESpatialStatus::StaleRevision;
	}
	std::size_t Vacant = Revisions.size();
	for (std::size_t Index = 0; Index < Revisions.size(); ++Index)
	{
		const FSpatialRevision& Revision = Revisions[Index];
		if (Revision.Key == Key)
		{
			if (Current && !Current->CanFollow(Revision))
			{
				return ESpatialStatus::StaleRevision;
			}
			Out = Index;
			return ESpatialStatus::Ready;
		}
		if (Vacant == Revisions.size() && !Revision.IsValid())
		{
			Vacant = Index;
		}
	}
	if (!Current)
	{
		Out = Revisions.size();
		return ESpatialStatus::Ready;
	}
	for (const FSpatialQueryServiceSlot& Slot : Slots)
	{
		if (Slot.Requester != 0 && Slot.Revision.Key == Key && Slot.Revision.Tile == Current->Tile)
		{
			return ESpatialStatus::StaleRevision;
		}
	}
	if (Vacant == Revisions.size())
	{
		return ESpatialStatus::Capacity;
	}
	Out = Vacant;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryServiceState::CanSetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) const noexcept
{
	std::size_t Slot = Revisions.size();
	return FindRevisionSlot(Key, Current, Slot);
}

ESpatialStatus FSpatialQueryServiceState::SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept
{
	std::size_t Slot = Revisions.size();
	const ESpatialStatus Valid = FindRevisionSlot(Key, Current, Slot);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	if (Slot != Revisions.size())
	{
		Revisions[Slot] = Current ? *Current : FSpatialRevision{};
		if (Current)
		{
			WorldKey = Key.World;
		}
		Fence(Key, Current);
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryServiceState::FindSubmissionSlot(const FSpatialQueryServiceRequest& Request, std::size_t& Out) const noexcept
{
	if (bIsTicking || Request.Requester == 0 || Request.Sequence == 0 || !Request.Query.Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (bIsStopping)
	{
		return ESpatialStatus::Unavailable;
	}
	if (!HasRevision(Request.Query.Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	const ESpatialStatus Input = FSpatialQueryJobData::ValidateInput(Request.Query, false);
	if (Input != ESpatialStatus::Ready)
	{
		return Input;
	}
	std::size_t Free = Slots.size();
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		const FSpatialQueryServiceSlot& Slot = Slots[Index];
		if (Slot.Requester == Request.Requester && Slot.Sequence == Request.Sequence)
		{
			return ESpatialStatus::InvalidInput;
		}
		if (Free == Slots.size() && Slot.Requester == 0 && Slot.Generation != std::numeric_limits<std::uint32_t>::max())
		{
			Free = Index;
		}
	}
	if (Free == Slots.size())
	{
		return ESpatialStatus::Capacity;
	}
	Out = Free;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryServiceState::CanSubmit(const FSpatialQueryServiceRequest& Request) const noexcept
{
	std::size_t Slot = Slots.size();
	return FindSubmissionSlot(Request, Slot);
}

ESpatialStatus FSpatialQueryServiceState::Submit(const FSpatialQueryServiceRequest& Request, FSpatialQueryServiceTicket& Out) noexcept
{
	std::size_t Free = Slots.size();
	const ESpatialStatus Admission = FindSubmissionSlot(Request, Free);
	if (Admission != ESpatialStatus::Ready)
	{
		return Admission;
	}
	FSpatialQueryServiceSlot& Slot = Slots[Free];
	const ESpatialStatus Begun = Slot.Job.Begin(Nav, Slot.Port, Request.Query);
	if (Begun != ESpatialStatus::Pending)
	{
		return Begun;
	}
	Slot.Revision = Request.Query.Revision;
	Slot.Requester = Request.Requester;
	Slot.Sequence = Request.Sequence;
	Slot.Priority = Request.Priority;
	Slot.Status = ESpatialStatus::Pending;
	Slot.bIsAdmitted = false;
	Slot.bIsCancelled = false;
	Slot.bIsStale = false;
	Slot.bNeedsOwnNavigation = false;
	Out = {static_cast<std::uint32_t>(Free), ++Slot.Generation};
	return ESpatialStatus::Pending;
}

FSpatialQueryServiceSlot* FSpatialQueryServiceState::Find(FSpatialQueryServiceTicket Ticket) noexcept
{
	if (bIsTicking || !Ticket.IsValid())
	{
		return nullptr;
	}
	FSpatialQueryServiceSlot& Slot = Slots[Ticket.Slot];
	return Slot.Requester != 0 && Slot.Generation == Ticket.Generation ? &Slot : nullptr;
}

ESpatialStatus FSpatialQueryServiceState::RequestCancel(FSpatialQueryServiceTicket Ticket) noexcept
{
	FSpatialQueryServiceSlot* Slot = Find(Ticket);
	if (!Slot)
	{
		return ESpatialStatus::InvalidInput;
	}
	Slot->bIsCancelled = true;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryServiceState::Poll(FSpatialQueryServiceTicket Ticket, FSpatialQueryResult& Out) noexcept
{
	FSpatialQueryServiceSlot* Slot = Find(Ticket);
	if (!Slot)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Slot->Status == ESpatialStatus::Pending)
	{
		return ESpatialStatus::Pending;
	}
	ESpatialStatus Status = Slot->Status;
	if (Slot->bIsStale)
	{
		Status = ESpatialStatus::StaleRevision;
	}
	else if (Slot->bIsCancelled)
	{
		Status = ESpatialStatus::Cancelled;
	}
	if (Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty)
	{
		Out = Slot->Result;
	}
	Slot->Port.ResetAcknowledgedQuery();
	Slot->Requester = 0;
	return Status;
}

void FSpatialQueryServiceState::BeginShutdown() noexcept
{
	if (bIsTicking)
	{
		return;
	}
	bIsStopping = true;
	for (FSpatialQueryServiceSlot& Slot : Slots)
	{
		if (Slot.Requester != 0)
		{
			Slot.bIsCancelled = true;
		}
	}
}

bool FSpatialQueryServiceState::IsDrained() const noexcept
{
	for (const FSpatialQueryServiceRayGroup& Group : Groups)
	{
		if (Group.Ticket.IsValid())
		{
			return false;
		}
	}
	for (const FSpatialQueryServiceSlot& Slot : Slots)
	{
		if (Slot.Requester != 0 && Slot.Status == ESpatialStatus::Pending)
		{
			return false;
		}
	}
	return true;
}
}
