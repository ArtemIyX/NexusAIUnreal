#include "RuntimeFoliageCodec.h"
#include "Foliage/FoliageSnapshot.h"
#include "Foliage/Bake/FoliageCook.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::AIRuntime
{
namespace RuntimeFoliageCodecDetail
{
constexpr std::uint32_t Magic = 0x31464e52;
struct FWriter
{
	std::span<std::byte> Bytes; std::size_t Offset = 0;
	void Put(std::uint64_t Value, unsigned Width) noexcept
	{
		for (unsigned Index = 0; Index < Width; ++Index) { Bytes[Offset++] = std::byte((Value >> (8 * Index)) & 255); }
	}
	void Real(double Value) noexcept { Put(std::bit_cast<std::uint64_t>(Value), 8); }
	void Vector(Foliage::FFoliageVector V) noexcept { Real(V.X); Real(V.Y); Real(V.Z); }
	void Raw(std::span<const std::byte> V) noexcept { std::copy(V.begin(), V.end(), Bytes.begin() + Offset); Offset += V.size(); }
};
struct FReader
{
	std::span<const std::byte> Bytes; std::size_t Offset = 0; bool Valid = true;
	std::uint64_t Get(unsigned Width) noexcept
	{
		if (Width > Bytes.size() - Offset) { Valid = false; return 0; }
		std::uint64_t Value = 0;
		for (unsigned Index = 0; Index < Width; ++Index) { Value |= std::uint64_t(std::to_integer<unsigned>(Bytes[Offset++])) << (8 * Index); }
		return Value;
	}
	double Real() noexcept { return std::bit_cast<double>(Get(8)); }
	Foliage::FFoliageVector Vector() noexcept { const auto X = Real(), Y = Real(), Z = Real(); return {X, Y, Z}; }
	std::span<const std::byte> Raw(std::size_t Count) noexcept
	{
		if (Count > Bytes.size() - Offset) { Valid = false; return {}; }
		const auto V = Bytes.subspan(Offset, Count); Offset += Count; return V;
	}
};
bool ValidLimits(const FRuntimeFoliageSceneLimits& L) noexcept
{
	const auto Max = std::uint64_t((std::numeric_limits<std::ptrdiff_t>::max)());
	return L.MaxProfiles != 0 && L.MaxPlacements != 0 && L.MaxTiles != 0 && L.MaxMedia != 0 && L.MaxCells != 0 && L.MaxReferences != 0
		&& L.MaxCanonicalBytes >= FoliageEnvelopeHeaderBytes + 64 && L.MaxCanonicalBytes <= UINT32_MAX
		&& L.MaxSnapshotBytes != 0 && L.MaxSnapshotBytes <= Max && L.MaxRetainedBytes != 0 && L.MaxRetainedBytes <= Max
		&& L.MaxColdPeakBytes != 0 && L.MaxColdPeakBytes <= Max;
}
bool Density(double V) noexcept { return std::isfinite(V) && V >= 0; }
bool Position(Foliage::FFoliageVector V) noexcept { return std::isfinite(V.X) && std::isfinite(V.Y) && std::isfinite(V.Z); }
bool Medium(const Foliage::FFoliageMedium& V) noexcept
{
	return V.Key != 0 && Position(V.MinMetres) && Position(V.MaxMetres) && Density(V.Sigma)
		&& V.MinMetres.X < V.MaxMetres.X && V.MinMetres.Y < V.MaxMetres.Y && V.MinMetres.Z < V.MaxMetres.Z;
}
bool Add(std::uint64_t& Total, std::uint64_t Count, std::uint64_t Width, std::uint64_t Max) noexcept
{
	if (Total > Max || Count > (Max - Total) / Width) { return false; }
	Total += Count * Width; return true;
}
EFoliageSceneStatus Domain(Foliage::EFoliageBuildStatus S) noexcept
{
	if (S == Foliage::EFoliageBuildStatus::Ready) { return EFoliageSceneStatus::Ready; }
	if (S == Foliage::EFoliageBuildStatus::Capacity) { return EFoliageSceneStatus::Capacity; }
	return S == Foliage::EFoliageBuildStatus::UnsupportedVersion ? EFoliageSceneStatus::UnsupportedVersion : EFoliageSceneStatus::InvalidScene;
}
Foliage::FFoliageCookLimits CookLimits(const FRuntimeFoliageSceneView& V, const FRuntimeFoliageSceneLimits& L) noexcept
{
	return {V.Grid.MaxProfiles, V.Grid.MaxInstances, V.Grid.MaxTiles, static_cast<std::size_t>(L.MaxCanonicalBytes)};
}
void WriteMedium(FWriter& W, const Foliage::FFoliageMedium& V) noexcept { W.Put(V.Key, 8); W.Vector(V.MinMetres); W.Vector(V.MaxMetres); W.Real(V.Sigma); }
Foliage::FFoliageMedium ReadMedium(FReader& R) noexcept
{
	Foliage::FFoliageMedium V; V.Key = R.Get(8); V.MinMetres = R.Vector(); V.MaxMetres = R.Vector(); V.Sigma = R.Real(); return V;
}
void WriteHeader(FWriter& W, const FRuntimeFoliageSceneView& V, std::uint64_t Total) noexcept
{
	W.Put(Magic, 4); W.Put(FoliageEnvelopeVersion, 2); W.Put(0, 2); W.Put(Total, 4);
	W.Put(V.Key.Id, 8); W.Put(V.Key.Revision, 8); W.Real(V.Grid.CellSizeMetres); W.Put(V.Grid.TileSideCells, 4);
	W.Put(V.Grid.bHasFarCellAverages ? 1 : 0, 1);
	for (auto Count : {V.Grid.MaxTiles, V.Grid.MaxProfiles, V.Grid.MaxInstances, V.Grid.MaxCells, V.Grid.MaxReferences, V.Grid.MaxMedia}) { W.Put(Count, 4); }
	W.Put(V.Grid.MaxSnapshotBytes, 8); W.Real(V.Environment.FogSigma); W.Real(V.Environment.FogBaseHeightMetres); W.Real(V.Environment.FogFalloffPerMetre);
	W.Put(V.DefaultRegionalSigma ? 1 : 0, 1); W.Real(V.DefaultRegionalSigma.value_or(0.0));
	W.Put(V.CookedGeometry.size(), 4); W.Put(V.Environment.SmokeAndGas.size(), 4);
}
EFoliageSceneStatus ReadHeader(FReader& R, const FRuntimeFoliageSceneLimits& L, FRuntimeFoliageSceneView& V, std::size_t& MediaCount) noexcept
{
	if (R.Get(4) != Magic) { return EFoliageSceneStatus::InvalidScene; }
	if (R.Get(2) != FoliageEnvelopeVersion) { return EFoliageSceneStatus::UnsupportedVersion; }
	if (R.Get(2) != 0 || R.Get(4) != R.Bytes.size()) { return EFoliageSceneStatus::InvalidScene; }
	V.Key.Id = R.Get(8); V.Key.Revision = R.Get(8); V.Grid.CellSizeMetres = R.Real();
	V.Grid.TileSideCells = static_cast<std::uint32_t>(R.Get(4)); const auto Far = R.Get(1); V.Grid.bHasFarCellAverages = Far != 0;
	V.Grid.MaxTiles = static_cast<std::size_t>(R.Get(4)); V.Grid.MaxProfiles = static_cast<std::size_t>(R.Get(4));
	V.Grid.MaxInstances = static_cast<std::size_t>(R.Get(4)); V.Grid.MaxCells = static_cast<std::size_t>(R.Get(4));
	V.Grid.MaxReferences = static_cast<std::size_t>(R.Get(4)); V.Grid.MaxMedia = static_cast<std::size_t>(R.Get(4));
	const auto SnapshotBytes = R.Get(8);
	if (SnapshotBytes > (std::numeric_limits<std::size_t>::max)()) { return EFoliageSceneStatus::ByteCapacity; }
	V.Grid.MaxSnapshotBytes = static_cast<std::size_t>(SnapshotBytes);
	V.Environment.FogSigma = R.Real(); V.Environment.FogBaseHeightMetres = R.Real(); V.Environment.FogFalloffPerMetre = R.Real();
	const auto Regional = R.Get(1); const auto Sigma = R.Real();
	const auto CookedBytes = R.Get(4); MediaCount = static_cast<std::size_t>(R.Get(4));
	if (!R.Valid || Far > 1 || Regional > 1 || (Regional == 0 && std::bit_cast<std::uint64_t>(Sigma) != 0)
		|| MediaCount > L.MaxMedia || CookedBytes > L.MaxCanonicalBytes) { return EFoliageSceneStatus::InvalidScene; }
	if (Regional != 0) { V.DefaultRegionalSigma = Sigma; }
	V.CookedGeometry = R.Raw(static_cast<std::size_t>(CookedBytes));
	if (!R.Valid || MediaCount > (R.Bytes.size() - R.Offset) / FoliageEnvelopeMediumBytes
		|| MediaCount * FoliageEnvelopeMediumBytes != R.Bytes.size() - R.Offset) { return EFoliageSceneStatus::InvalidScene; }
	return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus MeasureCanonicalEnvelope(std::span<const std::byte> Bytes, const FRuntimeFoliageSceneLimits& Limits,
	FRuntimeFoliageSceneCapacity& Out) noexcept
{
	if (!ValidLimits(Limits)) { return EFoliageSceneStatus::InvalidConfiguration; }
	if (Bytes.size() > Limits.MaxCanonicalBytes) { return EFoliageSceneStatus::ByteCapacity; }
	if (Bytes.size() < FoliageEnvelopeHeaderBytes) { return EFoliageSceneStatus::InvalidScene; }
	FReader Reader{Bytes}; FRuntimeFoliageSceneView View; std::size_t MediaCount = 0;
	const auto Header = ReadHeader(Reader, Limits, View, MediaCount);
	if (Header != EFoliageSceneStatus::Ready) { return Header; }
	FRuntimeFoliageSceneCapacity Candidate;
	const auto Measured = MeasureFoliageScene(View, Limits, Candidate);
	if (Measured != EFoliageSceneStatus::Ready) { return Measured; }
	if (MediaCount > View.Grid.MaxMedia) { return EFoliageSceneStatus::ByteCapacity; }
	std::uint64_t Previous = 0;
	for (std::size_t Index = 0; Index < MediaCount; ++Index)
	{
		const auto Value = ReadMedium(Reader);
		if (!Medium(Value) || Value.Key <= Previous) { return EFoliageSceneStatus::InvalidScene; }
		Previous = Value.Key;
	}
	if (!Reader.Valid || Reader.Offset != Bytes.size()) { return EFoliageSceneStatus::InvalidScene; }
	Candidate.CanonicalBytes = Bytes.size();
	Out = Candidate;
	return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus ValidateEnvelopeLimits(std::span<const std::byte> Bytes, const FRuntimeFoliageSceneLimits& Limits) noexcept
{
	if (!ValidLimits(Limits)) { return EFoliageSceneStatus::InvalidConfiguration; }
	if (Bytes.size() > Limits.MaxCanonicalBytes) { return EFoliageSceneStatus::ByteCapacity; }
	FReader R{Bytes}; FRuntimeFoliageSceneView View; std::size_t Media = 0;
	const auto Read = ReadHeader(R, Limits, View, Media);
	if (Read != EFoliageSceneStatus::Ready) { return Read; }
	FRuntimeFoliageSceneCapacity Capacity;
	const auto Status = MeasureFoliageScene(View, Limits, Capacity);
	return Status != EFoliageSceneStatus::Ready ? Status : Media > View.Grid.MaxMedia ? EFoliageSceneStatus::ByteCapacity : EFoliageSceneStatus::Ready;
}
}
EFoliageSceneStatus MeasureFoliageScene(const FRuntimeFoliageSceneView& V, const FRuntimeFoliageSceneLimits& L, FRuntimeFoliageSceneCapacity& Out) noexcept
{
	if (!RuntimeFoliageCodecDetail::ValidLimits(L)) { return EFoliageSceneStatus::InvalidConfiguration; }
	const auto& G = V.Grid; const auto& E = V.Environment;
	if (V.Key.Id == 0 || V.Key.Revision == 0 || V.CookedGeometry.size() < 64 || !(std::isfinite(G.CellSizeMetres) && G.CellSizeMetres > 0)
		|| G.TileSideCells == 0 || G.TileSideCells > INT32_MAX || !RuntimeFoliageCodecDetail::Density(E.FogSigma)
		|| !std::isfinite(E.FogBaseHeightMetres) || !RuntimeFoliageCodecDetail::Density(E.FogFalloffPerMetre)
		|| (V.DefaultRegionalSigma && !RuntimeFoliageCodecDetail::Density(*V.DefaultRegionalSigma))) { return EFoliageSceneStatus::InvalidScene; }
	if (G.MaxProfiles == 0 || G.MaxProfiles > L.MaxProfiles || G.MaxInstances == 0 || G.MaxInstances > L.MaxPlacements
		|| G.MaxTiles == 0 || G.MaxTiles > L.MaxTiles || G.MaxMedia == 0 || G.MaxMedia > L.MaxMedia
		|| G.MaxCells == 0 || G.MaxCells > L.MaxCells || G.MaxReferences == 0 || G.MaxReferences > L.MaxReferences
		|| G.MaxSnapshotBytes == 0 || G.MaxSnapshotBytes > L.MaxSnapshotBytes || E.SmokeAndGas.size() > G.MaxMedia) { return EFoliageSceneStatus::ByteCapacity; }
	for (std::size_t Index = 0; Index < E.SmokeAndGas.size(); ++Index)
	{
		if (!RuntimeFoliageCodecDetail::Medium(E.SmokeAndGas[Index])) { return EFoliageSceneStatus::InvalidScene; }
		for (std::size_t Prior = 0; Prior < Index; ++Prior) { if (E.SmokeAndGas[Prior].Key == E.SmokeAndGas[Index].Key) { return EFoliageSceneStatus::InvalidScene; } }
	}
	std::uint64_t Canonical = FoliageEnvelopeHeaderBytes;
	if (!RuntimeFoliageCodecDetail::Add(Canonical, V.CookedGeometry.size(), 1, L.MaxCanonicalBytes)
		|| !RuntimeFoliageCodecDetail::Add(Canonical, E.SmokeAndGas.size(), FoliageEnvelopeMediumBytes, L.MaxCanonicalBytes)) { return EFoliageSceneStatus::ByteCapacity; }
	const std::array<std::byte, 16> KeyBytes{};
	FProviderCapacity Base;
	if (FProviderData::Measure(FoliageSceneSchema, KeyBytes, {}, Base, 0) != EProviderStatus::Ready) { return EFoliageSceneStatus::InvalidConfiguration; }
	std::uint64_t Retained = Base.ReservedBytes, Peak = 0;
	if (!RuntimeFoliageCodecDetail::Add(Retained, G.MaxSnapshotBytes, 1, L.MaxRetainedBytes)
		|| !RuntimeFoliageCodecDetail::Add(Retained, L.MaxCanonicalBytes, 1, L.MaxRetainedBytes)) { return EFoliageSceneStatus::ByteCapacity; }
	Peak = Retained;
	if (!RuntimeFoliageCodecDetail::Add(Peak, L.MaxCanonicalBytes, 1, L.MaxColdPeakBytes)
		|| !RuntimeFoliageCodecDetail::Add(Peak, G.MaxProfiles, sizeof(Foliage::FFoliageProfile), L.MaxColdPeakBytes)
		|| !RuntimeFoliageCodecDetail::Add(Peak, G.MaxInstances, sizeof(Foliage::FFoliagePlacement), L.MaxColdPeakBytes)
		|| !RuntimeFoliageCodecDetail::Add(Peak, G.MaxTiles, sizeof(Foliage::FFoliageTile), L.MaxColdPeakBytes)
		|| !RuntimeFoliageCodecDetail::Add(Peak, G.MaxMedia, sizeof(Foliage::FFoliageMedium), L.MaxColdPeakBytes)) { return EFoliageSceneStatus::ByteCapacity; }
	Out = {Canonical, G.MaxSnapshotBytes, Retained, Peak}; return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus EncodeFoliageEnvelope(const FRuntimeFoliageSceneView& V, const FRuntimeFoliageSceneLimits& L, RuntimeSupport::FBuffer<std::byte>& Out) noexcept
{
	FRuntimeFoliageSceneCapacity Capacity;
	auto Status = MeasureFoliageScene(V, L, Capacity);
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	Foliage::FFoliageCookedData Geometry;
	Status = RuntimeFoliageCodecDetail::Domain(Foliage::FFoliageCook::Decode(V.CookedGeometry, RuntimeFoliageCodecDetail::CookLimits(V, L), Geometry));
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	if (Geometry.Layout.CellSizeMetres != V.Grid.CellSizeMetres || Geometry.Layout.TileSideCells != V.Grid.TileSideCells) { return EFoliageSceneStatus::InvalidScene; }
	RuntimeSupport::FBuffer<std::byte> Candidate;
	if (!Candidate.TryResize(static_cast<std::size_t>(Capacity.CanonicalBytes))) { return EFoliageSceneStatus::AllocationFailure; }
	RuntimeFoliageCodecDetail::FWriter W{{Candidate.data(), Candidate.size()}};
	RuntimeFoliageCodecDetail::WriteHeader(W, V, Capacity.CanonicalBytes); W.Raw(V.CookedGeometry);
	std::uint64_t Previous = 0;
	for (std::size_t Index = 0; Index < V.Environment.SmokeAndGas.size(); ++Index)
	{
		const Foliage::FFoliageMedium* Next = nullptr;
		for (const auto& Medium : V.Environment.SmokeAndGas) { if (Medium.Key > Previous && (!Next || Medium.Key < Next->Key)) { Next = &Medium; } }
		RuntimeFoliageCodecDetail::WriteMedium(W, *Next); Previous = Next->Key;
	}
	Out = std::move(Candidate); return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus DecodeFoliageEnvelope(std::span<const std::byte> Bytes, const FRuntimeFoliageSceneLimits& L, FRuntimeFoliageDecodedScene& Out) noexcept
{
	if (!RuntimeFoliageCodecDetail::ValidLimits(L)) { return EFoliageSceneStatus::InvalidConfiguration; }
	if (Bytes.size() > L.MaxCanonicalBytes || Bytes.size() < FoliageEnvelopeHeaderBytes) { return EFoliageSceneStatus::InvalidScene; }
	RuntimeFoliageCodecDetail::FReader R{Bytes}; FRuntimeFoliageSceneView V; std::size_t Count = 0;
	auto Status = RuntimeFoliageCodecDetail::ReadHeader(R, L, V, Count);
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	const auto MediaOffset = R.Offset; std::uint64_t Previous = 0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const auto Medium = RuntimeFoliageCodecDetail::ReadMedium(R);
		if (!RuntimeFoliageCodecDetail::Medium(Medium) || Medium.Key <= Previous) { return EFoliageSceneStatus::InvalidScene; }
		Previous = Medium.Key;
	}
	// The scalar/count preflight precedes any decoded-array allocation.
	FRuntimeFoliageSceneCapacity Capacity;
	Status = MeasureFoliageScene(V, L, Capacity);
	if (Status != EFoliageSceneStatus::Ready || Count > V.Grid.MaxMedia) { return Status == EFoliageSceneStatus::Ready ? EFoliageSceneStatus::ByteCapacity : Status; }
	FRuntimeFoliageDecodedScene Candidate;
	Status = RuntimeFoliageCodecDetail::Domain(Foliage::FFoliageCook::Decode(V.CookedGeometry, RuntimeFoliageCodecDetail::CookLimits(V, L), Candidate.Geometry));
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	if (Candidate.Geometry.Layout.CellSizeMetres != V.Grid.CellSizeMetres || Candidate.Geometry.Layout.TileSideCells != V.Grid.TileSideCells) { return EFoliageSceneStatus::InvalidScene; }
	if (!Candidate.Media.TryResize(Count)) { return EFoliageSceneStatus::AllocationFailure; }
	R.Offset = MediaOffset;
	for (auto& Medium : Candidate.Media) { Medium = RuntimeFoliageCodecDetail::ReadMedium(R); }
	Candidate.Key = V.Key; Candidate.Grid = V.Grid; Candidate.FogSigma = V.Environment.FogSigma;
	Candidate.FogBaseHeightMetres = V.Environment.FogBaseHeightMetres; Candidate.FogFalloffPerMetre = V.Environment.FogFalloffPerMetre;
	Candidate.DefaultRegionalSigma = V.DefaultRegionalSigma;
	Out = std::move(Candidate); return EFoliageSceneStatus::Ready;
}
std::uint64_t FRuntimeFoliageSceneLease::GetRetainedBytes() const noexcept { return *this ? Snapshot->GetStats().ReservedBytes + Context->GetRetainedBytes() : 0; }
EFoliageSceneStatus PrepareFoliageScene(std::span<const std::byte> Bytes, const FRuntimeFoliageSceneLimits& L, FRuntimeFoliageSceneLease& Out) noexcept
{
	FRuntimeFoliageDecodedScene Decoded;
	auto Status = DecodeFoliageEnvelope(Bytes, L, Decoded);
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	auto Input = Foliage::FFoliageSnapshotInput::FromCooked(Decoded.Geometry, Decoded.Key.Revision);
	Input.Environment = {Decoded.FogSigma, Decoded.FogBaseHeightMetres, Decoded.FogFalloffPerMetre, Decoded.Media};
	Input.DefaultRegionalSigma = Decoded.DefaultRegionalSigma;
	FRuntimeFoliageSceneLease Candidate;
	std::array<std::byte, 16> Revision;
	RuntimeFoliageCodecDetail::FWriter W{Revision}; W.Put(Decoded.Key.Id, 8); W.Put(Decoded.Key.Revision, 8);
	const auto Prepared = FProviderData::Prepare(FoliageSceneSchema, Revision, Bytes, Candidate.Context, L.MaxCanonicalBytes);
	if (Prepared != EProviderStatus::Ready) { return Prepared == EProviderStatus::AllocationFailure ? EFoliageSceneStatus::AllocationFailure : EFoliageSceneStatus::ByteCapacity; }
	// Required canonical ownership precedes the snapshot's optional lookup allocation.
	Status = RuntimeFoliageCodecDetail::Domain(Foliage::FFoliageSnapshot::Build(Input, Decoded.Grid, Candidate.Snapshot));
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	Candidate.Key = Decoded.Key;
	if (Candidate.GetRetainedBytes() > L.MaxRetainedBytes) { return EFoliageSceneStatus::ByteCapacity; }
	Out = std::move(Candidate); return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus PrepareFoliageScene(const FRuntimeFoliageSceneView& V, const FRuntimeFoliageSceneLimits& L, FRuntimeFoliageSceneLease& Out) noexcept
{
	RuntimeSupport::FBuffer<std::byte> Bytes;
	const auto Status = EncodeFoliageEnvelope(V, L, Bytes);
	return Status == EFoliageSceneStatus::Ready ? PrepareFoliageScene({Bytes.data(), Bytes.size()}, L, Out) : Status;
}
}
