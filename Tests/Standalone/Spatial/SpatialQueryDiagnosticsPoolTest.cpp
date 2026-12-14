#include "Spatial/SpatialQueryDiagnosticsPublicationPool.h"
#include "Spatial/SpatialQueryWork.h"
#include "Spatial/SpatialCoverGenerator.h"
#include "SpatialQueryTestScene.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "AttentionAllocationProbe.h"

#include <array>
#include <cstdio>
#include <memory>
#include <thread>
#include <utility>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace
{
using namespace Nexus::Spatial;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;
using FFailure = Nexus::RuntimeSupport::FAllocationFailureScope;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Diagnostics pool failure: %s\n", Message);
		std::exit(1);
	}
}

void Preparation()
{
	FSpatialQueryDiagnosticsPublicationPool Pool;
	Require(!Pool.IsPrepared() && !Pool.HasNonUniqueAnchors()
		&& Pool.GetPreparedStorageBytes() == sizeof(Pool), "unprepared storage includes owner only");
	FSpatialQueryDiagnosticsPoolConfig Config{2, 1024 * 1024};
	FSpatialQueryDiagnosticsPoolPreparation Measured;
	const std::size_t BeforeMeasure = FAllocation::AllocationAttempts();
	Require(Pool.Measure(Config, Measured) == ESpatialStatus::Ready && Measured.AllocationCount == 3
		&& Measured.ReservedBytes == sizeof(Pool) + 2 * (sizeof(Nexus::RuntimeSupport::TShared<FSpatialQueryDiagnostics>)
			+ Nexus::RuntimeSupport::SharedAllocationSize<FSpatialQueryDiagnostics>())
		&& BeforeMeasure == FAllocation::AllocationAttempts(), "exact owner-inclusive allocation-free measure");
	const std::size_t BeforePrepare = FAllocation::AllocationAttempts();
	Require(Pool.Prepare(Config) == ESpatialStatus::Ready && Pool.IsPrepared()
		&& FAllocation::AllocationAttempts() - BeforePrepare == Measured.AllocationCount
		&& Pool.GetPreparedStorageBytes() == Measured.ReservedBytes, "all cold storage and allocations accounted");
	for (std::size_t Index = 0; Index < Measured.AllocationCount; ++Index)
	{
		const FFailure Fault(Index);
		const std::size_t Before = FAllocation::AllocationAttempts();
		Require(Pool.Prepare(Config) == ESpatialStatus::AllocationFailure
			&& FAllocation::AllocationAttempts() - Before == Index + 1
			&& Pool.IsPrepared() && !Pool.HasNonUniqueAnchors()
			&& Pool.GetPreparedStorageBytes() == Measured.ReservedBytes, "every failed candidate preserves active pool");
	}
	Config.MaxReservedBytes = Measured.ReservedBytes;
	Require(Pool.Prepare(Config) == ESpatialStatus::Ready, "exact byte budget accepted");
	--Config.MaxReservedBytes;
	FSpatialQueryDiagnosticsPoolPreparation Sentinel{123, 456};
	const std::size_t BeforeInvalid = FAllocation::AllocationAttempts();
	Require(Pool.Measure(Config, Sentinel) == ESpatialStatus::Capacity && Sentinel.ReservedBytes == 123
		&& Sentinel.AllocationCount == 456 && Pool.Prepare(Config) == ESpatialStatus::Capacity,
		"one-byte-short budget preserves measurement and preparation");
	Config.Slots = 0;
	Require(Pool.Measure(Config, Sentinel) == ESpatialStatus::InvalidInput && Sentinel.ReservedBytes == 123
		&& Sentinel.AllocationCount == 456 && Pool.Prepare(Config) == ESpatialStatus::InvalidInput, "zero slots rejected");
	Config = {std::numeric_limits<std::uint32_t>::max(), 0};
	Require(Pool.Measure(Config, Sentinel) == ESpatialStatus::Capacity && Sentinel.ReservedBytes == 123
		&& Sentinel.AllocationCount == 456 && Pool.Prepare(Config) == ESpatialStatus::Capacity,
		"maximum count with insufficient bytes rejected before allocation");
	Config.MaxReservedBytes = std::numeric_limits<std::size_t>::max();
	FSpatialQueryDiagnosticsPoolPreparation Huge;
	const ESpatialStatus HugeStatus = Pool.Measure(Config, Huge);
	Require(HugeStatus == ESpatialStatus::Capacity || (HugeStatus == ESpatialStatus::Ready
		&& Huge.ReservedBytes > Measured.ReservedBytes && Huge.AllocationCount == static_cast<std::size_t>(Config.Slots) + 1),
		"large representable count arithmetic cannot wrap");
	Require(BeforeInvalid == FAllocation::AllocationAttempts() && Pool.GetPreparedStorageBytes() == Measured.ReservedBytes,
		"invalid preparation and all measurements allocate nothing");
	FSpatialQueryDiagnosticsPoolPreparation Default;
	Require(Pool.Measure({}, Default) == ESpatialStatus::Ready && Default.AllocationCount == 33, "default pool has 32 slots");
}

