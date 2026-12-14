#include "Spatial/SpatialTerrainPublicationPool.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "AttentionAllocationProbe.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>

namespace
{
using namespace Nexus::Spatial;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;
using FFailure = Nexus::RuntimeSupport::FAllocationFailureScope;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
constexpr FSpatialRevision Source{{9, 14}, 2, 3, 4};
constexpr FSpatialTerrainGrid RidgeGrid{-4.0, 0.0, 4.0, 4.0, 3, 1};
constexpr std::array<FSpatialTerrainSample, 3> Ridge{{{0.0, true}, {4.0, true}, {0.0, true}}};
constexpr std::uint64_t Golden = 0x842722f3e55eb27eULL;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Terrain pool failure: %s\n", Message);
		std::exit(1);
	}
}

void CheckSame(const FSpatialTerrainTile& Expected, const FSpatialTerrainTile& Actual)
{
	Require(Expected.GetSource() == Actual.GetSource() && Expected.GetContentId() == Actual.GetContentId()
		&& std::ranges::equal(Expected.GetBytes(), Actual.GetBytes()), "exact canonical wire and revision parity");
	Require(Expected.GetCells().size() == Actual.GetCells().size(), "cell count parity");
	for (std::size_t Index = 0; Index < Expected.GetCells().size(); ++Index)
	{
		const auto& A = Expected.GetCells()[Index];
		const auto& B = Actual.GetCells()[Index];
		Require(std::bit_cast<std::uint64_t>(A.Height) == std::bit_cast<std::uint64_t>(B.Height)
			&& A.HorizonDegrees == B.HorizonDegrees && A.HorizonSampled == B.HorizonSampled
			&& A.HorizonComplete == B.HorizonComplete && A.CrestFacing == B.CrestFacing
			&& A.MilitaryCrestFacing == B.MilitaryCrestFacing && A.SlopeDegrees == B.SlopeDegrees
			&& A.bHasHeight == B.bHasHeight && A.bHasSlope == B.bHasSlope, "all logical cells match legacy");
	}
}

void Preparation()
{
	FSpatialTerrainPublicationPool Pool;
	Require(!Pool.IsPrepared() && !Pool.HasNonUniqueAnchors()
		&& Pool.GetPreparedStorageBytes() == sizeof(Pool), "default pool storage");
	FSpatialTerrainLease Output;
	Require(Pool.Build(Source, RidgeGrid, Ridge, Output) == ESpatialStatus::Unavailable && !Output, "unprepared build");
	FSpatialTerrainPoolConfig Config{2, 16, 1024 * 1024};
	FSpatialTerrainPoolPreparation Measured;
	const std::size_t BeforeMeasure = FAllocation::AllocationAttempts();
	Require(Pool.Measure(Config, Measured) == ESpatialStatus::Ready && Measured.AllocationCount == 7
		&& BeforeMeasure == FAllocation::AllocationAttempts(), "allocation-free exact measurement");
	const std::size_t BeforePrepare = FAllocation::AllocationAttempts();
	Require(Pool.Prepare(Config) == ESpatialStatus::Ready && Pool.IsPrepared()
		&& FAllocation::AllocationAttempts() - BeforePrepare == Measured.AllocationCount
		&& Pool.GetPreparedStorageBytes() == Measured.ReservedBytes, "all allocations accounted");
	for (std::size_t Index = 0; Index < Measured.AllocationCount; ++Index)
	{
		{
			const FFailure Failure(Index);
			const std::size_t Before = FAllocation::AllocationAttempts();
			Require(Pool.Prepare(Config) == ESpatialStatus::AllocationFailure
				&& FAllocation::AllocationAttempts() - Before == Index + 1
				&& Pool.GetPreparedStorageBytes() == Measured.ReservedBytes, "every cold fault preserves old pool");
		}
		Require(Pool.Build(Source, RidgeGrid, Ridge, Output) == ESpatialStatus::Ready
			&& Output->GetContentId() == Golden, "old pool remains usable after failed preparation");
		Output.reset();
	}
	Config.MaxReservedBytes = Measured.ReservedBytes;
	Require(Pool.Prepare(Config) == ESpatialStatus::Ready, "exact byte budget");
	--Config.MaxReservedBytes;
	FSpatialTerrainPoolPreparation Sentinel{123, 456};
	const std::size_t BeforeInvalid = FAllocation::AllocationAttempts();
	Require(Pool.Measure(Config, Sentinel) == ESpatialStatus::Capacity && Sentinel.ReservedBytes == 123
		&& Sentinel.AllocationCount == 456 && Pool.Prepare(Config) == ESpatialStatus::Capacity,
		"one-byte-short budget preserves measurement and old pool");
	Config = {0, 16, 1024 * 1024};
	Require(Pool.Prepare(Config) == ESpatialStatus::InvalidInput, "zero slots");
	Config = {1, 0, 1024 * 1024};
	Require(Pool.Prepare(Config) == ESpatialStatus::InvalidInput, "zero cell bound");
	Config.MaxCells = FSpatialTerrainLimits::MaxCells + 1;
	Require(Pool.Prepare(Config) == ESpatialStatus::InvalidInput, "excess cell bound");
	Config = {std::numeric_limits<std::uint32_t>::max(), FSpatialTerrainLimits::MaxCells,
		std::numeric_limits<std::size_t>::max()};
	FSpatialTerrainPoolPreparation Huge;
	const ESpatialStatus HugeStatus = Pool.Measure(Config, Huge);
	Require(HugeStatus == ESpatialStatus::Capacity || (HugeStatus == ESpatialStatus::Ready
		&& Huge.ReservedBytes > Measured.ReservedBytes), "large count arithmetic never wraps");
	Require(BeforeInvalid == FAllocation::AllocationAttempts(), "invalid preparation performs no allocation");
}

