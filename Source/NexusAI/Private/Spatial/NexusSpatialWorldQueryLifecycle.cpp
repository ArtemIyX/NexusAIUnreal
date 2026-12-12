#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "SpatialWorldState.h"
#include <limits>

using namespace Nexus::Spatial;

DEFINE_LOG_CATEGORY_STATIC(LogNexusSpatialQueryWorld, Log, All);

ESpatialStatus UNexusSpatialWorldSubsystem::PrepareQueries()
{
	if (State->QueryGeneration != 0)
	{
		return ESpatialStatus::Ready;
	}
	if (State->Queries || NextQueryGeneration == std::numeric_limits<std::uint64_t>::max())
	{
		return ESpatialStatus::Capacity;
	}
	Nexus::RuntimeSupport::TUnique<FSpatialQueryService> Candidate = Nexus::RuntimeSupport::TryMakeUnique<FSpatialQueryService>();
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	const ESpatialStatus Prepared = Candidate->Prepare(*State, *State);
	if (Prepared != ESpatialStatus::Ready)
	{
		return Prepared;
	}
	for (const FSpatialWorldTile& Tile : State->Tiles)
	{
		const FSpatialRevision& Revision = Tile.Observation.Requested;
		if (Tile.bIsRetired || !Revision.IsValid())
		{
			continue;
		}
		const ESpatialStatus Primed = Candidate->SetTileRevision(Tile.Key, &Revision);
		if (Primed != ESpatialStatus::Ready)
		{
			return Primed;
		}
	}
	State->Queries = MoveTemp(Candidate);
#if WITH_EDITOR
	State->DiscardedQueries.fill(FSpatialQueryServiceTicket{});
#endif
	State->QueryGeneration = NextQueryGeneration++;
	return ESpatialStatus::Ready;
}

void UNexusSpatialWorldSubsystem::TickQueries()
{
	if (!State->Queries)
	{
		return;
	}
#if WITH_EDITOR
	for (FSpatialQueryServiceTicket& Ticket : State->DiscardedQueries)
	{
		if (Ticket.IsValid() && State->Queries->RequestCancel(Ticket) != ESpatialStatus::Ready)
		{
			Ticket = {};
		}
	}
#endif
	constexpr FSpatialQueryServiceBudget QueryBudget{4, 2, 64};
	const ESpatialStatus Status = State->Queries->Tick(State->QueryGeneration == 0 ? FSpatialQueryServiceBudget{} : QueryBudget);
	if (Status != ESpatialStatus::Ready)
	{
		UE_LOG(LogNexusSpatialQueryWorld, Error, TEXT("Spatial query service failed to advance its world tick."));
	}
#if WITH_EDITOR
	FSpatialQueryResult Discarded;
	for (FSpatialQueryServiceTicket& Ticket : State->DiscardedQueries)
	{
		if (Ticket.IsValid() && State->Queries->Poll(Ticket, Discarded) != ESpatialStatus::Pending)
		{
			Ticket = {};
		}
	}
#endif
	if (State->QueryGeneration == 0 && State->Queries->IsDrained())
	{
		State->Queries.reset();
	}
}

void UNexusSpatialWorldSubsystem::DrainQueries(FSpatialWorldState& Retiring)
{
	if (!Retiring.Queries)
	{
		return;
	}
	Retiring.Queries->BeginShutdown();
	const ESpatialStatus Status = Retiring.Queries->Tick({});
	if (Status != ESpatialStatus::Ready || !Retiring.Queries->IsDrained())
	{
		UE_LOG(LogNexusSpatialQueryWorld, Error, TEXT("Spatial physics provider failed to acknowledge detached query work during shutdown."));
	}
}