struct FHarness
{
	Nexus::Spatial::Tests::FSpatialQueryTestScene Scene;
	FSpatialQueryWork Work;
	FSpatialQueryDiagnosticsPublicationPool Pool;
	std::array<FSpatialPathResult, 256> Paths;
	std::array<FSpatialRayHit, 256> Hits;
	std::uint64_t Tick = 0;
	std::uint64_t Sequence = 0;

	explicit FHarness(std::uint32_t Slots = 1)
	{
		Require(Scene.Build() && Work.Prepare({}) == ESpatialStatus::Ready
			&& Work.SetTileRevision(Scene.Initial.Key, &Scene.Initial) == ESpatialStatus::Ready
			&& Pool.Prepare({Slots, 1024 * 1024}) == ESpatialStatus::Ready, "cold real query fixture");
	}

	FSpatialQueryPreparedRequest Request()
	{
		FSpatialQueryPreparedRequest Value;
		Value.Request = {Scene.Input(), 1, ++Sequence, 0};
		Value.Request.Query.bCollectDiagnostics = true;
		Value.Providers = {11, 12, 13};
		Value.Source = {1, 1, 1};
		Value.bProjectOrigin = false;
		return Value;
	}

	ESpatialStatus Complete(FSpatialQueryTicket Ticket, FSpatialQueryResult& Out)
	{
		for (std::size_t Step = 0; Step < 1024; ++Step)
		{
			const ESpatialStatus Polled = Work.Poll(Ticket, Out);
			if (Polled != ESpatialStatus::Pending)
			{
				return Polled;
			}
			Require(Work.PlanTick(++Tick, {}) == ESpatialStatus::Ready, "plan query work");
			FSpatialQueryProjectionWork Projection;
			while (Work.TakeProjectionWork(11, Projection) == ESpatialStatus::Ready)
			{
				FSpatialNavLocation Location;
				const ESpatialStatus Status = Scene.Nav.Project(Projection.Revision, Projection.Projection, Location);
				Require(Work.CommitDispatch(Projection.Ticket) == ESpatialStatus::Ready
					&& Work.ApplyProjection(Tick, Projection.Ticket, Status, Location) == ESpatialStatus::Ready,
					"deliver real fake-provider projection");
			}
			FSpatialQueryNavigationWork Navigation;
			while (Work.TakeNavigationWork(12, Navigation) == ESpatialStatus::Ready)
			{
				const auto Results = std::span{Paths}.first(Navigation.Query.Destinations.size());
				const ESpatialStatus Status = Scene.Nav.TestReachability(Navigation.Revision, Navigation.Query, Results);
				Require(Work.CommitDispatch(Navigation.Ticket) == ESpatialStatus::Ready
					&& Work.ApplyNavigation(Tick, Navigation.Ticket, Status, Results) == ESpatialStatus::Ready,
					"deliver real fake-provider navigation");
			}
			FSpatialQueryRayWork Rays;
			while (Work.TakeRayWork(13, Hits.size(), Rays) == ESpatialStatus::Ready)
			{
				FSpatialTicket NativeTicket;
				const auto Results = std::span{Hits}.first(Rays.Batch.Rays.size());
				Require(Scene.Physics.SubmitRays(Rays.Batch, NativeTicket) == ESpatialStatus::Pending, "copy ray request");
				Scene.Physics.Finish();
				const auto Native = Scene.Physics.PollRays(NativeTicket, Results);
				Require(Native.Status == ESpatialStatus::Ready && Native.Count == Results.size()
					&& Work.CommitDispatch(Rays.Ticket) == ESpatialStatus::Ready
					&& Work.ApplyRays(Tick, Rays.Ticket, Native.Status, Results) == ESpatialStatus::Ready,
					"deliver real fake-provider rays");
			}
		}
		return ESpatialStatus::Failed;
	}

