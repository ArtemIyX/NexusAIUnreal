#include "Spatial/SpatialCoverArtifactCodec.h"
#include "Spatial/SpatialCoverPeek.h"
#include "Spatial/SpatialTerrainArtifactCodec.h"
#include "Spatial/SpatialTerrainTile.h"
#include "Spatial/SpatialCoverGenerator.h"
#include "SpatialQueryTestScene.h"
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
#include <memory>

namespace
{
using namespace Nexus::Spatial;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
constexpr FSpatialRevision Source{{9, 14}, 2, 3, 4};
constexpr FSpatialTerrainGrid RidgeGrid{-4.0, 0.0, 4.0, 4.0, 3, 1};
constexpr std::array<FSpatialTerrainSample, 3> Ridge{{{0.0, true}, {4.0, true}, {0.0, true}}};

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Tile artifact failure: %s\n", Message);
		std::exit(1);
	}
}
void Put(std::span<std::byte> Bytes, std::size_t Offset, std::uint64_t Value, std::size_t Count)
{
	for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Offset + Index] = static_cast<std::byte>(Value >> (8 * Index)); }
}
void Real(std::span<std::byte> Bytes, std::size_t Offset, double Value) { Put(Bytes, Offset, std::bit_cast<std::uint64_t>(Value), 8); }
std::uint64_t Hash(std::span<const std::byte> Bytes)
{
	std::uint64_t Value = 14695981039346656037ULL;
	for (auto Byte : Bytes) { Value = (Value ^ std::to_integer<std::uint8_t>(Byte)) * 1099511628211ULL; }
	return Value == 0 ? 1 : Value;
}
struct FFixture
{
	Nexus::Spatial::Tests::FSpatialQueryTestScene Scene;
	FSpatialCoverLease Dense;
	FSpatialTerrainLease Terrain;
	FSpatialTerrainLease SmallTerrain;
	std::array<FSpatialCoverPoint, FSpatialCoverLimits::MaxSamples + 1> Points{};
	std::array<FSpatialTerrainCell, FSpatialTerrainLimits::MaxCells + 1> Cells{};
	std::array<FSpatialTerrainSample, FSpatialTerrainLimits::MaxCells> Samples{};
	Nexus::RuntimeSupport::FBuffer<std::byte> Wire;
	Nexus::RuntimeSupport::FBuffer<std::byte> Saved;
	FSpatialCoverArtifactView CoverView;
	FSpatialTerrainArtifactView TerrainView;

