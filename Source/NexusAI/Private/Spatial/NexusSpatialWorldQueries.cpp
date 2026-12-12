#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Spatial/SpatialWorldQueryRequest.h"
#include "SpatialWorldState.h"
#include "Templates/UnrealTemplate.h"
#include <algorithm>
#include <cmath>

using namespace Nexus::Spatial;

ESpatialStatus UNexusSpatialWorldSubsystem::SubmitQuery(const FSpatialWorldQueryRequest& Request, FSpatialWorldQueryTicket& Out)
{
	constexpr double MaxOriginProjection = 2.0;
	if (!IsInGameThread() || bIsCallingProviders || !Request.Revision.IsValid()
		|| Request.Requester == 0 || Request.Sequence == 0
		|| !FSpatialUnrealCoordinates::Fits(Request.Origin, Request.OriginProjectionDistance)
		|| Request.OriginProjectionDistance > MaxOriginProjection)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Request.Overwatch)
	{
		if (!Request.Overwatch->Definition.IsValid() || Request.Overwatch->GetWeightSum() <= 0.0)
		{
			return ESpatialStatus::InvalidInput;
		}
		for (const FSpatialObservationSample& Sample : Request.Overwatch->Samples)
		{
			if (!FSpatialUnrealCoordinates::Fits(Sample.Aim))
			{
				return ESpatialStatus::InvalidInput;
			}
		}
	}
	else if (!Request.Definition.IsValid() || !FSpatialUnrealCoordinates::Fits(Request.Target))
	{
		return ESpatialStatus::InvalidInput;
	}
	const ESpatialStatus PathStatus = Request.Path.ValidateSource(Request.Revision);
	if (PathStatus != ESpatialStatus::Ready)
	{
		return PathStatus;
	}
	if (Request.ExcludedCover.size() > FSpatialQueryLimits::MaxExcluded)
	{
		return ESpatialStatus::Capacity;
	}
	for (const FSpatialCoverKey& Key : Request.ExcludedCover)
	{
		if (Key.Edge == 0)
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	FSpatialWorldTile* Tile = FindTile(Request.Tile);
	if (!Tile || Tile->Observation.Requested != Request.Revision)
	{
		return ESpatialStatus::StaleRevision;
	}

	FSpatialQueryServiceRequest Candidate;
	Candidate.Query.Revision = Request.Revision;
	Candidate.Query.Definition = Request.Definition;
	Candidate.Query.Origin.Position = Request.Origin;
	Candidate.Query.Target = Request.Target;
	Candidate.Query.TargetObstacle = Request.TargetObstacle;
	Candidate.Query.ExcludedCover = Request.ExcludedCover;
	Candidate.Query.Path = Request.Path;
	Candidate.Query.Overwatch = Request.Overwatch;
	Candidate.Query.bCollectDiagnostics = Request.bCollectDiagnostics;
	Candidate.Requester = Request.Requester;
	Candidate.Sequence = Request.Sequence;
	Candidate.Priority = Request.Priority;
	if (Tile->Observation.Active && Tile->Observation.Active->GetRevision() == Request.Revision)
	{
		Candidate.Query.Cover = Tile->Observation.Active;
	}
	if (Candidate.Query.Overwatch)
	{
		FSpatialOverwatchRequest& Overwatch = *Candidate.Query.Overwatch;
		const bool bHasCurrentTerrain = Tile->Terrain && Tile->Terrain->GetSource() == Request.Revision;
		if (Overwatch.Terrain && (Overwatch.Terrain->GetSource() != Request.Revision || !bHasCurrentTerrain))
		{
			return ESpatialStatus::StaleRevision;
		}
		if (Overwatch.Terrain && Overwatch.Terrain.get() != Tile->Terrain.get()
			&& (Overwatch.Terrain->GetContentId() != Tile->Terrain->GetContentId()
				|| !std::ranges::equal(Overwatch.Terrain->GetBytes(), Tile->Terrain->GetBytes())))
		{
			return ESpatialStatus::InvalidInput;
		}
		if (bHasCurrentTerrain)
		{
			Overwatch.Terrain = Tile->Terrain;
		}
		if (!Overwatch.Terrain && !Candidate.Query.Cover)
		{
			return ESpatialStatus::Unavailable;
		}
	}
	else if (!Candidate.Query.Cover && !Request.Definition.bAllowsNavFallback)
	{
		return ESpatialStatus::Unavailable;
	}

	const ESpatialStatus Prepared = PrepareQueries();
	if (Prepared != ESpatialStatus::Ready)
	{
		return Prepared;
	}
	const ESpatialStatus Admission = State->Queries->CanSubmit(Candidate);
	if (Admission != ESpatialStatus::Ready)
	{
		return Admission;
	}
	ESpatialStatus ContextStatus;
	{
		const TGuardValue<bool> CallingProviders(bIsCallingProviders, true);
		ContextStatus = ResolveQueryContext(Request, *Tile, Candidate);
	}
	FinishProviderCalls();
	if (!State)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (ContextStatus != ESpatialStatus::Ready)
	{
		return ContextStatus;
	}

	FSpatialQueryServiceTicket Ticket;
	const ESpatialStatus Status = State->Queries->Submit(Candidate, Ticket);
	if (Status == ESpatialStatus::Pending)
	{
		if (Candidate.Query.Navigation)
		{
			Tile->QueryNavigation = MoveTemp(Candidate.Query.Navigation);
		}
		Out = {FObjectKey(this), State->QueryGeneration, Ticket};
	}
	return Status;
}