	ESpatialStatus Run(FSpatialQueryPreparedRequest Value, FSpatialQueryResult& Out)
	{
		FSpatialQueryTicket Ticket;
		const ESpatialStatus Submitted = Work.SubmitPrepared(Tick, Value, Pool, Ticket);
		return Submitted == ESpatialStatus::Pending ? Complete(Ticket, Out) : Submitted;
	}
};

void SameDiagnostics(const FSpatialQueryDiagnostics& A, const FSpatialQueryDiagnostics& B)
{
	Require(A.GetCandidates().size() == B.GetCandidates().size() && A.GetRays().size() == B.GetRays().size()
		&& A.GetOmittedRays() == B.GetOmittedRays(), "diagnostic counts match legacy");
	for (std::size_t Index = 0; Index < A.GetCandidates().size(); ++Index)
	{
		const auto& X = A.GetCandidates()[Index];
		const auto& Y = B.GetCandidates()[Index];
		Require(X.Key == Y.Key && X.Location.Position == Y.Location.Position && X.Location.Polygon == Y.Location.Polygon
			&& X.Disposition == Y.Disposition && X.UpperBound == Y.UpperBound && X.Score == Y.Score
			&& X.PathCost == Y.PathCost && X.PathDistance == Y.PathDistance && X.PathExposure == Y.PathExposure
			&& X.PathExposureCoverage == Y.PathExposureCoverage && X.VisibleFraction == Y.VisibleFraction
			&& X.CoincidentSampleMask == Y.CoincidentSampleMask, "every candidate diagnostic field matches legacy");
	}
	for (std::size_t Index = 0; Index < A.GetRays().size(); ++Index)
	{
		const auto& X = A.GetRays()[Index];
		const auto& Y = B.GetRays()[Index];
		Require(X.Key == Y.Key && X.Ray.Start == Y.Ray.Start && X.Ray.End == Y.Ray.End
			&& X.Hit.Position == Y.Hit.Position && X.Hit.Normal == Y.Hit.Normal && X.Hit.Distance == Y.Hit.Distance
			&& X.Hit.Obstacle == Y.Hit.Obstacle && X.Hit.Material == Y.Hit.Material
			&& X.Hit.bIsBlocking == Y.Hit.bIsBlocking && X.SampleIndex == Y.SampleIndex,
			"every ray diagnostic field matches legacy");
	}
}

