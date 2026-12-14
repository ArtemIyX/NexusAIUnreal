#include "AIRuntime/RuntimeSpatialProtocol.h"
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

namespace
{
using namespace Nexus::AIRuntime;
using namespace Nexus::Spatial;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
constexpr FSpatialRevision Revision{{9, 14}, 2, 3, 4};
constexpr std::uint64_t Projection = ToMask(ESpatialProviderCapability::Projection);
constexpr std::uint64_t SolidRays = ToMask(ESpatialProviderCapability::SolidRays);
constexpr std::size_t CommandBytes = 145;
constexpr std::size_t ReplyBytes = 230;
constexpr std::size_t ProviderBytes = 89;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Spatial protocol failure: %s\n", Message);
		std::exit(1);
	}
}

struct FStorage
{
	Nexus::RuntimeSupport::FBuffer<std::byte> Payload;
	Nexus::RuntimeSupport::FBuffer<std::byte> Snapshot;
	Nexus::RuntimeSupport::FBuffer<std::byte> Wire;
	Nexus::RuntimeSupport::FBuffer<std::byte> SavedWire;
	Nexus::RuntimeSupport::FBuffer<FSpatialTerrainSample> Samples;
	Nexus::RuntimeSupport::TUnique<FSpatialCommandScratch> Scratch;
	FSpatialProviderRequestScratch ProviderScratch;
	std::array<FSpatialRay, SpatialMaxRaysPerDispatch + 1> Rays{};
	std::array<FSpatialRayHit, SpatialMaxRaysPerDispatch + 1> Hits{};

	FStorage()
	{
		Require(Payload.TryResize(8192) && Wire.TryResize(8192) && SavedWire.TryResize(8192)
			&& Snapshot.TryResize(SpatialMaxCommandSnapshotBytes + 1) && Samples.TryResize(4097), "cold test buffers");
		Scratch = Nexus::RuntimeSupport::TryMakeUnique<FSpatialCommandScratch>();
		Require(static_cast<bool>(Scratch), "cold scratch");
		for (std::size_t Index = 0; Index < Samples.size(); ++Index)
		{
			Samples[Index] = {static_cast<double>(Index % 97) * 0.125, true};
		}
		for (std::size_t Index = 0; Index < Rays.size(); ++Index)
		{
			Rays[Index] = {{-0.0, static_cast<double>(Index), 1.0}, {2.0, static_cast<double>(Index) + 1.0, 3.0}};
			Hits[Index] = {{1.0, 2.0, -0.0}, {0.0, 0.0, 1.0}, 4.0, 17, 18, true};
		}
	}
};

void Put(std::span<std::byte> Bytes, std::size_t Offset, std::uint64_t Value, std::size_t Width)
{
	for (std::size_t Index = 0; Index < Width; ++Index)
	{
		Bytes[Offset + Index] = static_cast<std::byte>(Value >> (8 * Index));
	}
}

bool Filled(std::span<const std::byte> Bytes, std::byte Value)
{
	return std::ranges::all_of(Bytes, [Value](std::byte Item) { return Item == Value; });
}

FSpatialCommandView Command(ESpatialCommand Kind)
{
	FSpatialCommandView Value;
	Value.Kind = Kind;
	Value.Tile = Revision.Key;
	Value.Incarnation = Kind == ESpatialCommand::Register ? 0 : 7;
	Value.Revision = Revision;
	Value.Providers = {11, 12};
	if (Kind == ESpatialCommand::ActivateProvider)
	{
		Value.Provider = 11;
		Value.bActivate = false;
		Value.bReplace = true;
	}
	if (Kind == ESpatialCommand::ProviderResult || Kind == ESpatialCommand::ProviderAck)
	{
		Value.ProviderKey = {11, 13, 17};
		Value.Capability = Projection;
		Value.ProviderSchema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderResult);
		Value.Outcome = EProviderStatus::Ready;
	}
	if (Kind == ESpatialCommand::ReadChunk || Kind == ESpatialCommand::Release)
	{
		Value.Pin = 19;
		Value.Offset = 23;
		Value.Length = Kind == ESpatialCommand::ReadChunk ? SpatialMaxChunkBytes : 0;
	}
	return Value;
}

FSpatialCommandSizes Encode(FStorage& Storage, const FSpatialCommandView& Value)
{
	FSpatialCommandSizes Sizes;
	Require(EncodeSpatialCommand(Value, Storage.Payload, Storage.Snapshot, Sizes) == ERuntimeStatus::Ready,
		"encode valid command");
	return Sizes;
}

