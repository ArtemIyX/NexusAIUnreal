#include "Beliefs/BeliefNavigationSnapshot.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <thread>
using namespace Nexus::Beliefs;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)
int main()
{
	std::array<FBeliefNavigationCell, 3> Cells;
	for (unsigned Index = 0; Index < 3; ++Index) { Cells[Index].PositionM = {1.5 * Index, 0, 0}; Cells[Index].State = EBeliefNavigationCellState::Walkable; }
	Cells[0].Neighbours[0] = 1; Cells[0].Count = 1;
	Cells[1].Neighbours = {0, 2, 0, 0}; Cells[1].Count = 2;
	Cells[2].Neighbours[0] = 1; Cells[2].Count = 1;
	FBeliefNavigationInput Input{{1, 7}, 3, 1, 0, 0, 1.5, Cells};
	FBeliefNavigationLimits Limits; FBeliefNavigationCapacity Capacity;
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FBeliefNavigationSnapshot::Measure(Input, Limits, Capacity) == EBeliefStatus::Ok && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FBeliefNavigationLease Snapshot;
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, Limits, Snapshot) == EBeliefStatus::Ok && Snapshot->GetRetainedBytes() == Capacity.ReservedBytes);
	const auto Sites = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(Sites == Capacity.AllocationCount && Snapshot->GetStats().DirectedEdges == 4);
	auto SparseLimits = Limits; SparseLimits.MaxOptionalCacheBytes = 0; FBeliefNavigationLease Sparse;
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, SparseLimits, Sparse) == EBeliefStatus::Ok && std::ranges::equal(Snapshot->GetCanonicalBytes(), Sparse->GetCanonicalBytes()));
	FBeliefNavLocation Start, Partial; std::array<FBeliefNavLocation, 4> Neighbours;
	REQUIRE(Snapshot->Project({.75, 0, 0}, .75, Start) == EBeliefNavigationStatus::Available && Start.Node == 1 && Start.Region == 1);
	REQUIRE(Snapshot->Neighbours(Start, Neighbours).Count == 1 && Neighbours[0].Node == 2);
	REQUIRE(Snapshot->Step(Start, Neighbours[0], .5, Partial) == EBeliefNavigationStatus::Available && Partial.PositionM.X == .5 && Partial.Destination == 2);
	REQUIRE(Snapshot->Neighbours(Partial, Neighbours).Count == 1);
	for (std::size_t Index = 0; Index < Snapshot->GetCanonicalBytes().size(); ++Index)
	{
		auto Output = Snapshot;
		REQUIRE(FBeliefNavigationSnapshot::Decode(Snapshot->GetCanonicalBytes().first(Index), Limits, Output) != EBeliefStatus::Ok && Output.get() == Snapshot.get());
	}
	FBeliefNavigationLease Decoded;
	Cells[0].PositionM.Y = -0.0;
	FBeliefNavigationLease Signed;
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, Limits, Signed) == EBeliefStatus::Ok);
	REQUIRE(FBeliefNavigationSnapshot::Decode(Signed->GetCanonicalBytes(), Limits, Decoded) == EBeliefStatus::Ok);
	FBeliefNavLocation SignedLocation;
	REQUIRE(Decoded->Project({0, 0, 0}, 0, SignedLocation) == EBeliefNavigationStatus::Available && std::bit_cast<std::uint64_t>(SignedLocation.PositionM.Y) == std::bit_cast<std::uint64_t>(-0.0));
	Cells[0].PositionM.Y = 0.0;
	REQUIRE(FBeliefNavigationSnapshot::Decode(Snapshot->GetCanonicalBytes(), Limits, Decoded) == EBeliefStatus::Ok && std::ranges::equal(Decoded->GetCanonicalBytes(), Snapshot->GetCanonicalBytes()));
	const auto DecodeBefore = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FBeliefNavigationSnapshot::Decode(Snapshot->GetCanonicalBytes(), Limits, Decoded) == EBeliefStatus::Ok);
	const auto DecodeSites = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - DecodeBefore;
	unsigned DecodeFallback = 0;
	for (std::size_t Index = 0; Index < DecodeSites; ++Index)
	{
		auto Output = Snapshot; EBeliefStatus Status;
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = FBeliefNavigationSnapshot::Decode(Snapshot->GetCanonicalBytes(), Limits, Output); }
		if (Status == EBeliefStatus::Ok) { ++DecodeFallback; REQUIRE(Output->GetStats().OptionalCacheBytes == 0); }
		else { REQUIRE(Status == EBeliefStatus::AllocationFailure && Output.get() == Snapshot.get()); }
	}
	REQUIRE(DecodeSites == Sites + 1 && DecodeFallback == 1);
	unsigned Fallback = 0;
	for (std::size_t Index = 0; Index < Sites; ++Index)
	{
		auto Output = Snapshot; EBeliefStatus Status;
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = FBeliefNavigationSnapshot::Prepare(Input, Limits, Output); }
		if (Status == EBeliefStatus::Ok) { ++Fallback; REQUIRE(Output->GetStats().OptionalCacheBytes == 0); }
		else { REQUIRE(Status == EBeliefStatus::AllocationFailure && Output.get() == Snapshot.get()); }
	}
	REQUIRE(Fallback == 1);
	auto Cold = Limits; Cold.MaxColdPeakBytes = Capacity.RequiredBytes + Snapshot->GetStats().ColdScratchBytes;
	FBeliefNavigationLease ColdSparse;
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, Cold, ColdSparse) == EBeliefStatus::Ok && ColdSparse->GetStats().OptionalCacheBytes == 0);
	Cold.MaxColdPeakBytes -= 1;
	const auto ColdAttempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, Cold, ColdSparse) == EBeliefStatus::CapacityExceeded && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == ColdAttempts);
	auto Small = Limits; Small.MaxPreparedBytes = Capacity.RequiredBytes - 1;
	const auto Attempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, Small, Decoded) == EBeliefStatus::CapacityExceeded && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	Cells[1].Neighbours[1] = 0; REQUIRE(FBeliefNavigationSnapshot::Prepare(Input, Limits, Decoded) == EBeliefStatus::InvalidEvidence); Cells[1].Neighbours[1] = 2;
	REQUIRE(Nexus::AITransport::Tests::AllocationProbe::Calibrate());
	bool Valid = true; Nexus::AITransport::Tests::AllocationProbe::Begin();
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		FBeliefNavLocation A, B; std::array<FBeliefNavLocation, 4> Left, Right;
		if (Snapshot->Project({.75, 0, 0}, .75, A) != Sparse->Project({.75, 0, 0}, .75, B) || A.Node != B.Node
			|| Snapshot->Neighbours(A, Left).Count != Sparse->Neighbours(B, Right).Count
			|| Snapshot->Step(A, Left[0], .5, A) != Sparse->Step(B, Right[0], .5, B) || A.Node != B.Node || A.Destination != B.Destination
			|| std::bit_cast<std::uint64_t>(A.PositionM.X) != std::bit_cast<std::uint64_t>(B.PositionM.X)) { Valid = false; break; }
	}
	const auto Allocations = Nexus::AITransport::Tests::AllocationProbe::End(); REQUIRE(Valid && Allocations == 0);
	bool ThreadValid = false;
	std::thread Thread([Owned = std::move(Decoded), &ThreadValid]() mutable { FBeliefNavLocation L; ThreadValid = Owned->Project({0, 0, 0}, 0, L) == EBeliefNavigationStatus::Available; Owned.reset(); });
	Thread.join(); REQUIRE(ThreadValid);
	Nexus::RuntimeSupport::FBuffer<FBeliefNavigationCell> MaximumCells;
	REQUIRE(MaximumCells.TryResize(1024));
	FBeliefNavigationInput Maximum{{2, 8}, 32, 32, 0, 0, 1.5, MaximumCells};
	FBeliefNavigationLease MaximumSnapshot;
	REQUIRE(FBeliefNavigationSnapshot::Prepare(Maximum, Limits, MaximumSnapshot) == EBeliefStatus::Ok && MaximumSnapshot->GetCellCount() == 1024
		&& MaximumSnapshot->GetStats().CanonicalBytes == 43072 && MaximumSnapshot->GetStats().OptionalCacheBytes == 0);
	FBeliefNavLocation Unknown = Start;
	REQUIRE(MaximumSnapshot->Project({0, 0, 0}, 0, Unknown) == EBeliefNavigationStatus::Unknown && Unknown.Node == Start.Node);
	std::printf("nav required=%zu reserved=%zu prepare allocations=%zu fallback=%u hot=%zu\n", Capacity.RequiredBytes, Capacity.ReservedBytes, Sites, Fallback, Allocations);
	return 0;
}