void Capacity()
{
	auto Fixture = std::make_unique<FHarness>();
	auto Request = Fixture->Request();
	FSpatialQueryDiagnosticsPublicationPool Unprepared;
	FSpatialQueryTicket Untouched;
	Require(Fixture->Work.SubmitPrepared(0, Request, Unprepared, Untouched) == ESpatialStatus::Unavailable
		&& !Untouched.IsValid() && !Fixture->Pool.HasNonUniqueAnchors(), "unprepared pool rejects without consuming query identity");
	FSpatialQueryTicket First;
	Require(Fixture->Work.SubmitPrepared(0, Request, Fixture->Pool, First) == ESpatialStatus::Pending
		&& Fixture->Pool.HasNonUniqueAnchors(), "accepted query pins writer before admission");
	const std::size_t Before = FAllocation::AllocationAttempts();
	Require(Fixture->Pool.Prepare({1, 0}) == ESpatialStatus::Busy
		&& Before == FAllocation::AllocationAttempts(), "active writer prevents reprepare before validation/allocation");
	FSpatialQueryTicket Sentinel = First;
	Request.Request.Sequence++;
	Require(Fixture->Work.SubmitPrepared(0, Request, Fixture->Pool, Sentinel) == ESpatialStatus::Capacity
		&& Sentinel == First, "full pool preserves caller ticket and active query");
	FSpatialQueryResult Held;
	Require(Fixture->Complete(First, Held) == ESpatialStatus::Ready && Held.Diagnostics
		&& Held.Diagnostics->GetPreparedStorageBytes() == sizeof(FSpatialQueryDiagnostics), "publish immutable diagnostics");
	const auto* Identity = Held.Diagnostics.get();
	FSpatialQueryDiagnosticsLease Reader = Held.Diagnostics;
	Held = {};
	Require(Fixture->Work.SubmitPrepared(Fixture->Tick, Request, Fixture->Pool, Sentinel) == ESpatialStatus::Capacity
		&& Sentinel == First && Reader.get() == Identity && Reader->GetCandidates().size() == 2,
		"slow reader prevents reuse and failed acceptance consumes no identity");
	Reader.reset();
	Require(!Fixture->Pool.HasNonUniqueAnchors() && Fixture->Run(Request, Held) == ESpatialStatus::Ready
		&& Held.Diagnostics.get() == Identity, "release recovers same anchor and rejected sequence is retryable");
	Held = {};
	FSpatialQueryDiagnosticsPoolPreparation Measured;
	Require(Fixture->Pool.Measure({1, 1024 * 1024}, Measured) == ESpatialStatus::Ready, "measure old active pool");
	for (std::size_t Index = 0; Index < Measured.AllocationCount; ++Index)
	{
		{
			const FFailure Fault(Index);
			Require(Fixture->Pool.Prepare({1, 1024 * 1024}) == ESpatialStatus::AllocationFailure,
				"fault each replacement allocation");
		}
		Require(Fixture->Run(Fixture->Request(), Held) == ESpatialStatus::Ready && Held.Diagnostics.get() == Identity,
			"failed candidate retains original anchor identity and usable contents");
		Held = {};
	}
	Request = Fixture->Request();
	FSpatialQueryTicket Cancelled;
	Require(Fixture->Work.SubmitPrepared(Fixture->Tick, Request, Fixture->Pool, Cancelled) == ESpatialStatus::Pending
		&& Fixture->Work.RequestCancel(Fixture->Tick, Cancelled) == ESpatialStatus::Ready, "cancel accepted capture");
	Held.DefinitionId = 777;
	Require(Fixture->Complete(Cancelled, Held) == ESpatialStatus::Cancelled && Held.DefinitionId == 777
		&& !Held.Diagnostics && !Fixture->Pool.HasNonUniqueAnchors(), "cancellation releases unpublished writer and preserves output");
	Request = Fixture->Request();
	Require(Fixture->Work.SubmitPrepared(Fixture->Tick, Request, Fixture->Pool, Cancelled) == ESpatialStatus::Pending
		&& Fixture->Work.SetTileRevision(Fixture->Scene.Initial.Key, &Fixture->Scene.Updated) == ESpatialStatus::Ready,
		"retire capture revision");
	Require(Fixture->Complete(Cancelled, Held) == ESpatialStatus::StaleRevision && Held.DefinitionId == 777
		&& !Held.Diagnostics && !Fixture->Pool.HasNonUniqueAnchors(), "stale query returns anchor without changing output");
}

