#include "SpatialQueryServicePort.h"
#include <algorithm>
#include <limits>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialQueryServicePort::SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept
{
	if (Batch.Rays.empty() || Batch.Rays.size() > Rays.size() || !Batch.Revision.IsValid()
		|| Generation == std::numeric_limits<std::uint32_t>::max())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Count != 0)
	{
		return ESpatialStatus::Capacity;
	}
	std::ranges::copy(Batch.Rays, Rays.begin());
	Revision = Batch.Revision;
	Count = Batch.Rays.size();
	Received = 0;
	Status = ESpatialStatus::Pending;
	bIsCancelled = false;
	Out = {0, ++Generation};
	return ESpatialStatus::Pending;
}

void FSpatialQueryServicePort::ResetAcknowledgedQuery() noexcept
{
	// The job and native groups have both released this port before the public acknowledgement.
	Generation = 0;
}

bool FSpatialQueryServicePort::Owns(FSpatialTicket Ticket) const noexcept
{
	return Count != 0 && Ticket.Slot == 0 && Ticket.Generation == Generation;
}

bool FSpatialQueryServicePort::CanDispatch() const noexcept
{
	return Count != 0 && Status == ESpatialStatus::Pending && !bHasNativeTicket && !bIsCancelled;
}

FSpatialPoll FSpatialQueryServicePort::PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept
{
	if (!Owns(Ticket))
	{
		return {ESpatialStatus::InvalidInput, 0};
	}
	if (Status == ESpatialStatus::Pending)
	{
		return {Status, 0};
	}
	std::size_t Written = 0;
	if (Status == ESpatialStatus::Ready)
	{
		if (Results.size() < Count)
		{
			return {ESpatialStatus::Capacity, 0};
		}
		std::ranges::copy(std::span{Hits}.first(Count), Results.begin());
		Written = Count;
	}
	Count = 0;
	return {Status, Written};
}

void FSpatialQueryServicePort::RequestCancel(FSpatialTicket Ticket) noexcept
{
	if (Owns(Ticket))
	{
		bIsCancelled = true;
		if (!bHasNativeTicket)
		{
			Status = ESpatialStatus::Cancelled;
		}
	}
}

void FSpatialQueryServicePort::Deliver(ESpatialStatus Delivered, std::span<const FSpatialRayHit> Results) noexcept
{
	bHasNativeTicket = false;
	if (bIsCancelled)
	{
		Status = ESpatialStatus::Cancelled;
		return;
	}
	if (Delivered != ESpatialStatus::Ready)
	{
		Status = Delivered;
		return;
	}
	std::ranges::copy(Results, Hits.begin() + Received);
	Received += Results.size();
	if (Received == Count)
	{
		Status = ESpatialStatus::Ready;
	}
}
}