void Parity()
{
	FSpatialTerrainPublicationPool Pool;
	Require(Pool.Prepare({1, FSpatialTerrainLimits::MaxCells, 1024 * 1024}) == ESpatialStatus::Ready, "parity pool");
	FSpatialTerrainLease Expected;
	FSpatialTerrainLease Actual;
	Require(FSpatialTerrainTile::Build(Source, RidgeGrid, Ridge, Expected) == ESpatialStatus::Ready
		&& Pool.Build(Source, RidgeGrid, Ridge, Actual) == ESpatialStatus::Ready
		&& Actual->GetContentId() == Golden && Actual->GetBytes().size() == 184, "legacy golden unchanged");
	CheckSame(*Expected, *Actual);
	Actual.reset();
	std::array<FSpatialTerrainSample, FSpatialTerrainLimits::MaxCells> Samples;
	std::uint32_t Seed = 0x81924567;
	for (std::size_t Index = 0; Index < Samples.size(); ++Index)
	{
		Seed = Seed * 1664525u + 1013904223u;
		Samples[Index] = {static_cast<double>((Seed >> 16) % 97) * 0.125, Index % 13 != 0};
	}
	const FSpatialTerrainGrid Grid{-128.0, -128.0, 4.0, 32.0, 64, 64};
	Require(FSpatialTerrainTile::Build(Source, Grid, Samples, Expected) == ESpatialStatus::Ready
		&& Pool.Build(Source, Grid, Samples, Actual) == ESpatialStatus::Ready, "seeded worst-size build");
	CheckSame(*Expected, *Actual);
	Actual.reset();
	auto Zeros = Ridge;
	Zeros[0].Height = -0.0;
	FSpatialTerrainGrid SignedGrid = RidgeGrid;
	SignedGrid.OriginY = -0.0;
	Require(Pool.Build(Source, SignedGrid, Zeros, Actual) == ESpatialStatus::Ready
		&& !std::signbit(Actual->GetGrid().OriginY) && !std::signbit(Actual->GetCells()[0].Height)
		&& Actual->GetContentId() == Golden, "negative zero normalizes exactly");
	Actual.reset();
	const FSpatialTerrainGrid Translated{100.0, 100.0, 0.3, 0.6, 2, 2};
	const std::array<FSpatialTerrainSample, 4> Input{{{0.0, true}, {1.0, true}, {2.0, true}, {3.0, true}}};
	Require(FSpatialTerrainTile::Build(Source, Translated, Input, Expected) == ESpatialStatus::Ready
		&& Pool.Build(Source, Translated, Input, Actual) == ESpatialStatus::Ready, "translated fractional grid");
	CheckSame(*Expected, *Actual);
	const double Boundary = Translated.OriginX + Translated.CellSize;
	Require(Actual->FindCell(Boundary, Boundary) == &Actual->GetCells()[3]
		&& Actual->FindCell(std::nextafter(Boundary, Translated.OriginX), Translated.OriginY) == &Actual->GetCells()[0],
		"pooled cell lookup retains exact grid boundaries");
}