void Reset()
{
	auto Fixture = std::make_unique<FHarness>();
	auto Request = Fixture->Request();
	Request.Request.Query.Definition.ResultLimit = 2;
	FSpatialQueryResult Actual;
	Require(Fixture->Run(Request, Actual) == ESpatialStatus::Ready && Actual.Diagnostics
		&& Actual.Diagnostics->GetCandidates().size() == 2 && Actual.Diagnostics->GetRays().size() == 2,
		"larger capture fills candidate and ray rows");
	FSpatialQueryJob Legacy;
	FSpatialQueryResult Expected;
	Require(Legacy.Prepare() == ESpatialStatus::Ready
		&& Legacy.Begin(Fixture->Scene.Nav, Fixture->Scene.Physics, Request.Request.Query) == ESpatialStatus::Pending
		&& Fixture->Scene.Complete(Legacy, Fixture->Scene.Physics, Fixture->Scene.Initial, Expected) == ESpatialStatus::Ready,
		"legacy algorithm capture");
	SameDiagnostics(*Expected.Diagnostics, *Actual.Diagnostics);
	const auto* Identity = Actual.Diagnostics.get();
	Actual = {};
	const std::array<FSpatialBoundary, 1> Edges{{{7, 2, {0, -0.5625, 0}, {0, -0.4375, 0}, ESpatialBoundaryKind::Obstacle}}};
	Require(Fixture->Scene.Nav.Publish(Fixture->Scene.Initial, Edges) == ESpatialStatus::Ready, "publish dense diagnostic fixture");
	FSpatialCoverGenerator Generator;
	FSpatialCoverSettings Settings;
	Settings.Spacing = 0.125 / FSpatialQueryLimits::MaxCandidates;
	Settings.MergeDistance = 0.0;
	Require(Generator.Prepare(Settings) == ESpatialStatus::Ready
		&& Generator.Begin(Fixture->Scene.Nav, Fixture->Scene.Physics, Fixture->Scene.Initial) == ESpatialStatus::Pending,
		"prepare maximum-candidate fixture");
	FSpatialCoverLease Dense;
	ESpatialStatus Generated = ESpatialStatus::Pending;
	for (std::size_t Step = 0; Step < 1024 && Generated == ESpatialStatus::Pending; ++Step)
	{
		Generated = Generator.Advance(Fixture->Scene.Initial, Dense);
		Fixture->Scene.Physics.Finish();
	}
	if (Generated != ESpatialStatus::Ready || !Dense || Dense->GetPoints().size() != FSpatialQueryLimits::MaxCandidates)
	{
		std::fprintf(stderr, "Dense fixture status=%u points=%zu\n", static_cast<unsigned>(Generated), Dense ? Dense->GetPoints().size() : 0);
	}
	Require(Generated == ESpatialStatus::Ready && Dense && Dense->GetPoints().size() == FSpatialQueryLimits::MaxCandidates,
		"dense fixture fills candidate capacity");
	Request = Fixture->Request();
	Request.Request.Query.Cover = Dense;
	Request.Request.Query.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Request.Query.Definition.TopK = FSpatialQueryLimits::MaxPacketCandidates;
	Request.Request.Query.Definition.ResultLimit = FSpatialQueryLimits::MaxResults;
	Request.Request.Query.Definition.RayLimit = FSpatialQueryLimits::MaxRays;
	Request.Request.Query.Definition.Weights = {0, 0, 0, 0, 1};
	// Keep every peek sightline behind the high wall so ranking cannot prune the dense capture.
	Request.Request.Query.Target = {0.05, -0.5, 0.65};
	Fixture->Scene.Physics.BlockLateralPath(1.0);
	const ESpatialStatus DenseStatus = Fixture->Run(Request, Actual);
	Require((DenseStatus == ESpatialStatus::Ready || DenseStatus == ESpatialStatus::Empty) && Actual.Diagnostics
		&& Actual.Diagnostics->GetCandidates().size() == FSpatialQueryLimits::MaxCandidates
		&& Actual.Diagnostics->GetRays().size() == FSpatialQueryDiagnostics::MaxRecordedRays
		&& Actual.Diagnostics->GetOmittedRays() == 384,
		"maximum candidate and recorded-ray arrays fill with omitted rays before reuse");
	Expected = {};
	Require(Legacy.Begin(Fixture->Scene.Nav, Fixture->Scene.Physics, Request.Request.Query) == ESpatialStatus::Pending
		&& Fixture->Scene.Complete(Legacy, Fixture->Scene.Physics, Fixture->Scene.Initial, Expected) == DenseStatus,
		"legacy maximum capture parity");
	SameDiagnostics(*Expected.Diagnostics, *Actual.Diagnostics);
	Actual = {};
	Request = Fixture->Request();
	Request.Request.Query.Cover = Fixture->Scene.EmptyCover;
	Require(Fixture->Run(Request, Actual) == ESpatialStatus::Empty && Actual.Diagnostics.get() == Identity
		&& Actual.Diagnostics->GetCandidates().empty() && Actual.Diagnostics->GetRays().empty()
		&& Actual.Diagnostics->GetOmittedRays() == 0, "reuse resets all published counts and omitted rays");
	Actual = {};
	Request = Fixture->Request();
	Require(Fixture->Run(Request, Actual) == ESpatialStatus::Ready && Actual.Diagnostics.get() == Identity
		&& Actual.Diagnostics->GetCandidates().size() == 2 && Actual.Diagnostics->GetRays().size() == 1,
		"large-empty-small reuse keeps current rows only");
	Expected = {};
	Require(Legacy.Begin(Fixture->Scene.Nav, Fixture->Scene.Physics, Request.Request.Query) == ESpatialStatus::Pending
		&& Fixture->Scene.Complete(Legacy, Fixture->Scene.Physics, Fixture->Scene.Initial, Expected) == ESpatialStatus::Ready,
		"legacy smaller capture");
	SameDiagnostics(*Expected.Diagnostics, *Actual.Diagnostics);
}

