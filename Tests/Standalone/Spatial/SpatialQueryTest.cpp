#include "SpatialQueryTestScene.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cstdio>
#include <limits>

namespace Nexus::Spatial::Tests
{
class FSpatialQueryTest
{
public:
	[[nodiscard]] static bool CheckRanking() noexcept;
	[[nodiscard]] static bool CheckFiringPoses() noexcept;
	[[nodiscard]] static bool CheckFallback() noexcept;
	[[nodiscard]] static bool CheckWeightedFallback() noexcept;
	[[nodiscard]] static bool CheckBudgetsAndValidation() noexcept;
	[[nodiscard]] static bool CheckDrain(bool bIsStale) noexcept;
	[[nodiscard]] static bool CheckRaySlices() noexcept;
	[[nodiscard]] static bool CheckResultReuse() noexcept;
	[[nodiscard]] static bool CheckCoverage() noexcept;
	[[nodiscard]] static bool CheckDiagnostics() noexcept;
	[[nodiscard]] static bool CheckPartialRayDiagnostics() noexcept;
};

bool FSpatialQueryTest::CheckRanking() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	FSpatialQueryResult Pruned;
	FSpatialQueryResult Exhaustive;
	if (Scene.Run(Request, Pruned) != ESpatialStatus::Ready || Pruned.Count != 1
		|| Pruned.Rows[0].Key.Point != Scene.South || Pruned.Rows[0].Score != 1.0
		|| Pruned.Stats.NavSearches != 1 || Pruned.Stats.BoundPruned != 1 || Pruned.Stats.RaysSubmitted != 1)
	{
		return false;
	}
	Request.Definition.ResultLimit = 2;
	if (Scene.Run(Request, Exhaustive) != ESpatialStatus::Ready || Exhaustive.Count != 2
		|| Exhaustive.Rows[0].Key != Pruned.Rows[0].Key || Exhaustive.Rows[0].Score != Pruned.Rows[0].Score
		|| Exhaustive.Rows[1].Key.Point != Scene.North || Exhaustive.Stats.RaysSubmitted != 2)
	{
		return false;
	}
	Request.Origin.Position.Y = 0.0;
	Request.Definition.ResultLimit = 1;
	if (Scene.Run(Request, Pruned) != ESpatialStatus::Ready || Pruned.Count != 1
		|| Pruned.Rows[0].Key.Point != Scene.North || Pruned.Stats.BoundPruned != 1)
	{
		return false;
	}
	Request = Scene.Input();
	Scene.Physics.DropQueryShelterSouthOf(Request.Target, 0.0);
	return Scene.Run(Request, Pruned) == ESpatialStatus::Ready && Pruned.Count == 1
		&& Pruned.Rows[0].Key.Point == Scene.North && Pruned.Stats.RayRejected == 1 && Pruned.Stats.RaysSubmitted == 2;
}

bool FSpatialQueryTest::CheckFiringPoses() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Definition.Weights = {0, 0, 0, 0, 1};
	const std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Request.ExcludedCover = Excluded;
	FSpatialQueryResult Result;
	if (Scene.Run(Request, Result) != ESpatialStatus::Ready || Result.Count != 1
		|| Result.Rows[0].Key.Point != Scene.North || Result.Rows[0].Pose != ESpatialQueryPose::PeekLeft
		|| Result.Rows[0].Eye.Y <= 1.0 || Result.Rows[0].Score != 1.0)
	{
		return false;
	}
	Scene.Physics.BlockLateralPath(0.3);
	if (Scene.Run(Request, Result) != ESpatialStatus::Ready || Result.Count != 1
		|| Result.Rows[0].Key.Point != Scene.North || Result.Rows[0].Pose != ESpatialQueryPose::PeekOver
		|| Result.Rows[0].Eye.Z != 1.25 || Result.Rows[0].Score != 0.75)
	{
		return false;
	}
	Scene.Physics.BlockLateralPath(0.0);
	Scene.Nav.SeparateNorthStrip();
	return Scene.Run(Request, Result) == ESpatialStatus::Ready && Result.Count == 1
		&& Result.Rows[0].Pose == ESpatialQueryPose::PeekOver && Result.Stats.RaysSubmitted == 3;
}