FSpatialProviderRequest Request(std::span<const FSpatialRay> Rays = {})
{
	FSpatialProviderRequest Value;
	Value.Key = {11, 13, 17};
	Value.Capability = Rays.empty() ? Projection : SolidRays;
	Value.Schema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest);
	Value.ExpiryTick = 100;
	Value.Revision = Revision;
	Value.Projection = {{1.0, -0.0, 2.0}, 3.0};
	Value.Rays = Rays;
	return Value;
}

void Commands()
{
	auto Storage = std::make_unique<FStorage>();
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(ESpatialCommand::Release); ++Kind)
	{
		FSpatialCommandView Value = Command(static_cast<ESpatialCommand>(Kind));
		if (Value.Kind == ESpatialCommand::QueueTerrain)
		{
			Value.Grid = {0.0, 0.0, 4.0, 4.0, 3, 1};
			Value.Samples = std::span{Storage->Samples}.first(3);
		}
		std::size_t ResultBytes = 0;
		if (Value.Kind == ESpatialCommand::ProviderResult)
		{
			Require(EncodeSpatialProjectionResult({{1.0, 2.0, 3.0}, 99}, Storage->Wire, ResultBytes)
				== ERuntimeStatus::Ready, "encode nested projection result");
			Value.Result = std::span{Storage->Wire}.first(ResultBytes);
		}
		const auto Sizes = Encode(*Storage, Value);
		FSpatialCommandView Decoded;
		Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
			std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->Scratch, Decoded) == ERuntimeStatus::Ready,
			"decode every command kind");
		Require(Decoded.Kind == Value.Kind && Decoded.Tile == Value.Tile && Decoded.Incarnation == Value.Incarnation
			&& Decoded.Revision == Value.Revision, "command identity/revision roundtrip");
		if (Value.Kind == ESpatialCommand::Register || Value.Kind == ESpatialCommand::RequestRevision)
		{
			Require(Decoded.Providers == Value.Providers, "provider selection roundtrip");
		}
		if (Value.Kind == ESpatialCommand::ProviderResult || Value.Kind == ESpatialCommand::ProviderAck)
		{
			Require(Decoded.ProviderKey == Value.ProviderKey && Decoded.Capability == Projection
				&& Decoded.ProviderSchema == Value.ProviderSchema && std::ranges::equal(Decoded.Result, Value.Result),
				"provider correlation and nested result bytes roundtrip");
		}
		if (Value.Kind == ESpatialCommand::ActivateProvider)
		{
			Require(Decoded.Provider == 11 && !Decoded.bActivate && Decoded.bReplace, "activation replacement roundtrip");
		}
		if (Value.Kind == ESpatialCommand::ReadChunk || Value.Kind == ESpatialCommand::Release)
		{
			Require(Decoded.Pin == Value.Pin && Decoded.Offset == Value.Offset && Decoded.Length == Value.Length,
				"pin/chunk controls roundtrip");
		}
	}
	for (ESpatialCommand Kind : {ESpatialCommand::Register, ESpatialCommand::RequestRevision})
	{
		for (FSpatialRequestProviders Providers : {FSpatialRequestProviders{},
			FSpatialRequestProviders{0, 12}, FSpatialRequestProviders{11, 0}})
		{
			auto Value = Command(Kind);
			Value.Providers = Providers;
			const auto Sizes = Encode(*Storage, Value);
			FSpatialCommandView Decoded;
			Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
				std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->Scratch, Decoded)
				== ERuntimeStatus::Ready && Decoded.Kind == Kind && Decoded.Tile == Value.Tile
				&& Decoded.Incarnation == Value.Incarnation && Decoded.Revision == Value.Revision
				&& Decoded.Providers == Providers, "absent backend selections roundtrip without changing request identity");
		}
	}
	FSpatialCommandView Minimal;
	Minimal.Tile = {1, 2};
	Minimal.Incarnation = 3;
	const auto Sizes = Encode(*Storage, Minimal);
	std::array<std::byte, CommandBytes> Golden{};
	Golden[0] = std::byte{1}; Golden[2] = std::byte{4}; Golden[3] = std::byte{1};
	Golden[11] = std::byte{2}; Golden[19] = std::byte{3}; Golden[91] = std::byte{1};
	Require(Sizes.PayloadBytes == Golden.size() && Sizes.SnapshotBytes == 0
		&& std::ranges::equal(std::span{Storage->Payload}.first(Sizes.PayloadBytes), Golden),
		"independent fixed little-endian ReadTile golden");
}

