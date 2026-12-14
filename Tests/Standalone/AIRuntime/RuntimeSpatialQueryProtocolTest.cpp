#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "Spatial/SpatialOverwatchDefinitionCodec.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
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
#include <string_view>

namespace
{
using namespace Nexus::AIRuntime;
using namespace Nexus::Spatial;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
constexpr FSpatialRevision Revision{{9, 14}, 2, 3, 4};
constexpr auto Projection = ToMask(ESpatialProviderCapability::Projection);
constexpr auto Navigation = ToMask(ESpatialProviderCapability::Reachability);
constexpr auto SolidRays = ToMask(ESpatialProviderCapability::SolidRays);
constexpr std::size_t ArtifactHeader = 201;
constexpr std::size_t ArtifactKindOffset = 6;
constexpr std::size_t ArtifactRow = 111;
constexpr std::size_t ArtifactCandidate = 96;
constexpr std::size_t ArtifactRay = 138;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Spatial query protocol failure: %s\n", Message);
		std::exit(1);
	}
}
void Put(std::span<std::byte> Bytes, std::size_t Offset, std::uint64_t Value, std::size_t Count)
{
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Bytes[Offset + Index] = static_cast<std::byte>(Value >> (8 * Index));
	}
}
void Real(std::span<std::byte> Bytes, std::size_t Offset, double Value)
{
	Put(Bytes, Offset, std::bit_cast<std::uint64_t>(Value), 8);
}
bool Filled(std::span<const std::byte> Bytes, std::byte Value)
{
	return std::ranges::all_of(Bytes, [Value](std::byte Item) { return Item == Value; });
}

template <typename T> void SaveObject(const T& Value, std::span<std::byte> Bytes)
{
	Require(sizeof(T) <= Bytes.size(), "cold preservation buffer bound");
	std::memcpy(Bytes.data(), &Value, sizeof(T));
}
template <typename T> bool SameObject(const T& Value, std::span<const std::byte> Bytes)
{
	return std::memcmp(&Value, Bytes.data(), sizeof(T)) == 0;
}

struct FStorage
{
	Nexus::RuntimeSupport::FBuffer<std::byte> Payload, Snapshot, Wire, Saved, Exposure, Body, ScratchBefore, ViewBefore;
	std::array<FSpatialNavLocation, SpatialQueryMaxDestinations + 1> Goals;
	std::array<FSpatialRay, SpatialQueryMaxDispatchRays + 1> Rays;
	std::array<FSpatialRayHit, SpatialQueryMaxDispatchRays + 1> Hits;
	std::array<FSpatialPathResult, SpatialQueryMaxDestinations + 1> Paths;
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded + 1> Excluded;
	std::array<FSpatialObservationSample, FSpatialOverwatchDefinition::MaxSamples + 1> Samples;
	std::array<FSpatialExposureCell, FSpatialExposureRaster::MaxCells> Cells;
	Nexus::RuntimeSupport::TUnique<FSpatialQueryCommandScratch> CommandScratch;
	Nexus::RuntimeSupport::TUnique<FSpatialLargeProviderScratch> ProviderScratch;
	Nexus::RuntimeSupport::TUnique<FSpatialQueryArtifactScratch> ArtifactScratch;
	FSpatialQueryDefinitionValue Definition;
	FSpatialQueryDefinitionValue Placeholder;
	FSpatialOverwatchDefinitionValue TypedDefinition;
	FSpatialExposureLease Raster;
	std::size_t ExposureSize = 0;

	FStorage()
	{
		Require(Payload.TryResize(4097) && Snapshot.TryResize(SpatialQueryMaxRequestBytes + 1)
			&& Wire.TryResize(SpatialQueryMaxArtifactBytes + 1) && Saved.TryResize(SpatialQueryMaxArtifactBytes + 1)
			&& Exposure.TryResize(FSpatialExposureCodec::MaxEncodedBytes + 1) && Body.TryResize(SpatialQueryMaxResultBytes + 1)
			&& ScratchBefore.TryResize(sizeof(FSpatialQueryArtifactScratch)) && ViewBefore.TryResize(8192),
			"cold owned test buffers");
		CommandScratch = Nexus::RuntimeSupport::TryMakeUnique<FSpatialQueryCommandScratch>();
		ProviderScratch = Nexus::RuntimeSupport::TryMakeUnique<FSpatialLargeProviderScratch>();
		ArtifactScratch = Nexus::RuntimeSupport::TryMakeUnique<FSpatialQueryArtifactScratch>();
		Require(CommandScratch && ProviderScratch && ArtifactScratch, "cold scratch buffers");
		FSpatialQueryDefinition Def;
		Def.Id = 23;
		Require(FSpatialQueryDefinitionCodec::Cook(Def, Definition) == ESpatialStatus::Ready, "canonical value definition");
		FSpatialQueryDefinition PlaceholderDefinition;
		PlaceholderDefinition.Id = UINT64_MAX;
		FSpatialOverwatchDefinition Typed;
		Typed.Id = 0;
		Typed.RayLimit = 0;
		Require(FSpatialQueryDefinitionCodec::Cook(PlaceholderDefinition, Placeholder) == ESpatialStatus::Ready
			&& FSpatialOverwatchDefinitionCodec::Cook(Typed, TypedDefinition) == ESpatialStatus::Ready, "canonical typed definition and placeholder");
		for (std::size_t Index = 0; Index < Goals.size(); ++Index)
		{
			Goals[Index] = {{static_cast<double>(Index) * 0.125, -0.0, 0.0}, 2};
			Paths[Index] = {6.0, true, 3.0, 1.5, ESpatialExposureCoverage::Complete};
		}
		for (std::size_t Index = 0; Index < Rays.size(); ++Index)
		{
			Rays[Index] = {{-0.0, static_cast<double>(Index), 1.0}, {2.0, static_cast<double>(Index), 3.0}};
			Hits[Index] = {{1.0, -0.0, 2.0}, {0.0, 0.0, 1.0}, 3.0, 17, 18, true};
		}
		for (std::size_t Index = 0; Index < Excluded.size(); ++Index)
		{
			Excluded[Index] = {7, static_cast<std::uint32_t>(Index)};
		}
		for (std::size_t Index = 0; Index < Samples.size(); ++Index)
		{
			Samples[Index] = {{-0.0, static_cast<double>(Index), 2.0}, static_cast<double>(Index + 1)};
		}
		Cells.fill({0.5F, true});
		Require(FSpatialExposureRaster::Build(Revision, {-0.0, 0.0, 1.0, 64, 64}, Cells, Raster) == ESpatialStatus::Ready
			&& FSpatialExposureCodec::Write(*Raster, Exposure, ExposureSize) == ESpatialStatus::Ready
			&& ExposureSize == 20558, "maximum canonical exposure publication");
		std::fill(Body.begin(), Body.end(), std::byte{0x5C});
	}
};

