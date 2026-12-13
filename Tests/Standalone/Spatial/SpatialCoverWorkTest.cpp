#include "Spatial/SpatialCoverGenerator.h"
#include "Spatial/SpatialCoverWork.h"
#include "SpatialFakeNav.h"
#include "SpatialFakePhysics.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>
#include <thread>
#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace
{
thread_local bool bProbe = false;
thread_local std::size_t NewAttempts = 0;
void Count() noexcept { if (bProbe) { ++NewAttempts; } }
}
void* operator new(std::size_t Bytes)
{
	Count();
	void* Memory = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (!Memory) { std::exit(EXIT_FAILURE); }
	return Memory;
}
void* operator new[](std::size_t Bytes) { return ::operator new(Bytes); }
void operator delete(void* Memory) noexcept { std::free(Memory); }
void operator delete[](void* Memory) noexcept { std::free(Memory); }
void operator delete(void* Memory, std::size_t) noexcept { std::free(Memory); }
void operator delete[](void* Memory, std::size_t) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment)
{
	Count();
	const auto Align = static_cast<std::size_t>(Alignment);
#if defined(_MSC_VER)
	void* Memory = _aligned_malloc(Bytes == 0 ? 1 : Bytes, Align);
#else
	void* Memory = std::aligned_alloc(Align, ((Bytes == 0 ? 1 : Bytes) + Align - 1) / Align * Align);
#endif
	if (!Memory) { std::exit(EXIT_FAILURE); }
	return Memory;
}
void* operator new[](std::size_t Bytes, std::align_val_t Alignment) { return ::operator new(Bytes, Alignment); }
void operator delete(void* Memory, std::align_val_t) noexcept
{
#if defined(_MSC_VER)
	_aligned_free(Memory);
#else
	std::free(Memory);
#endif
}
void operator delete[](void* Memory, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete(void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete[](void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }

namespace Nexus::Spatial::Tests
{
struct FSpatialCoverWorkTestAccess
{
	static void ExhaustGeneration(FSpatialCoverWork& Work) noexcept
	{
		Work.Generation = (std::numeric_limits<std::uint64_t>::max)();
	}
	static void ExhaustSequence(FSpatialCoverWork& Work) noexcept
	{
		Work.Sequence = (std::numeric_limits<std::uint64_t>::max)();
	}
};
}

namespace
{
using namespace Nexus::Spatial;
using namespace Nexus::Spatial::Tests;
namespace Support = Nexus::RuntimeSupport;
void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Cover work failure: %s\n", Message);
		std::exit(EXIT_FAILURE);
	}
}
constexpr FSpatialRevision Revision{{1, 9}, 1, 1, 1};
constexpr FSpatialRevision Updated{{1, 9}, 2, 2, 2};
constexpr std::array<FSpatialCoverMaterial, 1> Materials{{{3, 200}}};
constexpr FSpatialCoverSettings Settings{.Spacing = 1.0, .Materials = Materials};
constexpr std::array<FSpatialBoundary, 8> Edges{{
	{20, 2, {0, -4, 0}, {0, 4, 0}, ESpatialBoundaryKind::Obstacle},
	{18, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle},
	{7, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Unknown},
	{9, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle},
	{10, 2, {0, -0.1, 0}, {0, 0.1, 0}, ESpatialBoundaryKind::Obstacle},
	{5, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::DropOff},
	{6, 3, {8, -1, 0}, {8, 0, 0}, ESpatialBoundaryKind::Obstacle},
	{11, 2, {0, 2, 0}, {0, 3, 0}, ESpatialBoundaryKind::Unknown}}};
struct FNav final : INavQuery
{
	FSpatialFakeNav Backend;
	std::array<FSpatialProjection, FSpatialCoverLimits::MaxSamples * 3> Calls{};
	std::size_t Count = 0;
	bool bEchoProjection = false;
	std::size_t FailureCall = (std::numeric_limits<std::size_t>::max)();
	ESpatialStatus FailureStatus = ESpatialStatus::Ready;
	FNav() noexcept = default;
	ESpatialStatus AcquireTile(const FSpatialRevision& Current, FSpatialNavLease& Out) noexcept override
	{
		return Backend.AcquireTile(Current, Out);
	}
	ESpatialStatus Project(const FSpatialRevision& Current, const FSpatialProjection& Request,
		FSpatialNavLocation& Out) noexcept override
	{
		Calls[Count++] = Request;
		if (Count == FailureCall)
		{
			return FailureStatus;
		}
		if (bEchoProjection)
		{
			Out = {Request.Position, 2};
			return ESpatialStatus::Ready;
		}
		return Backend.Project(Current, Request, Out);
	}
	ESpatialStatus TestReachability(const FSpatialRevision& Current, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Out) noexcept override
	{
		return Backend.TestReachability(Current, Request, Out);
	}
};
struct FPhysics final : IPhysicsQuery
{
	FSpatialFakePhysics Backend;
	std::array<FSpatialRay, FSpatialCoverLimits::MaxSamples * 47> Calls{};
	std::size_t Count = 0;
	FPhysics() noexcept = default;
	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override
	{
		const auto Result = Backend.SubmitRays(Batch, Out);
		if (Result == ESpatialStatus::Pending)
		{
			std::copy(Batch.Rays.begin(), Batch.Rays.end(), Calls.begin() + Count);
			Count += Batch.Rays.size();
		}
		return Result;
	}
	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override
	{
		return Backend.PollRays(Ticket, Results);
	}
	void RequestCancel(FSpatialTicket Ticket) noexcept override { Backend.RequestCancel(Ticket); }
};
void PrepareProviders(FNav& Nav, FPhysics& Physics, double Offset = 0.0, bool bSeparate = false)
{
	Require(Nav.Backend.Publish(Revision, Edges) == ESpatialStatus::Ready, "prepare fake navigation");
	Nav.Backend.SetProjectionOffset(Offset);
	if (bSeparate) { Nav.Backend.SeparateNorthStrip(); }
	Physics.Backend.Publish(Revision);
	Physics.Backend.EnableCoverScene();
}
ESpatialStatus Drive(FSpatialCoverWork& Work, FNav& Nav, FPhysics& Physics, FSpatialCoverLease& Out,
	std::size_t Budget, bool bDelay = true)
{
	std::array<FSpatialRayHit, FSpatialLimits::MaxRays> Hits{};
	for (std::size_t Call = 0; Call < 20'000; ++Call)
	{
		switch (Work.ReadPhase())
		{
		case ESpatialCoverWorkPhase::ProjectBase:
		case ESpatialCoverWorkPhase::ProjectLeft:
		case ESpatialCoverWorkPhase::ProjectRight:
		{
			FSpatialCoverProjectionWork Request;
			Require(Work.GetNextProjection(Request) == ESpatialStatus::Ready, "next projection");
			if (bDelay)
			{
				Require(Work.AcceptProjectionResult(Request.Token, Revision, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending,
					"delayed projection");
				Require(Work.AcceptProjectionResult(Request.Token, Revision, ESpatialStatus::Capacity, {}) == ESpatialStatus::Pending,
					"projection capacity");
				FSpatialCoverProjectionWork Retry;
				Require(Work.GetNextProjection(Retry) == ESpatialStatus::Ready && Retry.Token == Request.Token
					&& Retry.Projection.Position == Request.Projection.Position, "stable projection");
			}
			FSpatialNavLocation Location;
			const auto Result = Nav.Project(Revision, Request.Projection, Location);
			const auto Accepted = Work.AcceptProjectionResult(Request.Token, Revision, Result, Location);
			if (Accepted != ESpatialStatus::Ready) { return Accepted; }
			break;
		}
		case ESpatialCoverWorkPhase::RayBatch:
		{
			FSpatialCoverRayWork Request;
			Require(Work.GetNextRayBatch(Budget, Request) == ESpatialStatus::Ready, "next ray fragment");
			if (bDelay)
			{
				FSpatialCoverRayWork Retry;
				Require(Work.GetNextRayBatch(Budget, Retry) == ESpatialStatus::Ready && Retry.Token == Request.Token
					&& Retry.Rays.data() == Request.Rays.data() && Retry.Rays.size() == Request.Rays.size(), "stable ray fragment");
				if (Request.Rays.size() > 1)
				{
					Require(Work.GetNextRayBatch(Request.Rays.size() - 1, Retry) == ESpatialStatus::Capacity
						&& Retry.Token == Request.Token, "fragment cannot shrink after offer");
				}
				Require(Work.AcceptRayResults(Request.Token, Revision, ESpatialStatus::Pending, {}) == ESpatialStatus::Pending
					&& Work.AcceptRayResults(Request.Token, Revision, ESpatialStatus::Capacity, {}) == ESpatialStatus::Pending,
					"ray pending and capacity retain fragment");
				Require(Work.AcceptRayResults(Request.Token, Revision, ESpatialStatus::Ready, {}) == ESpatialStatus::InvalidInput,
					"wrong result count preserves offer");
			}
			FSpatialTicket Ticket;
			Require(Physics.SubmitRays({Revision, Request.Rays}, Ticket) == ESpatialStatus::Pending, "submit copied rays");
			Physics.Backend.Finish();
			const auto Result = Physics.PollRays(Ticket, Hits);
			Require(Result.Status == ESpatialStatus::Ready && Result.Count == Request.Rays.size(), "complete fragment");
			const auto Accepted = Work.AcceptRayResults(Request.Token, Revision, Result.Status, std::span{Hits}.first(Result.Count));
			if (Accepted != ESpatialStatus::Ready) { return Accepted; }
			break;
		}
		case ESpatialCoverWorkPhase::Complete:
			return Work.Finish(Revision, Out);
		case ESpatialCoverWorkPhase::Terminal:
			return Work.ReadStatus();
		default:
			return ESpatialStatus::InvalidInput;
		}
	}
	return ESpatialStatus::Failed;
}
void CompareTiles(const FSpatialCoverTile& A, const FSpatialCoverTile& B)
{
	Require(std::ranges::equal(A.GetBytes(), B.GetBytes()), "canonical legacy byte parity");
	Require(A.GetPoints().size() == B.GetPoints().size(), "point count parity");
	for (const auto& Point : A.GetPoints())
	{
		const auto CellsA = A.FindCell(Point.Location.Position);
		const auto CellsB = B.FindCell(Point.Location.Position);
		Require(CellsA.size() == CellsB.size(), "cell index count");
		for (std::size_t Index = 0; Index < CellsA.size(); ++Index)
		{
			Require(CellsA[Index].Key == CellsB[Index].Key && CellsA[Index].Point == CellsB[Index].Point, "cell index parity");
		}
		const auto ObstaclesA = A.FindObstacle(Point.Obstacle);
		const auto ObstaclesB = B.FindObstacle(Point.Obstacle);
		Require(ObstaclesA.size() == ObstaclesB.size(), "obstacle index count");
		for (std::size_t Index = 0; Index < ObstaclesA.size(); ++Index)
		{
			Require(ObstaclesA[Index].Key == ObstaclesB[Index].Key && ObstaclesA[Index].Point == ObstaclesB[Index].Point,
				"obstacle index parity");
		}
	}
}
void Parity()
{
	for (double Offset : {0.0, 0.15, -1.0})
	{
		for (bool bSeparate : {false, true})
		{
			auto LegacyPhysics = Support::TryMakeUnique<FPhysics>();
			auto AsyncPhysics = Support::TryMakeUnique<FPhysics>();
			Require(LegacyPhysics && AsyncPhysics, "physics fixture storage");
			FNav LegacyNav;
			FNav AsyncNav;
			PrepareProviders(LegacyNav, *LegacyPhysics, Offset, bSeparate);
			PrepareProviders(AsyncNav, *AsyncPhysics, Offset, bSeparate);
			FSpatialCoverGenerator Legacy;
			Require(Legacy.Prepare(Settings) == ESpatialStatus::Ready
				&& Legacy.Begin(LegacyNav, *LegacyPhysics, Revision) == ESpatialStatus::Pending, "legacy start");
			FSpatialCoverLease Expected;
			ESpatialStatus LegacyStatus = ESpatialStatus::Pending;
			for (std::size_t Count = 0; Count < 128 && LegacyStatus == ESpatialStatus::Pending; ++Count)
			{
				LegacyStatus = Legacy.Advance(Revision, Expected);
				LegacyPhysics->Backend.Finish();
			}
			Require(Expected && (LegacyStatus == ESpatialStatus::Ready || LegacyStatus == ESpatialStatus::Empty), "legacy completion");
			for (std::size_t Budget : {std::size_t{1}, std::size_t{47}, std::size_t{64}, std::size_t{235}})
			{
				AsyncNav.Count = 0;
				AsyncPhysics->Count = 0;
				FSpatialCoverPublicationPool Pool;
				FSpatialCoverWork Work;
				Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Ready && Work.Prepare(Settings) == ESpatialStatus::Ready,
					"async preparation");
				Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "async begin");
				FSpatialCoverLease Actual;
				Require(Drive(Work, AsyncNav, *AsyncPhysics, Actual, Budget) == LegacyStatus && Actual, "async completion");
				CompareTiles(*Expected, *Actual);
				Require(LegacyNav.Count == AsyncNav.Count && LegacyPhysics->Count == AsyncPhysics->Count, "provider request counts");
				for (std::size_t Index = 0; Index < LegacyNav.Count; ++Index)
				{
					Require(LegacyNav.Calls[Index].Position == AsyncNav.Calls[Index].Position
						&& LegacyNav.Calls[Index].MaxDistance == AsyncNav.Calls[Index].MaxDistance, "projection order parity");
				}
				for (std::size_t Index = 0; Index < LegacyPhysics->Count; ++Index)
				{
					Require(LegacyPhysics->Calls[Index].Start == AsyncPhysics->Calls[Index].Start
						&& LegacyPhysics->Calls[Index].End == AsyncPhysics->Calls[Index].End, "ray probe order parity");
				}
			}
		}
	}
}
void Preparation()
{
	FSpatialCoverPoolConfig Config{.Slots = 3};
	FSpatialCoverPoolPreparation PoolMeasure{99, 99};
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	Require(FSpatialCoverPublicationPool::Measure(Config, PoolMeasure) == ESpatialStatus::Ready
		&& PoolMeasure.AllocationCount == 4 && Before == Support::FFallibleAllocation::AllocationAttempts(), "pool measure");
	Config.MaxReservedBytes = PoolMeasure.ReservedBytes - 1;
	auto Sentinel = PoolMeasure;
	Require(FSpatialCoverPublicationPool::Measure(Config, Sentinel) == ESpatialStatus::Capacity
		&& Sentinel.ReservedBytes == PoolMeasure.ReservedBytes, "pool byte cap sentinel");
	FSpatialCoverPublicationPool Pool;
	Require(Pool.Prepare(Config) == ESpatialStatus::Capacity
		&& Before == Support::FFallibleAllocation::AllocationAttempts(), "budget checked before allocation");
	Config.MaxReservedBytes = PoolMeasure.ReservedBytes;
	Require(Pool.Prepare(Config) == ESpatialStatus::Ready && Pool.GetPreparedStorageBytes() == PoolMeasure.ReservedBytes,
		"exact prepared pool bytes");
	for (std::size_t Index = 0; Index < PoolMeasure.AllocationCount; ++Index)
	{
		const Support::FAllocationFailureScope Fault(Index);
		Require(Pool.Prepare(Config) == ESpatialStatus::AllocationFailure && Pool.IsPrepared()
			&& Pool.GetPreparedStorageBytes() == PoolMeasure.ReservedBytes, "every pool allocation rollback");
	}
	Require(FSpatialCoverPublicationPool::Measure({.Slots = 0}, Sentinel) == ESpatialStatus::InvalidInput,
		"zero slots");
	Require(FSpatialCoverPublicationPool::Measure({.Slots = (std::numeric_limits<std::uint32_t>::max)()}, Sentinel)
		== ESpatialStatus::Capacity, "oversize pool budget");
	FSpatialCoverWork Work;
	FSpatialCoverWorkPreparation Measured;
	Require(FSpatialCoverWork::Measure(Settings, Measured) == ESpatialStatus::Ready && Measured.AllocationCount == 1
		&& Work.Prepare(Settings) == ESpatialStatus::Ready && Work.GetPreparedStorageBytes() == Measured.ReservedBytes, "work bytes");
	{
		const Support::FAllocationFailureScope Fault(0);
		Require(Work.Prepare(Settings) == ESpatialStatus::AllocationFailure && Work.GetPreparedStorageBytes() == Measured.ReservedBytes,
			"work allocation rollback");
	}
	auto Invalid = Settings;
	Invalid.Spacing = 0.0;
	const auto WorkSentinel = Measured;
	Require(FSpatialCoverWork::Measure(Invalid, Measured) == ESpatialStatus::InvalidInput
		&& Measured.ReservedBytes == WorkSentinel.ReservedBytes, "invalid work preserves measurement");
	Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "old state usable after faults");
	Require(Work.Prepare(Settings) == ESpatialStatus::Busy, "busy work cannot reprepare");
	Work.Cancel();
	const std::array<FSpatialBoundary, 1> Oversize{{{1, 2, {0, 0, 0}, {0, 300, 0}, ESpatialBoundaryKind::Obstacle}}};
	Require(Work.Begin(Pool, Revision, Oversize) == ESpatialStatus::Capacity && !Work.IsBusy()
		&& !Pool.HasNonUniqueAnchors(), "sample overflow preflight");
}
void CheckLegacyProjectionFailures()
{
	const std::array<FSpatialBoundary, 1> Boundary{{{1, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle}}};
	FSpatialCoverPublicationPool Pool;
	FSpatialCoverWork Work;
	FSpatialCoverLease Sentinel;
	Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Ready && Work.Prepare(Settings) == ESpatialStatus::Ready
		&& Work.Begin(Pool, Revision, {}) == ESpatialStatus::Pending
		&& Work.Finish(Revision, Sentinel) == ESpatialStatus::Empty, "legacy failure output sentinel");
	for (const auto Status : {ESpatialStatus::Capacity, ESpatialStatus::Pending})
	{
		for (std::size_t Call = 1; Call <= 3; ++Call)
		{
			FNav Nav;
			Require(Nav.Backend.Publish(Revision, Boundary) == ESpatialStatus::Ready, "legacy failure source");
			Nav.bEchoProjection = true;
			Nav.FailureCall = Call;
			Nav.FailureStatus = Status;
			FSpatialFakePhysics Physics;
			Physics.Publish(Revision);
			FSpatialCoverGenerator Legacy;
			Require(Legacy.Prepare(Settings) == ESpatialStatus::Ready, "legacy failure prepare");
			const auto Expected = Status == ESpatialStatus::Capacity ? ESpatialStatus::Capacity : ESpatialStatus::Failed;
			Require(Legacy.Begin(Nav, Physics, Revision) == Expected && !Legacy.IsBusy() && Nav.Count == Call,
				"base and lateral legacy failure status");
			FSpatialCoverLease Out = Sentinel;
			Require(Legacy.Advance(Revision, Out) == ESpatialStatus::InvalidInput && Out.get() == Sentinel.get()
				&& Out->GetBytes().size() == 60, "failed begin leaves no pending work or changed output");
			Require(Legacy.Begin(Nav, Physics, Revision) == ESpatialStatus::InvalidInput, "failed begin consumes prepared candidate");
			Nav.Count = 0;
			Nav.FailureCall = (std::numeric_limits<std::size_t>::max)();
			Require(Legacy.Prepare(Settings) == ESpatialStatus::Ready
				&& Legacy.Begin(Nav, Physics, Revision) == ESpatialStatus::Pending && Legacy.IsBusy(), "legacy failure recovery");
			Legacy.RequestCancel();
			Require(Legacy.Advance(Revision, Out) == ESpatialStatus::Cancelled && !Legacy.IsBusy()
				&& Out.get() == Sentinel.get(), "legacy recovered cancellation preserves output");
		}
	}
}

