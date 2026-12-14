#include "Spatial/SpatialQueryJob.h"
#include "SpatialQueryJobData.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
FSpatialQueryJob::FSpatialQueryJob() noexcept = default;
FSpatialQueryJob::~FSpatialQueryJob() = default;

ESpatialStatus FSpatialQueryJob::Prepare() noexcept
{
	if (!Data)
	{
		Data = RuntimeSupport::TryMakeUnique<FSpatialQueryJobData>();
	}
	return Data ? ESpatialStatus::Ready : ESpatialStatus::AllocationFailure;
}

ESpatialStatus FSpatialQueryJob::Begin(INavQuery& Nav, IPhysicsQuery& Physics, const FSpatialQueryRequest& Request) noexcept
{
	return Data ? Data->Begin(Nav, Physics, Request) : ESpatialStatus::Unavailable;
}

ESpatialStatus FSpatialQueryJob::Advance(const FSpatialRevision& Current, std::size_t DispatchRayQuota, FSpatialQueryResult& Out) noexcept
{
	return Data ? Data->Advance(Current, DispatchRayQuota, Out) : ESpatialStatus::InvalidInput;
}

void FSpatialQueryJob::RequestCancel() noexcept
{
	if (Data)
	{
		Data->Stop(ESpatialStatus::Cancelled);
	}
}

ESpatialQueryStage FSpatialQueryJob::GetStage() const noexcept
{
	return Data ? Data->Stage : ESpatialQueryStage::Idle;
}

FSpatialQueryStats FSpatialQueryJob::GetStats() const noexcept
{
	return Data ? Data->Stats : FSpatialQueryStats{};
}