FSpatialQueryCommandView Command(FStorage& Storage, ESpatialQueryCommand Kind)
{
	FSpatialQueryCommandView Value;
	Value.Kind = Kind;
	Value.Incarnation = 13;
	Value.Pin = 17;
	Value.Offset = 19;
	Value.Length = SpatialQueryMaxChunkBytes;
	Value.ProviderKey = {11, 12, 13};
	Value.Capability = Navigation;
	Value.ProviderSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult);
	Value.Revision = Revision;
	Value.Query.Tile = Revision.Key;
	Value.Query.TileIncarnation = 7;
	Value.Query.Revision = Revision;
	Value.Query.Definition = Storage.Definition.Definition;
	Value.Query.Origin = {{-0.0, 1.0, 2.0}, 3};
	Value.Query.Target = {4.0, 5.0, 6.0};
	Value.Query.Providers = {11, 12, 13};
	Value.Query.Sequence = 17;
	Value.Query.LifetimeTicks = 700;
	Value.Query.Excluded = std::span{Storage.Excluded}.first(FSpatialQueryLimits::MaxExcluded);
	FSpatialRuntimeOverwatch Overwatch;
	Overwatch.Definition.Id = 29;
	Overwatch.Samples = std::span{Storage.Samples}.first(FSpatialOverwatchDefinition::MaxSamples);
	Value.Query.Overwatch = Overwatch;
	if (Kind == ESpatialQueryCommand::ProviderResult)
	{
		Value.Result = std::span{Storage.Body}.first(SpatialQueryMaxResultBytes);
	}
	return Value;
}
FSpatialLargeProviderRequest Provider(FStorage& Storage, ESpatialProviderWork Kind)
{
	FSpatialLargeProviderRequest Value;
	Value.Kind = Kind;
	Value.Key = {11, 12, 13};
	Value.ExpiryTick = 700;
	Value.Revision = Revision;
	Value.Origin = {{-0.0, 1.0, 2.0}, 3};
	if (Kind == ESpatialProviderWork::QueryNavigation)
	{
		Value.Capability = Navigation;
		Value.Destinations = std::span{Storage.Goals}.first(SpatialQueryMaxDestinations);
		Value.MaxCost = 30.0;
		Value.MaxSearchNodes = FSpatialLimits::MaxSearchNodes;
		Value.Exposure = {19, Revision};
		Value.ExposureBytes = std::span{Storage.Exposure}.first(Storage.ExposureSize);
	}
	else if (Kind == ESpatialProviderWork::CoverRays || Kind == ESpatialProviderWork::QueryRays)
	{
		Value.Capability = SolidRays;
		Value.Rays = std::span{Storage.Rays}.first(SpatialQueryMaxDispatchRays);
	}
	else
	{
		Value.Capability = Projection;
	}
	return Value;
}
FSpatialRuntimeQueryResult Artifact(FStorage& Storage)
{
	FSpatialRuntimeQueryResult Value;
	Value.Value.Revision = Revision;
	Value.Value.TerrainRevision = Revision;
	Value.Exposure = {19, Revision};
	Value.Value.DefinitionId = Storage.Definition.Definition.Id;
	Value.DefinitionRevision = Storage.Definition.Revision;
	Value.Value.Count = FSpatialQueryLimits::MaxResults;
	Value.Value.Stats = {128, 120, 110, 2, 3, 165, 4, 160, 5, 6};
	for (std::size_t Index = 0; Index < Value.Value.Count; ++Index)
	{
		auto& Row = Value.Value.Rows[Index];
		Row.Key = {ESpatialQuerySource::Cover, {7, static_cast<std::uint32_t>(Index)}};
		Row.Location = {{1.0, -0.0, 2.0}, 3};
		Row.Eye = {1.0, 0.0, 3.0};
		Row.Score = 0.75;
		Row.PathCost = 6.0;
		Row.PathDistance = 3.0;
		Row.PathExposure = 1.5;
		Row.PathExposureCoverage = ESpatialExposureCoverage::Complete;
		Row.VisibleFraction = 0.5;
	}
	return Value;
}