	FFixture()
	{
		Require(Scene.Build() && Wire.TryResize(FSpatialTerrainArtifactCodec::MaxEncodedBytes + 1)
			&& Saved.TryResize(sizeof(Cells) + sizeof(Points)), "cold owned fixture buffers");
		const std::array<FSpatialBoundary, 1> Edges{{{7, 2, {0, -0.5625, 0}, {0, -0.4375, 0}, ESpatialBoundaryKind::Obstacle}}};
		Require(Scene.Nav.Publish(Scene.Initial, Edges) == ESpatialStatus::Ready, "dense immutable source");
		FSpatialCoverGenerator Generator;
		FSpatialCoverSettings Settings;
		Settings.Spacing = 0.125 / FSpatialCoverLimits::MaxSamples;
		Settings.MergeDistance = 0.0;
		Require(Generator.Prepare(Settings) == ESpatialStatus::Ready && Generator.Begin(Scene.Nav, Scene.Physics, Scene.Initial)
			== ESpatialStatus::Pending, "cold dense generator");
		ESpatialStatus Status = ESpatialStatus::Pending;
		for (std::size_t Step = 0; Step < 1024 && Status == ESpatialStatus::Pending; ++Step)
		{
			Status = Generator.Advance(Scene.Initial, Dense);
			Scene.Physics.Finish();
		}
		Require(Status == ESpatialStatus::Ready && Dense->GetPoints().size() == 128 && Dense->GetBytes().size() == 11452,
			"existing writer produces maximum cover");
		std::uint32_t Seed = 0x81924567;
		for (std::size_t Index = 0; Index < Samples.size(); ++Index)
		{
			Seed = Seed * 1664525u + 1013904223u;
			Samples[Index] = {static_cast<double>((Seed >> 16) % 97) * 0.125, Index % 13 != 0};
		}
		Require(FSpatialTerrainTile::Build(Source, {-128.0, -128.0, 4.0, 32.0, 64, 64}, Samples, Terrain) == ESpatialStatus::Ready
			&& Terrain->GetBytes().size() == 139346 && FSpatialTerrainTile::Build(Source, RidgeGrid, Ridge, SmallTerrain)
			== ESpatialStatus::Ready && SmallTerrain->GetContentId() == 0x842722f3e55eb27eULL, "existing terrain maximum and ridge golden");
	}
	std::span<std::byte> Copy(std::span<const std::byte> Bytes)
	{
		std::copy(Bytes.begin(), Bytes.end(), Wire.begin());
		return std::span{Wire}.first(Bytes.size());
	}
};
void SamePoint(const FSpatialCoverPoint& A, const FSpatialCoverPoint& B)
{
	Require(A.Key == B.Key && A.Location.Polygon == B.Location.Polygon && A.Location.Position == B.Location.Position
		&& A.WalkableNormal == B.WalkableNormal && A.Obstacle == B.Obstacle && A.Material == B.Material
		&& A.CoveredDirections == B.CoveredDirections && A.Peeks == B.Peeks && A.Protection == B.Protection && A.Height == B.Height,
		"every decoded cover field matches producer");
}
void SameCell(const FSpatialTerrainCell& A, const FSpatialTerrainCell& B)
{
	Require(std::bit_cast<std::uint64_t>(A.Height) == std::bit_cast<std::uint64_t>(B.Height)
		&& A.HorizonDegrees == B.HorizonDegrees && A.HorizonSampled == B.HorizonSampled && A.HorizonComplete == B.HorizonComplete
		&& A.CrestFacing == B.CrestFacing && A.MilitaryCrestFacing == B.MilitaryCrestFacing && A.SlopeDegrees == B.SlopeDegrees
		&& A.bHasHeight == B.bHasHeight && A.bHasSlope == B.bHasSlope, "every decoded terrain field matches producer");
}
void CheckCoverFailure(FFixture& F, std::span<const std::byte> Bytes)
{
	std::memcpy(F.Saved.data(), F.Points.data(), sizeof(F.Points));
	std::array<std::byte, sizeof(F.CoverView)> Prior;
	std::memcpy(Prior.data(), &F.CoverView, Prior.size());
	std::size_t Count = 777;
	Require(FSpatialCoverArtifactCodec::Measure(Bytes, Count) != ESpatialStatus::Ready && Count == 777
		&& FSpatialCoverArtifactCodec::Validate(Bytes) != ESpatialStatus::Ready
		&& FSpatialCoverArtifactCodec::DecodeInto(Bytes, F.Points, F.CoverView) != ESpatialStatus::Ready
		&& std::memcmp(F.Points.data(), F.Saved.data(), sizeof(F.Points)) == 0
		&& std::memcmp(&F.CoverView, Prior.data(), Prior.size()) == 0, "cover failure preserves count, every caller row and previous borrowed view");
}
void CheckImpossibleCoverRecords(FFixture& F)
{
	constexpr std::size_t NormalOffset = 44;
	constexpr std::size_t PeekOffset = 86;
	constexpr std::size_t HeightOffset = 88;
	enum class EInvalidCoverRecord { NonPlanarNormal, ZeroPlanarNormal, StandingOverPeek };
	const auto CoverBytes = F.Dense->GetBytes();
	for (std::size_t Index : {std::size_t{0}, FSpatialCoverLimits::MaxSamples - 1})
	{
		const std::size_t Record = FSpatialCoverArtifactCodec::HeaderBytes + Index * FSpatialCoverArtifactCodec::PointBytes;
		for (auto Corruption : {EInvalidCoverRecord::NonPlanarNormal, EInvalidCoverRecord::ZeroPlanarNormal,
			EInvalidCoverRecord::StandingOverPeek})
		{
			auto Bytes = F.Copy(CoverBytes);
			if (Index != 0)
			{
				Real(Bytes, FSpatialCoverArtifactCodec::HeaderBytes + 20, 99.0);
			}
			if (Corruption == EInvalidCoverRecord::NonPlanarNormal)
			{
				Real(Bytes, Record + NormalOffset + 16, 1.0);
			}
			else if (Corruption == EInvalidCoverRecord::ZeroPlanarNormal)
			{
				Real(Bytes, Record + NormalOffset, 0.0);
				Real(Bytes, Record + NormalOffset + 8, 0.0);
			}
			else
			{
				Bytes[Record + PeekOffset] |= static_cast<std::byte>(ESpatialCoverPeek::Over);
				Bytes[Record + HeightOffset] = static_cast<std::byte>(ESpatialCoverHeight::Standing);
			}
			CheckCoverFailure(F, Bytes);
		}
	}
}
void CheckTerrainFailure(FFixture& F, std::span<const std::byte> Bytes)
{
	std::memcpy(F.Saved.data(), F.Cells.data(), sizeof(F.Cells));
	std::array<std::byte, sizeof(F.TerrainView)> Prior;
	std::memcpy(Prior.data(), &F.TerrainView, Prior.size());
	std::size_t Count = 777;
	Require(FSpatialTerrainArtifactCodec::Measure(Bytes, Count) != ESpatialStatus::Ready && Count == 777
		&& FSpatialTerrainArtifactCodec::Validate(Bytes) != ESpatialStatus::Ready
		&& FSpatialTerrainArtifactCodec::DecodeInto(Bytes, F.Cells, F.TerrainView) != ESpatialStatus::Ready
		&& std::memcmp(F.Cells.data(), F.Saved.data(), sizeof(F.Cells)) == 0
		&& std::memcmp(&F.TerrainView, Prior.data(), Prior.size()) == 0, "terrain failure preserves count, every caller cell and previous borrowed view");
}
void Cover()
{
	auto F = std::make_unique<FFixture>();
	F->Points.back().Key = {999, 888};
	std::size_t Count = 0;
	Require(FSpatialCoverArtifactCodec::Measure(F->Dense->GetBytes(), Count) == ESpatialStatus::Ready && Count == 128
		&& FSpatialCoverArtifactCodec::Validate(F->Dense->GetBytes()) == ESpatialStatus::Ready
		&& FSpatialCoverArtifactCodec::DecodeInto(F->Dense->GetBytes(), F->Points, F->CoverView) == ESpatialStatus::Ready
		&& F->CoverView.Points.data() == F->Points.data() && F->CoverView.Revision == F->Scene.Initial && F->CoverView.CellSize == 2.0
		&& F->CoverView.Points.size() == 128 && F->Points.back().Key == FSpatialCoverKey{999, 888}, "maximum cover count and untouched caller tail");
	for (std::size_t Index = 0; Index < Count; ++Index) { SamePoint(F->Dense->GetPoints()[Index], F->CoverView.Points[Index]); }
	const auto Tail = F->Points[2];
	Require(FSpatialCoverArtifactCodec::DecodeInto(F->Scene.Cover->GetBytes(), F->Points, F->CoverView) == ESpatialStatus::Ready
		&& F->CoverView.Points.size() == 2, "smaller cover decode");
	SamePoint(Tail, F->Points[2]);
	Require(std::ranges::any_of(F->CoverView.Points, [](const FSpatialCoverPoint& Point) {
		return Point.Height == ESpatialCoverHeight::Crouched
			&& (Point.Peeks & static_cast<std::uint8_t>(ESpatialCoverPeek::Over)) != 0;
	}), "crouched cover still permits the producer's over peek");
	for (std::size_t Index = 0; Index < 2; ++Index) { SamePoint(F->Scene.Cover->GetPoints()[Index], F->CoverView.Points[Index]); }
	std::array<std::byte, 60> Golden{};
	Put(Golden, 0, 0x564F434E, 4); Put(Golden, 4, 1, 4); Put(Golden, 8, 1, 8); Put(Golden, 16, 9, 8);
	Put(Golden, 24, 1, 8); Put(Golden, 32, 1, 8); Put(Golden, 40, 1, 8); Real(Golden, 48, 2.0);
	Require(std::ranges::equal(F->Scene.EmptyCover->GetBytes(), Golden)
		&& FSpatialCoverArtifactCodec::Measure(Golden, Count) == ESpatialStatus::Ready && Count == 0
		&& FSpatialCoverArtifactCodec::DecodeInto(Golden, {}, F->CoverView) == ESpatialStatus::Ready
		&& F->CoverView.Points.empty() && F->CoverView.Revision == F->Scene.Initial, "independent empty cover golden succeeds with no storage");
	Require(!std::signbit(F->Points[0].Location.Position.Z) && !std::signbit(F->Points[0].WalkableNormal.Z),
		"readback preserves writer positive-zero canonical bits");
	Require(F->Scene.Nav.Publish(F->Scene.Initial, {}) == ESpatialStatus::Ready, "tiny-cell empty source");
	FSpatialCoverGenerator Generator;
	FSpatialCoverSettings Tiny;
	Tiny.CellSize = 1.0e-300;
	Require(Generator.Prepare(Tiny) == ESpatialStatus::Ready
		&& Generator.Begin(F->Scene.Nav, F->Scene.Physics, F->Scene.Initial) == ESpatialStatus::Pending, "producer accepts tiny cells for an empty tile");
	FSpatialCoverLease EmptyTiny;
	ESpatialStatus Status = ESpatialStatus::Pending;
	for (std::size_t Step = 0; Step < 16 && Status == ESpatialStatus::Pending; ++Step)
	{
		Status = Generator.Advance(F->Scene.Initial, EmptyTiny);
		F->Scene.Physics.Finish();
	}
	Require(Status == ESpatialStatus::Empty && EmptyTiny && EmptyTiny->GetPoints().empty()
		&& FSpatialCoverArtifactCodec::DecodeInto(EmptyTiny->GetBytes(), {}, F->CoverView) == ESpatialStatus::Ready
		&& F->CoverView.CellSize == Tiny.CellSize && F->CoverView.Points.empty(), "tiny-cell empty artifact remains valid without a blanket minimum cell size");
}
void CheckLookup(const FSpatialTerrainTile& Tile, const FSpatialTerrainArtifactView& View, double X, double Y)
{
	const auto* A = Tile.FindCell(X, Y);
	const auto* B = View.FindCell(X, Y);
	Require((A == nullptr) == (B == nullptr), "lookup in-domain and out-of-domain parity");
	if (A)
	{
		Require(A - Tile.GetCells().data() == B - View.Cells.data(), "lookup row-major boundary parity");
	}
}
void Terrain()
{
	auto F = std::make_unique<FFixture>();
	F->Cells.back().Height = 777.0;
	std::size_t Count = 0;
	Require(FSpatialTerrainArtifactCodec::Measure(F->Terrain->GetBytes(), Count) == ESpatialStatus::Ready && Count == 4096
		&& FSpatialTerrainArtifactCodec::Validate(F->Terrain->GetBytes()) == ESpatialStatus::Ready
		&& FSpatialTerrainArtifactCodec::DecodeInto(F->Terrain->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready
		&& F->TerrainView.Cells.size() == 4096 && F->TerrainView.Cells.data() == F->Cells.data()
		&& F->TerrainView.Source == Source && F->TerrainView.ContentId == F->Terrain->GetContentId()
		&& F->TerrainView.ContentId == Hash(F->Terrain->GetBytes()) && F->Cells.back().Height == 777.0, "maximum terrain and actual wire hash");
	for (std::size_t Index = 0; Index < Count; ++Index) { SameCell(F->Terrain->GetCells()[Index], F->Cells[Index]); }
	const auto Tail = F->Cells[3];
	Require(FSpatialTerrainArtifactCodec::DecodeInto(F->SmallTerrain->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready
		&& F->TerrainView.ContentId == 0x842722f3e55eb27eULL && F->TerrainView.Cells.size() == 3, "ridge golden content id and small reuse");
	SameCell(Tail, F->Cells[3]);
	for (std::size_t Index = 0; Index < 3; ++Index) { SameCell(F->SmallTerrain->GetCells()[Index], F->Cells[Index]); }
	for (double X : {-4.01, -4.0, std::nextafter(0.0, -1.0), 0.0, std::nextafter(0.0, 1.0),
		std::nextafter(8.0, 0.0), 8.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
	{
		CheckLookup(*F->SmallTerrain, F->TerrainView, X, 0.0);
		CheckLookup(*F->SmallTerrain, F->TerrainView, X, 4.0);
	}
	FSpatialTerrainArtifactView Invalid;
	Require(!Invalid.FindCell(0, 0), "default aggregate lookup safe");
	Invalid = F->TerrainView; Invalid.Cells = Invalid.Cells.first(2);
	Require(!Invalid.FindCell(0, 0), "short cell aggregate lookup safe");
	Invalid = F->TerrainView; Invalid.Grid.Width = 65;
	Require(!Invalid.FindCell(0, 0), "oversized grid aggregate lookup safe");
	Invalid = F->TerrainView; Invalid.Grid.CellSize = std::numeric_limits<double>::quiet_NaN();
	Require(!Invalid.FindCell(0, 0), "invalid grid aggregate lookup safe");
	FSpatialTerrainLease Equivalent;
	auto SignedRidge = Ridge; SignedRidge[0].Height = -0.0;
	auto SignedGrid = RidgeGrid; SignedGrid.OriginY = -0.0;
	Require(FSpatialTerrainTile::Build(Source, SignedGrid, SignedRidge, Equivalent) == ESpatialStatus::Ready
		&& std::ranges::equal(Equivalent->GetBytes(), F->SmallTerrain->GetBytes())
		&& FSpatialTerrainArtifactCodec::DecodeInto(Equivalent->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready
		&& !std::signbit(F->TerrainView.Grid.OriginY) && !std::signbit(F->Cells[0].Height), "writer signed-zero normalization unchanged");
	const std::array<FSpatialTerrainSample, 4> Input{{{0.0, true}, {1.0, true}, {2.0, true}, {3.0, true}}};
	Require(FSpatialTerrainTile::Build(Source, {100, 100, 0.3, 0.6, 2, 2}, Input, Equivalent) == ESpatialStatus::Ready
		&& FSpatialTerrainArtifactCodec::DecodeInto(Equivalent->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready,
		"translated fractional grid");
	for (double X : {100.0, std::nextafter(100.3, 0.0), 100.3, std::nextafter(100.3, 101.0), 100.6})
	{
		CheckLookup(*Equivalent, F->TerrainView, X, 100.3);
	}
}
void Malformed()
{
	auto F = std::make_unique<FFixture>();
	Require(FSpatialCoverArtifactCodec::DecodeInto(F->Dense->GetBytes(), F->Points, F->CoverView) == ESpatialStatus::Ready
		&& FSpatialTerrainArtifactCodec::DecodeInto(F->Terrain->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready, "prior views");
	const auto CoverBytes = F->Dense->GetBytes();
	for (std::size_t Size = 0; Size < CoverBytes.size(); ++Size)
	{
		std::size_t Count = 777;
		Require(FSpatialCoverArtifactCodec::Measure(CoverBytes.first(Size), Count) != ESpatialStatus::Ready && Count == 777,
			"every truncated cover size rejects without count publication");
	}
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{56}, std::size_t{60 + 86}, std::size_t{60 + 88}})
	{
		auto Bytes = F->Copy(CoverBytes); Bytes[Offset] = std::byte{0xFF}; CheckCoverFailure(*F, Bytes);
	}
	for (std::size_t Offset : {std::size_t{40}, std::size_t{60}, std::size_t{60 + 12}, std::size_t{60 + 68}})
	{
		auto Bytes = F->Copy(CoverBytes); Put(Bytes, Offset, 0, 8); CheckCoverFailure(*F, Bytes);
	}
	for (std::size_t Offset : {std::size_t{48}, std::size_t{60 + 20}, std::size_t{60 + 44}})
	{
		auto Bytes = F->Copy(CoverBytes); Real(Bytes, Offset, std::numeric_limits<double>::quiet_NaN()); CheckCoverFailure(*F, Bytes);
	}
	{
		auto Bytes = F->Copy(CoverBytes); Real(Bytes, 48, 1.0e-300); CheckCoverFailure(*F, Bytes);
		Bytes = F->Copy(CoverBytes); Real(Bytes, 60 + 127 * 89 + 20, 1.0e12); CheckCoverFailure(*F, Bytes);
		Bytes = F->Copy(CoverBytes); Real(Bytes, 60 + 36, -0.0); CheckCoverFailure(*F, Bytes);
		F->Copy(CoverBytes); CheckCoverFailure(*F, std::span{F->Wire}.first(CoverBytes.size() + 1));
	}
	CheckImpossibleCoverRecords(*F);
	const auto TerrainBytes = F->Terrain->GetBytes();
	for (std::size_t Size = 0; Size < TerrainBytes.size(); ++Size)
	{
		std::size_t Count = 777;
		Require(FSpatialTerrainArtifactCodec::Measure(TerrainBytes.first(Size), Count) != ESpatialStatus::Ready && Count == 777,
			"every truncated terrain size rejects without count publication");
	}
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{46}, std::size_t{82 + 16}, std::size_t{82 + 32}, std::size_t{82 + 33}})
	{
		auto Bytes = F->Copy(TerrainBytes); Bytes[Offset] = std::byte{0x7F}; CheckTerrainFailure(*F, Bytes);
	}
	for (std::size_t Offset : {std::size_t{38}, std::size_t{46}})
	{
		auto Bytes = F->Copy(TerrainBytes); Put(Bytes, Offset, 0, Offset == 46 ? 2 : 8); CheckTerrainFailure(*F, Bytes);
	}
	for (std::size_t Offset : {std::size_t{50}, std::size_t{66}, std::size_t{82}})
	{
		auto Bytes = F->Copy(TerrainBytes); Real(Bytes, Offset, std::numeric_limits<double>::infinity()); CheckTerrainFailure(*F, Bytes);
	}
	{
		auto Bytes = F->Copy(TerrainBytes); Real(Bytes, 82, FSpatialTerrainLimits::MaxHeight + 1.0); CheckTerrainFailure(*F, Bytes);
		Bytes = F->Copy(TerrainBytes); Put(Bytes, 82 + 10, 1, 2); CheckTerrainFailure(*F, Bytes);
		Bytes = F->Copy(TerrainBytes); Real(Bytes, 50, -0.0); CheckTerrainFailure(*F, Bytes);
		F->Copy(TerrainBytes); CheckTerrainFailure(*F, std::span{F->Wire}.first(TerrainBytes.size() + 1));
	}
}
void Preservation()
{
	auto F = std::make_unique<FFixture>();
	Require(FSpatialCoverArtifactCodec::DecodeInto(F->Dense->GetBytes(), F->Points, F->CoverView) == ESpatialStatus::Ready
		&& FSpatialTerrainArtifactCodec::DecodeInto(F->Terrain->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready, "borrowed prior full outputs");
	{
		auto Bytes = F->Copy(F->Dense->GetBytes()); Real(Bytes, 60 + 20, 99.0); Bytes.back() = std::byte{0xFF}; CheckCoverFailure(*F, Bytes);
		Bytes = F->Copy(F->Terrain->GetBytes()); Real(Bytes, 82 + 34, 99.0); Bytes.back() = std::byte{0x80}; CheckTerrainFailure(*F, Bytes);
	}
	std::memcpy(F->Saved.data(), F->Points.data(), sizeof(F->Points));
	std::array<std::byte, sizeof(F->CoverView)> CoverBefore;
	std::memcpy(CoverBefore.data(), &F->CoverView, CoverBefore.size());
	Require(FSpatialCoverArtifactCodec::DecodeInto(F->Dense->GetBytes(), std::span{F->Points}.first(127), F->CoverView) == ESpatialStatus::Capacity
		&& std::memcmp(F->Saved.data(), F->Points.data(), sizeof(F->Points)) == 0
		&& std::memcmp(CoverBefore.data(), &F->CoverView, CoverBefore.size()) == 0, "cover capacity preflight preserves entire output");
	std::memcpy(F->Saved.data(), F->Cells.data(), sizeof(F->Cells));
	std::array<std::byte, sizeof(F->TerrainView)> TerrainBefore;
	std::memcpy(TerrainBefore.data(), &F->TerrainView, TerrainBefore.size());
	Require(FSpatialTerrainArtifactCodec::DecodeInto(F->Terrain->GetBytes(), std::span{F->Cells}.first(4095), F->TerrainView) == ESpatialStatus::Capacity
		&& std::memcmp(F->Saved.data(), F->Cells.data(), sizeof(F->Cells)) == 0
		&& std::memcmp(TerrainBefore.data(), &F->TerrainView, TerrainBefore.size()) == 0, "terrain capacity preflight preserves entire output");
	{
		const auto Bytes = F->Dense->GetBytes();
		auto StorageBytes = std::as_writable_bytes(std::span{F->Points});
		std::copy(Bytes.begin(), Bytes.end(), StorageBytes.begin());
		std::memcpy(F->Saved.data(), StorageBytes.data(), StorageBytes.size());
		Require(FSpatialCoverArtifactCodec::DecodeInto(StorageBytes.first(Bytes.size()), F->Points, F->CoverView) != ESpatialStatus::Ready
			&& std::memcmp(F->Saved.data(), StorageBytes.data(), StorageBytes.size()) == 0
			&& std::memcmp(CoverBefore.data(), &F->CoverView, CoverBefore.size()) == 0, "owned overlapping cover input rejects before writing");
	}
	{
		const auto Bytes = F->Terrain->GetBytes();
		auto StorageBytes = std::as_writable_bytes(std::span{F->Cells});
		std::copy(Bytes.begin(), Bytes.end(), StorageBytes.begin());
		std::memcpy(F->Saved.data(), StorageBytes.data(), StorageBytes.size());
		Require(FSpatialTerrainArtifactCodec::DecodeInto(StorageBytes.first(Bytes.size()), F->Cells, F->TerrainView) != ESpatialStatus::Ready
			&& std::memcmp(F->Saved.data(), StorageBytes.data(), StorageBytes.size()) == 0
			&& std::memcmp(TerrainBefore.data(), &F->TerrainView, TerrainBefore.size()) == 0, "owned overlapping terrain input rejects before writing");
	}
}
void Allocations()
{
	Require(FProbe::Calibrate(), "ordinary and aligned allocation probe calibration");
	auto F = std::make_unique<FFixture>();
	const auto BeforeCpp = FProbe::GetCount();
	const auto BeforeFallible = FAllocation::AllocationAttempts();
	{
		const Nexus::RuntimeSupport::FAllocationFailureScope Fault(0);
		for (std::size_t Index = 0; Index < 32; ++Index)
		{
			std::size_t Count = 0;
			Require(FSpatialCoverArtifactCodec::Measure(F->Dense->GetBytes(), Count) == ESpatialStatus::Ready && Count == 128
				&& FSpatialCoverArtifactCodec::Validate(F->Dense->GetBytes()) == ESpatialStatus::Ready
				&& FSpatialCoverArtifactCodec::DecodeInto(F->Dense->GetBytes(), F->Points, F->CoverView) == ESpatialStatus::Ready
				&& FSpatialTerrainArtifactCodec::Measure(F->Terrain->GetBytes(), Count) == ESpatialStatus::Ready && Count == 4096
				&& FSpatialTerrainArtifactCodec::Validate(F->Terrain->GetBytes()) == ESpatialStatus::Ready
				&& FSpatialTerrainArtifactCodec::DecodeInto(F->Terrain->GetBytes(), F->Cells, F->TerrainView) == ESpatialStatus::Ready
				&& F->TerrainView.FindCell(0, 0), "all maximum artifact operations succeed under forced allocation failure");
			CheckImpossibleCoverRecords(*F);
			Require(FSpatialCoverArtifactCodec::DecodeInto(F->Dense->GetBytes(), {}, F->CoverView) == ESpatialStatus::Capacity
				&& FSpatialTerrainArtifactCodec::DecodeInto(F->Terrain->GetBytes(), {}, F->TerrainView) == ESpatialStatus::Capacity,
				"hot failure preflight without allocation");
		}
	}
	Require(BeforeCpp == FProbe::GetCount() && BeforeFallible == FAllocation::AllocationAttempts(),
		"zero owner-local ordinary aligned and fallible hot allocation attempts");
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	if (std::strcmp(Argv[1], "cover") == 0) { Cover(); }
	else if (std::strcmp(Argv[1], "terrain") == 0) { Terrain(); }
	else if (std::strcmp(Argv[1], "malformed") == 0) { Malformed(); }
	else if (std::strcmp(Argv[1], "preservation") == 0) { Preservation(); }
	else if (std::strcmp(Argv[1], "allocations") == 0) { Allocations(); }
	else { return 2; }
	return 0;
}