void Lifetime()
{
	FSpatialQueryDiagnosticsLease Held;
	{
		auto Fixture = std::make_unique<FHarness>();
		FSpatialQueryResult Result;
		Require(Fixture->Run(Fixture->Request(), Result) == ESpatialStatus::Ready, "lifetime capture");
		Held = Result.Diagnostics;
	}
	bool bValid = false;
	std::thread Reader([Lease = std::move(Held), &bValid]() mutable {
		bValid = Lease && Lease->GetCandidates().size() == 2 && Lease->GetRays().size() == 1
			&& Lease->GetCandidates()[0].Key.Source == ESpatialQuerySource::Cover;
		Lease.reset();
	});
	Reader.join();
	Require(bValid && !Held, "immutable reader survives owner destruction and final release on another thread");
}

void Allocations()
{
	Require(FProbe::Calibrate(), "ordinary and aligned allocation probe calibration");
	auto Fixture = std::make_unique<FHarness>();
	const std::size_t BeforeCpp = FProbe::GetCount();
	const std::size_t BeforeFallible = FAllocation::AllocationAttempts();
	{
		const FFailure Fault(0);
		for (std::size_t Index = 0; Index < 32; ++Index)
		{
			FSpatialQueryResult Result;
			Require(Fixture->Run(Fixture->Request(), Result) == ESpatialStatus::Ready && Result.Diagnostics,
				"real query capture succeeds with all allocation disabled");
			auto Request = Fixture->Request();
			FSpatialQueryTicket Sentinel;
			Require(Fixture->Work.SubmitPrepared(Fixture->Tick, Request, Fixture->Pool, Sentinel) == ESpatialStatus::Capacity
				&& !Sentinel.IsValid(), "hot full rejection preserves ticket");
		}
	}
	Require(BeforeCpp == FProbe::GetCount() && BeforeFallible == FAllocation::AllocationAttempts(),
		"zero owner-local ordinary aligned and fallible hot allocations including full rejection");
}
}

int main(int Argc, char** Argv)
{
	if (Argc == 2 && std::strcmp(Argv[1], "preparation") == 0)
	{
		Preparation();
	}
	else if (Argc == 2 && std::strcmp(Argv[1], "capacity") == 0)
	{
		Capacity();
	}
	else if (Argc == 2 && std::strcmp(Argv[1], "reset") == 0)
	{
		Reset();
	}
	else if (Argc == 2 && std::strcmp(Argv[1], "lifetime") == 0)
	{
		Lifetime();
	}
	else if (Argc == 2 && std::strcmp(Argv[1], "allocations") == 0)
	{
		Allocations();
	}
	else
	{
		return 2;
	}
	return 0;
}