void Terrain()
{
	auto Storage = std::make_unique<FStorage>();
	auto Value = Command(ESpatialCommand::QueueTerrain);
	Value.Grid = {-0.0, 0.0, 4.0, 32.0, 64, 64};
	Storage->Samples[0].Height = -0.0;
	Value.Samples = std::span{Storage->Samples}.first(4096);
	const auto Sizes = Encode(*Storage, Value);
	Require(Sizes.PayloadBytes == CommandBytes && Sizes.SnapshotBytes == 36904 && Sizes.SnapshotBytes > 4096,
		"maximum terrain uses bounded owned snapshot beyond inline payload");
	FSpatialCommandView Decoded;
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->Scratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.Samples.size() == 4096 && Decoded.Samples.data() == Storage->Scratch->Samples.data()
		&& std::signbit(Decoded.Grid.OriginX) && std::signbit(Decoded.Samples[0].Height)
		&& Decoded.Samples.back().Height == Value.Samples.back().Height, "terrain scratch ownership and raw signed-zero parity");
	Value.Grid.Width = 1;
	Value.Grid.Height = 1;
	Value.Samples = std::span{Storage->Samples}.first(1);
	const auto One = Encode(*Storage, Value);
	Require(One.SnapshotBytes == 49, "smallest terrain body");
	Value.Grid = {0.0, 0.0, 4.0, 32.0, 64, 65};
	Value.Samples = Storage->Samples;
	FSpatialCommandSizes Sentinel{123, 456};
	Require(EncodeSpatialCommand(Value, Storage->Payload, Storage->Snapshot, Sentinel) != ERuntimeStatus::Ready
		&& Sentinel.PayloadBytes == 123 && Sentinel.SnapshotBytes == 456, "oversized terrain rejected transactionally");
}

void Replies()
{
	auto Storage = std::make_unique<FStorage>();
	std::fill(Storage->Snapshot.begin(), Storage->Snapshot.begin() + SpatialMaxChunkBytes + 1, std::byte{0x5A});
	FSpatialCommandReply Value;
	Value.Kind = ESpatialCommand::ReadChunk;
	Value.Tick = 17;
	Value.Tile.Key = Revision.Key;
	Value.Tile.Incarnation = 7;
	Value.Tile.Requested = Revision;
	Value.Tile.TerrainRevision = Revision;
	Value.Tile.TerrainStatus = ESpatialStatus::Ready;
	Value.Tile.bCoverQueued = true;
	Value.Tile.Tick = 17;
	Value.Pin = {{21, 22, 23}, 24};
	Value.TotalBytes = SpatialMaxChunkBytes + 100;
	Value.Offset = 100;
	Value.Chunk = std::span{Storage->Snapshot}.first(SpatialMaxChunkBytes);
	std::size_t Written = 0;
	Require(EncodeSpatialReply(Value, Storage->Wire, Written) == ERuntimeStatus::Ready && Written == ReplyBytes + SpatialMaxChunkBytes
		&& Written <= 4096, "maximum chunk fits reserved inline reply");
	FSpatialCommandReply Decoded;
	Require(DecodeSpatialReply(std::span{Storage->Wire}.first(Written), Decoded) == ERuntimeStatus::Ready
		&& Decoded.Pin == Value.Pin && Decoded.Tile.Requested == Revision && Decoded.Tile.bCoverQueued
		&& Decoded.Offset == 100 && Decoded.TotalBytes == Value.TotalBytes
		&& std::ranges::equal(Decoded.Chunk, Value.Chunk), "reply identity, observation and chunk parity");
	Value.Chunk = std::span{Storage->Snapshot}.first(SpatialMaxChunkBytes + 1);
	Require(EncodeSpatialReply(Value, Storage->Wire, Written) != ERuntimeStatus::Ready, "excess chunk rejected");
	FSpatialCommandReply Minimal;
	Require(EncodeSpatialReply(Minimal, Storage->Wire, Written) == ERuntimeStatus::Ready && Written == ReplyBytes,
		"empty reply is fixed header");
	std::array<std::byte, ReplyBytes> Golden{};
	Golden[0] = std::byte{1}; Golden[2] = std::byte{4}; Golden[4] = std::byte{1};
	Golden[174] = std::byte{3}; Golden[175] = std::byte{3};
	Require(std::ranges::equal(std::span{Storage->Wire}.first(Written), Golden), "independent empty reply golden");
}

