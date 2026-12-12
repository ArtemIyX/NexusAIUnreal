#include "SpatialQueryTestScene.h"
#include "Spatial/SpatialCoverGenerator.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include <array>
#include <utility>

namespace Nexus::Spatial::Tests
{
bool FSpatialQueryTestScene::Build(bool bIsCoverInputReversed) noexcept
{
	std::array<FSpatialBoundary, 2> Edges{{
		{South.Edge, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle},
		{North.Edge, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle}}};
	if (bIsCoverInputReversed)
	{
		std::swap(Edges[0], Edges[1]);
	}
	Physics.Publish(Initial);
	Physics.EnableCoverScene();
	return Nav.Publish(Initial, {}) == ESpatialStatus::Ready && Generate(EmptyCover, ESpatialStatus::Empty)
		&& Nav.Publish(Initial, Edges) == ESpatialStatus::Ready && Generate(Cover, ESpatialStatus::Ready)
		&& Nav.AcquireTile(Initial, Navigation) == ESpatialStatus::Ready && Cover && Cover->GetPoints().size() == Edges.size();
}

bool FSpatialQueryTestScene::RebuildSparseFan(FSpatialCoverLease& Out) noexcept
{
	Physics.RestrictCoverFanToAxis();
	return Generate(Out, ESpatialStatus::Ready);
}

bool FSpatialQueryTestScene::Generate(FSpatialCoverLease& Out, ESpatialStatus Expected) noexcept
{
	FSpatialCoverGenerator Job;
	FSpatialCoverSettings Settings;
	Settings.Spacing = 1.0;
	if (Job.Prepare(Settings) != ESpatialStatus::Ready || Job.Begin(Nav, Physics, Initial) != ESpatialStatus::Pending)
	{
		return false;
	}
	for (std::size_t Step = 0; Step < FSpatialCoverLimits::MaxSamples + 1; ++Step)
	{
		const ESpatialStatus Status = Job.Advance(Initial, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status == Expected;
		}
		Physics.Finish();
	}
	return false;
}

FSpatialQueryRequest FSpatialQueryTestScene::Input() const noexcept
{
	FSpatialQueryRequest Request;
	Request.Definition.Id = 23;
	Request.Definition.Radius = 3.0;
	Request.Definition.TopK = 1;
	Request.Definition.ResultLimit = 1;
	Request.Definition.Weights = {1, 0, 1, 0, 0};
	Request.Revision = Initial;
	Request.Origin = {{-0.35, -0.5, 0}, 2};
	Request.Target = {4, 0, 0.65};
	Request.Cover = Cover;
	Request.Navigation = Navigation;
	return Request;
}

ESpatialStatus FSpatialQueryTestScene::Complete(FSpatialQueryJob& Job, FSpatialFakePhysics& Provider,
	const FSpatialRevision& Revision, FSpatialQueryResult& Out, std::size_t Quota) noexcept
{
	for (std::size_t Step = 0; Step <= FSpatialQueryLimits::MaxRays + 2; ++Step)
	{
		const ESpatialStatus Status = Job.Advance(Revision, Quota, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status;
		}
		Provider.Finish();
	}
	return ESpatialStatus::Failed;
}

ESpatialStatus FSpatialQueryTestScene::Run(const FSpatialQueryRequest& Request, FSpatialQueryResult& Out) noexcept
{
	using FCppAllocation = Attention::Tests::FAttentionAllocationProbe;
	using FRuntimeAllocation = RuntimeSupport::FFallibleAllocation;
	FSpatialQueryJob Job;
	if (Job.Prepare() != ESpatialStatus::Ready)
	{
		return ESpatialStatus::AllocationFailure;
	}
	const std::size_t BeforeCpp = FCppAllocation::GetCount();
	const std::size_t BeforeRuntime = FRuntimeAllocation::AllocationAttempts();
	const ESpatialStatus Begun = Job.Begin(Nav, Physics, Request);
	const ESpatialStatus Status = Begun == ESpatialStatus::Pending ? Complete(Job, Physics, Request.Revision, Out) : Begun;
	return FCppAllocation::GetCount() == BeforeCpp && FRuntimeAllocation::AllocationAttempts() == BeforeRuntime
		? Status : ESpatialStatus::Failed;
}
}
