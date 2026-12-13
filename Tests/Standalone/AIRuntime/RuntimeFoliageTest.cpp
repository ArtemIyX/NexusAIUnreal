#include "AIRuntime/RuntimeFoliageProtocol.h"
#include "RuntimeFoliageCatalogState.h"
#include "Foliage/Bake/FoliageCook.h"
#include "Foliage/FoliageSnapshot.h"
#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/GridTransmittancePort.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
struct FFoliageFixture
{
	Foliage::FFoliageCookedBytes Cooked;
	std::array<Foliage::FFoliageMedium, 2> Media{{{9, {0, 0, 0}, {8, 8, 8}, .2}, {3, {0, 0, 0}, {8, 8, 8}, .1}}};
	FRuntimeFoliageSceneView View;
	FRuntimeFoliageSceneLimits Limits;
	bool Prepare() noexcept
	{
		Foliage::FFoliageCookedData Input;
		if (!Input.Profiles.TryResize(1) || !Input.Placements.TryResize(1) || !Input.Tiles.TryResize(1)) { return false; }
		Input.Profiles[0].Key = 1; Input.Profiles[0].SourceHash = 17; Input.Profiles[0].SamplingVersion = 1;
		Input.Profiles[0].RadiiMetres = {1, 1, 1};
		Input.Profiles[0].SigmaLow = 1; Input.Profiles[0].SigmaHigh = 1;
		Input.Placements[0].Key = 2; Input.Placements[0].ProfileKey = 1; Input.Placements[0].CentreMetres = {2, 2, 2};
		Input.Tiles[0] = {0, 0, true, {}};
		if (Foliage::FFoliageCook::Encode(Input, {}, Cooked) != Foliage::EFoliageBuildStatus::Ready) { return false; }
		View.Key = {1, 1}; View.CookedGeometry = Cooked; View.Environment = {.1, 0, 0, Media};
		View.DefaultRegionalSigma = .7; return true;
	}
};
bool FoliageCodec()
{
	FFoliageFixture F; REQUIRE(F.Prepare());
	FRuntimeFoliageSceneCapacity Capacity;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(MeasureFoliageScene(F.View, F.Limits, Capacity) == EFoliageSceneStatus::Ready
		&& Capacity.CanonicalBytes == 114 + F.Cooked.size() + 128
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	RuntimeSupport::FBuffer<std::byte> Bytes;
	REQUIRE(EncodeFoliageEnvelope(F.View, F.Limits, Bytes) == EFoliageSceneStatus::Ready && Bytes.size() == Capacity.CanonicalBytes);
	FRuntimeFoliageDecodedScene Decoded;
	REQUIRE(DecodeFoliageEnvelope(Bytes, F.Limits, Decoded) == EFoliageSceneStatus::Ready
		&& Decoded.Key == F.View.Key && Decoded.Media.size() == 2 && Decoded.Media[0].Key == 3 && Decoded.Media[1].Key == 9
		&& Decoded.FogSigma == .1 && Decoded.DefaultRegionalSigma == .7);
	auto* Geometry = Decoded.Geometry.Profiles.data();
	for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
	{
		REQUIRE(DecodeFoliageEnvelope(std::span<const std::byte>{Bytes.data(), Index}, F.Limits, Decoded) != EFoliageSceneStatus::Ready
			&& Decoded.Key == F.View.Key && Decoded.Geometry.Profiles.data() == Geometry && Decoded.Media[0].Key == 3);
	}
	RuntimeSupport::FBuffer<std::byte> Reversed;
	std::swap(F.Media[0], F.Media[1]);
	REQUIRE(EncodeFoliageEnvelope(F.View, F.Limits, Reversed) == EFoliageSceneStatus::Ready && std::ranges::equal(Bytes, Reversed));
	FRuntimeFoliageSceneLease A, B;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, A) == EFoliageSceneStatus::Ready
		&& PrepareFoliageScene(Bytes, F.Limits, B) == EFoliageSceneStatus::Ready
		&& std::ranges::equal(A.GetContext()->GetBytes(), B.GetContext()->GetBytes()));
	Foliage::FTransmittanceQuery Query{1, 1, 100, {.5, 2, 2}, {4, 2, 2}};
	const auto X = Foliage::FFoliageGridMarcher::March(*A.GetSnapshot().get(), Query, {});
	const auto Y = Foliage::FFoliageGridMarcher::March(*B.GetSnapshot().get(), Query, {});
	REQUIRE(X.Status == Foliage::ETransmittanceStatus::Exact && Y.Status == X.Status
		&& std::bit_cast<std::uint64_t>(X.Transmittance) == std::bit_cast<std::uint64_t>(Y.Transmittance)
		&& X.Work.Cells == Y.Work.Cells && X.Work.Intersections == Y.Work.Intersections);
	auto Bad = F.View; Bad.Grid.MaxSnapshotBytes = F.Limits.MaxSnapshotBytes + 1;
	auto* Old = Bytes.data();
	REQUIRE(EncodeFoliageEnvelope(Bad, F.Limits, Bytes) == EFoliageSceneStatus::ByteCapacity && Bytes.data() == Old);
	Bad = F.View; Bad.Environment.FogSigma = std::numeric_limits<double>::quiet_NaN();
	REQUIRE(EncodeFoliageEnvelope(Bad, F.Limits, Bytes) == EFoliageSceneStatus::InvalidScene && Bytes.data() == Old);
	RuntimeSupport::FBuffer<std::byte> Alias;
	REQUIRE(Alias.TryCopy(F.Cooked));
	auto AliasView = F.View; AliasView.CookedGeometry = Alias;
	REQUIRE(EncodeFoliageEnvelope(AliasView, F.Limits, Alias) == EFoliageSceneStatus::Ready && std::ranges::equal(Alias, Reversed));
	const auto OwnedCanonical = A.GetContext()->GetBytes();
	REQUIRE(PrepareFoliageScene(OwnedCanonical, F.Limits, A) == EFoliageSceneStatus::Ready
		&& std::ranges::equal(A.GetContext()->GetBytes(), Reversed));
	const auto BeforeBadCounts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (unsigned Index = 110; Index < 114; ++Index) { Bytes[Index] = std::byte{255}; }
	REQUIRE(DecodeFoliageEnvelope(Bytes, F.Limits, Decoded) != EFoliageSceneStatus::Ready
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeBadCounts && Decoded.Geometry.Profiles.data() == Geometry);
	REQUIRE(EncodeFoliageEnvelope(F.View, F.Limits, Bytes) == EFoliageSceneStatus::Ready);
	Bytes[7] = std::byte{1};
	REQUIRE(DecodeFoliageEnvelope(Bytes, F.Limits, Decoded) == EFoliageSceneStatus::InvalidScene && Decoded.Geometry.Profiles.data() == Geometry);
	Foliage::FFoliageCookedData Maximum;
	REQUIRE(Maximum.Profiles.TryResize(16) && Maximum.Placements.TryResize(256) && Maximum.Tiles.TryResize(64));
	for (std::size_t Index = 0; Index < Maximum.Profiles.size(); ++Index)
	{
		auto& Profile = Maximum.Profiles[Index]; Profile.Key = Index + 1; Profile.SourceHash = Index + 1; Profile.SamplingVersion = 1;
		Profile.RadiiMetres = {1, 1, 1}; Profile.SigmaLow = 1; Profile.SigmaHigh = 1;
	}
	for (std::size_t Index = 0; Index < Maximum.Placements.size(); ++Index)
	{
		Maximum.Placements[Index].Key = Index + 1; Maximum.Placements[Index].ProfileKey = Index % 16 + 1; Maximum.Placements[Index].CentreMetres = {2, 2, 2};
	}
	for (std::size_t Index = 0; Index < Maximum.Tiles.size(); ++Index) { Maximum.Tiles[Index] = {static_cast<std::int32_t>(Index), 0, true, {}}; }
	Foliage::FFoliageCookedBytes MaximumCooked;
	REQUIRE(Foliage::FFoliageCook::Encode(Maximum, {}, MaximumCooked) == Foliage::EFoliageBuildStatus::Ready);
	std::array<Foliage::FFoliageMedium, 16> MaximumMedia;
	for (std::size_t Index = 0; Index < MaximumMedia.size(); ++Index) { MaximumMedia[Index] = {Index + 1, {0, 0, 0}, {8, 8, 8}, .1}; }
	auto Full = F.View; Full.CookedGeometry = MaximumCooked; Full.Environment.SmokeAndGas = MaximumMedia;
	REQUIRE(MeasureFoliageScene(Full, F.Limits, Capacity) == EFoliageSceneStatus::Ready && Capacity.CanonicalBytes == 41394);
	REQUIRE(PrepareFoliageScene(Full, F.Limits, B) == EFoliageSceneStatus::Ready && B.GetContext()->GetBytes().size() == 41394);
	std::printf("foliage maximum envelope=%zu retained=%llu\n", B.GetContext()->GetBytes().size(), static_cast<unsigned long long>(B.GetRetainedBytes()));
	return true;
}
bool FoliageCatalog()
{
	FFoliageFixture F; REQUIRE(F.Prepare());
	FRuntimeFoliageSceneLease A, Same, Conflict, B;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, A) == EFoliageSceneStatus::Ready
		&& PrepareFoliageScene(F.View, F.Limits, Same) == EFoliageSceneStatus::Ready);
	F.View.Environment.FogSigma = .2;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, Conflict) == EFoliageSceneStatus::Ready);
	F.View.Key.Revision = 2;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, B) == EFoliageSceneStatus::Ready);
	FRuntimeFoliageConfig C; C.bEnabled = true; C.MaxRevisions = 2;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> State;
	REQUIRE(FRuntimeFoliageCatalogState::Prepare(C, State) == EFoliageSceneStatus::Ready);
	auto Publisher = FRuntimeFoliageCatalogState::MakePublisher(State);
	FRuntimeFoliageKey Key{99, 99};
	REQUIRE(Publisher.TryPublish(A, Key) == EFoliageSceneStatus::Ready && Key == A.GetKey() && State->PublishedCount() == 1
		&& State->RetainedBytes() == A.GetRetainedBytes());
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Publisher.TryPublish(Same, Key) == EFoliageSceneStatus::Ready && State->PublishedCount() == 1
		&& State->RetainedBytes() == A.GetRetainedBytes() && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	REQUIRE(Publisher.TryPublish(Conflict, Key) == EFoliageSceneStatus::IdentityConflict && State->PublishedCount() == 1);
	REQUIRE(Publisher.TryPublish(B, Key) == EFoliageSceneStatus::Ready && State->PublishedCount() == 2);
	FRuntimeFoliageSceneLease Copy = A;
	REQUIRE(State->Find(B.GetKey(), 1, Copy) == EFoliageSceneStatus::UnknownRevision && Copy.GetSnapshot().get() == A.GetSnapshot().get());
	REQUIRE(State->Find(A.GetKey(), 2, Copy) == EFoliageSceneStatus::Ready && Copy.GetSnapshot().get() == A.GetSnapshot().get());
	F.View.Key.Revision = 3; FRuntimeFoliageSceneLease Third;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, Third) == EFoliageSceneStatus::Ready
		&& Publisher.TryPublish(Third, Key) == EFoliageSceneStatus::Full && State->PublishedCount() == 2);
	State->Close(); Key = {99, 99};
	REQUIRE(Publisher.TryPublish(A, Key) == EFoliageSceneStatus::Closed && Key == FRuntimeFoliageKey{99, 99});
	REQUIRE(State->Find(A.GetKey(), 2, Copy) == EFoliageSceneStatus::Ready);
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> Tight;
	C.MaxRetainedBytes = A.GetRetainedBytes() - 1;
	REQUIRE(FRuntimeFoliageCatalogState::Prepare(C, Tight) == EFoliageSceneStatus::Ready);
	auto TightPublisher = FRuntimeFoliageCatalogState::MakePublisher(Tight); Key = {99, 99};
	REQUIRE(TightPublisher.TryPublish(A, Key) == EFoliageSceneStatus::ByteCapacity && Key == FRuntimeFoliageKey{99, 99}
		&& Tight->PublishedCount() == 0 && Tight->RetainedBytes() == 0);
	return true;
}
bool FoliageFaults()
{
	FFoliageFixture F; REQUIRE(F.Prepare());
	FRuntimeFoliageSceneLease Old;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, Old) == EFoliageSceneStatus::Ready);
	FRuntimeFoliageSceneLease New;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, New) == EFoliageSceneStatus::Ready);
	const auto Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(Sites != 0);
	unsigned Fallbacks = 0;
	for (std::size_t Fault = 0; Fault < Sites; ++Fault)
	{
		auto Output = Old; EFoliageSceneStatus Status;
		{ RuntimeSupport::FAllocationFailureScope Failure(Fault); Status = PrepareFoliageScene(F.View, F.Limits, Output); }
		if (Status == EFoliageSceneStatus::Ready)
		{
			++Fallbacks;
			Foliage::FTransmittanceQuery Q{1, 1, 0, {.5, 2, 2}, {4, 2, 2}};
			const auto A = Foliage::FFoliageGridMarcher::March(*Old.GetSnapshot().get(), Q, {});
			const auto B = Foliage::FFoliageGridMarcher::March(*Output.GetSnapshot().get(), Q, {});
			REQUIRE(A.Status == B.Status && std::bit_cast<std::uint64_t>(A.Transmittance) == std::bit_cast<std::uint64_t>(B.Transmittance)
				&& std::bit_cast<std::uint64_t>(A.OpticalDepth) == std::bit_cast<std::uint64_t>(B.OpticalDepth)
				&& A.Work.Cells == B.Work.Cells && A.Work.Intersections == B.Work.Intersections && A.Work.FieldSamples == B.Work.FieldSamples);
		}
		else { REQUIRE(Output.GetSnapshot().get() == Old.GetSnapshot().get() && Output.GetContext().get() == Old.GetContext().get()); }
	}
	REQUIRE(Fallbacks == 1);
	FRuntimeFoliageSceneCapacity Capacity;
	REQUIRE(MeasureFoliageScene(F.View, F.Limits, Capacity) == EFoliageSceneStatus::Ready);
	auto Limit = F.Limits; Limit.MaxRetainedBytes = Capacity.RetainedByteLimit - 1;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(PrepareFoliageScene(F.View, Limit, New) == EFoliageSceneStatus::ByteCapacity
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	Limit = F.Limits; Limit.MaxColdPeakBytes = Capacity.ColdPeakByteLimit - 1;
	REQUIRE(PrepareFoliageScene(F.View, Limit, New) == EFoliageSceneStatus::ByteCapacity
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	FRuntimeFoliageConfig Config; Config.bEnabled = true;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> State;
	REQUIRE(FRuntimeFoliageCatalogState::Prepare(Config, State) == EFoliageSceneStatus::Ready);
	auto* OldState = State.get();
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		EFoliageSceneStatus Status;
		{ RuntimeSupport::FAllocationFailureScope Failure(Index); Status = FRuntimeFoliageCatalogState::Prepare(Config, State); }
		REQUIRE(Status == EFoliageSceneStatus::AllocationFailure && State.get() == OldState);
	}
	FRuntimeFoliageCatalogCapacity CatalogCapacity;
	REQUIRE(FRuntimeFoliageCatalogState::Measure(Config, CatalogCapacity) == EFoliageSceneStatus::Ready && CatalogCapacity.AllocationCount == 2);
	std::printf("foliage catalog reserved=%llu allocations=%llu\n", static_cast<unsigned long long>(CatalogCapacity.ReservedBytes),
		static_cast<unsigned long long>(CatalogCapacity.AllocationCount));
	std::printf("foliage cold sites=%zu sparse fallback sites=%u retained=%llu envelope=%zu\n", Sites, Fallbacks,
		static_cast<unsigned long long>(Old.GetRetainedBytes()), Old.GetContext()->GetBytes().size());
	return true;
}
bool FoliageLifetime()
{
	FFoliageFixture F; REQUIRE(F.Prepare());
	FRuntimeFoliageSceneLease Scene;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, Scene) == EFoliageSceneStatus::Ready);
	FRuntimeFoliageConfig C; C.bEnabled = true;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> State;
	REQUIRE(FRuntimeFoliageCatalogState::Prepare(C, State) == EFoliageSceneStatus::Ready);
	auto Publisher = FRuntimeFoliageCatalogState::MakePublisher(State);
	FRuntimeFoliagePublication Transaction;
	REQUIRE(FRuntimeFoliageCatalogState::BeginPublish(State, Scene, Transaction) == EFoliageSceneStatus::Ready && State->PublishedCount() == 0);
	FRuntimeFoliageKey Key{99, 99};
	REQUIRE(Publisher.TryPublish(Scene, Key) == EFoliageSceneStatus::Busy && Key == FRuntimeFoliageKey{99, 99});
	State->Close();
	REQUIRE(Transaction.Commit(Key) == EFoliageSceneStatus::Closed && State->PublishedCount() == 0 && State->RetainedBytes() == 0 && Key == FRuntimeFoliageKey{99, 99});
	Publisher = {}; State.reset();
	bool Valid = false;
	std::thread Thread([Owned = std::move(Scene), &Valid]() mutable
	{
		Foliage::FTransmittanceQuery Q{1, 1, 0, {.5, 2, 2}, {4, 2, 2}};
		Valid = Owned.GetContext()->GetBytes().size() != 0
			&& Foliage::FFoliageGridMarcher::March(*Owned.GetSnapshot().get(), Q, {}).Status == Foliage::ETransmittanceStatus::Exact;
		Owned = {};
	});
	Thread.join();
	REQUIRE(Valid);
	return true;
}
bool FoliageAllocations()
{
	FFoliageFixture F; REQUIRE(F.Prepare());
	FRuntimeFoliageSceneLease Scene;
	REQUIRE(PrepareFoliageScene(F.View, F.Limits, Scene) == EFoliageSceneStatus::Ready && AITransport::Tests::AllocationProbe::Calibrate());
	FRuntimeFoliageConfig C; C.bEnabled = true;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> State;
	REQUIRE(FRuntimeFoliageCatalogState::Prepare(C, State) == EFoliageSceneStatus::Ready);
	auto Publisher = FRuntimeFoliageCatalogState::MakePublisher(State);
	FRuntimeFoliageKey Key; bool Valid = true;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AITransport::Tests::AllocationProbe::Begin();
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		FRuntimeFoliageSceneLease Copy;
		if (Publisher.TryPublish(Scene, Key) != EFoliageSceneStatus::Ready
			|| State->Find(Key, State->PublishedCount(), Copy) != EFoliageSceneStatus::Ready
			|| Copy.GetSnapshot().get() != Scene.GetSnapshot().get()) { Valid = false; break; }
	}
	State->Close();
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(Valid && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	std::printf("foliage publish/find cycles=1000 hot allocations=%zu\n", Allocations);
	return true;
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	using namespace Nexus::AIRuntime::Tests;
	return (Case == "codec" ? FoliageCodec() : Case == "catalog" ? FoliageCatalog() : Case == "faults" ? FoliageFaults()
		: Case == "lifetime" ? FoliageLifetime() : Case == "allocations" ? FoliageAllocations() : false) ? 0 : 1;
}