void Providers()
{
	auto Storage = std::make_unique<FStorage>();
	std::size_t Written = 0;
	Require(EncodeSpatialProjectionResult({{1.0, -0.0, 2.0}, 0x0102}, Storage->Wire, Written) == ERuntimeStatus::Ready
		&& Written == 32, "projection result size");
	std::array<std::byte, 32> Golden{};
	Golden[6] = std::byte{0xF0}; Golden[7] = std::byte{0x3F}; Golden[15] = std::byte{0x80};
	Golden[23] = std::byte{0x40}; Golden[24] = std::byte{2}; Golden[25] = std::byte{1};
	Require(std::ranges::equal(std::span{Storage->Wire}.first(Written), Golden), "projection raw IEEE and polygon golden");
	auto Value = Request();
	Require(EncodeSpatialProviderRequest(Value, Storage->Wire, Written) == ERuntimeStatus::Ready && Written == ProviderBytes + 32,
		"projection request width");
	FSpatialProviderRequest Decoded;
	Require(DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, Decoded)
		== ERuntimeStatus::Ready && Decoded.Key == Value.Key && Decoded.Revision == Revision
		&& Decoded.Capability == Projection && std::signbit(Decoded.Projection.Position.Y)
		&& Decoded.Projection.MaxDistance == 3.0, "projection request roundtrip");
	Value = Request(std::span{Storage->Rays}.first(SpatialMaxRaysPerDispatch));
	Require(EncodeSpatialProviderRequest(Value, Storage->Wire, Written) == ERuntimeStatus::Ready
		&& Written == ProviderBytes + 48 * SpatialMaxRaysPerDispatch
		&& DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, Decoded)
		== ERuntimeStatus::Ready && Decoded.Rays.size() == SpatialMaxRaysPerDispatch
		&& Decoded.Rays.back().End == Value.Rays.back().End && std::signbit(Decoded.Rays[0].Start.X),
		"maximum 32-ray request roundtrip");
	Value.Rays = Storage->Rays;
	Require(EncodeSpatialProviderRequest(Value, Storage->Wire, Written) != ERuntimeStatus::Ready, "33 rays rejected");
	Require(EncodeSpatialRayResults(std::span{Storage->Hits}.first(SpatialMaxRaysPerDispatch), Storage->Wire, Written)
		== ERuntimeStatus::Ready && Written == 2 + 73 * SpatialMaxRaysPerDispatch, "maximum result-hit width");
	Require(Storage->Wire[0] == std::byte{32} && Storage->Wire[1] == std::byte{0} && Storage->Wire[74] == std::byte{1},
		"ray count and blocking flag wire anchors");
	Require(EncodeSpatialRayResults(Storage->Hits, Storage->Wire, Written) != ERuntimeStatus::Ready, "33 hits rejected");
	FSpatialServiceFrame Frame{0x0102, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
	Require(EncodeSpatialFrame(Frame, Storage->Wire, Written) == ERuntimeStatus::Ready && Written == SpatialFrameBytes,
		"frame width");
	std::array<std::byte, 52> FrameGolden{};
	FrameGolden[0] = std::byte{2}; FrameGolden[1] = std::byte{1};
	for (unsigned Index = 0; Index < 11; ++Index)
	{
		FrameGolden[8 + Index * 4] = static_cast<std::byte>(Index + 1);
	}
	Require(std::ranges::equal(std::span{Storage->Wire}.first(Written), FrameGolden), "frame canonical counter golden");
}

