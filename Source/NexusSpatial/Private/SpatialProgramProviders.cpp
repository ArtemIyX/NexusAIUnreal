#include "Spatial/SpatialProgramProviders.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include "Spatial/INavQuery.h"
#include "Spatial/IPhysicsQuery.h"
#include "Spatial/SpatialExposureRaster.h"
#include "Spatial/SpatialQueryLimits.h"
#include <cmath>
#include <limits>

namespace Nexus::Spatial
{
namespace
{
ESpatialStatus ProjectPoint(INavQuery& Nav, const FSpatialRevision& Revision, const FSpatialPoint& Point,
	double Distance, FSpatialNavLocation& Out) noexcept
{
	if (!FSpatialExposureRaster::Fits(Point) || !std::isfinite(Distance)
		|| Distance <= 0.0 || Distance > FSpatialQueryLimits::MaxCoordinate)
	{
		return ESpatialStatus::InvalidInput;
	}

	const ESpatialStatus Status = Nav.Project(Revision, {Point, Distance}, Out);
	if (Status == ESpatialStatus::Pending
		|| (Status == ESpatialStatus::Ready && (!FSpatialExposureRaster::Fits(Out.Position) || Out.Polygon == 0)))
	{
		return ESpatialStatus::Failed;
	}
	return Status;
}
}

FSpatialProgramProvider::FSpatialProgramProvider(INavQuery* InNav, IPhysicsQuery* InPhysics,
	const FSpatialPathContext& InPath, double InProjectionDistance, double InMaxPathCost,
	std::span<const FSpatialProgramMeasurementExtension> InExtensions) noexcept
	: Nav(InNav), Physics(InPhysics), Path(InPath), ProjectionDistance(InProjectionDistance)
	, MaxPathCost(InMaxPathCost), Extensions(InExtensions)
{
}

FSpatialProgramProvider::~FSpatialProgramProvider()
{
	NEXUS_CHECKF(!RayTicket.IsValid(), "Drain spatial program provider work before releasing the adapter");
}

const FSpatialProgramMeasurementExtension* FSpatialProgramProvider::FindExtension(
	std::uint32_t Id, std::uint16_t Version) const noexcept
{
	if (Id == 0 || Version == 0)
	{
		return nullptr;
	}
	const FSpatialProgramMeasurementExtension* Match = nullptr;
	for (const FSpatialProgramMeasurementExtension& Extension : Extensions)
	{
		if (Extension.Id == Id && Extension.Version == Version)
		{
			if (Match || !Extension.Evaluate)
			{
				return nullptr;
			}
			Match = &Extension;
		}
	}
	return Match;
}

bool FSpatialProgramProvider::Supports(ESpatialProgramOp Op, std::uint32_t Id, std::uint16_t Version) const noexcept
{
	switch (Op)
	{
	case ESpatialProgramOp::Project:
	case ESpatialProgramOp::MeasurePathDistance:
		return Nav != nullptr;
	case ESpatialProgramOp::MeasureVisibility:
		return Physics != nullptr;
	case ESpatialProgramOp::MeasureCustom:
		return FindExtension(Id, Version) != nullptr;
	default:
		return false;
	}
}

ESpatialStatus FSpatialProgramProvider::MeasurePath(const FSpatialProgramWork& Work, FSpatialProgramWorkResult& Out) noexcept
{
	if (!std::isfinite(MaxPathCost) || MaxPathCost < 0.0 || Work.SearchNodeLimit == 0
		|| Work.SearchNodeLimit > FSpatialProgramLimits::MaxSearchNodes)
	{
		return ESpatialStatus::InvalidInput;
	}

	FSpatialNavLocation Origin;
	ESpatialStatus Status = ProjectPoint(*Nav, Work.Revision, Work.Context, ProjectionDistance, Origin);
	FSpatialNavLocation Destination;
	if (Status == ESpatialStatus::Ready)
	{
		Status = ProjectPoint(*Nav, Work.Revision, Work.Candidate, ProjectionDistance, Destination);
	}
	if (Status == ESpatialStatus::Empty)
	{
		Out = {};
		Out.bAvailable = false;
		return ESpatialStatus::Ready;
	}
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}

