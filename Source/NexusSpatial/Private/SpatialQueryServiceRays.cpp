#include "SpatialQueryServiceState.h"
#include "SpatialTrace.h"
#include <algorithm>

namespace Nexus::Spatial
{
FSpatialQueryServiceRayGroup* FSpatialQueryServiceState::FindFreeGroup() noexcept
{
	for (FSpatialQueryServiceRayGroup& Group : Groups)
	{
		if (!Group.Ticket.IsValid())
		{
			return &Group;
		}
	}
	return nullptr;
}

void FSpatialQueryServiceState::GatherRayGroup(FSpatialQueryServiceRayGroup& Group, std::size_t Begin) noexcept
{
	static_assert(FSpatialQueryServiceLimits::MaxSlots * FSpatialQueryServiceLimits::MaxRaysPerMember <= FSpatialLimits::MaxRays);
	Group = {};
	const std::span<const std::size_t> RemainingSlots = OrderedSlots().subspan(Begin);
	Group.Revision = Slots[RemainingSlots.front()].Port.Revision;
	for (std::size_t Index : RemainingSlots)
	{
		FSpatialQueryServicePort& Port = Slots[Index].Port;
		const std::size_t Count = RayGrants[Index];
		if (Count == 0 || !Port.CanDispatch() || Port.Revision != Group.Revision)
		{
			continue;
		}
		std::ranges::copy(std::span{Port.Rays}.subspan(Port.Received, Count), NativeRays.begin() + Group.RayCount);
		Group.Members[Group.MemberCount++] = {Index, Group.RayCount, Count};
		Group.RayCount += Count;
		RayGrants[Index] = 0;
	}
}

void FSpatialQueryServiceState::DispatchGroups() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryDispatch);
	const std::span<const std::size_t> Ordered = OrderedSlots();
	for (std::size_t Position = 0; Position < Ordered.size(); ++Position)
	{
		if (RayGrants[Ordered[Position]] == 0)
		{
			continue;
		}
		FSpatialQueryServiceRayGroup* Group = FindFreeGroup();
		if (!Group)
		{
			return;
		}
		GatherRayGroup(*Group, Position);
		const FSpatialRayBatch Batch{Group->Revision, std::span{NativeRays}.first(Group->RayCount)};
		const ESpatialStatus Status = Physics.SubmitRays(Batch, Group->Ticket);
		if (Status == ESpatialStatus::Capacity)
		{
			return;
		}
		if (Status == ESpatialStatus::Pending && Group->Ticket.IsValid())
		{
			for (const FSpatialQueryServiceRayMember& Member : std::span{Group->Members}.first(Group->MemberCount))
			{
				Slots[Member.Slot].Port.bHasNativeTicket = true;
			}
			Stats.RaysDispatched += Group->RayCount;
			Stats.PhysicsMembers += Group->MemberCount;
			++Stats.PhysicsBatches;
		}
		else
		{
			const bool bIsProtocolError = Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty
				|| Status == ESpatialStatus::Pending;
			DeliverGroup(*Group, bIsProtocolError ? ESpatialStatus::Failed : Status);
		}
	}
}

void FSpatialQueryServiceState::PollGroups() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryDrain);
	for (FSpatialQueryServiceRayGroup& Group : Groups)
	{
		if (!Group.Ticket.IsValid())
		{
			continue;
		}
		bool bAllRetired = true;
		for (const FSpatialQueryServiceRayMember& Member : std::span{Group.Members}.first(Group.MemberCount))
		{
			bAllRetired &= Slots[Member.Slot].Port.bIsCancelled;
		}
		if (bAllRetired && !Group.bCancelIssued)
		{
			Physics.RequestCancel(Group.Ticket);
			Group.bCancelIssued = true;
		}
		const FSpatialPoll Poll = Physics.PollRays(Group.Ticket, std::span{NativeHits}.first(Group.RayCount));
		if (Poll.Status == ESpatialStatus::Pending)
		{
			continue;
		}
		if (Poll.Status == ESpatialStatus::Capacity)
		{
			Group.bHasPollFailure = true;
			if (!Group.bCancelIssued)
			{
				Physics.RequestCancel(Group.Ticket);
				Group.bCancelIssued = true;
			}
			continue;
		}
		const bool bMalformed = Group.bHasPollFailure || Poll.Status == ESpatialStatus::Empty
			|| (Poll.Status == ESpatialStatus::Ready && Poll.Count != Group.RayCount);
		DeliverGroup(Group, bMalformed ? ESpatialStatus::Failed : Poll.Status);
		++Stats.PhysicsDrained;
	}
}

void FSpatialQueryServiceState::DeliverGroup(FSpatialQueryServiceRayGroup& Group, ESpatialStatus Status) noexcept
{
	for (const FSpatialQueryServiceRayMember& Member : std::span{Group.Members}.first(Group.MemberCount))
	{
		FSpatialQueryServicePort& Port = Slots[Member.Slot].Port;
		Port.Deliver(Status, std::span{NativeHits}.subspan(Member.Offset, Member.Count));
	}
	Group = {};
}
}