void Malformed()
{
	auto Storage = std::make_unique<FStorage>();
	auto Value = Command(ESpatialCommand::ReadTile);
	const auto Sizes = Encode(*Storage, Value);
	FSpatialCommandView Output = Command(ESpatialCommand::Retire);
	const auto Reject = [&] {
		Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes), {}, *Storage->Scratch, Output)
			!= ERuntimeStatus::Ready && Output.Kind == ESpatialCommand::Retire, "malformed command preserves sentinel");
	};
	for (std::size_t Offset : {std::size_t{0}, std::size_t{2}, std::size_t{91}, std::size_t{92},
		std::size_t{129}, std::size_t{130}})
	{
		const std::byte Old = Storage->Payload[Offset];
		Storage->Payload[Offset] = std::byte{0xFF};
		Reject();
		Storage->Payload[Offset] = Old;
	}
	for (std::size_t Length : {std::size_t{0}, std::size_t{1}, CommandBytes - 1, CommandBytes + 1})
	{
		Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Length), {}, *Storage->Scratch, Output)
			!= ERuntimeStatus::Ready && Output.Kind == ESpatialCommand::Retire, "truncated or extra command rejected");
	}
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(1), *Storage->Scratch, Output) != ERuntimeStatus::Ready, "unexpected snapshot rejected");
	Value = Command(ESpatialCommand::QueueTerrain);
	Value.Grid = {0.0, 0.0, 4.0, 32.0, 64, 64};
	Value.Samples = std::span{Storage->Samples}.first(4096);
	const auto TerrainSizes = Encode(*Storage, Value);
	Put(Storage->Snapshot, 36, 4097, 4);
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(TerrainSizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(TerrainSizes.SnapshotBytes), *Storage->Scratch, Output)
		!= ERuntimeStatus::Ready && Output.Kind == ESpatialCommand::Retire, "encoded terrain count bounded before scratch access");
	Value = Command(ESpatialCommand::ProviderResult);
	const std::array<std::byte, 2> Inner{std::byte{1}, std::byte{2}};
	Value.Result = Inner;
	const auto ResultSizes = Encode(*Storage, Value);
	Put(Storage->Payload, CommandBytes, 65535, 2);
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(ResultSizes.PayloadBytes), {}, *Storage->Scratch, Output)
		!= ERuntimeStatus::Ready && Output.Kind == ESpatialCommand::Retire, "nested provider result length cannot exceed owned bytes");
	Value = Command(ESpatialCommand::Register);
	Value.Revision.Key.Tile++;
	FSpatialCommandSizes Sentinel{123, 456};
	Require(EncodeSpatialCommand(Value, Storage->Payload, Storage->Snapshot, Sentinel) != ERuntimeStatus::Ready,
		"mismatched revision key rejected");
	Value = Command(ESpatialCommand::ProviderAck);
	Value.ProviderSchema = 0;
	Require(EncodeSpatialCommand(Value, Storage->Payload, Storage->Snapshot, Sentinel) != ERuntimeStatus::Ready,
		"zero provider schema rejected");
	Value = Command(ESpatialCommand::ReadChunk);
	Value.Length = SpatialMaxChunkBytes + 1;
	Require(EncodeSpatialCommand(Value, Storage->Payload, Storage->Snapshot, Sentinel) != ERuntimeStatus::Ready,
		"excess read bound rejected");
	std::size_t Written = 0;
	FSpatialCommandReply Reply;
	Require(EncodeSpatialReply(Reply, Storage->Wire, Written) == ERuntimeStatus::Ready, "prepare malformed reply");
	for (std::size_t Offset : {std::size_t{0}, std::size_t{2}, std::size_t{3}, std::size_t{4},
		std::size_t{5}, std::size_t{174}, std::size_t{175}, std::size_t{176}, std::size_t{187}})
	{
		const std::byte Old = Storage->Wire[Offset];
		Storage->Wire[Offset] = std::byte{0xFF};
		FSpatialCommandReply Output;
		Output.Tick = 777;
		Require(DecodeSpatialReply(std::span{Storage->Wire}.first(Written), Output) != ERuntimeStatus::Ready
			&& Output.Tick == 777, "malformed late reply field preserves output");
		Storage->Wire[Offset] = Old;
	}
	auto Provider = Request(std::span{Storage->Rays}.first(SpatialMaxRaysPerDispatch));
	Require(EncodeSpatialProviderRequest(Provider, Storage->Wire, Written) == ERuntimeStatus::Ready, "prepare provider corruption");
	for (std::size_t Offset : {std::size_t{0}, std::size_t{26}, std::size_t{34}, std::size_t{86}, std::size_t{87}})
	{
		const std::byte Old = Storage->Wire[Offset];
		Storage->Wire[Offset] = std::byte{0xFF};
		FSpatialProviderRequest Output;
		Output.ExpiryTick = 777;
		Require(DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, Output)
			!= ERuntimeStatus::Ready && Output.ExpiryTick == 777, "provider version/schema/mode/count bounds");
		Storage->Wire[Offset] = Old;
	}
	for (std::size_t Offset : {std::size_t{18}, std::size_t{38}, std::size_t{70}})
	{
		const std::byte Old = Storage->Wire[Offset];
		Storage->Wire[Offset] = std::byte{0};
		FSpatialProviderRequest Output;
		Output.ExpiryTick = 777;
		Require(DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, Output)
			!= ERuntimeStatus::Ready && Output.ExpiryTick == 777, "zero sequence expiry or revision rejected transactionally");
		Storage->Wire[Offset] = Old;
	}
}