void Projection()
{
	CheckLegacyProjectionFailures();
	// Finite elevated geometry can collapse short vertical probe endpoints at double precision.
	// The legacy adapter must retain Begin's projection-only boundary and reject probes in Advance.
	const std::array<FSpatialBoundary, 1> Elevated{{{1, 2, {0, 0, 1e308}, {0, 1, 1e308}, ESpatialBoundaryKind::Obstacle}}};
	FNav ElevatedNav;
	Require(ElevatedNav.Backend.Publish(Revision, Elevated) == ESpatialStatus::Ready, "elevated source");
	ElevatedNav.bEchoProjection = true;
	FSpatialFakePhysics ElevatedPhysics;
	ElevatedPhysics.Publish(Revision);
	FSpatialCoverGenerator Legacy;
	FSpatialCoverLease Unchanged;
	Require(Legacy.Prepare(Settings) == ESpatialStatus::Ready
		&& Legacy.Begin(ElevatedNav, ElevatedPhysics, Revision) == ESpatialStatus::Pending
		&& Legacy.Advance(Revision, Unchanged) == ESpatialStatus::InvalidInput && !Unchanged,
		"legacy deferred probe validation boundary");
	FSpatialCoverPublicationPool Pool;
	FSpatialCoverWork Work;
	Require(Pool.Prepare({.Slots = 2}) == ESpatialStatus::Ready && Work.Prepare(Settings) == ESpatialStatus::Ready,
		"projection preparation");
	Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "projection begin");
	FSpatialCoverProjectionWork Request;
	Require(Work.GetNextProjection(Request) == ESpatialStatus::Ready, "base request");
	Require(Work.AcceptProjectionResult(Request.Token, Revision, ESpatialStatus::Ready, {Request.Projection.Position, 0})
		== ESpatialStatus::Failed && !Work.IsBusy(), "invalid polygon terminal");
	Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "retry after failure");
	Require(Work.GetNextProjection(Request) == ESpatialStatus::Ready, "retry request");
	Require(Work.AcceptProjectionResult(Request.Token, Updated, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision
		&& Work.ReadPhase() == ESpatialCoverWorkPhase::ProjectBase, "stale projection keeps current job");
	Require(Work.AcceptProjectionResult(Request.Token, Revision, ESpatialStatus::Unavailable, {}) == ESpatialStatus::Unavailable
		&& !Work.IsBusy(), "unavailable requires explicit retry");
	Require(Work.Begin(Pool, Revision, {}) == ESpatialStatus::Pending && Work.ReadPhase() == ESpatialCoverWorkPhase::Complete,
		"loaded empty boundaries");
	FSpatialCoverLease Empty;
	Require(Work.Finish(Revision, Empty) == ESpatialStatus::Empty && Empty && !Empty->GetBytes().empty(), "sealed empty publication");
	Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "stale finish setup");
	FSpatialCoverLease Out = Empty;
	Require(Work.Finish(Updated, Out) == ESpatialStatus::StaleRevision && Out.get() == Empty.get() && !Work.IsBusy(),
		"stale current revision preserves output");
	auto Physics = Support::TryMakeUnique<FPhysics>();
	FNav Nav;
	PrepareProviders(Nav, *Physics);
	Physics->Backend.InjectInvalidHit();
	Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending
		&& Drive(Work, Nav, *Physics, Out, 64) == ESpatialStatus::Failed && Out.get() == Empty.get(),
		"invalid partial hit computation preserves active output");
}
void PoolReuse()
{
	FSpatialCoverPublicationPool Pool;
	FSpatialCoverWork Work;
	Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Ready && Work.Prepare(Settings) == ESpatialStatus::Ready, "pool setup");
	auto Physics = Support::TryMakeUnique<FPhysics>();
	FNav Nav;
	PrepareProviders(Nav, *Physics);
	Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending && Pool.HasNonUniqueAnchors(), "job anchor");
	Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Busy, "job blocks pool reprepare");
	FSpatialCoverLease Old;
	Require(Drive(Work, Nav, *Physics, Old, 64) == ESpatialStatus::Ready, "first publication");
	std::array<std::byte, 11'452> Bytes{};
	const auto Length = Old->GetBytes().size();
	std::copy(Old->GetBytes().begin(), Old->GetBytes().end(), Bytes.begin());
	Require(Work.Begin(Pool, Updated, {}) == ESpatialStatus::Capacity && Old->GetRevision() == Revision
		&& std::equal(Old->GetBytes().begin(), Old->GetBytes().end(), Bytes.begin()), "slow reader full preserves active");
	Require(Pool.Prepare({.Slots = 2}) == ESpatialStatus::Busy, "reader prevents pool chains");
	Old.reset();
	Require(!Pool.HasNonUniqueAnchors() && Work.Begin(Pool, Updated, {}) == ESpatialStatus::Pending, "released slot reused");
	FSpatialCoverLease Empty;
	Require(Work.Finish(Updated, Empty) == ESpatialStatus::Empty && Empty->GetBytes().size() == 60
		&& Empty->GetPoints().empty() && Empty->FindObstacle(7).empty() && Empty->FindCell({0, 0, 0}).empty()
		&& Length > Empty->GetBytes().size(), "all stale point and index state reset");
	Empty.reset();
	Require(Pool.Prepare({.Slots = 2}) == ESpatialStatus::Ready, "quiescent reprepare succeeds");
}
void CheckMaterialMoves()
{
	const std::array<FSpatialCoverMaterial, 1> ChangedMaterials{{{3, 17}}};
	const FSpatialCoverSettings Changed{.Spacing = 1.0, .Materials = ChangedMaterials};
	FSpatialCoverPublicationPool Pool;
	Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Ready, "move material pool");
	FSpatialCoverWork Source;
	Require(Source.Prepare(Settings) == ESpatialStatus::Ready, "cold move source");
	FSpatialCoverWork Cold(std::move(Source));
	Require(Source.Prepare(Changed) == ESpatialStatus::Ready, "overwrite cold moved source materials");
	auto Physics = Support::TryMakeUnique<FPhysics>();
	FNav Nav;
	PrepareProviders(Nav, *Physics);
	Require(Cold.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "cold move begin");
	FSpatialCoverLease Out;
	Require(Drive(Cold, Nav, *Physics, Out, 64) == ESpatialStatus::Ready, "cold move completes");
	Require(!Out->GetPoints().empty(), "move material points");
	for (const auto& Point : Out->GetPoints())
	{
		Require(Point.Material != 3 || Point.Protection == 200, "cold move uses destination material storage");
	}
	Out.reset();
	Require(Source.Prepare(Settings) == ESpatialStatus::Ready && Source.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending,
		"active move source");
	while (Source.ReadPhase() != ESpatialCoverWorkPhase::RayBatch)
	{
		FSpatialCoverProjectionWork Request;
		Require(Source.GetNextProjection(Request) == ESpatialStatus::Ready, "active move projection");
		FSpatialNavLocation Location;
		const auto Result = Nav.Backend.Project(Revision, Request.Projection, Location);
		Require(Source.AcceptProjectionResult(Request.Token, Revision, Result, Location) == ESpatialStatus::Ready,
			"active move projection accept");
	}
	FSpatialCoverRayWork Before;
	Require(Source.GetNextRayBatch(64, Before) == ESpatialStatus::Ready, "active move offered span");
	FSpatialCoverWork Active(std::move(Source));
	FSpatialCoverRayWork After;
	Require(!Source.IsBusy() && Source.Begin(Pool, Revision, {}) == ESpatialStatus::InvalidInput
		&& Active.GetNextRayBatch(64, After) == ESpatialStatus::Ready && After.Token == Before.Token
		&& After.Rays.data() != Before.Rays.data() && After.Rays.size() == Before.Rays.size(),
		"active move transfers issuer and rebinds offered span");
	Require(Source.Prepare(Changed) == ESpatialStatus::Ready, "overwrite active moved source materials");
	Nav.Count = 0;
	Physics->Count = 0;
	Require(Drive(Active, Nav, *Physics, Out, 64) == ESpatialStatus::Ready, "active moved state completes");
	for (const auto& Point : Out->GetPoints())
	{
		Require(Point.Material != 3 || Point.Protection == 200, "active move uses destination material storage");
	}
}