void TypedCommands(FStorage& Storage)
{
	constexpr std::string_view GoldenHex =
		"4e534f570100000000000000000000000000000039400000000000003e400000000000000000"
		"9a9999999999f93f000000000000f03f0300000000080000";
	constexpr std::string_view Digits = "0123456789abcdef";
	static_assert(GoldenHex.size() == FSpatialOverwatchDefinitionCodec::EncodedBytes * 2);
	Require(Storage.TypedDefinition.Revision == 0x8ef30481ade4ac75ULL, "typed62-byte independent definition hash");
	for (std::size_t Index = 0; Index < Storage.TypedDefinition.Bytes.size(); ++Index)
	{
		const auto Byte = std::to_integer<unsigned>(Storage.TypedDefinition.Bytes[Index]);
		Require(GoldenHex[Index * 2] == Digits[Byte >> 4] && GoldenHex[Index * 2 + 1] == Digits[Byte & 15],
			"typed62-byte independent little-endian definition golden");
	}
	auto Value = Command(Storage, ESpatialQueryCommand::Submit);
	Value.Query.Overwatch->Definition = Storage.TypedDefinition.Definition;
	FSpatialCommandSizes Sizes;
	Require(EncodeSpatialQueryCommand(Value, Storage.Payload, Storage.Snapshot, Sizes) == ERuntimeStatus::Ready,
		"typed Overwatch Id0 and RayLimit0 encode");
	FSpatialQueryCommandView Decoded;
	Require(DecodeSpatialQueryCommand(std::span{Storage.Payload}.first(Sizes.PayloadBytes),
		std::span{Storage.Snapshot}.first(Sizes.SnapshotBytes), *Storage.CommandScratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.Query.Overwatch->Definition.Id == 0 && Decoded.Query.Overwatch->Definition.RayLimit == 0
		&& Decoded.Query.Definition.Id == UINT64_MAX, "typed zero identity/budget roundtrip with exact ordinary placeholder");
	FSpatialOverwatchDefinitionValue Roundtripped;
	Require(FSpatialOverwatchDefinitionCodec::Cook(Decoded.Query.Overwatch->Definition, Roundtripped) == ESpatialStatus::Ready
		&& Roundtripped.Revision == Storage.TypedDefinition.Revision && Roundtripped.Bytes == Storage.TypedDefinition.Bytes,
		"accepted typed identity uses canonical62-byte revision");
	Value.Query.Definition = {};
	Value.Query.Definition.Kind = static_cast<ESpatialQueryKind>(255);
	Value.Query.Definition.Radius = std::numeric_limits<double>::quiet_NaN();
	Value.Query.Definition.MaxPathCost = std::numeric_limits<double>::infinity();
	Value.Query.Definition.CandidateLimit = 0;
	Value.Query.Definition.RayLimit = 0;
	Value.Query.Target = {std::numeric_limits<double>::quiet_NaN(), -0.0, std::numeric_limits<double>::infinity()};
	Value.Query.TargetObstacle = UINT64_MAX;
	FSpatialCommandSizes Ignored;
	Require(EncodeSpatialQueryCommand(Value, Storage.Saved, Storage.Wire, Ignored) == ERuntimeStatus::Ready
		&& Ignored.PayloadBytes == Sizes.PayloadBytes && Ignored.SnapshotBytes == Sizes.SnapshotBytes
		&& std::ranges::equal(std::span{Storage.Payload}.first(Sizes.PayloadBytes), std::span{Storage.Saved}.first(Sizes.PayloadBytes))
		&& std::ranges::equal(std::span{Storage.Snapshot}.first(Sizes.SnapshotBytes), std::span{Storage.Wire}.first(Sizes.SnapshotBytes)),
		"invalid ignored ordinary base and target cannot change typed canonical bytes or hash");
	const std::size_t TypedOffset = Sizes.SnapshotBytes - (1 + Value.Query.Overwatch->Samples.size() * 32)
		- FSpatialOverwatchDefinitionCodec::EncodedBytes;
	Require(std::ranges::equal(Storage.TypedDefinition.Bytes,
		std::span{Storage.Snapshot}.subspan(TypedOffset, FSpatialOverwatchDefinitionCodec::EncodedBytes)),
		"submit embeds the exact typed62-byte value");
	SaveObject(*Storage.CommandScratch, Storage.ScratchBefore); SaveObject(Decoded, Storage.ViewBefore);
	std::copy(Storage.Definition.Bytes.begin(), Storage.Definition.Bytes.end(), Storage.Snapshot.begin() + 65);
	Require(DecodeSpatialQueryCommand(std::span{Storage.Payload}.first(Sizes.PayloadBytes),
		std::span{Storage.Snapshot}.first(Sizes.SnapshotBytes), *Storage.CommandScratch, Decoded) != ERuntimeStatus::Ready
		&& SameObject(*Storage.CommandScratch, Storage.ScratchBefore) && SameObject(Decoded, Storage.ViewBefore),
		"valid ordinary bytes differing from exact typed placeholder reject transactionally");
	std::copy(Storage.Placeholder.Bytes.begin(), Storage.Placeholder.Bytes.end(), Storage.Snapshot.begin() + 65);
	Real(Storage.Snapshot, 189, -0.0);
	Require(DecodeSpatialQueryCommand(std::span{Storage.Payload}.first(Sizes.PayloadBytes),
		std::span{Storage.Snapshot}.first(Sizes.SnapshotBytes), *Storage.CommandScratch, Decoded) != ERuntimeStatus::Ready
		&& SameObject(*Storage.CommandScratch, Storage.ScratchBefore) && SameObject(Decoded, Storage.ViewBefore),
		"typed ignored target requires canonical positive zero and preserves prior borrowed views");
	Real(Storage.Snapshot, 189, 0.0);
	Put(Storage.Snapshot, 213, 1, 8);
	Require(DecodeSpatialQueryCommand(std::span{Storage.Payload}.first(Sizes.PayloadBytes),
		std::span{Storage.Snapshot}.first(Sizes.SnapshotBytes), *Storage.CommandScratch, Decoded) != ERuntimeStatus::Ready
		&& SameObject(*Storage.CommandScratch, Storage.ScratchBefore) && SameObject(Decoded, Storage.ViewBefore),
		"typed ignored obstacle requires canonical zero and preserves prior borrowed views");
	Put(Storage.Snapshot, 213, 0, 8);
	Put(Storage.Snapshot, TypedOffset + 56, FSpatialOverwatchDefinition::MaxRays + 1, 2);
	Require(DecodeSpatialQueryCommand(std::span{Storage.Payload}.first(Sizes.PayloadBytes),
		std::span{Storage.Snapshot}.first(Sizes.SnapshotBytes), *Storage.CommandScratch, Decoded) != ERuntimeStatus::Ready
		&& SameObject(*Storage.CommandScratch, Storage.ScratchBefore) && SameObject(Decoded, Storage.ViewBefore),
		"invalid typed ray limit preserves prior output and scratch");
	Value.Query.Overwatch->Definition.ResultLimit = 0;
	std::fill(Storage.Payload.begin(), Storage.Payload.end(), std::byte{0xA5});
	std::fill(Storage.Snapshot.begin(), Storage.Snapshot.end(), std::byte{0xA5});
	Ignored = {123, 456};
	Require(EncodeSpatialQueryCommand(Value, Storage.Payload, Storage.Snapshot, Ignored) != ERuntimeStatus::Ready
		&& Ignored.PayloadBytes == 123 && Ignored.SnapshotBytes == 456
		&& Filled(Storage.Payload, std::byte{0xA5}) && Filled(Storage.Snapshot, std::byte{0xA5}),
		"invalid typed result limit rejects before any encoder output");
	auto Ordinary = Storage.Definition.Definition;
	FSpatialQueryDefinitionValue OrdinaryOut = Storage.Definition;
	Ordinary.Id = 0;
	Require(FSpatialQueryDefinitionCodec::Cook(Ordinary, OrdinaryOut) != ESpatialStatus::Ready,
		"ordinary92-byte definition still rejects Id0");
	Ordinary = Storage.Definition.Definition;
	Ordinary.RayLimit = 0;
	Require(FSpatialQueryDefinitionCodec::Cook(Ordinary, OrdinaryOut) != ESpatialStatus::Ready,
		"ordinary92-byte definition still rejects RayLimit0");
	FSpatialOverwatchDefinition Typed = Storage.TypedDefinition.Definition;
	Typed.MinVisibleFraction = -0.0;
	FSpatialOverwatchDefinitionValue TypedOut;
	Require(FSpatialOverwatchDefinitionCodec::Cook(Typed, TypedOut) == ESpatialStatus::Ready
		&& TypedOut.Bytes == Storage.TypedDefinition.Bytes && TypedOut.Revision == Storage.TypedDefinition.Revision,
		"typed signed-zero authoring normalizes canonical bytes and hash");
	SaveObject(TypedOut, Storage.ViewBefore);
	auto Noncanonical = TypedOut.Bytes;
	Real(Noncanonical, 30, -0.0);
	Require(FSpatialOverwatchDefinitionCodec::Decode(Noncanonical, TypedOut) != ESpatialStatus::Ready
		&& SameObject(TypedOut, Storage.ViewBefore), "typed negative-zero wire encoding rejects without modifying prepared value");
}

void Commands()
{
	auto Storage = std::make_unique<FStorage>();
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(ESpatialQueryCommand::ProviderAck); ++Kind)
	{
		auto Value = Command(*Storage, static_cast<ESpatialQueryCommand>(Kind));
		FSpatialCommandSizes Sizes;
		Require(EncodeSpatialQueryCommand(Value, Storage->Payload, Storage->Snapshot, Sizes) == ERuntimeStatus::Ready
			&& Sizes.PayloadBytes == SpatialQueryCommandHeaderBytes, "encode every query command");
		FSpatialQueryCommandView Decoded;
		Require(DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
			std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Decoded) == ERuntimeStatus::Ready
			&& Decoded.Kind == Value.Kind && Decoded.Incarnation == Value.Incarnation && Decoded.Revision == Revision,
			"query command identity/revision roundtrip");
		if (Value.Kind == ESpatialQueryCommand::Submit)
		{
			Require(Sizes.SnapshotBytes == 2450 && Sizes.SnapshotBytes <= 8192
				&& Decoded.Query.Excluded.size() == FSpatialQueryLimits::MaxExcluded
				&& Decoded.Query.Excluded.back() == Value.Query.Excluded.back()
				&& Decoded.Query.Overwatch->Samples.size() == FSpatialOverwatchDefinition::MaxSamples
				&& Decoded.Query.Overwatch->Samples.back().Weight == Value.Query.Overwatch->Samples.back().Weight
				&& Decoded.Query.Providers == Value.Query.Providers && std::signbit(Decoded.Query.Origin.Position.X)
				&& std::ranges::equal(Storage->Placeholder.Bytes, std::span{Storage->Snapshot}.subspan(65, 92)),
				"copied submit inputs and canonical92-byte definition");
		}
		if (Value.Kind == ESpatialQueryCommand::ProviderResult || Value.Kind == ESpatialQueryCommand::ProviderAck)
		{
			Require(Decoded.ProviderKey == Value.ProviderKey && Decoded.ProviderSchema == 0x4E530205
				&& std::ranges::equal(Decoded.Result, Value.Result), "large result and acknowledgement correlation");
		}
		FSpatialCommandSizes Reencoded;
		Require(EncodeSpatialQueryCommand(Decoded, Storage->Saved, Storage->Wire, Reencoded) == ERuntimeStatus::Ready
			&& Sizes.PayloadBytes == Reencoded.PayloadBytes && Sizes.SnapshotBytes == Reencoded.SnapshotBytes
			&& std::ranges::equal(std::span{Storage->Payload}.first(Sizes.PayloadBytes), std::span{Storage->Saved}.first(Sizes.PayloadBytes))
			&& std::ranges::equal(std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), std::span{Storage->Wire}.first(Sizes.SnapshotBytes)),
			"canonical query command reencode");
	}
	auto Value = Command(*Storage, ESpatialQueryCommand::Submit);
	for (double Radius : {-0.0, 0.0, 2.0})
	{
		Value.Query.OriginProjectionDistance = Radius;
		Value.Query.Providers = {};
		FSpatialCommandSizes Sizes;
		FSpatialQueryCommandView Decoded;
		Require(EncodeSpatialQueryCommand(Value, Storage->Payload, Storage->Snapshot, Sizes) == ERuntimeStatus::Ready
			&& DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
				std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Decoded) == ERuntimeStatus::Ready
			&& std::bit_cast<std::uint64_t>(Decoded.Query.OriginProjectionDistance) == std::bit_cast<std::uint64_t>(Radius),
			"query origin radius includes zero through two and absent backend selections");
	}
	FSpatialQueryCommandView Minimal;
	Minimal.Incarnation = 1;
	FSpatialCommandSizes Sizes;
	Require(EncodeSpatialQueryCommand(Minimal, Storage->Payload, Storage->Snapshot, Sizes) == ERuntimeStatus::Ready,
		"minimal read command");
	std::array<std::byte, SpatialQueryCommandHeaderBytes> Golden{};
	Golden[0] = std::byte{0x4E}; Golden[1] = std::byte{0x53}; Golden[2] = std::byte{0x51}; Golden[3] = std::byte{0x43};
	Golden[4] = std::byte{1}; Golden[6] = std::byte{1}; Golden[7] = std::byte{1};
	Require(Sizes.PayloadBytes == Golden.size() && Sizes.SnapshotBytes == 0
		&& std::ranges::equal(Golden, std::span{Storage->Payload}.first(Golden.size())), "independent fixed read golden");
	FSpatialCookedQueryLease Legacy;
	Require(FSpatialCookedQuery::Cook(Storage->Definition.Definition, Legacy) == ESpatialStatus::Ready
		&& Legacy->GetRevision() == Storage->Definition.Revision && std::ranges::equal(Legacy->GetBytes(), Storage->Definition.Bytes),
		"value definition codec preserves legacy canonical hash and bytes");
	FSpatialQueryDefinition GoldenDefinition;
	GoldenDefinition.Id = 1401;
	GoldenDefinition.Radius = 20.0;
	GoldenDefinition.MaxPathCost = 28.0;
	GoldenDefinition.MinCoverage = -0.0;
	GoldenDefinition.Weights = {0.75, 0.5, 0.25, 1.0, 0.5};
	GoldenDefinition.CandidateLimit = 64;
	GoldenDefinition.ResultLimit = 2;
	GoldenDefinition.TopK = 4;
	GoldenDefinition.RayLimit = 80;
	GoldenDefinition.SearchNodeLimit = 512;
	GoldenDefinition.bAllowsNavFallback = true;
	FSpatialQueryDefinitionValue GoldenValue;
	Require(FSpatialQueryDefinitionCodec::Cook(GoldenDefinition, GoldenValue) == ESpatialStatus::Ready
		&& GoldenValue.Revision == 0x45f64420457528c2ULL && !std::signbit(GoldenValue.Definition.MinCoverage),
		"existing cooked-definition golden hash survives value extraction");
	constexpr std::string_view GoldenHex =
		"4e5351540100000079050000000000000001400002000400500000020000000000"
		"0034400000000000003c400000000000000000000000000000e83f000000000000"
		"e03f000000000000d03f000000000000f03f000000000000e03f";
	constexpr std::string_view Digits = "0123456789abcdef";
	static_assert(GoldenHex.size() == FSpatialQueryDefinitionCodec::EncodedBytes * 2);
	for (std::size_t Index = 0; Index < GoldenValue.Bytes.size(); ++Index)
	{
		const auto Byte = std::to_integer<unsigned>(GoldenValue.Bytes[Index]);
		Require(GoldenHex[Index * 2] == Digits[Byte >> 4] && GoldenHex[Index * 2 + 1] == Digits[Byte & 15],
			"existing canonical92-byte definition golden");
	}
	TypedCommands(*Storage);
}