void Reuse()
{
	FSpatialTerrainPublicationPool Pool;
	Require(Pool.Prepare({1, FSpatialTerrainLimits::MaxCells, 1024 * 1024}) == ESpatialStatus::Ready, "reuse pool");
	FSpatialTerrainLease Actual;
	Require(Pool.Build(Source, RidgeGrid, Ridge, Actual) == ESpatialStatus::Ready, "initial crest state");
	const FSpatialTerrainTile* Address = Actual.get();
	Actual.reset();
	std::array<FSpatialTerrainSample, FSpatialTerrainLimits::MaxCells> Samples;
	for (std::size_t Iteration = 0; Iteration < 12; ++Iteration)
	{
		const std::size_t Count = Iteration % 3 == 0 ? 4096 : (Iteration % 3 == 1 ? 3 : 1);
		const FSpatialTerrainGrid Grid{0.0, 0.0, 4.0, 4.0,
			static_cast<std::uint16_t>(Count == 4096 ? 64 : Count),
			static_cast<std::uint16_t>(Count == 4096 ? 64 : 1)};
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			Samples[Index] = {Iteration % 2 == 0 ? 0.0 : static_cast<double>(Index % 7), Iteration % 4 != 0};
		}
		FSpatialRevision Revision = Source;
		Revision.Tile += Iteration;
		FSpatialTerrainLease Expected;
		Require(FSpatialTerrainTile::Build(Revision, Grid, std::span{Samples}.first(Count), Expected) == ESpatialStatus::Ready
			&& Pool.Build(Revision, Grid, std::span{Samples}.first(Count), Actual) == ESpatialStatus::Ready
			&& Actual.get() == Address, "same anchor reused across growth and shrink");
		CheckSame(*Expected, *Actual);
		Actual.reset();
	}
}

void Capacity()
{
	FSpatialTerrainPublicationPool Pool;
	Require(Pool.Prepare({2, 3, 1024 * 1024}) == ESpatialStatus::Ready, "bounded pool");
	FSpatialTerrainLease First;
	FSpatialTerrainLease Second;
	Require(Pool.Build(Source, RidgeGrid, Ridge, First) == ESpatialStatus::Ready, "first pin");
	FSpatialRevision Next = Source;
	++Next.Collision;
	Require(Pool.Build(Next, RidgeGrid, Ridge, Second) == ESpatialStatus::Ready, "second pin");
	const FSpatialTerrainTile* Original = First.get();
	const std::size_t Before = FAllocation::AllocationAttempts();
	Require(Pool.HasNonUniqueAnchors() && Pool.Prepare({1, 3, 1024 * 1024}) == ESpatialStatus::Busy
		&& Pool.Build(Next, RidgeGrid, Ridge, First) == ESpatialStatus::Capacity
		&& First.get() == Original && First->GetContentId() == Golden && Before == FAllocation::AllocationAttempts(),
		"full pool and reader-blocked reprepare preserve active output without allocation");
	Second.reset();
	Require(Pool.Build(Next, RidgeGrid, Ridge, Second) == ESpatialStatus::Ready
		&& First->GetContentId() == Golden && First->GetSource() == Source, "release permits retry; held bytes immutable");
	const auto Invalid = [&Pool, &First, Original](FSpatialRevision Revision, FSpatialTerrainGrid Grid,
		std::span<const FSpatialTerrainSample> Samples, ESpatialStatus Status) {
		const std::size_t Before = FAllocation::AllocationAttempts();
		Require(Pool.Build(Revision, Grid, Samples, First) == Status && First.get() == Original
			&& First->GetContentId() == Golden && Before == FAllocation::AllocationAttempts(),
			"invalid build preserves caller lease before any allocation or mutation");
	};
	Invalid({}, RidgeGrid, Ridge, ESpatialStatus::InvalidInput);
	auto BadGrid = RidgeGrid;
	BadGrid.OriginX = std::numeric_limits<double>::quiet_NaN();
	Invalid(Source, BadGrid, Ridge, ESpatialStatus::InvalidInput);
	Invalid(Source, RidgeGrid, std::span{Ridge}.first(2), ESpatialStatus::InvalidInput);
	auto Bad = Ridge;
	Bad[0] = {std::numeric_limits<double>::infinity(), false};
	Invalid(Source, RidgeGrid, Bad, ESpatialStatus::InvalidInput);
	const std::array<FSpatialTerrainSample, 4> Four{};
	Invalid(Source, {0.0, 0.0, 4.0, 4.0, 4, 1}, Four, ESpatialStatus::Capacity);
	std::array<FSpatialTerrainSample, 65> Excess{};
	Invalid(Source, {0.0, 0.0, 4.0, 4.0, 65, 1}, Excess, ESpatialStatus::Capacity);
	First.reset();
	Second.reset();
	Require(!Pool.HasNonUniqueAnchors() && Pool.Prepare({1, 3, 1024 * 1024}) == ESpatialStatus::Ready,
		"released readers permit reprepare without retired pool chains");
}