void Preservation()
{
	auto Storage = std::make_unique<FStorage>();
	auto Value = Command(ESpatialCommand::QueueTerrain);
	Value.Grid = {0.0, 0.0, 4.0, 32.0, 64, 64};
	Value.Samples = std::span{Storage->Samples}.first(4096);
	const auto Sizes = Encode(*Storage, Value);
	FSpatialCommandView Previous;
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->Scratch, Previous) == ERuntimeStatus::Ready,
		"previous decoded terrain borrows scratch");
	Put(Storage->Snapshot, 40, std::bit_cast<std::uint64_t>(99.0), 8);
	Storage->Snapshot[Sizes.SnapshotBytes - 1] = std::byte{2};
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
		std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->Scratch, Previous) != ERuntimeStatus::Ready
		&& Previous.Samples.size() == 4096 && Previous.Samples[0].Height == Storage->Samples[0].Height
		&& Previous.Samples.back().Height == Storage->Samples[4095].Height,
		"late invalid terrain flag cannot mutate prior scratch-backed output through a valid prefix");
	{
		constexpr std::size_t InlineLimit = 4096;
		constexpr std::size_t ResultPrefix = CommandBytes + sizeof(std::uint16_t);
		constexpr std::size_t MaxBody = InlineLimit - ResultPrefix;
		Nexus::RuntimeSupport::FBuffer<std::byte> ResultBody;
		Nexus::RuntimeSupport::FBuffer<std::byte> OversizedWire;
		Require(ResultBody.TryResize(65535) && OversizedWire.TryResize(ResultPrefix + ResultBody.size()),
			"cold owned buffers for inline-limit regression");
		std::fill(ResultBody.begin(), ResultBody.end(), std::byte{0x5C});
		auto ResultCommand = Command(ESpatialCommand::ProviderResult);
		ResultCommand.Result = std::span{ResultBody}.first(MaxBody);
		const auto ExactSizes = Encode(*Storage, ResultCommand);
		FSpatialCommandView Exact;
		Require(ExactSizes.PayloadBytes == InlineLimit && ExactSizes.SnapshotBytes == 0
			&& DecodeSpatialCommand(std::span{Storage->Payload}.first(InlineLimit), {}, *Storage->Scratch, Exact)
			== ERuntimeStatus::Ready && Exact.Result.size() == MaxBody, "exact 4096-byte provider result accepted");
		FSpatialCommandSizes Canonical;
		Require(EncodeSpatialCommand(Exact, Storage->SavedWire, Storage->Wire, Canonical) == ERuntimeStatus::Ready
			&& Canonical.PayloadBytes == InlineLimit && Canonical.SnapshotBytes == 0
			&& std::ranges::equal(std::span{Storage->SavedWire}.first(InlineLimit),
				std::span{Storage->Payload}.first(InlineLimit)), "maximum provider result reencodes identical canonical bytes");
		std::copy_n(Storage->SavedWire.begin(), CommandBytes, OversizedWire.begin());
		std::fill(OversizedWire.begin() + ResultPrefix, OversizedWire.end(), std::byte{0x5C});
		const auto TerrainIntact = [&] {
			return Previous.Kind == ESpatialCommand::QueueTerrain && Previous.Tile == Value.Tile
				&& Previous.Incarnation == Value.Incarnation && Previous.Revision == Value.Revision
				&& Previous.Grid.Width == 64 && Previous.Grid.Height == 64
				&& Previous.Samples.data() == Storage->Scratch->Samples.data()
				&& std::ranges::equal(Previous.Samples, Value.Samples,
					[](const FSpatialTerrainSample& A, const FSpatialTerrainSample& B) {
						return std::bit_cast<std::uint64_t>(A.Height) == std::bit_cast<std::uint64_t>(B.Height)
							&& A.bHasHeight == B.bHasHeight;
					});
		};
		for (std::size_t BodyBytes : {MaxBody + 1, std::size_t{65535}})
		{
			Put(OversizedWire, CommandBytes, BodyBytes, sizeof(std::uint16_t));
			Require(DecodeSpatialCommand(std::span{OversizedWire}.first(ResultPrefix + BodyBytes), {},
				*Storage->Scratch, Previous) != ERuntimeStatus::Ready && TerrainIntact(),
				"fully owned oversized provider result preserves prior terrain output and every scratch sample");
			std::fill(Storage->Payload.begin(), Storage->Payload.end(), std::byte{0xA5});
			std::fill(Storage->Snapshot.begin(), Storage->Snapshot.end(), std::byte{0xA5});
			ResultCommand.Result = std::span{ResultBody}.first(BodyBytes);
			FSpatialCommandSizes Rejected{123, 456};
			Require(EncodeSpatialCommand(ResultCommand, Storage->Payload, Storage->Snapshot, Rejected)
				!= ERuntimeStatus::Ready && Rejected.PayloadBytes == 123 && Rejected.SnapshotBytes == 456
				&& Filled(Storage->Payload, std::byte{0xA5}) && Filled(Storage->Snapshot, std::byte{0xA5})
				&& TerrainIntact(), "oversized encoder rejects before buffer writes or size publication");
		}
	}
	auto Provider = Request(std::span{Storage->Rays}.first(SpatialMaxRaysPerDispatch));
	std::size_t Written = 0;
	Require(EncodeSpatialProviderRequest(Provider, Storage->Wire, Written) == ERuntimeStatus::Ready, "provider preservation input");
	FSpatialProviderRequest PriorRequest;
	Require(DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, PriorRequest)
		== ERuntimeStatus::Ready, "previous provider rays");
	Put(Storage->Wire, ProviderBytes, std::bit_cast<std::uint64_t>(99.0), 8);
	Put(Storage->Wire, Written - 8, std::bit_cast<std::uint64_t>(std::numeric_limits<double>::infinity()), 8);
	Require(DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, PriorRequest)
		!= ERuntimeStatus::Ready && std::signbit(PriorRequest.Rays[0].Start.X)
		&& PriorRequest.Rays.back().End == Provider.Rays.back().End, "late invalid ray preserves prior scratch-backed output");
	std::fill(Storage->Payload.begin(), Storage->Payload.end(), std::byte{0xA5});
	std::fill(Storage->Snapshot.begin(), Storage->Snapshot.end(), std::byte{0xA5});
	FSpatialCommandSizes Sentinel{123, 456};
	Require(EncodeSpatialCommand(Value, std::span{Storage->Payload}.first(CommandBytes - 1), Storage->Snapshot, Sentinel)
		== ERuntimeStatus::CapacityExceeded && Filled(Storage->Payload, std::byte{0xA5})
		&& Filled(Storage->Snapshot, std::byte{0xA5}) && Sentinel.PayloadBytes == 123 && Sentinel.SnapshotBytes == 456,
		"short command buffer leaves both buffers and sizes untouched");
	Require(EncodeSpatialCommand(Value, Storage->Payload, std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes - 1), Sentinel)
		== ERuntimeStatus::CapacityExceeded && Filled(Storage->Payload, std::byte{0xA5})
		&& Filled(Storage->Snapshot, std::byte{0xA5}), "short terrain snapshot does not write valid inline prefix");
	Storage->Samples[4095].Height = std::numeric_limits<double>::infinity();
	Require(EncodeSpatialCommand(Value, Storage->Payload, Storage->Snapshot, Sentinel) != ERuntimeStatus::Ready
		&& Filled(Storage->Payload, std::byte{0xA5}) && Filled(Storage->Snapshot, std::byte{0xA5}),
		"late invalid source sample rejected before any encode writes");
	std::fill(Storage->Wire.begin(), Storage->Wire.end(), std::byte{0xA5});
	Written = 777;
	Require(EncodeSpatialProjectionResult({{1.0, 2.0, 3.0}, 0}, Storage->Wire, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "invalid polygon preserves result buffer");
	Storage->Hits[SpatialMaxRaysPerDispatch - 1].Normal.Z = std::numeric_limits<double>::quiet_NaN();
	Require(EncodeSpatialRayResults(std::span{Storage->Hits}.first(SpatialMaxRaysPerDispatch), Storage->Wire, Written)
		!= ERuntimeStatus::Ready && Written == 777 && Filled(Storage->Wire, std::byte{0xA5}),
		"late invalid hit rejects before writing any valid prefix");
	Provider = Request(std::span{Storage->Rays}.first(SpatialMaxRaysPerDispatch));
	Storage->Rays[SpatialMaxRaysPerDispatch - 1].End.X = std::numeric_limits<double>::infinity();
	Require(EncodeSpatialProviderRequest(Provider, Storage->Wire, Written) != ERuntimeStatus::Ready
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "late nonfinite provider ray preserves output");
	FSpatialCommandReply Reply;
	Require(EncodeSpatialReply(Reply, std::span{Storage->Wire}.first(ReplyBytes - 1), Written) == ERuntimeStatus::CapacityExceeded
		&& Written == 777 && Filled(Storage->Wire, std::byte{0xA5}), "short reply preserves output");
	Reply.TotalBytes = 4;
	Reply.Chunk = std::span{Storage->Snapshot}.first(4);
	Require(EncodeSpatialReply(Reply, Storage->Wire, Written) == ERuntimeStatus::Ready, "prepare borrowed reply");
	std::copy_n(Storage->Wire.begin(), Written, Storage->SavedWire.begin());
	FSpatialCommandReply PriorReply;
	Require(DecodeSpatialReply(std::span{Storage->SavedWire}.first(Written), PriorReply) == ERuntimeStatus::Ready,
		"previous reply borrows preserved source bytes");
	const std::byte* ReplyData = PriorReply.Chunk.data();
	Storage->Wire[187] = std::byte{2};
	Storage->Wire[ReplyBytes] = std::byte{0x77};
	Require(DecodeSpatialReply(std::span{Storage->Wire}.first(Written), PriorReply) != ERuntimeStatus::Ready
		&& PriorReply.Chunk.data() == ReplyData && PriorReply.Chunk.size() == 4 && PriorReply.Chunk[0] == std::byte{0xA5},
		"failed reply decode preserves prior borrowed payload");
	FSpatialCommandView Result = Command(ESpatialCommand::ProviderResult);
	Result.Result = Reply.Chunk;
	const auto ResultSizes = Encode(*Storage, Result);
	std::copy_n(Storage->Payload.begin(), ResultSizes.PayloadBytes, Storage->SavedWire.begin());
	FSpatialCommandView PriorResult;
	Require(DecodeSpatialCommand(std::span{Storage->SavedWire}.first(ResultSizes.PayloadBytes), {}, *Storage->Scratch,
		PriorResult) == ERuntimeStatus::Ready, "previous provider result borrows prior wire");
	const std::byte* ResultData = PriorResult.Result.data();
	Put(Storage->Payload, CommandBytes, 65535, 2);
	Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(ResultSizes.PayloadBytes), {}, *Storage->Scratch,
		PriorResult) != ERuntimeStatus::Ready && PriorResult.Result.data() == ResultData && PriorResult.Result.size() == 4,
		"failed nested result decode preserves prior borrowed output");
}