bool FSpatialQueryTest::CheckFallback() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	FSpatialQueryResult Result;
	Result.DefinitionId = Scene.ResultSentinel;
	Request.Cover.reset();
	if (Scene.Run(Request, Result) != ESpatialStatus::Unavailable || Result.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Request.Definition.bAllowsNavFallback = true;
	Request.Cover = Scene.EmptyCover;
	if (Scene.Run(Request, Result) != ESpatialStatus::Empty || Result.Count != 0
		|| Result.Stats.Generated != 0 || Result.Stats.Projections != 0)
	{
		return false;
	}
	Request.Cover.reset();
	Request.Origin = {{-2.0, 0, 0}, 2};
	Request.Target = {-2, 0, 3};
	Request.Definition.Radius = 1.0;
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Definition.Weights = {0, 0, 0, 0, 1};
	if (Scene.Run(Request, Result) != ESpatialStatus::Empty || Result.Count != 0)
	{
		return false;
	}
	Request.Definition.MinCoverage = 0.0;
	const ESpatialStatus Fallback = Scene.Run(Request, Result);
	if (Fallback != ESpatialStatus::Ready || Result.Count != 1 || Result.Rows[0].Key.Source != ESpatialQuerySource::NavRing
		|| Result.Rows[0].Key.Point.Sample != 0 || Result.Rows[0].Pose != ESpatialQueryPose::Upright
		|| Result.Rows[0].Score != 0.5 || Result.Stats.NavSearches != 1 || Result.Stats.Projections != 16)
	{
		return false;
	}
	Request.Origin.Position = {-0.65, 0.5, 0};
	Request.Target = {4, 0.5, 0.65};
	Request.Definition.Radius = 0.4;
	Request.Definition.MinCoverage = 0.6;
	Request.Definition.Weights = {1, 0, 0, 0, 1};
	return Scene.Run(Request, Result) == ESpatialStatus::Ready && Result.Count == 1
		&& Result.Rows[0].Pose == ESpatialQueryPose::Upright && Result.Rows[0].Score == 0.75;
}

bool FSpatialQueryTest::CheckWeightedFallback() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	Request.Cover.reset();
	Request.Origin.Position = {-0.65, 1.0, 0};
	Request.Target = {4, 1.0, 0.65};
	Request.Definition.bAllowsNavFallback = true;
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Definition.Radius = 0.4;
	Request.Definition.MinCoverage = 0.0;
	Request.Definition.Weights = {1, 0, 0, 0, 1};
	Request.Definition.ResultLimit = FSpatialQueryLimits::MaxResults;
	FSpatialQueryResult Exhaustive;
	if (Scene.Run(Request, Exhaustive) != ESpatialStatus::Ready || Exhaustive.Count < 2
		|| Exhaustive.Rows[0].Score != 0.75 || Exhaustive.Rows[Exhaustive.Count - 1].Score != 0.25)
	{
		return false;
	}
	FSpatialQueryResult Best;
	Request.Definition.ResultLimit = 1;
	return Scene.Run(Request, Best) == ESpatialStatus::Ready && Best.Count == 1
		&& Best.Rows[0].Key == Exhaustive.Rows[0].Key && Best.Rows[0].Score == Exhaustive.Rows[0].Score;
}