void Lifetime()
{
	FSpatialTerrainLease Held;
	{
		FSpatialTerrainPublicationPool Pool;
		Require(Pool.Prepare({1, 3, 1024 * 1024}) == ESpatialStatus::Ready
			&& Pool.Build(Source, RidgeGrid, Ridge, Held) == ESpatialStatus::Ready, "lifetime publication");
	}
	bool bPure = false;
	std::thread Reader([Lease = std::move(Held), &bPure]() mutable {
		bPure = Lease->GetContentId() == Golden && Lease->GetCells()[1].Height == 4.0;
		Lease.reset();
	});
	Reader.join();
	Require(bPure && !Held, "reader survives pool destruction and performs final release on another thread");
	FSpatialTerrainPublicationPool First;
	FSpatialTerrainPublicationPool Second;
	Require(First.Prepare({1, 3, 1024 * 1024}) == ESpatialStatus::Ready
		&& Second.Prepare({1, 3, 1024 * 1024}) == ESpatialStatus::Ready, "independent pools");
	FSpatialTerrainLease A;
	FSpatialTerrainLease B;
	Require(First.Build(Source, RidgeGrid, Ridge, A) == ESpatialStatus::Ready
		&& Second.Build(Source, RidgeGrid, Ridge, B) == ESpatialStatus::Ready && A.get() != B.get(),
		"no cross-pool anchor alias");
	A.reset();
	Require(!First.HasNonUniqueAnchors() && Second.HasNonUniqueAnchors(), "independent reader pressure");
}

void Allocations()
{
	Require(FProbe::Calibrate(), "ordinary aligned probe calibration");
	FSpatialTerrainPublicationPool Pool;
	Require(Pool.Prepare({2, 3, 1024 * 1024}) == ESpatialStatus::Ready, "hot pool");
	const std::size_t BeforeOrdinary = FProbe::GetCount();
	const std::size_t BeforeFallible = FAllocation::AllocationAttempts();
	{
		const FFailure Failure(0);
		for (std::size_t Index = 0; Index < 128; ++Index)
		{
			FSpatialTerrainLease Lease;
			Require(Pool.Build(Source, RidgeGrid, Ridge, Lease) == ESpatialStatus::Ready
				&& Lease->GetContentId() == Golden, "allocation-free build under forced allocator failure");
			FSpatialTerrainLease Reader = Lease;
			Require(Pool.HasNonUniqueAnchors() && Reader->GetBytes().size() == 184, "hot reader copy");
		}
	}
	Require(BeforeOrdinary == FProbe::GetCount() && BeforeFallible == FAllocation::AllocationAttempts(),
		"zero owner-local ordinary aligned and fallible hot allocations");
}
}

int main(int Count, char** Arguments)
{
	if (Count != 2) { return 2; }
	if (std::strcmp(Arguments[1], "preparation") == 0) { Preparation(); }
	else if (std::strcmp(Arguments[1], "parity") == 0) { Parity(); }
	else if (std::strcmp(Arguments[1], "reuse") == 0) { Reuse(); }
	else if (std::strcmp(Arguments[1], "capacity") == 0) { Capacity(); }
	else if (std::strcmp(Arguments[1], "lifetime") == 0) { Lifetime(); }
	else if (std::strcmp(Arguments[1], "allocations") == 0) { Allocations(); }
	else { return 2; }
	return 0;
}
