#include "AIRuntime/RuntimeSpatialProgramSession.h"
#include "Spatial/INavQuery.h"
#include "Spatial/IPhysicsQuery.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::AIRuntime
{
using namespace Spatial;

struct FRuntimeSpatialProgramSession::FState
{
	FState(RuntimeSupport::TShared<INavQuery> InNavigation,
		RuntimeSupport::TShared<IPhysicsQuery> InPhysics, const FSpatialPathContext& Path,
		double ProjectionDistance, double MaxPathCost,
		std::span<const FSpatialProgramMeasurementExtension> InExtensions) noexcept
		: Navigation(std::move(InNavigation)), Physics(std::move(InPhysics)),
		Provider(Navigation.get(), Physics.get(), Path, ProjectionDistance, MaxPathCost,
			std::span{Extensions}.first(InExtensions.size()))
	{
		std::copy(InExtensions.begin(), InExtensions.end(), Extensions.begin());
	}

	RuntimeSupport::TShared<INavQuery> Navigation;
	RuntimeSupport::TShared<IPhysicsQuery> Physics;
	std::array<FSpatialProgramMeasurementExtension, FSpatialProgramLimits::MaxStages> Extensions{};
	FSpatialProgramProvider Provider;
	FSpatialProgramJob Job;
};

FRuntimeSpatialProgramSession::FRuntimeSpatialProgramSession() noexcept = default;

FRuntimeSpatialProgramSession::~FRuntimeSpatialProgramSession()
{
	NEXUS_CHECKF(!bPending, "A spatial program session must be drained before destruction.");
}

ESpatialStatus FRuntimeSpatialProgramSession::Prepare(RuntimeSupport::TShared<INavQuery> Navigation,
	RuntimeSupport::TShared<IPhysicsQuery> Physics, const FSpatialPathContext& Path,
	double ProjectionDistance, double MaxPathCost,
	std::span<const FSpatialProgramMeasurementExtension> Extensions) noexcept
{
	if (bPending)
	{
		return ESpatialStatus::Busy;
	}
	if (!std::isfinite(ProjectionDistance) || ProjectionDistance < 0.0 ||
		!std::isfinite(MaxPathCost) || MaxPathCost < 0.0 || Extensions.size() > FSpatialProgramLimits::MaxStages)
	{
		return ESpatialStatus::InvalidInput;
	}
	auto Prepared = RuntimeSupport::TryMakeUnique<FState>(std::move(Navigation),
		std::move(Physics), Path, ProjectionDistance, MaxPathCost, Extensions);
	if (!Prepared)
	{
		return ESpatialStatus::AllocationFailure;
	}
	const ESpatialStatus Status = Prepared->Job.Prepare();
	if (Status == ESpatialStatus::Ready)
	{
		State = std::move(Prepared);
	}
	return Status;
}

ESpatialStatus FRuntimeSpatialProgramSession::Begin(const FSpatialProgramRequest& Request) noexcept
{
	if (bPending)
	{
		return ESpatialStatus::Busy;
	}
	if (!State)
	{
		return ESpatialStatus::Unavailable;
	}
	const ESpatialStatus Status = State->Job.Begin(&State->Provider, Request);
	bPending = Status == ESpatialStatus::Pending;
	return Status;
}

FSpatialProgramDiagnostic FRuntimeSpatialProgramSession::BeginCooked(std::span<const std::byte> Bytes,
	const FSpatialProgramRequest& Context) noexcept
{
	if (bPending || !State)
	{
		return {bPending ? ESpatialStatus::Busy : ESpatialStatus::Unavailable, 0};
	}
	FSpatialProgramRequest Request = Context;
	const FSpatialProgramDiagnostic Diagnostic = FSpatialProgram::Decode(Bytes, Request.Program);
	if (Diagnostic.Status != ESpatialStatus::Ready)
	{
		return Diagnostic;
	}
	return {Begin(Request), 0};
}

ESpatialStatus FRuntimeSpatialProgramSession::Advance(const FSpatialRevision& Current,
	std::size_t WorkQuota, FSpatialProgramResult& Out) noexcept
{
	if (!State || !bPending)
	{
		return ESpatialStatus::Unavailable;
	}
	const ESpatialStatus Status = State->Job.Advance(Current, WorkQuota, Out);
	bPending = Status == ESpatialStatus::Pending;
	return Status;
}

void FRuntimeSpatialProgramSession::RequestCancel() noexcept
{
	if (bPending)
	{
		State->Job.RequestCancel();
	}
}

ESpatialStatus FRuntimeSpatialProgramSession::Reset() noexcept
{
	if (bPending)
	{
		return ESpatialStatus::Busy;
	}
	State.reset();
	return ESpatialStatus::Ready;
}

std::span<const FSpatialProgramCandidateDiagnostic> FRuntimeSpatialProgramSession::GetDiagnostics() const noexcept
{
	return State ? State->Job.GetDiagnostics() : std::span<const FSpatialProgramCandidateDiagnostic>{};
}
}