void Replies()
{
	auto Storage = std::make_unique<FStorage>();
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(ESpatialQueryCommand::ProviderAck); ++Kind)
	{
		FSpatialQueryCommandReply Value;
		Value.Kind = static_cast<ESpatialQueryCommand>(Kind);
		Value.Tick = 101;
		Value.Query.Incarnation = 13;
		Value.Query.Sequence = 17;
		Value.Query.DefinitionId = 23;
		Value.Query.DefinitionRevision = Storage->Definition.Revision;
		Value.Query.Revision = Revision;
		Value.Query.Exposure = {19, Revision};
		Value.Pin = {{31, 32, 33}, 34};
		Value.TotalBytes = 3900;
		Value.Offset = 100;
		Value.Chunk = std::span{Storage->Body}.first(SpatialQueryMaxChunkBytes);
		std::size_t Written = 0;
		FSpatialQueryCommandReply Decoded;
		Require(EncodeSpatialQueryReply(Value, Storage->Wire, Written) == ERuntimeStatus::Ready && Written == 4086
			&& DecodeSpatialQueryReply(std::span{Storage->Wire}.first(Written), Decoded) == ERuntimeStatus::Ready
			&& Decoded.Kind == Value.Kind && Decoded.Tick == 101 && Decoded.Query.Incarnation == 13
			&& Decoded.Query.DefinitionRevision == Value.Query.DefinitionRevision && Decoded.Query.Revision == Revision
			&& Decoded.Query.Exposure == Value.Query.Exposure && Decoded.Pin == Value.Pin
			&& Decoded.Offset == 100 && std::ranges::equal(Decoded.Chunk, Value.Chunk), "max reply4086 and owned pin identity");
	}
	FSpatialQueryCommandReply Value;
	std::size_t Written = 0;
	Require(EncodeSpatialQueryReply(Value, Storage->Wire, Written) == ERuntimeStatus::Ready, "minimal reply");
	std::array<std::byte, SpatialQueryReplyHeaderBytes> Golden{};
	Golden[0] = std::byte{0x4E}; Golden[1] = std::byte{0x53}; Golden[2] = std::byte{0x51}; Golden[3] = std::byte{0x52};
	Golden[4] = std::byte{1}; Golden[6] = std::byte{1}; Golden[9] = std::byte{1};
	Require(Written == Golden.size() && std::ranges::equal(Golden, std::span{Storage->Wire}.first(Written)),
		"independent minimal reply golden");
}

void Providers()
{
	auto Storage = std::make_unique<FStorage>();
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(ESpatialProviderWork::QueryRays); ++Kind)
	{
		auto Value = Provider(*Storage, static_cast<ESpatialProviderWork>(Kind));
		std::size_t Written = 0;
		FSpatialLargeProviderRequest Decoded;
		Require(EncodeSpatialLargeProviderRequest(Value, Storage->Wire, Written) == ERuntimeStatus::Ready
			&& Written <= SpatialQueryMaxRequestBytes
			&& DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, Decoded)
			== ERuntimeStatus::Ready && Decoded.Kind == Value.Kind && Decoded.Key == Value.Key && Decoded.Revision == Revision
			&& Decoded.Schema == 0x4E530204 && Decoded.ExpiryTick == 700, "all six provider work kinds roundtrip");
		if (Value.Kind == ESpatialProviderWork::QueryNavigation)
		{
			Require(Written == 29219 && Decoded.Destinations.size() == 256 && Decoded.ExposureBytes.size() == 20558
				&& Decoded.Destinations.back().Position == Storage->Goals[255].Position
				&& std::signbit(Decoded.Destinations.back().Position.Y) && Decoded.Exposure == Value.Exposure
				&& FSpatialExposureCodec::Validate(Decoded.ExposureBytes) == ESpatialStatus::Ready,
				"maximum256 goals plus canonical20558 exposure fits32768 owned request");
		}
		else if (!Value.Rays.empty())
		{
			Require(Decoded.Rays.size() == 64 && Decoded.Rays.back().End == Value.Rays.back().End
				&& std::signbit(Decoded.Rays[0].Start.X), "maximum64 copied rays preserve IEEE signs");
		}
		std::size_t Reencoded = 0;
		Require(EncodeSpatialLargeProviderRequest(Decoded, Storage->Saved, Reencoded) == ERuntimeStatus::Ready
			&& Written == Reencoded && std::ranges::equal(std::span{Storage->Wire}.first(Written),
				std::span{Storage->Saved}.first(Reencoded)), "canonical large provider reencode");
	}
	for (auto Kind : {ESpatialProviderWork::QueryOriginProjection, ESpatialProviderWork::QueryCandidateProjection})
	{
		auto Value = Provider(*Storage, Kind);
		for (double Radius : {-0.0, 2.0})
		{
			Value.ProjectionDistance = Radius;
			std::size_t Written = 0;
			FSpatialLargeProviderRequest Decoded;
			Require(EncodeSpatialLargeProviderRequest(Value, Storage->Wire, Written) == ERuntimeStatus::Ready
				&& DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, Decoded)
				== ERuntimeStatus::Ready && std::bit_cast<std::uint64_t>(Decoded.ProjectionDistance) == std::bit_cast<std::uint64_t>(Radius),
				"query projection zero and two bounds");
		}
	}
	auto ZeroCost = Provider(*Storage, ESpatialProviderWork::QueryNavigation);
	ZeroCost.MaxCost = -0.0;
	std::size_t Written = 0;
	FSpatialLargeProviderRequest ZeroCostOut;
	Require(EncodeSpatialLargeProviderRequest(ZeroCost, Storage->Wire, Written) == ERuntimeStatus::Ready
		&& DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, ZeroCostOut)
		== ERuntimeStatus::Ready && std::signbit(ZeroCostOut.MaxCost), "zero navigation cost matches reachable-request validation and preserves IEEE sign");
	Require(EncodeSpatialNavigationResults(std::span{Storage->Paths}.first(256), Storage->Body, Written) == ERuntimeStatus::Ready
		&& Written == 6658 && Written <= SpatialQueryMaxResultBytes && Storage->Body[0] == std::byte{0}
		&& Storage->Body[1] == std::byte{1} && Storage->Body[2] == std::byte{1}, "maximum navigation result count and framing");
	Require(EncodeSpatialQueryRayResults(std::span{Storage->Hits}.first(64), Storage->Body, Written) == ERuntimeStatus::Ready
		&& Written == 4674 && Written <= SpatialQueryMaxResultBytes && Storage->Body[0] == std::byte{64},
		"maximum64 ray results fit8192 publication");
}