bool FSpatialQueryTest::CheckBudgetsAndValidation() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	FSpatialQueryResult Result;
	Result.DefinitionId = Scene.ResultSentinel;
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		FSpatialQueryJob Job;
		if (Job.Prepare() != ESpatialStatus::AllocationFailure || Job.GetStage() != ESpatialQueryStage::Idle)
		{
			return false;
		}
	}
	Request.Definition.Weights.Coverage = std::numeric_limits<double>::quiet_NaN();
	if (Scene.Run(Request, Result) != ESpatialStatus::InvalidInput || Result.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Request = Scene.Input();
	Request.Revision = Scene.Updated;
	if (Scene.Run(Request, Result) != ESpatialStatus::StaleRevision || Result.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Request = Scene.Input();
	Request.Definition.SearchNodeLimit = 1;
	if (Scene.Run(Request, Result) != ESpatialStatus::SearchBudgetExhausted || Result.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Request = Scene.Input();
	Request.Definition.CandidateLimit = 1;
	if (Scene.Run(Request, Result) != ESpatialStatus::Capacity || Result.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Request = Scene.Input();
	Request.Definition.RayLimit = 1;
	FSpatialQueryResult Proven;
	if (Scene.Run(Request, Proven) != ESpatialStatus::Ready || Proven.Count != 1 || Proven.Rows[0].Key.Point != Scene.South)
	{
		return false;
	}
	Scene.Physics.DropQueryShelterSouthOf(Request.Target, 0.0);
	return Scene.Run(Request, Result) == ESpatialStatus::RayBudgetExhausted && Result.DefinitionId == Scene.ResultSentinel;
}

bool FSpatialQueryTest::CheckDrain(bool bIsStale) noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	std::array<FSpatialCoverKey, 1> Excluded{Scene.North};
	Request.ExcludedCover = Excluded;
	FSpatialQueryJob Job;
	FSpatialQueryResult Result;
	Result.DefinitionId = Scene.ResultSentinel;
	if (Job.Prepare() != ESpatialStatus::Ready || Job.Begin(Scene.Nav, Scene.Physics, Request) != ESpatialStatus::Pending)
	{
		return false;
	}
	Excluded[0] = Scene.South;
	Request.Cover.reset();
	Scene.Cover.reset();
	const FSpatialRevision Current = Scene.Initial;
	if (Job.Advance(Current, 0, Result) != ESpatialStatus::Pending || Job.GetStats().CheapQualified != 1
		|| Job.Advance(Current, 0, Result) != ESpatialStatus::Pending || Job.GetStage() != ESpatialQueryStage::Rays
		|| Job.Advance(Current, 0, Result) != ESpatialStatus::Pending || Job.GetStats().RaysSubmitted != 0
		|| Job.Advance(Current, 1, Result) != ESpatialStatus::Pending || Job.GetStats().RaysSubmitted != 1)
	{
		return false;
	}
	if (!bIsStale)
	{
		Job.RequestCancel();
		Job.RequestCancel();
	}
	const FSpatialRevision& DrainRevision = bIsStale ? Scene.Updated : Current;
	if (Job.Advance(DrainRevision, 0, Result) != ESpatialStatus::Pending || Job.GetStage() != ESpatialQueryStage::Drain
		|| Result.DefinitionId != Scene.ResultSentinel || Scene.Physics.GetRetainedRevision() != Current)
	{
		return false;
	}
	Scene.Physics.Finish();
	return Job.Advance(DrainRevision, 0, Result) == (bIsStale ? ESpatialStatus::StaleRevision : ESpatialStatus::Cancelled)
		&& Job.GetStage() == ESpatialQueryStage::Idle && Result.DefinitionId == Scene.ResultSentinel
		&& !Scene.Physics.GetRetainedRevision().IsValid();
}
bool FSpatialQueryTest::CheckRaySlices() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	const std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Request.ExcludedCover = Excluded;
	FSpatialQueryResult Full;
	if (Scene.Run(Request, Full) != ESpatialStatus::Ready || Full.Count != 1 || Full.Stats.RaysSubmitted < 2)
	{
		return false;
	}

	FSpatialQueryJob Job;
	FSpatialQueryResult Sliced;
	const FSpatialRevision Current = Scene.Initial;
	if (Job.Prepare() != ESpatialStatus::Ready || Job.Begin(Scene.Nav, Scene.Physics, Request) != ESpatialStatus::Pending
		|| Job.Advance(Current, 0, Sliced) != ESpatialStatus::Pending
		|| Job.Advance(Current, 0, Sliced) != ESpatialStatus::Pending)
	{
		return false;
	}
	constexpr std::array<FSpatialRay, 1> BusyRay{{{{-1, 0, 1}, {1, 0, 1}}}};
	FSpatialTicket Busy;
	if (Scene.Physics.SubmitRays({Current, BusyRay}, Busy) != ESpatialStatus::Pending
		|| Job.Advance(Current, 1, Sliced) != ESpatialStatus::Pending)
	{
		return false;
	}
	const std::size_t PreparedProjections = Job.GetStats().Projections;
	if (PreparedProjections == 0 || Job.GetStats().RaysSubmitted != 0
		|| Job.Advance(Current, 1, Sliced) != ESpatialStatus::Pending
		|| Job.Advance(Current, 0, Sliced) != ESpatialStatus::Pending
		|| Job.GetStats().Projections != PreparedProjections)
	{
		return false;
	}
	std::array<FSpatialRayHit, BusyRay.size()> Unused;
	Scene.Physics.Finish();
	if (Scene.Physics.PollRays(Busy, Unused).Status != ESpatialStatus::Ready
		|| Job.Advance(Current, 1, Sliced) != ESpatialStatus::Pending || Job.GetStats().RaysSubmitted != 1
		|| Job.Advance(Current, 0, Sliced) != ESpatialStatus::Pending || Job.GetStats().RayEvaluated != 0)
	{
		return false;
	}
	Scene.Physics.Finish();
	if (Job.Advance(Current, 0, Sliced) != ESpatialStatus::Pending || Job.GetStats().RaysSubmitted != 1
		|| Job.GetStats().RayEvaluated != 0 || Scene.Physics.GetRetainedRevision().IsValid())
	{
		return false;
	}
	return Scene.Complete(Job, Scene.Physics, Current, Sliced, 1) == ESpatialStatus::Ready && Sliced.Count == Full.Count
		&& Sliced.Rows[0].Key == Full.Rows[0].Key && Sliced.Rows[0].Score == Full.Rows[0].Score
		&& Sliced.Rows[0].Pose == Full.Rows[0].Pose && Sliced.Rows[0].Eye == Full.Rows[0].Eye
		&& Sliced.Stats.RaysSubmitted == Full.Stats.RaysSubmitted && Sliced.Stats.RayPackets == Sliced.Stats.RaysSubmitted
		&& Sliced.Stats.Projections == PreparedProjections;
}

bool FSpatialQueryTest::CheckResultReuse() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryJob Job;
	FSpatialQueryResult Result;
	FSpatialQueryRequest Request = Scene.Input();
	Request.Definition.ResultLimit = 2;
	if (Job.Prepare() != ESpatialStatus::Ready || Job.Begin(Scene.Nav, Scene.Physics, Request) != ESpatialStatus::Pending
		|| Scene.Complete(Job, Scene.Physics, Scene.Initial, Result) != ESpatialStatus::Ready
		|| Result.Count != 2 || Result.Rows[1].Key.Point != Scene.North)
	{
		return false;
	}
	Request.Definition.ResultLimit = 1;
	if (Job.Begin(Scene.Nav, Scene.Physics, Request) != ESpatialStatus::Pending
		|| Scene.Complete(Job, Scene.Physics, Scene.Initial, Result) != ESpatialStatus::Ready || Result.Count != 1
		|| Result.Rows[1].Key != FSpatialQueryKey{} || Result.Rows[1].Eye != FSpatialPoint{} || Result.Rows[1].Score != 0.0)
	{
		return false;
	}
	Request.Cover = Scene.EmptyCover;
	return Job.Begin(Scene.Nav, Scene.Physics, Request) == ESpatialStatus::Pending
		&& Scene.Complete(Job, Scene.Physics, Scene.Initial, Result) == ESpatialStatus::Empty && Result.Count == 0
		&& Result.Rows[0].Key == FSpatialQueryKey{} && Result.Rows[0].Location.Polygon == 0
		&& Result.Rows[0].Eye == FSpatialPoint{} && Result.Rows[0].Score == 0.0;
}

