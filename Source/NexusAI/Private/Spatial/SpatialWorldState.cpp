#include "SpatialWorldState.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"

namespace Nexus::Spatial
{
ESpatialStatus FSpatialWorldState::AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept
{
	return Host.CanContinueProviderCalls() ? Navigation->AcquireTile(Revision, Out) : ESpatialStatus::StaleRevision;
}

ESpatialStatus FSpatialWorldState::Project(const FSpatialRevision& Revision,
	const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept
{
	return Host.CanContinueProviderCalls() ? Navigation->Project(Revision, Request, Out) : ESpatialStatus::StaleRevision;
}

ESpatialStatus FSpatialWorldState::TestReachability(const FSpatialRevision& Revision,
	const FSpatialReachabilityRequest& Request, std::span<FSpatialPathResult> Results) noexcept
{
	return Host.CanContinueProviderCalls()
		? Navigation->TestReachability(Revision, Request, Results) : ESpatialStatus::StaleRevision;
}

ESpatialStatus FSpatialWorldState::SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept
{
	return Host.CanContinueProviderCalls() ? Physics->SubmitRays(Batch, Out) : ESpatialStatus::StaleRevision;
}

FSpatialPoll FSpatialWorldState::PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept
{
	if (bIsDraining || Host.CanContinueProviderCalls())
	{
		return Physics->PollRays(Ticket, Results);
	}
	return {ESpatialStatus::Pending, 0};
}

void FSpatialWorldState::RequestCancel(FSpatialTicket Ticket) noexcept
{
	if (bIsDraining || Host.CanContinueProviderCalls())
	{
		Physics->RequestCancel(Ticket);
	}
}
}