void Allocations()
{
	Require(FProbe::Calibrate(), "ordinary aligned probe calibration");
	auto Storage = std::make_unique<FStorage>();
	auto Value = Command(ESpatialCommand::QueueTerrain);
	Value.Grid = {0.0, 0.0, 4.0, 32.0, 64, 64};
	Value.Samples = std::span{Storage->Samples}.first(4096);
	auto Provider = Request(std::span{Storage->Rays}.first(SpatialMaxRaysPerDispatch));
	const std::size_t Ordinary = FProbe::GetCount();
	const std::size_t Fallible = FAllocation::AllocationAttempts();
	{
		const Nexus::RuntimeSupport::FAllocationFailureScope Failure(0);
		for (std::size_t Index = 0; Index < 64; ++Index)
		{
			const auto Sizes = Encode(*Storage, Value);
			FSpatialCommandView Decoded;
			Require(DecodeSpatialCommand(std::span{Storage->Payload}.first(Sizes.PayloadBytes),
				std::span{Storage->Snapshot}.first(Sizes.SnapshotBytes), *Storage->Scratch, Decoded) == ERuntimeStatus::Ready,
				"hot terrain codec");
			std::size_t Written = 0;
			FSpatialProviderRequest RequestOutput;
			Require(EncodeSpatialProviderRequest(Provider, Storage->Wire, Written) == ERuntimeStatus::Ready
				&& DecodeSpatialProviderRequest(std::span{Storage->Wire}.first(Written), Storage->ProviderScratch, RequestOutput)
				== ERuntimeStatus::Ready, "hot provider codec");
			FSpatialCommandReply Reply;
			FSpatialCommandReply ReplyOutput;
			Require(EncodeSpatialReply(Reply, Storage->Wire, Written) == ERuntimeStatus::Ready
				&& DecodeSpatialReply(std::span{Storage->Wire}.first(Written), ReplyOutput) == ERuntimeStatus::Ready,
				"hot reply codec");
		}
	}
	Require(Ordinary == FProbe::GetCount() && Fallible == FAllocation::AllocationAttempts(),
		"all codecs zero ordinary aligned and fallible allocations after test buffers prepared");
}
}

int main(int Count, char** Arguments)
{
	if (Count != 2) { return 2; }
	if (std::strcmp(Arguments[1], "commands") == 0) { Commands(); }
	else if (std::strcmp(Arguments[1], "terrain") == 0) { Terrain(); }
	else if (std::strcmp(Arguments[1], "replies") == 0) { Replies(); }
	else if (std::strcmp(Arguments[1], "providers") == 0) { Providers(); }
	else if (std::strcmp(Arguments[1], "malformed") == 0) { Malformed(); }
	else if (std::strcmp(Arguments[1], "preservation") == 0) { Preservation(); }
	else if (std::strcmp(Arguments[1], "allocations") == 0) { Allocations(); }
	else { return 2; }
	return 0;
}
