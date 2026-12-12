#include "Spatial/SpatialQueryService.h"
#include "SpatialQueryServiceState.h"

namespace Nexus::Spatial
{
FSpatialQueryService::FSpatialQueryService() noexcept = default;
FSpatialQueryService::~FSpatialQueryService() = default;

ESpatialStatus FSpatialQueryService::Prepare(INavQuery& Nav, IPhysicsQuery& Physics) noexcept
{
	if (State)
	{
		return State->CanUse(Nav, Physics) ? ESpatialStatus::Ready : ESpatialStatus::Unavailable;
	}
	RuntimeSupport::TUnique<FSpatialQueryServiceState> Candidate = RuntimeSupport::TryMakeUnique<FSpatialQueryServiceState>(Nav, Physics);
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	const ESpatialStatus Status = Candidate->PrepareJobs();
	if (Status == ESpatialStatus::Ready)
	{
		State = std::move(Candidate);
	}
	return Status;
}

ESpatialStatus FSpatialQueryService::CanSetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) const noexcept
{
	return State ? State->CanSetTileRevision(Key, Current) : ESpatialStatus::Unavailable;
}

ESpatialStatus FSpatialQueryService::CanSubmit(const FSpatialQueryServiceRequest& Request) const noexcept
{
	return State ? State->CanSubmit(Request) : ESpatialStatus::Unavailable;
}

ESpatialStatus FSpatialQueryService::SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept
{
	return State ? State->SetTileRevision(Key, Current) : ESpatialStatus::Unavailable;
}

ESpatialStatus FSpatialQueryService::Submit(const FSpatialQueryServiceRequest& Request, FSpatialQueryServiceTicket& Out) noexcept
{
	return State ? State->Submit(Request, Out) : ESpatialStatus::Unavailable;
}

ESpatialStatus FSpatialQueryService::RequestCancel(FSpatialQueryServiceTicket Ticket) noexcept
{
	return State ? State->RequestCancel(Ticket) : ESpatialStatus::InvalidInput;
}

ESpatialStatus FSpatialQueryService::Poll(FSpatialQueryServiceTicket Ticket, FSpatialQueryResult& Out) noexcept
{
	return State ? State->Poll(Ticket, Out) : ESpatialStatus::InvalidInput;
}

ESpatialStatus FSpatialQueryService::Tick(const FSpatialQueryServiceBudget& Budget) noexcept
{
	return State ? State->Tick(Budget) : ESpatialStatus::Unavailable;
}

FSpatialQueryServiceStats FSpatialQueryService::GetTickStats() const noexcept
{
	return State ? State->Stats : FSpatialQueryServiceStats{};
}

void FSpatialQueryService::BeginShutdown() noexcept
{
	if (State)
	{
		State->BeginShutdown();
	}
}

bool FSpatialQueryService::IsDrained() const noexcept
{
	return !State || State->IsDrained();
}
}