	const FSpatialReachabilityRequest Request{Origin, {&Destination, 1}, MaxPathCost, Work.SearchNodeLimit, Path};
	Status = Request.Validate(1, Work.Revision);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}

	FSpatialPathResult Result;
	Status = Nav->TestReachability(Work.Revision, Request, {&Result, 1});
	if (Status == ESpatialStatus::Pending)
	{
		return ESpatialStatus::Failed;
	}
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	if (Result.bIsReachable && (!std::isfinite(Result.Distance) || Result.Distance < 0.0))
	{
		return ESpatialStatus::Failed;
	}

	// The navigation interface reports the route, but has no discovered-node counter.
	Out = {};
	Out.SearchNodesUsed = Work.SearchNodeLimit;
	Out.bAvailable = Result.bIsReachable;
	Out.Value = Result.bIsReachable ? Result.Distance : 0.0;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialProgramProvider::Begin(const FSpatialProgramWork& Work, std::uint64_t& Ticket,
	FSpatialProgramWorkResult& Out) noexcept
{
	if (RayTicket.IsValid())
	{
		return ESpatialStatus::Busy;
	}
	if (!Work.Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!Supports(Work.Op, Work.ExtensionId, Work.ExtensionVersion))
	{
		return ESpatialStatus::Unavailable;
	}

	switch (Work.Op)
	{
	case ESpatialProgramOp::Project:
	{
		FSpatialNavLocation Projected;
		const ESpatialStatus Status = ProjectPoint(*Nav, Work.Revision, Work.Candidate, Work.A, Projected);
		if (Status != ESpatialStatus::Ready && Status != ESpatialStatus::Empty)
		{
			return Status;
		}
		Out = {};
		Out.Point = Projected.Position;
		Out.bAvailable = Status == ESpatialStatus::Ready;
		return ESpatialStatus::Ready;
	}
	case ESpatialProgramOp::MeasurePathDistance:
		return MeasurePath(Work, Out);
	case ESpatialProgramOp::MeasureVisibility:
	{
		if (!FSpatialExposureRaster::Fits(Work.Candidate) || !FSpatialExposureRaster::Fits(Work.Context))
		{
			return ESpatialStatus::InvalidInput;
		}
		if (Work.Candidate == Work.Context)
		{
			Out = {};
			Out.Value = 1.0;
			return ESpatialStatus::Ready;
		}
		if (Generation == std::numeric_limits<std::uint64_t>::max())
		{
			return ESpatialStatus::Capacity;
		}
		const FSpatialRay Ray{Work.Candidate, Work.Context};
		FSpatialTicket Pending;
		const ESpatialStatus Status = Physics->SubmitRays({Work.Revision, {&Ray, 1}}, Pending);
		if (Status == ESpatialStatus::Pending && Pending.IsValid())
		{
			RayTicket = Pending;
			bCancelRequested = false;
			Ticket = ++Generation;
			return ESpatialStatus::Pending;
		}
		return Status == ESpatialStatus::Pending || Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty
			? ESpatialStatus::Failed : Status;
	}
	case ESpatialProgramOp::MeasureCustom:
	{
		const FSpatialProgramMeasurementExtension& Extension = *FindExtension(Work.ExtensionId, Work.ExtensionVersion);
		double Value = 0.0;
		const ESpatialStatus Status = Extension.Evaluate(Extension.UserData, Work, Value);
		if (Status == ESpatialStatus::Pending || (Status == ESpatialStatus::Ready && !std::isfinite(Value)))
		{
			return ESpatialStatus::Failed;
		}
		if (Status != ESpatialStatus::Ready && Status != ESpatialStatus::Empty)
		{
			return Status;
		}
		Out = {};
		Out.Value = Status == ESpatialStatus::Ready ? Value : 0.0;
		Out.bAvailable = Status == ESpatialStatus::Ready;
		return ESpatialStatus::Ready;
	}
	default:
		return ESpatialStatus::Unavailable;
	}
}

ESpatialStatus FSpatialProgramProvider::Poll(std::uint64_t Ticket, FSpatialProgramWorkResult& Out) noexcept
{
	if (!RayTicket.IsValid() || Ticket != Generation)
	{
		return ESpatialStatus::InvalidInput;
	}

	FSpatialRayHit Hit;
	const FSpatialPoll Result = Physics->PollRays(RayTicket, {&Hit, 1});
	if (Result.Status == ESpatialStatus::Pending || Result.Status == ESpatialStatus::Capacity)
	{
		return ESpatialStatus::Pending;
	}

	RayTicket = {};
	const bool bWasCancelled = bCancelRequested;
	bCancelRequested = false;
	if (bWasCancelled && (Result.Status == ESpatialStatus::Ready || Result.Status == ESpatialStatus::Cancelled))
	{
		return ESpatialStatus::Cancelled;
	}
	if (Result.Status != ESpatialStatus::Ready)
	{
		return Result.Status;
	}
	if (Result.Count != 1)
	{
		return ESpatialStatus::Failed;
	}

	Out = {};
	Out.Value = Hit.bIsBlocking ? 0.0 : 1.0;
	return ESpatialStatus::Ready;
}

void FSpatialProgramProvider::RequestCancel(std::uint64_t Ticket) noexcept
{
	if (RayTicket.IsValid() && Ticket == Generation && !bCancelRequested)
	{
		bCancelRequested = true;
		Physics->RequestCancel(RayTicket);
	}
}
}