bool FSpatialQueryTest::CheckCoverage() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialCoverLease Sparse;
	if (!Scene.Build() || !Scene.RebuildSparseFan(Sparse) || !Sparse || Sparse->GetPoints().empty()
		|| Sparse->GetPoints()[0].CoveredDirections != 1 || Sparse->GetPoints()[0].Key != Scene.North)
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	Request.Definition.Weights = {1, 0, 0, 0, 0};
	Request.Definition.MinCoverage = 0.5;
	Request.Cover = Sparse;
	const std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Request.ExcludedCover = Excluded;
	const FSpatialPoint Base = Sparse->GetPoints()[0].Location.Position;
	constexpr double Forward = 4.0;
	constexpr double Adjacent = -1.6;
	Request.Target = {Base.X + Forward, Base.Y + Adjacent, 0.65};
	Scene.Physics.AcceptQueryShelterTo(Request.Target);
	FSpatialQueryResult Result;
	if (Scene.Run(Request, Result) != ESpatialStatus::Ready || Result.Count != 1
		|| Result.Rows[0].Key.Point != Sparse->GetPoints()[0].Key || Result.Rows[0].Score != 0.5)
	{
		return false;
	}
	Request.Definition.MinCoverage = 1.0;
	if (Scene.Run(Request, Result) != ESpatialStatus::Empty || Result.Count != 0)
	{
		return false;
	}
	Request.Target.Y = Base.Y;
	Scene.Physics.AcceptQueryShelterTo(Request.Target);
	return Scene.Run(Request, Result) == ESpatialStatus::Ready && Result.Count == 1 && Result.Rows[0].Score == 1.0;
}
bool FSpatialQueryTest::CheckDiagnostics() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryJob Job;
	if (!Scene.Build() || Job.Prepare() != ESpatialStatus::Ready)
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	const std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Request.ExcludedCover = Excluded;
	Request.bCollectDiagnostics = true;
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		if (Job.Begin(Scene.Nav, Scene.Physics, Request) != ESpatialStatus::AllocationFailure
			|| Job.GetStage() != ESpatialQueryStage::Idle)
		{
			return false;
		}
	}
	if (Job.Begin(Scene.Nav, Scene.Physics, Request) != ESpatialStatus::Pending)
	{
		return false;
	}
	using FCppAllocation = Attention::Tests::FAttentionAllocationProbe;
	using FRuntimeAllocation = RuntimeSupport::FFallibleAllocation;
	const std::size_t BeforeCpp = FCppAllocation::GetCount();
	const std::size_t BeforeRuntime = FRuntimeAllocation::AllocationAttempts();
	FSpatialQueryResult Result;
	if (Scene.Complete(Job, Scene.Physics, Scene.Initial, Result, 1) != ESpatialStatus::Ready || !Result.Diagnostics
		|| Result.Count != 1 || Result.Rows[0].Key.Point != Scene.North)
	{
		return false;
	}
	const FSpatialQueryDiagnosticsLease Capture = Result.Diagnostics;
	const std::span<const FSpatialQueryCandidateDiagnostic> Candidates = Capture->GetCandidates();
	const std::span<const FSpatialQueryRayDiagnostic> Rays = Capture->GetRays();
	if (Candidates.size() != 2 || Candidates[0].Key.Point != Scene.North
		|| Candidates[0].Disposition != ESpatialQueryDisposition::Selected || Candidates[0].Score != Result.Rows[0].Score
		|| Candidates[1].Key.Point != Scene.South || Candidates[1].Disposition != ESpatialQueryDisposition::Excluded
		|| Rays.size() != 1 || !Rays[0].Hit.bIsBlocking || Rays[0].Key != Result.Rows[0].Key
		|| FCppAllocation::GetCount() != BeforeCpp || FRuntimeAllocation::AllocationAttempts() != BeforeRuntime)
	{
		return false;
	}
	Request.bCollectDiagnostics = false;
	return Job.Begin(Scene.Nav, Scene.Physics, Request) == ESpatialStatus::Pending
		&& Scene.Complete(Job, Scene.Physics, Scene.Initial, Result) == ESpatialStatus::Ready
		&& !Result.Diagnostics && Capture->GetCandidates()[1].Disposition == ESpatialQueryDisposition::Excluded;
}
bool FSpatialQueryTest::CheckPartialRayDiagnostics() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Definition.Weights = {0, 0, 0, 0, 1};
	Request.Definition.TopK = 2;
	const std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Request.ExcludedCover = Excluded;
	FSpatialQueryResult Baseline;
	if (Scene.Run(Request, Baseline) != ESpatialStatus::Ready || Baseline.Count != 1
		|| Baseline.Rows[0].Key.Point != Scene.North || Baseline.Rows[0].Score != 1.0)
	{
		return false;
	}
	Request.ExcludedCover = {};
	Request.bCollectDiagnostics = true;
	FSpatialQueryResult Captured;
	FSpatialQueryJob Job;
	const std::size_t Quota = Baseline.Stats.RaysSubmitted + 1;
	return Job.Prepare() == ESpatialStatus::Ready && Job.Begin(Scene.Nav, Scene.Physics, Request) == ESpatialStatus::Pending
		&& Scene.Complete(Job, Scene.Physics, Scene.Initial, Captured, Quota) == ESpatialStatus::Ready
		&& Captured.Diagnostics && Captured.Count == 1 && Captured.Rows[0].Key == Baseline.Rows[0].Key
		&& Captured.Stats.RaysSubmitted == Quota && Captured.Stats.BoundPruned == 1
		&& Captured.Diagnostics->GetRays().size() == Baseline.Stats.RaysSubmitted
		&& Captured.Diagnostics->GetOmittedRays() == 1;
}
}

int main()
{
	using FTest = Nexus::Spatial::Tests::FSpatialQueryTest;
	if (!FTest::CheckRanking())
	{
		std::fputs("Spatial query ranking failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckFiringPoses())
	{
		std::fputs("Spatial query firing poses failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckFallback() || !FTest::CheckWeightedFallback())
	{
		std::fputs("Spatial query fallback failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckBudgetsAndValidation())
	{
		std::fputs("Spatial query budgets or validation failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckDrain(false) || !FTest::CheckDrain(true))
	{
		std::fputs("Spatial query cancellation or stale drain failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckRaySlices())
	{
		std::fputs("Spatial query retained ray slices failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckResultReuse() || !FTest::CheckCoverage())
	{
		std::fputs("Spatial query result reuse or directional coverage failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckDiagnostics() || !FTest::CheckPartialRayDiagnostics())
	{
		std::fputs("Spatial query optional diagnostics failed.\n", stderr);
		return 1;
	}
	return 0;
}