void Tokens()
{
	CheckMaterialMoves();
	FSpatialCoverPublicationPool Pool;
	FSpatialCoverWork A;
	FSpatialCoverWork B;
	Require(Pool.Prepare({.Slots = 2}) == ESpatialStatus::Ready && A.Prepare(Settings) == ESpatialStatus::Ready
		&& B.Prepare(Settings) == ESpatialStatus::Ready, "token setup");
	Require(A.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending && B.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending,
		"same revision jobs");
	FSpatialCoverProjectionWork First;
	FSpatialCoverProjectionWork Second;
	Require(A.GetNextProjection(First) == ESpatialStatus::Ready && B.GetNextProjection(Second) == ESpatialStatus::Ready
		&& First.Token != Second.Token, "issuer separates jobs");
	Require(B.AcceptProjectionResult(First.Token, Revision, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision,
		"cross-job token rejected");
	A.Cancel();
	B.Cancel();
	FSpatialCoverWork Moved(std::move(A));
	Require(A.Begin(Pool, Revision, Edges) == ESpatialStatus::InvalidInput, "moved source unprepared");
	Require(Moved.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending
		&& Moved.AcceptProjectionResult(First.Token, Revision, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision,
		"transferred state advances generation");
	Moved.Cancel();
	Require(A.Prepare(Settings) == ESpatialStatus::Ready && A.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending
		&& A.AcceptProjectionResult(First.Token, Revision, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision, "fresh issuer on source reuse");
	A.Cancel();
	Require(B.Prepare(Settings) == ESpatialStatus::Ready && B.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending
		&& B.AcceptProjectionResult(Second.Token, Revision, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision, "reprepare rejects old token");
	FSpatialCoverWorkTestAccess::ExhaustSequence(B);
	Require(B.GetNextProjection(Second) == ESpatialStatus::Ready
		&& B.AcceptProjectionResult(Second.Token, Revision, ESpatialStatus::Empty, {}) == ESpatialStatus::Capacity,
		"sequence overflow cannot alias");
	B.Cancel();
	FSpatialCoverWorkTestAccess::ExhaustGeneration(B);
	Require(B.Begin(Pool, Revision, Edges) == ESpatialStatus::Capacity && !B.IsBusy(), "generation overflow preflight");

	auto ReachRays = [&](FSpatialCoverWork& Work)
	{
		while (Work.ReadPhase() != ESpatialCoverWorkPhase::RayBatch)
		{
			FSpatialCoverProjectionWork Request;
			Require(Work.GetNextProjection(Request) == ESpatialStatus::Ready
				&& Work.AcceptProjectionResult(Request.Token, Revision, ESpatialStatus::Ready,
					{Request.Projection.Position, 2}) == ESpatialStatus::Ready, "prepare owned ray input");
		}
	};
	Require(A.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "cancel pending start");
	ReachRays(A);
	FSpatialCoverRayWork Ray;
	Require(A.GetNextRayBatch(64, Ray) == ESpatialStatus::Ready, "cancel pending fragment");
	auto Physics = Support::TryMakeUnique<FPhysics>();
	Physics->Backend.Publish(Revision);
	Physics->Backend.EnableCoverScene();
	FSpatialTicket Ticket;
	Require(Physics->SubmitRays({Revision, Ray.Rays}, Ticket) == ESpatialStatus::Pending, "independent copied provider work");
	A.Cancel();
	Require(!A.IsBusy() && !Pool.HasNonUniqueAnchors(), "cancel releases local candidate without acknowledgement");
	Require(A.Begin(Pool, Revision, {}) == ESpatialStatus::Pending, "reuse while external work remains");
	Physics->Backend.Finish();
	std::array<FSpatialRayHit, FSpatialLimits::MaxRays> Results{};
	const auto Polled = Physics->PollRays(Ticket, Results);
	Require(Polled.Status == ESpatialStatus::Ready
		&& A.AcceptRayResults(Ray.Token, Revision, Polled.Status, std::span{Results}.first(Polled.Count))
			== ESpatialStatus::StaleRevision, "late external completion cannot affect reused job");
	FSpatialCoverLease Empty;
	Require(A.Finish(Revision, Empty) == ESpatialStatus::Empty, "replacement still completes");
	Empty.reset();
	Require(A.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "ray sequence overflow setup");
	ReachRays(A);
	FSpatialCoverWorkTestAccess::ExhaustSequence(A);
	Require(A.GetNextRayBatch(64, Ray) == ESpatialStatus::Ready
		&& A.AcceptRayResults(Ray.Token, Revision, ESpatialStatus::Ready, std::span{Results}.first(Ray.Rays.size()))
			== ESpatialStatus::Capacity, "ray sequence overflow preserves pending fragment");
	A.Cancel();
	B = std::move(A);
	Require(A.Begin(Pool, Revision, {}) == ESpatialStatus::InvalidInput
		&& B.Prepare(Settings) == ESpatialStatus::Ready && B.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending,
		"move assignment clears source and permits fresh preparation");
	Require(B.AcceptProjectionResult(Second.Token, Revision, ESpatialStatus::Ready, {}) == ESpatialStatus::StaleRevision,
		"old destination token rejected");
	FSpatialCoverProjectionWork BeforeMove;
	Require(B.GetNextProjection(BeforeMove) == ESpatialStatus::Ready, "self move setup");
	B = std::move(B);
	Require(B.GetNextProjection(Second) == ESpatialStatus::Ready && Second.Token == BeforeMove.Token, "self move retains state");
	B.Cancel();
}
void Lifetime()
{
	FSpatialCoverLease Retained;
	{
		FSpatialCoverPublicationPool Pool;
		FSpatialCoverWork Work;
		Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Ready && Work.Prepare(Settings) == ESpatialStatus::Ready
			&& Work.Begin(Pool, Revision, {}) == ESpatialStatus::Pending
			&& Work.Finish(Revision, Retained) == ESpatialStatus::Empty, "lifetime publication");
	}
	Require(Retained && Retained->GetRevision() == Revision && Retained->GetBytes().size() == 60, "lease outlives all owners");
	std::thread Releaser([Owned = std::move(Retained)]() mutable { Owned.reset(); });
	Releaser.join();
}
void Allocations()
{
	FSpatialCoverPublicationPool Pool;
	FSpatialCoverWork Work;
	Require(Pool.Prepare({.Slots = 1}) == ESpatialStatus::Ready && Work.Prepare(Settings) == ESpatialStatus::Ready, "hot preparation");
	auto Physics = Support::TryMakeUnique<FPhysics>();
	FNav Nav;
	PrepareProviders(Nav, *Physics);
	bProbe = true;
	const auto Calibration = NewAttempts;
	void* Plain = ::operator new(17);
	void* Aligned = ::operator new(64, std::align_val_t{64});
	::operator delete(Plain);
	::operator delete(Aligned, std::align_val_t{64});
	bProbe = false;
	Require(NewAttempts == Calibration + 2, "calibrated allocation hooks");
	const auto BeforeNew = NewAttempts;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	bProbe = true;
	{
		const Support::FAllocationFailureScope FailAll(0);
		for (std::size_t Iteration = 0; Iteration < 4; ++Iteration)
		{
			Nav.Count = 0;
			Physics->Count = 0;
			Require(Work.Begin(Pool, Revision, Edges) == ESpatialStatus::Pending, "hot begin");
			FSpatialCoverLease Out;
			Require(Drive(Work, Nav, *Physics, Out, Iteration == 0 ? 1 : 64) == ESpatialStatus::Ready, "hot complete");
			Out.reset();
			Require(Work.Begin(Pool, Updated, {}) == ESpatialStatus::Pending, "hot replacement");
			Work.Cancel();
		}
	}
	bProbe = false;
	Require(NewAttempts == BeforeNew && Support::FFallibleAllocation::AllocationAttempts() == Before, "zero hot actual allocation");
}
}

int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 1; }
	const std::string_view Case = Argv[1];
	if (Case == "preparation") { Preparation(); }
	else if (Case == "parity") { Parity(); }
	else if (Case == "projection") { Projection(); }
	else if (Case == "pool") { PoolReuse(); }
	else if (Case == "tokens") { Tokens(); }
	else if (Case == "lifetime") { Lifetime(); }
	else if (Case == "allocations") { Allocations(); }
	else { return 1; }
	return 0;
}
