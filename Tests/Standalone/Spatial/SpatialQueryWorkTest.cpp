#include "Spatial/SpatialQueryWork.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "Spatial/SpatialOverwatchDefinitionCodec.h"
#include "Spatial/SpatialQueryDiagnosticsPublicationPool.h"
#include "SpatialQueryTestScene.h"
#include "SpatialOverwatchTestScene.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>

namespace
{
using namespace Nexus::Spatial;
using namespace Nexus::Spatial::Tests;
namespace Support = Nexus::RuntimeSupport;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
void Require(bool bPassed, const char* Message)
{
	if (!bPassed) { std::fprintf(stderr, "Query work failure: %s\n", Message); std::exit(EXIT_FAILURE); }
}
struct FHarness
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryWork Work;
	FSpatialQueryDiagnosticsPublicationPool Pool;
	std::array<FSpatialPathResult, FSpatialLimits::MaxDestinations> Paths{};
	std::array<FSpatialRayHit, FSpatialLimits::MaxRays> Hits{};
	std::uint64_t Tick = 0, Sequence = 0;
	std::uint32_t ProjectionMode = 0;
	FHarness()
	{
		Require(Scene.Build() && Work.Prepare({}) == ESpatialStatus::Ready
			&& Work.SetTileRevision(Scene.Initial.Key, &Scene.Initial) == ESpatialStatus::Ready
			&& Pool.Prepare({.Slots = 16}) == ESpatialStatus::Ready, "prepare real query harness");
	}
	FSpatialQueryPreparedRequest Request()
	{
		FSpatialQueryPreparedRequest Value;
		Value.Request = {Scene.Input(), 1, ++Sequence, 0};
		Value.Providers = {11, 12, 13}; Value.Source = {1, 1, 1}; Value.bProjectOrigin = false;
		return Value;
	}
	FSpatialQueryTicket Submit(FSpatialQueryPreparedRequest Request)
	{
		FSpatialQueryTicket Ticket;
		Require(Work.SubmitPrepared(Tick, Request, Pool, Ticket) == ESpatialStatus::Pending, "submit prepared");
		return Ticket;
	}
	void Dispatch(std::size_t Max = 256, bool bPending = false)
	{
		for (auto Tag : {std::uint64_t{11}, std::uint64_t{21}})
		{
			FSpatialQueryProjectionWork View;
			while (Work.TakeProjectionWork(Tag, View) == ESpatialStatus::Ready)
			{
				FSpatialNavLocation Location;
				auto Status = Scene.Nav.Project(View.Revision, View.Projection, Location);
				if (ProjectionMode == 1) { Status = ESpatialStatus::Empty; }
				else if (ProjectionMode == 2 && Status == ESpatialStatus::Ready) { Location.Polygon += 100; }
				else if (ProjectionMode == 3 && Status == ESpatialStatus::Ready) { Location.Position.X += 1.0; }
				else if (ProjectionMode == 4 && Status == ESpatialStatus::Ready) { Location.Polygon = 0; }
				Require(Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready, "commit projection once");
				if (bPending) { Require(Work.ApplyProjection(Tick, View.Ticket, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending, "pending projection"); }
				const auto Applied = Work.ApplyProjection(Tick, View.Ticket, Status, Location);
				Require(Applied == ESpatialStatus::Ready || (ProjectionMode == 4 && Applied == ESpatialStatus::Failed), "apply projection");
			}
		}
		for (auto Tag : {std::uint64_t{12}, std::uint64_t{22}})
		{
			FSpatialQueryNavigationWork View;
			while (Work.TakeNavigationWork(Tag, View) == ESpatialStatus::Ready)
			{
				const auto Results = std::span{Paths}.first(View.Query.Destinations.size());
				const auto Status = Scene.Nav.TestReachability(View.Revision, View.Query, Results);
				Require(Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready, "commit navigation");
				if (bPending) { Require(Work.ApplyNavigation(Tick, View.Ticket, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending, "pending navigation"); }
				Require(Work.ApplyNavigation(Tick, View.Ticket, Status, Results) == ESpatialStatus::Ready, "apply navigation");
			}
		}
		for (auto Tag : {std::uint64_t{13}, std::uint64_t{23}})
		{
			FSpatialQueryRayWork View;
			while (Work.TakeRayWork(Tag, Max, View) == ESpatialStatus::Ready)
			{
				FSpatialTicket Ticket;
				Require(Scene.Physics.SubmitRays(View.Batch, Ticket) == ESpatialStatus::Pending, "owned ray dispatch");
				Scene.Physics.Finish();
				const auto Results = std::span{Hits}.first(View.Batch.Rays.size());
				const auto Poll = Scene.Physics.PollRays(Ticket, Results);
				Require(Poll.Status == ESpatialStatus::Ready && Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready, "commit ray fragment");
				if (bPending) { Require(Work.ApplyRays(Tick, View.Ticket, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending, "pending rays"); }
				Require(Work.ApplyRays(Tick, View.Ticket, Poll.Status, Results) == ESpatialStatus::Ready, "apply rays");
			}
		}
	}
	ESpatialStatus Complete(FSpatialQueryTicket Ticket, FSpatialQueryResult& Out, std::size_t Max = 256)
	{
		for (std::size_t Count = 0; Count < 2048; ++Count)
		{
			const auto Status = Work.Poll(Ticket, Out);
			if (Status != ESpatialStatus::Pending) { return Status; }
			Require(Work.PlanTick(++Tick, {}) == ESpatialStatus::Ready, "fixed step plan");
			Dispatch(Max, true);
		}
		return ESpatialStatus::Failed;
	}
};
void SameRows(const FSpatialQueryResult& A, const FSpatialQueryResult& B)
{
	Require(A.Revision == B.Revision && A.DefinitionId == B.DefinitionId && A.Count == B.Count
		&& A.TerrainRevision == B.TerrainRevision && A.ExposureRevision == B.ExposureRevision, "same semantic result header");
	for (std::size_t Index = 0; Index < A.Count; ++Index)
	{
		const auto& X = A.Rows[Index]; const auto& Y = B.Rows[Index];
		Require(X.Key == Y.Key && X.Location.Position == Y.Location.Position && X.Location.Polygon == Y.Location.Polygon
			&& X.Score == Y.Score && X.PathCost == Y.PathCost && X.PathDistance == Y.PathDistance
			&& X.PathExposure == Y.PathExposure && X.PathExposureCoverage == Y.PathExposureCoverage
			&& X.VisibleFraction == Y.VisibleFraction && X.Eye == Y.Eye && X.Pose == Y.Pose, "same ordered route/scoring rows");
	}
}
void Codec()
{
	FSpatialQueryDefinition Definition;
	Definition.Id = 7;
	FSpatialQueryDefinitionValue Value;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	{
		const Support::FAllocationFailureScope NoAllocation(0);
		Require(FSpatialQueryDefinitionCodec::Cook(Definition, Value) == ESpatialStatus::Ready, "value cook no allocation");
		FSpatialQueryDefinitionValue Decoded;
		Require(FSpatialQueryDefinitionCodec::Decode(Value.Bytes, Decoded) == ESpatialStatus::Ready
			&& Decoded.Bytes == Value.Bytes && Decoded.Revision == Value.Revision, "value decode no allocation");
		const auto Old = Decoded;
		for (std::size_t Size = 0; Size < Value.Bytes.size(); ++Size)
		{
			Require(FSpatialQueryDefinitionCodec::Decode(std::span{Value.Bytes}.first(Size), Decoded) != ESpatialStatus::Ready
				&& Decoded.Bytes == Old.Bytes && Decoded.Revision == Old.Revision, "value malformed preserves all output");
		}
	}
	Require(Before == Support::FFallibleAllocation::AllocationAttempts(), "codec fallible attempts zero");
	FSpatialCookedQueryLease Legacy;
	Require(FSpatialCookedQuery::Cook(Definition, Legacy) == ESpatialStatus::Ready
		&& std::ranges::equal(Legacy->GetBytes(), Value.Bytes) && Legacy->GetRevision() == Value.Revision, "legacy/value canonical parity");
}
void Preparation()
{
	FSpatialQueryWorkConfig Config{.MaxQueries = 2, .MaxTileRevisions = 2, .MaxDispatches = 2, .MaxQueriesPerSource = 2};
	FSpatialQueryWorkPreparation Measure;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	Require(FSpatialQueryWork::Measure(Config, Measure) == ESpatialStatus::Ready && Measure.AllocationCount == 5
		&& Before == Support::FFallibleAllocation::AllocationAttempts(), "owner inclusive measure no allocation");
	FSpatialQueryWork Work;
	const auto AllocationBefore = Support::FFallibleAllocation::AllocationAttempts();
	Require(Work.Prepare(Config) == ESpatialStatus::Ready && Work.GetPreparedStorageBytes() == Measure.ReservedBytes
		&& Support::FFallibleAllocation::AllocationAttempts() - AllocationBefore == Measure.AllocationCount, "all work storage measured");
	for (std::size_t Index = 0; Index < Measure.AllocationCount; ++Index)
	{
		const Support::FAllocationFailureScope Fault(Index);
		Require(Work.Prepare(Config) == ESpatialStatus::AllocationFailure && Work.GetPreparedStorageBytes() == Measure.ReservedBytes,
			"every preparation allocation rollback");
	}
	Config.MaxReservedBytes = Measure.ReservedBytes - 1;
	auto Sentinel = Measure;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	Require(Work.Prepare(Config) == ESpatialStatus::Capacity && FSpatialQueryWork::Measure(Config, Sentinel) == ESpatialStatus::Capacity
		&& Sentinel.ReservedBytes == Measure.ReservedBytes && Attempts == Support::FFallibleAllocation::AllocationAttempts(), "one byte below no allocation");
	Config.MaxReservedBytes = Measure.ReservedBytes;
	Require(Work.Prepare(Config) == ESpatialStatus::Ready, "exact bytes accepted");
	std::printf("Work2: %zu bytes, %zu allocations\n", Measure.ReservedBytes, Measure.AllocationCount);
}
void Parity()
{
	for (std::size_t Max : {std::size_t{1}, std::size_t{9}, std::size_t{64}, std::size_t{256}})
	{
		FHarness H;
		auto Request = H.Request();
		FSpatialQueryResult Legacy, Actual;
		Require(H.Scene.Run(Request.Request.Query, Legacy) == ESpatialStatus::Ready, "legacy baseline");
		auto Ticket = H.Submit(Request);
		Require(H.Complete(Ticket, Actual, Max) == ESpatialStatus::Ready, "async completion");
		SameRows(Legacy, Actual);
	}
	FSpatialOverwatchTestScene Overwatch;
	Require(Overwatch.Build(), "overwatch fixture");
	FHarness H;
	auto Request = H.Request();
	Request.Request.Query = Overwatch.Input();
	Request.Request.Query.bCollectDiagnostics = false;
	FSpatialQueryResult Legacy, Actual;
	Require(Overwatch.Scene.Run(Request.Request.Query, Legacy) == ESpatialStatus::Ready, "legacy overwatch");
	auto Ticket = H.Submit(Request);
	// The overwatch fake answers use the same scene backend for the runtime driver.
	H.Scene.Physics.EnableOverwatchScene();
	Require(H.Complete(Ticket, Actual, 1) == ESpatialStatus::Ready, "async overwatch single ray");
	SameRows(Legacy, Actual);
}
void OverwatchCodec()
{
	FSpatialOverwatchDefinition Definition;
	Definition.Radius = 1.0; Definition.MaxPathCost = 2.0; Definition.MinVisibleFraction = 0.0;
	Definition.EyeHeight = 1.0; Definition.ProjectionDistance = 0.5;
	Definition.ResultLimit = 1; Definition.RayLimit = 0; Definition.SearchNodeLimit = 1;
	FSpatialOverwatchDefinitionValue Value;
	const auto BeforeNew = FProbe::GetCount();
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	const Support::FAllocationFailureScope NoAllocations(0);
	Require(FSpatialOverwatchDefinitionCodec::Cook(Definition, Value) == ESpatialStatus::Ready, "typed zero id and ray canonical cook");
	constexpr std::string_view Golden = "4e534f5701000000000000000000000000000000f03f00000000000000400000000000000000000000000000f03f000000000000e03f0100000001000000";
	constexpr std::string_view Digits = "0123456789abcdef";
	for (std::size_t Index = 0; Index < Value.Bytes.size(); ++Index)
	{
		const auto Byte = std::to_integer<unsigned int>(Value.Bytes[Index]);
		Require(Golden[Index * 2] == Digits[Byte >> 4] && Golden[Index * 2 + 1] == Digits[Byte & 15], "typed canonical golden");
	}
	FSpatialOverwatchDefinitionValue Decoded;
	Require(FSpatialOverwatchDefinitionCodec::Decode(Value.Bytes, Decoded) == ESpatialStatus::Ready
		&& Decoded.Bytes == Value.Bytes && Decoded.Revision == Value.Revision
		&& Decoded.Definition.Id == 0 && Decoded.Definition.RayLimit == 0, "typed round trip zero values");
	const auto Sentinel = Decoded;
	auto Reject = [&](std::span<const std::byte> Bytes)
	{
		Require(FSpatialOverwatchDefinitionCodec::Decode(Bytes, Decoded) != ESpatialStatus::Ready
			&& Decoded.Bytes == Sentinel.Bytes && Decoded.Revision == Sentinel.Revision
			&& Decoded.Definition.Id == Sentinel.Definition.Id, "typed rejected bytes preserve output");
	};
	for (std::size_t Size = 0; Size < Value.Bytes.size(); ++Size) { Reject(std::span{Value.Bytes}.first(Size)); }
	std::array<std::byte, 63> Extra{};
	std::ranges::copy(Value.Bytes, Extra.begin());
	Reject(Extra);
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{54}, std::size_t{56}, std::size_t{58}})
	{
		auto Bytes = Value.Bytes;
		Bytes[Offset] = std::byte{0xFF};
		if (Offset >= 54) { Bytes[Offset + 1] = std::byte{0xFF}; }
		Reject(Bytes);
	}
	for (std::size_t Offset : {std::size_t{14}, std::size_t{22}, std::size_t{30}, std::size_t{38}, std::size_t{46}})
	{
		auto Bytes = Value.Bytes;
		for (std::size_t Index = 0; Index < 8; ++Index) { Bytes[Offset + Index] = std::byte{0xFF}; }
		Reject(Bytes);
	}
	auto SignedZero = Value.Bytes;
	SignedZero[37] = std::byte{0x80};
	Reject(SignedZero);
	Definition.MinVisibleFraction = -0.0;
	Require(FSpatialOverwatchDefinitionCodec::Cook(Definition, Decoded) == ESpatialStatus::Ready
		&& Decoded.Bytes == Value.Bytes && Decoded.Revision == Value.Revision, "typed cook normalizes signed zero");
	for (std::size_t Field = 0; Field < 9; ++Field)
	{
		auto Changed = Definition;
		switch (Field)
		{
		case 0: Changed.Id = 1; break;
		case 1: Changed.Radius = 2; break;
		case 2: Changed.MaxPathCost = 3; break;
		case 3: Changed.MinVisibleFraction = 0.5; break;
		case 4: Changed.EyeHeight = 2; break;
		case 5: Changed.ProjectionDistance = 1; break;
		case 6: Changed.ResultLimit = 2; break;
		case 7: Changed.RayLimit = 1; break;
		default: Changed.SearchNodeLimit = 2; break;
		}
		Require(FSpatialOverwatchDefinitionCodec::Cook(Changed, Decoded) == ESpatialStatus::Ready
			&& Decoded.Bytes != Value.Bytes && Decoded.Revision != Value.Revision, "typed every field participates in identity");
	}
	Decoded = Sentinel;
	Definition.Radius = std::numeric_limits<double>::quiet_NaN();
	Require(FSpatialOverwatchDefinitionCodec::Cook(Definition, Decoded) == ESpatialStatus::InvalidInput
		&& Decoded.Bytes == Sentinel.Bytes && Decoded.Revision == Sentinel.Revision, "typed invalid cook preserves output");
	FSpatialQueryDefinition Ordinary;
	Ordinary.Id = 0;
	FSpatialQueryDefinitionValue OrdinaryOut;
	Require(FSpatialQueryDefinitionCodec::Cook(Ordinary, OrdinaryOut) == ESpatialStatus::InvalidInput, "ordinary codec stays strict");
	Require(BeforeNew == FProbe::GetCount() && Before == Support::FFallibleAllocation::AllocationAttempts(), "typed codec actual and fallible zero allocation");
}
void OverwatchAcceptance()
{
	for (std::uint32_t Mode = 0; Mode < 4; ++Mode)
	{
		for (bool bRegistered : {false, true})
		{
			FSpatialOverwatchTestScene Fixture;
			Require(Fixture.Build(), "overwatch acceptance fixture");
			FHarness H;
			H.Scene.Physics.EnableOverwatchScene();
			auto Input = H.Request();
			Input.Request.Query = Fixture.Input();
			Input.Request.Query.bCollectDiagnostics = false;
			Input.Request.Query.Definition.bAllowsNavFallback = false;
			auto& Typed = *Input.Request.Query.Overwatch;
			Typed.Terrain.reset();
			if (Mode == 0 || Mode == 2) { Typed.Definition.Id = 0; }
			if (Mode != 0) { Typed.Definition.RayLimit = 0; }
			const auto Points = Fixture.Scene.Cover->GetPoints();
			const auto South = std::ranges::find(Points, FSpatialOverwatchTestScene::CoverKey.Point, &FSpatialCoverPoint::Key);
			Require(South != Points.end(), "coincident candidate");
			FSpatialPoint Eye = South->Location.Position;
			Eye.Z += Typed.Definition.EyeHeight;
			const std::array<FSpatialObservationSample, 2> Coincident{{{Eye, 5.0}, {Eye, 1.0}}};
			if (Mode == 1 || Mode == 2)
			{
				Typed.Samples = Coincident;
				Typed.Definition.MinVisibleFraction = 1.0;
			}
			if (!bRegistered)
			{
				Require(H.Work.SetTileRevision(H.Scene.Initial.Key, nullptr) == ESpatialStatus::Ready, "typed explicit source without table");
			}
			FSpatialQueryJob Legacy;
			Require(Legacy.Prepare() == ESpatialStatus::Ready
				&& Legacy.Begin(Fixture.Scene.Nav, Fixture.Scene.Physics, Input.Request.Query) == ESpatialStatus::Pending,
				"legacy typed acceptance");
			FSpatialQueryResult Expected; Expected.DefinitionId = 777;
			const auto ExpectedStatus = Fixture.Scene.Complete(Legacy, Fixture.Scene.Physics, Fixture.Scene.Initial, Expected);
			const auto ExpectedStats = Legacy.GetStats();
			Require(H.Work.CanSubmitPrepared(0, Input) == ESpatialStatus::Ready, "prepared typed preflight matches legacy");
			const auto BeforeSubmissions = H.Scene.Physics.GetSubmissionCount();
			const auto Ticket = H.Submit(Input);
			FSpatialQueryResult Actual; Actual.DefinitionId = 777;
			FSpatialQueryWorkObservation Observation;
			ESpatialStatus ActualStatus = ESpatialStatus::Pending;
			for (std::size_t Step = 0; Step < 2048 && ActualStatus == ESpatialStatus::Pending; ++Step)
			{
				Require(H.Work.Observe(Ticket, Observation) == ESpatialStatus::Ready, "typed observation");
				ActualStatus = H.Work.Poll(Ticket, Actual);
				if (ActualStatus == ESpatialStatus::Pending)
				{
					Require(H.Work.PlanTick(++H.Tick, {}) == ESpatialStatus::Ready, "typed plan");
					H.Dispatch();
				}
			}
			Require(ActualStatus == ExpectedStatus, "typed zero id and ray limit status parity");
			const auto& Stats = Observation.Stats;
			Require(Stats.Generated == ExpectedStats.Generated && Stats.CheapQualified == ExpectedStats.CheapQualified
				&& Stats.NavQualified == ExpectedStats.NavQualified && Stats.NavSearches == ExpectedStats.NavSearches
				&& Stats.Projections == ExpectedStats.Projections && Stats.RaysSubmitted == ExpectedStats.RaysSubmitted
				&& Stats.RayPackets == ExpectedStats.RayPackets && Stats.RayEvaluated == ExpectedStats.RayEvaluated
				&& Stats.RayRejected == ExpectedStats.RayRejected && Stats.BoundPruned == ExpectedStats.BoundPruned,
				"typed exact stats parity");
			if (ActualStatus == ESpatialStatus::Ready)
			{
				SameRows(Expected, Actual);
				if (Mode == 1 || Mode == 2)
				{
					Require(Actual.Count == 1 && Actual.Rows[0].Eye == Eye && Actual.Rows[0].VisibleFraction == 1.0
						&& Stats.RaysSubmitted == 0 && Stats.RayPackets == 0 && Stats.RayEvaluated == 0
						&& H.Scene.Physics.GetSubmissionCount() == BeforeSubmissions, "coincident zero ray dispatch");
				}
			}
			else
			{
				Require(Mode == 3 && ActualStatus == ESpatialStatus::RayBudgetExhausted
					&& Actual.DefinitionId == 777 && Expected.DefinitionId == 777
					&& H.Scene.Physics.GetSubmissionCount() == BeforeSubmissions, "noncoincident zero ray exhaustion preserves output");
			}
		}
	}
}
struct FModifiedNav final : INavQuery
{
	FSpatialFakeNav& Backend;
	std::uint32_t Mode;
	FModifiedNav(FSpatialFakeNav& InBackend, std::uint32_t InMode) noexcept : Backend(InBackend), Mode(InMode) {}
	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override
	{ return Backend.AcquireTile(Revision, Out); }
	ESpatialStatus Project(const FSpatialRevision& Revision, const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept override
	{
		auto Status = Backend.Project(Revision, Request, Out);
		if (Mode == 1) { return ESpatialStatus::Empty; }
		if (Status == ESpatialStatus::Ready)
		{
			if (Mode == 2) { Out.Polygon += 100; }
			else if (Mode == 3) { Out.Position.X += 1.0; }
			else if (Mode == 4) { Out.Polygon = 0; }
		}
		return Status;
	}
	ESpatialStatus TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Results) noexcept override
	{ return Backend.TestReachability(Revision, Request, Results); }
};
void Firing()
{
	for (std::uint32_t Mode = 0; Mode < 5; ++Mode)
	{
		for (std::size_t Max : {std::size_t{1}, std::size_t{64}})
		{
			FHarness H;
			H.ProjectionMode = Mode;
			auto Request = H.Request();
			Request.Request.Query.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
			Request.Request.Query.Definition.Weights = {0, 0, 0, 0, 1};
			FModifiedNav Nav(H.Scene.Nav, Mode);
			FSpatialQueryJob Legacy;
			Require(Legacy.Prepare() == ESpatialStatus::Ready && Legacy.Begin(Nav, H.Scene.Physics, Request.Request.Query)
				== ESpatialStatus::Pending, "legacy firing start");
			FSpatialQueryResult Expected; Expected.DefinitionId = 777;
			const auto ExpectedStatus = H.Scene.Complete(Legacy, H.Scene.Physics, H.Scene.Initial, Expected, Max);
			const auto Ticket = H.Submit(Request);
			FSpatialQueryResult Actual; Actual.DefinitionId = 777;
			const auto ActualStatus = H.Complete(Ticket, Actual, Max);
			Require(ActualStatus == ExpectedStatus, "delayed firing projection status parity");
			if (ActualStatus == ESpatialStatus::Ready || ActualStatus == ESpatialStatus::Empty)
			{
				SameRows(Expected, Actual);
				Require(Expected.Stats.Projections == Actual.Stats.Projections, "peek projections counted only on dispatch");
			}
			else { Require(Actual.DefinitionId == 777 && Expected.DefinitionId == 777, "malformed peek preserves outputs"); }
		}
	}
	for (std::uint32_t Action = 0; Action < 3; ++Action)
	{
		FHarness H;
		auto Request = H.Request(); Request.Request.Query.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
		Request.Request.Query.Definition.Weights = {0, 0, 0, 0, 1};
		if (Action == 1) { Request.ExpiryTick = 1; }
		const auto Ticket = H.Submit(Request);
		Require(H.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "peek cancellation plan");
		FSpatialQueryNavigationWork Nav;
		Require(H.Work.TakeNavigationWork(12, Nav) == ESpatialStatus::Ready, "peek path request");
		auto Paths = std::span{H.Paths}.first(Nav.Query.Destinations.size());
		Require(H.Scene.Nav.TestReachability(Nav.Revision, Nav.Query, Paths) == ESpatialStatus::Ready
			&& H.Work.CommitDispatch(Nav.Ticket) == ESpatialStatus::Ready
			&& H.Work.ApplyNavigation(1, Nav.Ticket, ESpatialStatus::Ready, Paths) == ESpatialStatus::Ready, "peek path delivery");
		FSpatialQueryProjectionWork Peek;
		Require(H.Work.TakeProjectionWork(11, Peek) == ESpatialStatus::Ready && Peek.Kind == ESpatialQueryWorkKind::CandidateProjection
			&& H.Work.CommitDispatch(Peek.Ticket) == ESpatialStatus::Ready
			&& H.Work.ApplyProjection(1, Peek.Ticket, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending, "peek genuinely waits");
		ESpatialStatus Expected;
		if (Action == 0)
		{
			Require(H.Work.RequestCancel(2, Ticket) == ESpatialStatus::Ready, "peek local cancel");
			Expected = ESpatialStatus::Cancelled;
		}
		else if (Action == 1)
		{
			Require(H.Work.ApplyProjection(2, Peek.Ticket, ESpatialStatus::Ready, {Peek.Projection.Position, 2}) == ESpatialStatus::Expired,
				"peek inclusive expiry boundary");
			Expected = ESpatialStatus::Expired;
		}
		else
		{
			Require(H.Work.SetTileRevision(H.Scene.Updated.Key, &H.Scene.Updated) == ESpatialStatus::Ready, "peek source replacement");
			Expected = ESpatialStatus::StaleRevision;
		}
		FSpatialQueryResult Out; Out.DefinitionId = 777;
		Require(!H.Work.IsDispatchPending(Peek.Ticket) && H.Work.Poll(Ticket, Out) == Expected && Out.DefinitionId == 777,
			"peek terminal preserves output and detaches group");
		Require(H.Work.ApplyProjection(999, Peek.Ticket, ESpatialStatus::Ready, {Peek.Projection.Position, 2}) == ESpatialStatus::StaleRevision,
			"late peek cannot revive query");
	}
}
void Identity()
{
	for (std::uint32_t Scenario = 0; Scenario < 3; ++Scenario)
	{
		FHarness H;
		const FSpatialExposureGrid Grid{-4, -4, 8, 1, 1};
		const std::array<FSpatialExposureCell, 1> Cells{{{0.25F, true}}};
		FSpatialExposureLease First, Second;
		Require(FSpatialExposureRaster::Build(H.Scene.Initial, Grid, Cells, First) == ESpatialStatus::Ready
			&& FSpatialExposureRaster::Build(H.Scene.Initial, Grid, Cells, Second) == ESpatialStatus::Ready, "exposure source fixtures");
		auto A = H.Request(); auto B = H.Request();
		A.Request.Query.Path.Exposure = First; A.ExposurePublicationId = 71;
		B.Request.Query.Path.Exposure = Scenario == 1 ? First : Second;
		B.ExposurePublicationId = Scenario == 0 ? 71 : 72;
		H.Submit(A); H.Submit(B);
		Require(H.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "exposure plan");
		FSpatialQueryNavigationWork Nav;
		Require(H.Work.TakeNavigationWork(12, Nav) == ESpatialStatus::Ready && Nav.ExposurePublicationId == 71
			&& Nav.Query.Path.Exposure.get() == First.get() && H.Work.CommitDispatch(Nav.Ticket) == ESpatialStatus::Ready,
			"exact selected exposure context pinned");
		Require(H.Work.GetTickStats().NavigationMembers == (Scenario == 0 ? 2 : 1),
			"logical publication identity governs grouping independent of pointer or bytes");
		Require(H.Work.DetachAll(1) == ESpatialStatus::Ready, "exposure detach");
	}
}
void Readiness()
{
	FHarness H;
	auto A = H.Request(); auto B = H.Request();
	A.bProjectOrigin = true; B.bProjectOrigin = true; B.Providers.Projection = 21;
	const auto QA = H.Submit(A); const auto QB = H.Submit(B);
	FSpatialQueryWorkBudget Budget{4, 0, 0, 1};
	Require(H.Work.PlanTick(1, Budget) == ESpatialStatus::Ready
		&& H.Work.HasReadyWork(11, ESpatialQueryWorkKind::OriginProjection)
		&& H.Work.HasReadyWork(21, ESpatialQueryWorkKind::OriginProjection), "ready across backend tags");
	FSpatialQueryProjectionWork Projection;
	Require(H.Work.TakeProjectionWork(11, Projection) == ESpatialStatus::Ready && H.Work.CommitDispatch(Projection.Ticket) == ESpatialStatus::Ready,
		"consume projection budget");
	FSpatialNavLocation Location;
	Require(H.Scene.Nav.Project(Projection.Revision, Projection.Projection, Location) == ESpatialStatus::Ready
		&& H.Work.ApplyProjection(1, Projection.Ticket, ESpatialStatus::Ready, Location) == ESpatialStatus::Ready, "origin delivery");
	Require(H.Work.TakeProjectionWork(21, Projection) == ESpatialStatus::Empty
		&& H.Work.HasReadyWork(21, ESpatialQueryWorkKind::OriginProjection)
		&& H.Work.HasReadyWork(12, ESpatialQueryWorkKind::Reachability)
		&& !H.Work.HasReadyWork(999, ESpatialQueryWorkKind::Reachability), "readiness independent of spent grants");
	Budget = {0, 1, 0, 0};
	Require(H.Work.PlanTick(2, Budget) == ESpatialStatus::Ready, "zero ray budget plan");
	FSpatialQueryNavigationWork Nav;
	Require(H.Work.TakeNavigationWork(12, Nav) == ESpatialStatus::Ready && H.Work.CommitDispatch(Nav.Ticket) == ESpatialStatus::Ready
		&& !H.Work.HasReadyWork(12, ESpatialQueryWorkKind::Reachability), "waiting is not ready");
	auto Paths = std::span{H.Paths}.first(Nav.Query.Destinations.size());
	Require(H.Scene.Nav.TestReachability(Nav.Revision, Nav.Query, Paths) == ESpatialStatus::Ready
		&& H.Work.ApplyNavigation(2, Nav.Ticket, ESpatialStatus::Ready, Paths) == ESpatialStatus::Ready, "zero-budget ray eligibility");
	FSpatialQueryRayWork Rays;
	Require(H.Work.TakeRayWork(13, 1, Rays) == ESpatialStatus::Empty
		&& H.Work.HasReadyWork(13, ESpatialQueryWorkKind::Rays), "ray readiness ignores global spent budget");
	Require(H.Work.RequestCancel(2, QA) == ESpatialStatus::Ready && H.Work.RequestCancel(2, QB) == ESpatialStatus::Ready
		&& !H.Work.HasReadyWork(13, ESpatialQueryWorkKind::Rays)
		&& !H.Work.HasReadyWork(21, ESpatialQueryWorkKind::OriginProjection), "cancelled work not ready");
}

void Origin()
{
	FHarness H;
	auto Input = H.Request();
	Input.bProjectOrigin = true;
	const auto Ticket = H.Submit(Input);
	Require(H.Work.PlanTick(0, {}) == ESpatialStatus::Ready, "tick zero allowed");
	FSpatialQueryProjectionWork View, Retry;
	Require(H.Work.TakeProjectionWork(11, View) == ESpatialStatus::Ready && View.Kind == ESpatialQueryWorkKind::OriginProjection
		&& H.Work.TakeProjectionWork(11, Retry) == ESpatialStatus::Ready && Retry.Ticket == View.Ticket, "stable origin offer");
	Require(!H.Work.IsDispatchPending(View.Ticket) && H.Work.AbortDispatch(View.Ticket) == ESpatialStatus::Ready, "origin abort no grant");
	Require(H.Work.TakeProjectionWork(11, View) == ESpatialStatus::Ready && H.Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready,
		"origin commit");
	Require(H.Work.CommitDispatch(View.Ticket) == ESpatialStatus::StaleRevision && H.Work.IsDispatchPending(View.Ticket), "commit exactly once");
	Require(H.Work.ApplyProjection(1, View.Ticket, ESpatialStatus::Ready, {{0, 0, 0}, 0}) == ESpatialStatus::Failed,
		"matched malformed ready is domain failed");
	FSpatialQueryResult Out;
	Out.DefinitionId = 777;
	Require(H.Work.Poll(Ticket, Out) == ESpatialStatus::Failed && Out.DefinitionId == 777, "failed result preserves output");
	Require(H.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "admitted result at tick before plan");
	Input = H.Request(); Input.bProjectOrigin = true; Input.ExpiryTick = 0;
	FSpatialQueryTicket Sentinel;
	Require(H.Work.SubmitPrepared(9, Input, Sentinel) == ESpatialStatus::Expired && !Sentinel.IsValid()
		&& H.Work.PlanTick(2, {}) == ESpatialStatus::Ready, "rejected request does not advance owner clock");
}
void Groups()
{
	FHarness H;
	auto A = H.Request(); auto B = H.Request();
	H.Submit(A); H.Submit(B);
	Require(H.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "group plan");
	FSpatialQueryNavigationWork View;
	Require(H.Work.TakeNavigationWork(12, View) == ESpatialStatus::Ready && H.Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready
		&& H.Work.GetTickStats().NavigationSearches == 1 && H.Work.GetTickStats().NavigationMembers == 2, "shared search committed once");
	Require(H.Work.ApplyNavigation(1, View.Ticket, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending
		&& H.Work.TakeNavigationWork(12, View) == ESpatialStatus::Empty, "waiting does not repeat search");
	Require(H.Work.ApplyNavigation(1, View.Ticket, ESpatialStatus::SearchBudgetExhausted, {}) == ESpatialStatus::Ready,
		"group failure schedules individual retry");
	Require(H.Work.TakeNavigationWork(12, View) == ESpatialStatus::Empty, "group cannot retry same plan");
	Require(H.Work.PlanTick(2, {}) == ESpatialStatus::Ready && H.Work.TakeNavigationWork(12, View) == ESpatialStatus::Ready
		&& H.Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready && H.Work.GetTickStats().NavigationMembers == 1,
		"individual retry next plan");
	Require(H.Work.DetachAll(2) == ESpatialStatus::Ready && H.Work.IsDrained(), "silent group stop no acknowledgement");
}
void Expiry()
{
	FHarness H;
	auto A = H.Request(); auto B = H.Request();
	A.ExpiryTick = 1; B.ExpiryTick = 5;
	const auto QA = H.Submit(A); const auto QB = H.Submit(B);
	Require(H.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "expiry plan");
	FSpatialQueryNavigationWork View;
	Require(H.Work.TakeNavigationWork(12, View) == ESpatialStatus::Ready && View.ExpiryTick == 5, "group maximum live deadline");
	auto Results = std::span{H.Paths}.first(View.Query.Destinations.size());
	Require(H.Scene.Nav.TestReachability(View.Revision, View.Query, Results) == ESpatialStatus::Ready
		&& H.Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready, "expiry owned dispatch");
	Require(H.Work.ApplyNavigation(2, View.Ticket, ESpatialStatus::Ready, Results) == ESpatialStatus::Ready, "expire one before ready delivery");
	FSpatialQueryResult Out; Out.DefinitionId = 777;
	Require(H.Work.Poll(QA, Out) == ESpatialStatus::Expired && Out.DefinitionId == 777, "expired member output untouched");
	FSpatialQueryWorkObservation Observation;
	Require(H.Work.Observe(QB, Observation) == ESpatialStatus::Ready && Observation.Status == ESpatialStatus::Pending,
		"live member continues");
	Require(H.Work.PlanTick(2, {}) == ESpatialStatus::Ready, "owner tick separate planned tick");
	H.Tick = 2;
	Require(H.Complete(QB, Out, 1) == ESpatialStatus::Ready, "live member result");
}
void Cancellation()
{
	FHarness H;
	const auto A = H.Submit(H.Request()); const auto B = H.Submit(H.Request());
	Require(H.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "cancel plan");
	FSpatialQueryNavigationWork View;
	Require(H.Work.TakeNavigationWork(12, View) == ESpatialStatus::Ready && H.Work.CommitDispatch(View.Ticket) == ESpatialStatus::Ready,
		"cancel grouped operation");
	Require(H.Work.RequestCancel(1, A) == ESpatialStatus::Ready && H.Work.IsDispatchPending(View.Ticket), "one detach group remains");
	FSpatialQueryResult Sentinel; Sentinel.DefinitionId = 777;
	Require(H.Work.Poll(A, Sentinel) == ESpatialStatus::Cancelled && Sentinel.DefinitionId == 777, "cancel output sentinel");
	Require(H.Work.RequestCancel(1, B) == ESpatialStatus::Ready && !H.Work.IsDispatchPending(View.Ticket), "all detach no acknowledgement");
	Require(H.Work.ApplyNavigation(900, View.Ticket, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision
		&& H.Work.PlanTick(2, {}) == ESpatialStatus::Ready, "late stale result cannot advance clock or new state");
	H.Tick = 2;
	const auto New = H.Submit(H.Request());
	Require(New != A && H.Work.RequestCancel(2, A) == ESpatialStatus::StaleRevision, "query generation reuse");
	Require(H.Work.DetachAll(2) == ESpatialStatus::Ready && H.Work.IsDrained(), "stop detaches all");
}
void Pressure()
{
	FHarness H;
	for (std::size_t Index = 0; Index < 4; ++Index) { H.Submit(H.Request()); }
	auto Blocked = H.Request();
	FSpatialQueryTicket Out;
	Require(H.Work.SubmitPrepared(0, Blocked, Out) == ESpatialStatus::Capacity && !Out.IsValid(), "source quota");
	Blocked.Source.Connection = 2;
	H.Submit(Blocked);
	Require(H.Work.DetachAll(0) == ESpatialStatus::Ready, "pressure cleanup");
	FHarness Tags;
	auto A = Tags.Request(); auto B = Tags.Request(); B.Providers.Navigation = 22;
	Tags.Submit(A); Tags.Submit(B);
	Require(Tags.Work.PlanTick(1, {}) == ESpatialStatus::Ready, "backend isolation plan");
	FSpatialQueryNavigationWork First, Second;
	Require(Tags.Work.TakeNavigationWork(12, First) == ESpatialStatus::Ready && Tags.Work.AbortDispatch(First.Ticket) == ESpatialStatus::Ready
		&& Tags.Work.GetTickStats().NavigationSearches == 0, "backpressure abort spends no search");
	Require(Tags.Work.TakeNavigationWork(22, Second) == ESpatialStatus::Ready && Tags.Work.CommitDispatch(Second.Ticket) == ESpatialStatus::Ready
		&& Tags.Work.GetTickStats().NavigationMembers == 1, "other backend progresses without joining group");
	Require(Tags.Work.TakeNavigationWork(12, First) == ESpatialStatus::Ready && Tags.Work.CommitDispatch(First.Ticket) == ESpatialStatus::Ready,
		"aborted backend retains original grant");
	Require(Tags.Work.ApplyNavigation(1, First.Ticket, ESpatialStatus::Ready, {}) == ESpatialStatus::Failed, "malformed union count domain failure");
	Require(Tags.Work.DetachAll(1) == ESpatialStatus::Ready, "silent other backend stop");
}
void Validation()
{
	FHarness H;
	auto Request = H.Request();
	Request.Request.Query.Cover.reset();
	Request.Request.Query.Definition.bAllowsNavFallback = true;
	Require(H.Work.SetTileRevision(H.Scene.Initial.Key, nullptr) == ESpatialStatus::Ready, "no table registration");
	const auto Ticket = H.Submit(Request);
	FSpatialQueryResult Result;
	Require(H.Complete(Ticket, Result, 1) == ESpatialStatus::Ready, "explicit source fallback without table mutation");
	Require(H.Work.SetTileRevision(H.Scene.Updated.Key, &H.Scene.Updated) == ESpatialStatus::Ready, "registered newer revision");
	Request = H.Request();
	FSpatialQueryTicket Out;
	Require(H.Work.SubmitPrepared(H.Tick, Request, Out) == ESpatialStatus::StaleRevision && !Out.IsValid(), "registered mismatch rejected");
	Request.Request.Query.Path.Exposure.reset(); Request.ExposurePublicationId = 9;
	Require(H.Work.CanSubmitPrepared(H.Tick, Request) == ESpatialStatus::InvalidInput, "logical exposure identity consistency");
}
void Allocations()
{
	FHarness H;
	Require(FProbe::Calibrate(), "calibrated actual allocation probe");
	const auto BeforeNew = FProbe::GetCount(); const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	{
		const Support::FAllocationFailureScope NoAllocation(0);
		for (std::size_t Index = 0; Index < 8; ++Index)
		{
			auto Input = H.Request(); Input.Request.Query.bCollectDiagnostics = true;
			const auto Ticket = H.Submit(Input);
			FSpatialQueryResult Result;
			Require(H.Complete(Ticket, Result, 1) == ESpatialStatus::Ready, "hot diagnostic submit through result");
		}
	}
	Require(BeforeNew == FProbe::GetCount() && Before == Support::FFallibleAllocation::AllocationAttempts(), "actual hot allocation zero");
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 1; }
	const std::string_view Case = Argv[1];
	if (Case == "preparation") { Preparation(); }
	else if (Case == "parity") { Parity(); }
	else if (Case == "overwatch_acceptance") { OverwatchAcceptance(); }
	else if (Case == "overwatch_codec") { OverwatchCodec(); }
	else if (Case == "firing") { Firing(); }
	else if (Case == "identity") { Identity(); }
	else if (Case == "readiness") { Readiness(); }
	else if (Case == "origin") { Origin(); }
	else if (Case == "groups") { Groups(); }
	else if (Case == "expiry") { Expiry(); }
	else if (Case == "cancellation") { Cancellation(); }
	else if (Case == "pressure") { Pressure(); }
	else if (Case == "validation") { Validation(); }
	else if (Case == "allocations") { Allocations(); }
	else if (Case == "codec") { Codec(); }
	else { return 1; }
	return 0;
}