ESpatialStatus UNexusSpatialWorldSubsystem::ResolveQueryContext(const FSpatialWorldQueryRequest& Request,
	const FSpatialWorldTile& Tile, FSpatialQueryServiceRequest& Out)
{
	if (Out.Query.Overwatch || !Out.Query.Cover)
	{
		if (Tile.QueryNavigation && Tile.QueryNavigation->GetRevision() == Request.Revision)
		{
			Out.Query.Navigation = Tile.QueryNavigation;
		}
		if (!Out.Query.Navigation)
		{
			const ESpatialStatus Acquired = State->AcquireTile(Request.Revision, Out.Query.Navigation);
			if (Acquired != ESpatialStatus::Ready)
			{
				return Acquired == ESpatialStatus::Pending || Acquired == ESpatialStatus::Empty
					? ESpatialStatus::Unavailable : Acquired;
			}
			if (!Out.Query.Navigation || Out.Query.Navigation->GetRevision() != Request.Revision)
			{
				return ESpatialStatus::StaleRevision;
			}
		}
	}
	const ESpatialStatus Projected = State->Project(Request.Revision, {Request.Origin, Request.OriginProjectionDistance}, Out.Query.Origin);
	if (Projected != ESpatialStatus::Ready)
	{
		return Projected == ESpatialStatus::Pending ? ESpatialStatus::Unavailable : Projected;
	}
	const FSpatialPoint& Position = Out.Query.Origin.Position;
	if (Out.Query.Origin.Polygon == 0 || !FSpatialUnrealCoordinates::Fits(Position)
		|| std::hypot(Position.X - Request.Origin.X, Position.Y - Request.Origin.Y, Position.Z - Request.Origin.Z)
			> Request.OriginProjectionDistance)
	{
		return ESpatialStatus::Failed;
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus UNexusSpatialWorldSubsystem::ValidateQueryTicket(const FSpatialWorldQueryTicket& Ticket) const
{
	if (!IsInGameThread() || bIsCallingProviders || !Ticket.Ticket.IsValid() || Ticket.ServiceGeneration == 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!State || !State->Queries || !CanContinueProviderCalls() || Ticket.Owner != FObjectKey(this)
		|| Ticket.ServiceGeneration != State->QueryGeneration)
	{
		return ESpatialStatus::StaleRevision;
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus UNexusSpatialWorldSubsystem::PollQuery(const FSpatialWorldQueryTicket& Ticket, FSpatialQueryResult& Out)
{
	const ESpatialStatus Valid = ValidateQueryTicket(Ticket);
	return Valid == ESpatialStatus::Ready ? State->Queries->Poll(Ticket.Ticket, Out) : Valid;
}

ESpatialStatus UNexusSpatialWorldSubsystem::CancelQuery(const FSpatialWorldQueryTicket& Ticket)
{
	const ESpatialStatus Valid = ValidateQueryTicket(Ticket);
	return Valid == ESpatialStatus::Ready ? State->Queries->RequestCancel(Ticket.Ticket) : Valid;
}

#if WITH_EDITOR
ESpatialStatus UNexusSpatialWorldSubsystem::DiscardEditorQuery(const FSpatialWorldQueryTicket& Ticket)
{
	if (!IsInGameThread() || !Ticket.Ticket.IsValid() || Ticket.ServiceGeneration == 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!State || !State->Queries || Ticket.Owner != FObjectKey(this) || Ticket.ServiceGeneration != State->QueryGeneration)
	{
		return ESpatialStatus::StaleRevision;
	}
	FSpatialQueryServiceTicket& Queued = State->DiscardedQueries[Ticket.Ticket.Slot];
	if (!Queued.IsValid() || Queued.Generation <= Ticket.Ticket.Generation)
	{
		Queued = Ticket.Ticket;
	}
	return ESpatialStatus::Ready;
}
#endif

ESpatialStatus UNexusSpatialWorldSubsystem::GetQueryTickStats(FSpatialQueryServiceStats& Out) const
{
	if (!IsInGameThread() || bIsCallingProviders)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!State || !State->Queries || State->QueryGeneration == 0 || !CanContinueProviderCalls())
	{
		return ESpatialStatus::Unavailable;
	}
	Out = State->Queries->GetTickStats();
	return ESpatialStatus::Ready;
}