std::size_t FullDiagnosticGolden(FStorage& Storage)
{
	auto Value = Artifact(Storage);
	std::size_t Written = 0;
	Require(EncodeSpatialQueryArtifact(Value, Storage.Wire, Written) == ERuntimeStatus::Ready, "full diagnostic golden row prefix");
	const std::size_t Full = ArtifactHeader + 16 * ArtifactRow + 128 * ArtifactCandidate + 128 * ArtifactRay;
	std::fill(Storage.Wire.begin() + Written, Storage.Wire.begin() + Full, std::byte{0});
	Put(Storage.Wire, 193, 128, 2); Put(Storage.Wire, 195, 128, 2); Put(Storage.Wire, 197, 37, 4);
	for (std::size_t Index = 0; Index < 128; ++Index)
	{
		const std::size_t Candidate = ArtifactHeader + 16 * ArtifactRow + Index * ArtifactCandidate;
		Put(Storage.Wire, Candidate + 1, 7, 8); Put(Storage.Wire, Candidate + 9, Index, 4);
		Storage.Wire[Candidate + 45] = static_cast<std::byte>(ESpatialQueryDisposition::BoundPruned);
		const std::size_t Ray = ArtifactHeader + 16 * ArtifactRow + 128 * ArtifactCandidate + Index * ArtifactRay;
		Put(Storage.Wire, Ray + 1, 7, 8); Put(Storage.Wire, Ray + 9, Index, 4);
		Real(Storage.Wire, Ray + 37, 1.0); Put(Storage.Wire, Ray + 134, UINT32_MAX, 4);
	}
	return Full;
}

void Artifacts()
{
	auto Storage = std::make_unique<FStorage>();
	auto Value = Artifact(*Storage);
	std::size_t Written = 0;
	FSpatialQueryArtifactView Decoded;
	Require(EncodeSpatialQueryArtifact(Value, Storage->Wire, Written) == ERuntimeStatus::Ready
		&& Written == ArtifactHeader + 16 * ArtifactRow
		&& DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.DefinitionRevision == Storage->Definition.Revision && Decoded.Revision == Revision && Decoded.Rows.size() == 16
		&& Decoded.Rows.back().Key == Value.Value.Rows.back().Key && Decoded.Rows.back().PathCost == 6.0
		&& Decoded.Rows.back().PathDistance == 3.0 && Decoded.Rows.back().PathExposure == 1.5
		&& Decoded.Rows.back().PathExposureCoverage == ESpatialExposureCoverage::Complete
		&& Decoded.Rows.back().VisibleFraction == 0.5 && Decoded.Rows.back().Score == 0.75
		&& Decoded.TerrainRevision == Revision && Decoded.Exposure == Value.Exposure
		&& Decoded.Stats.Generated == 128 && Decoded.Stats.CheapQualified == 120 && Decoded.Stats.NavQualified == 110
		&& Decoded.Stats.NavSearches == 2 && Decoded.Stats.Projections == 3 && Decoded.Stats.RaysSubmitted == 165
		&& Decoded.Stats.RayPackets == 4 && Decoded.Stats.RayEvaluated == 160 && Decoded.Stats.RayRejected == 5
		&& Decoded.Stats.BoundPruned == 6 && std::signbit(Decoded.Rows.back().Location.Position.Y), "artifact rows retain same-route metrics and canonical definition hash");
	const std::size_t Full = FullDiagnosticGolden(*Storage);
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Full), *Storage->ArtifactScratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.Candidates.size() == 128 && Decoded.Rays.size() == 128 && Decoded.OmittedRays == 37
		&& Decoded.Stats.RaysSubmitted == 165 && Decoded.Candidates.back().Key.Point.Sample == 127
		&& Decoded.Candidates.back().Disposition == ESpatialQueryDisposition::BoundPruned
		&& Decoded.Rays.back().SampleIndex == std::numeric_limits<std::size_t>::max(), "independent full diagnostic arrays and omitted-ray golden");
	constexpr std::size_t LastCandidate = ArtifactHeader + 16 * ArtifactRow + 127 * ArtifactCandidate;
	for (auto Disposition : {ESpatialQueryDisposition::Pending, ESpatialQueryDisposition::Unreachable})
	{
		Storage->Wire[LastCandidate + 45] = static_cast<std::byte>(Disposition);
		Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Full), *Storage->ArtifactScratch, Decoded)
			== ERuntimeStatus::Ready && Decoded.Candidates.back().Disposition == Disposition
			&& Decoded.Candidates.back().PathCost == 0.0 && Decoded.Candidates.back().PathDistance == 0.0
			&& Decoded.Candidates.back().PathExposure == 0.0, "default zero route metrics remain valid for pending and unreachable candidates");
	}
	Value.Value.DefinitionId = 0;
	std::fill(Storage->Wire.begin(), Storage->Wire.end(), std::byte{0xA5});
	Written = 777;
	Require(EncodeSpatialQueryArtifact(Value, Storage->Wire, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "ordinary artifact still rejects definition Id0 before output");
	Value.DefinitionKind = ESpatialQueryDefinitionKind::Overwatch;
	Value.DefinitionRevision = Storage->TypedDefinition.Revision;
	Require(EncodeSpatialQueryArtifact(Value, Storage->Wire, Written) == ERuntimeStatus::Ready
		&& Written == ArtifactHeader + 16 * ArtifactRow
		&& DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.DefinitionKind == ESpatialQueryDefinitionKind::Overwatch && Decoded.DefinitionId == 0
		&& Decoded.DefinitionRevision == Storage->TypedDefinition.Revision, "typed artifact accepts Id0 with canonical typed hash");
	SaveObject(*Storage->ArtifactScratch, Storage->ScratchBefore); SaveObject(Decoded, Storage->ViewBefore);
	for (std::byte InvalidKind : {std::byte{0}, std::byte{0xFF}})
	{
		Storage->Wire[ArtifactKindOffset] = InvalidKind;
		Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, Decoded)
			!= ERuntimeStatus::Ready && SameObject(*Storage->ArtifactScratch, Storage->ScratchBefore)
			&& SameObject(Decoded, Storage->ViewBefore), "ordinary Id0 and unknown artifact kinds preserve prior typed borrowed views");
	}
	Value.DefinitionKind = static_cast<ESpatialQueryDefinitionKind>(255);
	std::fill(Storage->Wire.begin(), Storage->Wire.end(), std::byte{0xA5});
	Written = 777;
	Require(EncodeSpatialQueryArtifact(Value, Storage->Wire, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "unknown artifact definition kind rejected before output");
}