ESpatialStatus FSpatialQueryJobData::ValidateInput(const FSpatialQueryRequest& Input, bool bNeedsResolvedContext) noexcept
{
	if (!Input.Revision.IsValid() || (bNeedsResolvedContext && Input.Origin.Polygon == 0)
		|| !IsPositionValid(Input.Origin.Position))
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Input.Overwatch ? (!Input.Overwatch->Definition.IsValid() || Input.Overwatch->GetWeightSum() <= 0.0)
		: (!Input.Definition.IsValid() || !IsPositionValid(Input.Target)))
	{
		return ESpatialStatus::InvalidInput;
	}
	const ESpatialStatus PathStatus = Input.Path.ValidateSource(Input.Revision);
	if (PathStatus != ESpatialStatus::Ready)
	{
		return PathStatus;
	}
	if (Input.ExcludedCover.size() > FSpatialQueryLimits::MaxExcluded)
	{
		return ESpatialStatus::Capacity;
	}
	for (const FSpatialCoverKey& Key : Input.ExcludedCover)
	{
		if (Key.Edge == 0)
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	if ((Input.Cover && Input.Cover->GetRevision() != Input.Revision)
		|| (Input.Navigation && Input.Navigation->GetRevision() != Input.Revision)
		|| (Input.Overwatch && Input.Overwatch->Terrain && Input.Overwatch->Terrain->GetSource() != Input.Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Input.Overwatch)
	{
		return (Input.Cover || Input.Overwatch->Terrain) && (!bNeedsResolvedContext || Input.Navigation)
			? ESpatialStatus::Ready : ESpatialStatus::Unavailable;
	}
	if (!Input.Cover && (!Input.Definition.bAllowsNavFallback || (bNeedsResolvedContext && !Input.Navigation)))
	{
		return ESpatialStatus::Unavailable;
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryJobData::Begin(INavQuery& Nav, IPhysicsQuery& QueryPhysics, const FSpatialQueryRequest& Input) noexcept
{
	if (Stage != ESpatialQueryStage::Idle)
	{
		return ESpatialStatus::Capacity;
	}
	const ESpatialStatus Valid = ValidateInput(Input, true);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}

	RuntimeSupport::TShared<FSpatialQueryDiagnostics> Capture;
	if (Input.bCollectDiagnostics)
	{
		Capture = RuntimeSupport::TryMakeShared<FSpatialQueryDiagnostics>();
		if (!Capture)
		{
			return ESpatialStatus::AllocationFailure;
		}
	}
	Initialize(Input, std::move(Capture));
	Navigation = &Nav;
	Physics = &QueryPhysics;
	return ESpatialStatus::Pending;
}

void FSpatialQueryJobData::Initialize(const FSpatialQueryRequest& Input, RuntimeSupport::TShared<FSpatialQueryDiagnostics> Capture) noexcept
{
	PeekResults = {};
	bNeedsPeek = false;
	bPacketBuilding = false;
	ProjectionCount = 0;
	ProjectionCursor = 0;
	bProjectionPrepared = false;
	Diagnostics = std::move(Capture);
	Request = Input;
	std::ranges::copy(Input.ExcludedCover, Excluded.begin());
	Request.ExcludedCover = std::span{Excluded}.first(Input.ExcludedCover.size());


	Stats = {};
	Result = {};
	ResetPacket();
	CandidateCount = 0;
	Cursor = 0;
	StopReason = ESpatialStatus::Pending;
	if (Request.Overwatch)
	{
		ConfigureOverwatch();
	}
	else
	{
		const FSpatialQueryWeights& Weights = Request.Definition.Weights;
		WeightTotal = Request.Definition.Kind == ESpatialQueryKind::FindCover
			? Weights.Coverage + Weights.Protection + Weights.Proximity + Weights.Path : Weights.Sum();
	}
	Stage = ESpatialQueryStage::Generate;
}

bool FSpatialQueryJobData::IsPositionValid(const FSpatialPoint& Point) noexcept
{
	constexpr double Limit = FSpatialQueryLimits::MaxCoordinate;
	return Point.IsFinite() && std::abs(Point.X) <= Limit && std::abs(Point.Y) <= Limit && std::abs(Point.Z) <= Limit;
}

double FSpatialQueryJobData::Distance(const FSpatialPoint& A, const FSpatialPoint& B) noexcept
{
	return std::hypot(A.X - B.X, A.Y - B.Y, A.Z - B.Z);
}

void FSpatialQueryJobData::Stop(ESpatialStatus Reason) noexcept
{
	if (Stage == ESpatialQueryStage::Idle || Stage == ESpatialQueryStage::Drain)
	{
		return;
	}
	Stage = ESpatialQueryStage::Drain;
	StopReason = Reason;
	if (Ticket.IsValid())
	{
		Physics->RequestCancel(Ticket);
	}
}

ESpatialStatus FSpatialQueryJobData::Advance(const FSpatialRevision& Current, std::size_t DispatchRayQuota, FSpatialQueryResult& Out) noexcept
{
	if (Stage == ESpatialQueryStage::Idle)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Current != Request.Revision)
	{
		Stop(ESpatialStatus::StaleRevision);
	}
	ESpatialStatus Status = ESpatialStatus::Pending;
	switch (Stage)
	{
	case ESpatialQueryStage::Generate:
		Status = Generate();
		break;
	case ESpatialQueryStage::Navigation:
		Status = SearchNavigation();
		break;
	case ESpatialQueryStage::Rays:
	case ESpatialQueryStage::Drain:
		Status = RunRays(DispatchRayQuota);
		break;
	case ESpatialQueryStage::Idle:
		return ESpatialStatus::InvalidInput;
	}
	return Status == ESpatialStatus::Pending ? Status : Finish(Status, Out);
}

ESpatialStatus FSpatialQueryJobData::Finish(ESpatialStatus Status, FSpatialQueryResult& Out) noexcept
{
	if (Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty)
	{
		Result.DefinitionId = Request.Definition.Id;
		Result.Revision = Request.Revision;
		if (Request.Overwatch && Request.Overwatch->Terrain)
		{
			Result.TerrainRevision = Request.Overwatch->Terrain->GetSource();
		}
		if (Request.Path.Exposure)
		{
			Result.ExposureRevision = Request.Path.Exposure->GetSource();
		}
		Result.Stats = Stats;
		PublishDiagnostics();
		Out = Result;
		Result.Diagnostics.reset();
	}
	Diagnostics.reset();
	Request = {};
	Navigation = nullptr;
	Physics = nullptr;
	Ticket = {};
	Stage = ESpatialQueryStage::Idle;
	return Status;
}
}