void Malformed()
{
	auto Storage = std::make_unique<FStorage>();
	const auto BadCommand = [&](const FSpatialQueryCommandView& Value) {
		std::fill(Storage->Payload.begin(), Storage->Payload.end(), std::byte{0xA5});
		std::fill(Storage->Snapshot.begin(), Storage->Snapshot.end(), std::byte{0xA5});
		FSpatialCommandSizes Sizes{123, 456};
		Require(EncodeSpatialQueryCommand(Value, Storage->Payload, Storage->Snapshot, Sizes) != ERuntimeStatus::Ready
			&& Sizes.PayloadBytes == 123 && Sizes.SnapshotBytes == 456 && Filled(Storage->Payload, std::byte{0xA5})
			&& Filled(Storage->Snapshot, std::byte{0xA5}), "invalid command preflight preserves sizes and both buffers");
	};
	auto Value = Command(*Storage, ESpatialQueryCommand::Submit);
	Value.Kind = static_cast<ESpatialQueryCommand>(255); BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Sequence = 0; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Source = static_cast<ESpatialQueryInputSource>(255); BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Revision.Collision = 0; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Tile.Tile++; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.TileIncarnation = 0; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.bProjectOrigin = false; Value.Query.Origin.Polygon = 0; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.OriginProjectionDistance = std::nextafter(2.0, 3.0); BadCommand(Value);
	Value.Query.OriginProjectionDistance = -0.001; BadCommand(Value);
	Value.Query.OriginProjectionDistance = std::numeric_limits<double>::quiet_NaN(); BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Path.AreaFactors.back() = 0.0F; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Exposure = {19, Revision}; Value.Query.Exposure.Source.Navigation++; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Excluded = Storage->Excluded; BadCommand(Value);
	Value.Query.Excluded = std::span{Storage->Excluded}.first(1); Storage->Excluded[0].Edge = 0; BadCommand(Value); Storage->Excluded[0].Edge = 7;
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Value.Query.Overwatch->Samples = Storage->Samples; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::Submit); Storage->Samples.back().Weight = -1.0;
	Value.Query.Overwatch->Samples = std::span{Storage->Samples}.last(1); BadCommand(Value); Storage->Samples.back().Weight = 9.0;
	Value = Command(*Storage, ESpatialQueryCommand::ReadChunk); Value.Length = SpatialQueryMaxChunkBytes + 1; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::ProviderResult); Value.Result = Storage->Body; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::ProviderAck); Value.ProviderSchema = 0x4E530204; BadCommand(Value);
	Value = Command(*Storage, ESpatialQueryCommand::ProviderResult); Value.ProviderKey.Sequence = 0; BadCommand(Value);

	Value = Command(*Storage, ESpatialQueryCommand::Submit);
	FSpatialCommandSizes Sizes;
	Require(EncodeSpatialQueryCommand(Value, Storage->Payload, Storage->Snapshot, Sizes) == ERuntimeStatus::Ready, "valid malformed-command seed");
	FSpatialQueryCommandView Out;
	Out.Incarnation = 777;
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{6}})
	{
		const auto Old = Storage->Payload[Offset]; Storage->Payload[Offset] = std::byte{0xFF};
		Require(DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
			std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Out) != ERuntimeStatus::Ready
			&& Out.Incarnation == 777, "command magic/version/kind rejects before publication");
		Storage->Payload[Offset] = Old;
	}
	Require(DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes - 1),
		std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Out) != ERuntimeStatus::Ready
		&& DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes + 1),
			std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Out) != ERuntimeStatus::Ready
		&& DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
			std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes - 1), *Storage->CommandScratch, Out) != ERuntimeStatus::Ready
		&& DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
			std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes + 1), *Storage->CommandScratch, Out) != ERuntimeStatus::Ready,
		"command and submit snapshot require exact framing");

	const auto BadProvider = [&](const FSpatialLargeProviderRequest& Request) {
		std::fill(Storage->Wire.begin(), Storage->Wire.end(), std::byte{0xA5});
		std::size_t Written = 777;
		Require(EncodeSpatialLargeProviderRequest(Request, Storage->Wire, Written) != ERuntimeStatus::Ready
			&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "invalid provider request preserves buffer and length");
	};
	auto Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation);
	Request.Schema = 0x4E530205; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Request.Capability = SolidRays; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Request.Destinations = Storage->Goals; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Request.Destinations = {}; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Request.MaxSearchNodes = 0; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Request.ExpiryTick = 0; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Request.Path.ExposureWeight = std::numeric_limits<float>::infinity(); BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation); Storage->Goals[255].Polygon = 0; BadProvider(Request); Storage->Goals[255].Polygon = 2;
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation);
	Put(Storage->Exposure, 38, Revision.Collision + 1, 8);
	Require(FSpatialExposureCodec::Validate(Request.ExposureBytes) == ESpatialStatus::Ready, "wrong-revision exposure remains internally canonical");
	BadProvider(Request); Put(Storage->Exposure, 38, Revision.Collision, 8);
	Storage->Exposure[FSpatialExposureCodec::HeaderBytes + 4] = std::byte{0}; BadProvider(Request);
	Storage->Exposure[FSpatialExposureCodec::HeaderBytes + 4] = std::byte{1};
	Request = Provider(*Storage, ESpatialProviderWork::QueryRays); Request.Rays = Storage->Rays; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryRays); Storage->Rays[63].End = Storage->Rays[63].Start; BadProvider(Request);
	Storage->Rays[63].End = {2.0, 63.0, 3.0};
	Request = Provider(*Storage, ESpatialProviderWork::CoverProjection); Request.ProjectionDistance = 0.0; BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryOriginProjection); Request.ProjectionDistance = std::nextafter(2.0, 3.0); BadProvider(Request);
	Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation);
	std::size_t Written = 0;
	Require(EncodeSpatialLargeProviderRequest(Request, Storage->Wire, Written) == ERuntimeStatus::Ready, "valid malformed provider seed");
	FSpatialLargeProviderRequest ProviderOut;
	ProviderOut.ExpiryTick = 777;
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{6}, std::size_t{31}, std::size_t{39}, std::size_t{191}})
	{
		const auto Old = Storage->Wire[Offset]; Storage->Wire[Offset] = std::byte{0xFF};
		Require(DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, ProviderOut)
			!= ERuntimeStatus::Ready && ProviderOut.ExpiryTick == 777, "provider magic/version/kind/capability/schema/count corruption");
		Storage->Wire[Offset] = Old;
	}
	for (std::size_t Size : {std::size_t{0}, SpatialQueryProviderHeaderBytes - 1, Written - 1, Written + 1, SpatialQueryMaxRequestBytes + 1})
	{
		Require(DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Size), *Storage->ProviderScratch, ProviderOut)
			!= ERuntimeStatus::Ready && ProviderOut.ExpiryTick == 777, "provider truncated extra and absolute byte bound");
	}
	std::fill(Storage->Body.begin(), Storage->Body.end(), std::byte{0xA5}); Written = 777;
	Storage->Paths[255].IntegratedExposure = 4.0;
	Require(EncodeSpatialNavigationResults(std::span{Storage->Paths}.first(256), Storage->Body, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Body, std::byte{0xA5}), "same-route exposure cannot exceed route distance");
	Storage->Paths[255].IntegratedExposure = 1.5;
	Require(EncodeSpatialNavigationResults(Storage->Paths, Storage->Body, Written) != ERuntimeStatus::Ready
		&& EncodeSpatialQueryRayResults(Storage->Hits, Storage->Body, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Body, std::byte{0xA5}), "result count limits preflight before writing");

	FSpatialQueryCommandReply Reply;
	Reply.Result.Status = static_cast<ERuntimeStatus>(255);
	Written = 777;
	Require(EncodeSpatialQueryReply(Reply, Storage->Wire, Written) != ERuntimeStatus::Ready && Written == 777,
		"unknown runtime reply status rejected");
	Reply.Result.Status = ERuntimeStatus::Ready;
	Reply.TotalBytes = SpatialQueryMaxChunkBytes + 1; Reply.Chunk = std::span{Storage->Body}.first(SpatialQueryMaxChunkBytes + 1);
	Require(EncodeSpatialQueryReply(Reply, Storage->Wire, Written) != ERuntimeStatus::Ready, "chunk3801 rejected");
	Reply.Chunk = {}; Reply.TotalBytes = 0; Reply.Offset = 1;
	Require(EncodeSpatialQueryReply(Reply, Storage->Wire, Written) != ERuntimeStatus::Ready, "reply offset cannot exceed total");
	Reply.Offset = 0;
	Require(EncodeSpatialQueryReply(Reply, Storage->Wire, Written) == ERuntimeStatus::Ready, "valid malformed reply seed");
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{6}, std::size_t{7}, std::size_t{9}, std::size_t{10}, std::size_t{203}})
	{
		const auto Old = Storage->Wire[Offset]; Storage->Wire[Offset] = std::byte{0xFF};
		FSpatialQueryCommandReply ReplyOut; ReplyOut.Tick = 777;
		Require(DecodeSpatialQueryReply(std::span{Storage->Wire}.first(Written), ReplyOut) != ERuntimeStatus::Ready
			&& ReplyOut.Tick == 777, "reply enum magic and version corruption preserves output");
		Storage->Wire[Offset] = Old;
	}
	FSpatialQueryCommandReply ReplyOut; ReplyOut.Tick = 777;
	Require(DecodeSpatialQueryReply(std::span{Storage->Wire}.first(Written - 1), ReplyOut) != ERuntimeStatus::Ready
		&& DecodeSpatialQueryReply(std::span{Storage->Wire}.first(Written + 1), ReplyOut) != ERuntimeStatus::Ready
		&& ReplyOut.Tick == 777, "reply exact end of frame");
	Written = FullDiagnosticGolden(*Storage);
	constexpr std::size_t LastCandidate = ArtifactHeader + 16 * ArtifactRow + 127 * ArtifactCandidate;
	constexpr std::size_t LastRay = ArtifactHeader + 16 * ArtifactRow + 128 * ArtifactCandidate + 127 * ArtifactRay;
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, ArtifactKindOffset, std::size_t{191}, std::size_t{193}, std::size_t{195},
		ArtifactHeader, ArtifactHeader + 69, ArtifactHeader + 102, LastCandidate + 45, LastCandidate + 86})
	{
		const auto Old = Storage->Wire[Offset]; Storage->Wire[Offset] = std::byte{0xFF};
		FSpatialQueryArtifactView ArtifactOut; ArtifactOut.DefinitionId = 777;
		Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, ArtifactOut)
			!= ERuntimeStatus::Ready && ArtifactOut.DefinitionId == 777, "artifact header/count/row/diagnostic enum validation");
		Storage->Wire[Offset] = Old;
	}
	Put(Storage->Wire, LastRay + 134, 8, 4);
	FSpatialQueryArtifactView ArtifactOut; ArtifactOut.DefinitionId = 777;
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, ArtifactOut)
		!= ERuntimeStatus::Ready && ArtifactOut.DefinitionId == 777, "recorded ray observation index bound");
	Put(Storage->Wire, LastRay + 134, UINT32_MAX, 4);
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written - 1), *Storage->ArtifactScratch, ArtifactOut)
		!= ERuntimeStatus::Ready
		&& DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written + 1), *Storage->ArtifactScratch, ArtifactOut)
		!= ERuntimeStatus::Ready && ArtifactOut.DefinitionId == 777, "artifact requires exact end of frame");
}

void Preservation()
{
	auto Storage = std::make_unique<FStorage>();
	auto Value = Command(*Storage, ESpatialQueryCommand::Submit);
	FSpatialCommandSizes Sizes;
	Require(EncodeSpatialQueryCommand(Value, Storage->Payload, Storage->Snapshot, Sizes) == ERuntimeStatus::Ready, "preservation submit seed");
	FSpatialQueryCommandView Previous;
	Require(DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Previous) == ERuntimeStatus::Ready,
		"prior submit borrows populated scratch");
	SaveObject(*Storage->CommandScratch, Storage->ScratchBefore); SaveObject(Previous, Storage->ViewBefore);
	Real(Storage->Snapshot, Sizes.SnapshotBytes - 32, 99.0);
	Real(Storage->Snapshot, Sizes.SnapshotBytes - 8, -1.0);
	Require(DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, Previous) != ERuntimeStatus::Ready
		&& SameObject(*Storage->CommandScratch, Storage->ScratchBefore) && SameObject(Previous, Storage->ViewBefore)
		&& Previous.Query.Excluded.back() == Value.Query.Excluded.back() && Previous.Query.Overwatch->Samples.back().Weight == 8.0,
		"late invalid sample cannot alter previous Out or any scratch row through a valid prefix");

	auto Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation);
	std::size_t Written = 0;
	FSpatialLargeProviderRequest PriorProvider;
	Require(EncodeSpatialLargeProviderRequest(Request, Storage->Wire, Written) == ERuntimeStatus::Ready
		&& DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, PriorProvider)
		== ERuntimeStatus::Ready, "prior provider borrows maximum goals");
	SaveObject(*Storage->ProviderScratch, Storage->ScratchBefore); SaveObject(PriorProvider, Storage->ViewBefore);
	Real(Storage->Wire, SpatialQueryProviderHeaderBytes, 99.0);
	Put(Storage->Wire, SpatialQueryProviderHeaderBytes + 255 * 32 + 24, 0, 8);
	Require(DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, PriorProvider)
		!= ERuntimeStatus::Ready && SameObject(*Storage->ProviderScratch, Storage->ScratchBefore)
		&& SameObject(PriorProvider, Storage->ViewBefore) && PriorProvider.Destinations[0].Position.X == 0.0
		&& PriorProvider.Destinations.back().Polygon == 2, "late invalid goal preserves prior provider Out and every scratch destination");

	auto Result = Artifact(*Storage);
	FSpatialQueryArtifactView PriorArtifact;
	Written = FullDiagnosticGolden(*Storage);
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, PriorArtifact)
		== ERuntimeStatus::Ready, "prior artifact borrows maximum rows and diagnostic arrays");
	constexpr std::size_t LastCandidate = ArtifactHeader + 16 * ArtifactRow + 127 * ArtifactCandidate;
	Real(Storage->Wire, LastCandidate + 62, 6.0);
	Real(Storage->Wire, LastCandidate + 70, 3.0);
	Real(Storage->Wire, LastCandidate + 78, 1.5);
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, PriorArtifact)
		== ERuntimeStatus::Ready && PriorArtifact.Candidates.back().PathCost == 6.0
		&& PriorArtifact.Candidates.back().PathDistance == 3.0 && PriorArtifact.Candidates.back().PathExposure == 1.5,
		"prior full artifact has valid nonzero candidate route metrics");
	SaveObject(*Storage->ArtifactScratch, Storage->ScratchBefore); SaveObject(PriorArtifact, Storage->ViewBefore);
	std::copy_n(Storage->Wire.begin(), Written, Storage->Saved.begin());
	struct FInvalidMetric
	{
		std::size_t Offset;
		double Value;
	};
	for (const FInvalidMetric Invalid : {FInvalidMetric{62, -1.0}, FInvalidMetric{70, -1.0},
		FInvalidMetric{78, -0.5}, FInvalidMetric{78, 4.0}})
	{
		std::copy_n(Storage->Saved.begin(), Written, Storage->Wire.begin());
		Real(Storage->Wire, ArtifactHeader + 78, 99.0);
		Real(Storage->Wire, LastCandidate + Invalid.Offset, Invalid.Value);
		Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, PriorArtifact)
			!= ERuntimeStatus::Ready && SameObject(*Storage->ArtifactScratch, Storage->ScratchBefore)
			&& SameObject(PriorArtifact, Storage->ViewBefore) && PriorArtifact.Rows[0].PathCost == 6.0
			&& PriorArtifact.Candidates.back().PathCost == 6.0 && PriorArtifact.Candidates.back().PathDistance == 3.0
			&& PriorArtifact.Candidates.back().PathExposure == 1.5,
			"late invalid candidate route metrics preserve all scratch and prior borrowed output");
	}
	std::copy_n(Storage->Saved.begin(), Written, Storage->Wire.begin());
	Put(Storage->Wire, 127, Revision.Collision + 1, 8);
	Real(Storage->Wire, ArtifactHeader + 78, 99.0);
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, PriorArtifact)
		!= ERuntimeStatus::Ready && SameObject(*Storage->ArtifactScratch, Storage->ScratchBefore)
		&& SameObject(PriorArtifact, Storage->ViewBefore) && PriorArtifact.Exposure.Source == Revision,
		"internally valid exposure revision mismatch preserves all scratch and prior borrowed output");
	std::copy_n(Storage->Saved.begin(), Written, Storage->Wire.begin());
	Real(Storage->Wire, ArtifactHeader + 78, 99.0);
	Put(Storage->Wire, Written - 4, 8, 4);
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, PriorArtifact)
		!= ERuntimeStatus::Ready && SameObject(*Storage->ArtifactScratch, Storage->ScratchBefore)
		&& SameObject(PriorArtifact, Storage->ViewBefore) && PriorArtifact.Rows[0].PathCost == 6.0
		&& PriorArtifact.Candidates.size() == 128 && PriorArtifact.Rays.size() == 128 && PriorArtifact.OmittedRays == 37,
		"late invalid diagnostic preserves entire artifact scratch and prior borrowed output");
	Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written - 1), *Storage->ArtifactScratch, PriorArtifact)
		!= ERuntimeStatus::Ready && SameObject(*Storage->ArtifactScratch, Storage->ScratchBefore)
		&& SameObject(PriorArtifact, Storage->ViewBefore), "truncated artifact preserves prior views");
	std::fill(Storage->Wire.begin(), Storage->Wire.end(), std::byte{0xA5});
	Written = 777; Result.Value.Rows[15].PathExposure = 4.0;
	Require(EncodeSpatialQueryArtifact(Result, Storage->Wire, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "invalid late artifact preflight preserves encoder output");
	Result = Artifact(*Storage);
	Result.Exposure.Source.Navigation++;
	Require(EncodeSpatialQueryArtifact(Result, Storage->Wire, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "artifact exposure revision mismatch preserves encoder bytes and size");
	Result = Artifact(*Storage);
	Require(EncodeSpatialQueryArtifact(Result, std::span{Storage->Wire}.first(ArtifactHeader + 16 * ArtifactRow - 1), Written)
		!= ERuntimeStatus::Ready && Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "one-byte-short artifact output preserves prefix");
	FSpatialQueryDefinitionValue Definition = Storage->Definition;
	SaveObject(Definition, Storage->ViewBefore);
	auto DefinitionBytes = Storage->Definition.Bytes;
	DefinitionBytes.back() ^= std::byte{0x80};
	Require(FSpatialQueryDefinitionCodec::Decode(DefinitionBytes, Definition) != ESpatialStatus::Ready
		&& SameObject(Definition, Storage->ViewBefore), "malformed canonical definition preserves value and revision");
}

void Allocations()
{
	Require(FProbe::Calibrate(), "ordinary aligned allocation calibration");
	auto Storage = std::make_unique<FStorage>();
	auto Value = Command(*Storage, ESpatialQueryCommand::Submit);
	Value.Query.Overwatch->Definition = Storage->TypedDefinition.Definition;
	Value.Query.Definition = {};
	Value.Query.Definition.Radius = std::numeric_limits<double>::quiet_NaN();
	auto Request = Provider(*Storage, ESpatialProviderWork::QueryNavigation);
	auto Result = Artifact(*Storage);
	const std::size_t BeforeCpp = FProbe::GetCount();
	const std::size_t BeforeFallible = FAllocation::AllocationAttempts();
	{
		const Nexus::RuntimeSupport::FAllocationFailureScope Fault(0);
		for (std::size_t Index = 0; Index < 32; ++Index)
		{
			FSpatialOverwatchDefinitionValue TypedOut;
			Require(FSpatialOverwatchDefinitionCodec::Cook(Storage->TypedDefinition.Definition, TypedOut) == ESpatialStatus::Ready
				&& FSpatialOverwatchDefinitionCodec::Decode(Storage->TypedDefinition.Bytes, TypedOut) == ESpatialStatus::Ready
				&& TypedOut.Revision == Storage->TypedDefinition.Revision, "hot typed62-byte value codec without allocation");
			FSpatialCommandSizes Sizes;
			FSpatialQueryCommandView CommandOut;
			Require(EncodeSpatialQueryCommand(Value, Storage->Payload, Storage->Snapshot, Sizes) == ERuntimeStatus::Ready
				&& DecodeSpatialQueryCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
					std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->CommandScratch, CommandOut) == ERuntimeStatus::Ready,
				"hot submit codec without allocation");
			std::size_t Written = 0;
			FSpatialLargeProviderRequest ProviderOut;
			Require(EncodeSpatialLargeProviderRequest(Request, Storage->Wire, Written) == ERuntimeStatus::Ready
				&& DecodeSpatialLargeProviderRequest(std::span{Storage->Wire}.first(Written), *Storage->ProviderScratch, ProviderOut)
				== ERuntimeStatus::Ready, "hot maximum provider and exposure validation without allocation");
			FSpatialQueryArtifactView ArtifactOut;
			Require(EncodeSpatialQueryArtifact(Result, Storage->Wire, Written) == ERuntimeStatus::Ready
				&& DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, ArtifactOut)
				== ERuntimeStatus::Ready, "hot artifact codec without allocation");
			Result.Exposure.Source.Collision++;
			Written = 777;
			Require(EncodeSpatialQueryArtifact(Result, Storage->Wire, Written) != ERuntimeStatus::Ready && Written == 777,
				"hot artifact exposure mismatch preflight without allocation");
			Result.Exposure.Source.Collision--;
			Written = FullDiagnosticGolden(*Storage);
			constexpr std::size_t LastCandidate = ArtifactHeader + 16 * ArtifactRow + 127 * ArtifactCandidate;
			Real(Storage->Wire, LastCandidate + 62, -1.0);
			Require(DecodeSpatialQueryArtifact(std::span{Storage->Wire}.first(Written), *Storage->ArtifactScratch, ArtifactOut)
				!= ERuntimeStatus::Ready, "hot candidate route validation without allocation");
			Require(EncodeSpatialNavigationResults(std::span{Storage->Paths}.first(256), Storage->Body, Written) == ERuntimeStatus::Ready
				&& EncodeSpatialQueryRayResults(std::span{Storage->Hits}.first(64), Storage->Body, Written) == ERuntimeStatus::Ready,
				"hot maximum provider result codecs without allocation");
			FSpatialQueryCommandReply Reply;
			Reply.TotalBytes = SpatialQueryMaxChunkBytes;
			Reply.Chunk = std::span{Storage->Body}.first(SpatialQueryMaxChunkBytes);
			FSpatialQueryCommandReply ReplyOut;
			Require(EncodeSpatialQueryReply(Reply, Storage->Wire, Written) == ERuntimeStatus::Ready
				&& DecodeSpatialQueryReply(std::span{Storage->Wire}.first(Written), ReplyOut) == ERuntimeStatus::Ready,
				"hot maximum chunk reply codec without allocation");
		}
	}
	Require(BeforeCpp == FProbe::GetCount() && BeforeFallible == FAllocation::AllocationAttempts(),
		"zero owner-local ordinary aligned and fallible codec allocations");
}
}

int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	if (std::strcmp(Argv[1], "commands") == 0) { Commands(); }
	else if (std::strcmp(Argv[1], "replies") == 0) { Replies(); }
	else if (std::strcmp(Argv[1], "providers") == 0) { Providers(); }
	else if (std::strcmp(Argv[1], "artifacts") == 0) { Artifacts(); }
	else if (std::strcmp(Argv[1], "malformed") == 0) { Malformed(); }
	else if (std::strcmp(Argv[1], "preservation") == 0) { Preservation(); }
	else if (std::strcmp(Argv[1], "allocations") == 0) { Allocations(); }
	else { return 2; }
	return 0;
}
