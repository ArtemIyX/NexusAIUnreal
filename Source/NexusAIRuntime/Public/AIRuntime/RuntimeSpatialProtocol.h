#pragma once

#include "AIRuntime/RuntimeSpatial.h"
#include "Spatial/SpatialProjection.h"
#include "Spatial/SpatialNavLocation.h"
#include "Spatial/SpatialRay.h"
#include "Spatial/SpatialRayHit.h"

namespace Nexus::AIRuntime
{
enum class ESpatialCommand : std::uint8_t
{
	Register, RequestRevision, Retire, QueueTerrain, ReadTile, ActivateProvider,
	ProviderResult, ProviderAck, Pin, ReadChunk, Release
};
enum class ESpatialWireSchema : std::uint32_t
{
	Command = 0x4E530101, Reply = 0x4E530102, Terrain = 0x4E530103,
	ProviderRequest = 0x4E530104, ProviderResult = 0x4E530105
};
inline constexpr std::size_t SpatialMaxCommandSnapshotBytes = 256 * 1024;
inline constexpr std::size_t SpatialMaxChunkBytes = 3840;
inline constexpr std::uint16_t SpatialProtocolVersion = 1;
struct FSpatialCommandView
{
	ESpatialCommand Kind = ESpatialCommand::ReadTile;
	Spatial::FSpatialTileKey Tile;
	std::uint64_t Incarnation = 0;
	Spatial::FSpatialRevision Revision;
	FSpatialRequestProviders Providers;
	Spatial::FSpatialTerrainGrid Grid;
	std::span<const Spatial::FSpatialTerrainSample> Samples;
	std::uint64_t Provider = 0;
	bool bActivate = true;
	bool bReplace = false;
	FProviderWireKey ProviderKey;
	std::uint64_t Capability = 0;
	std::uint32_t ProviderSchema = 0;
	EProviderStatus Outcome = EProviderStatus::Ready;
	std::span<const std::byte> Result;
	ESpatialPublication Publication = ESpatialPublication::Cover;
	std::uint64_t Pin = 0;
	std::uint32_t Offset = 0;
	std::uint16_t Length = 0;
};
struct FSpatialCommandScratch
{
	std::array<Spatial::FSpatialTerrainSample, 4096> Samples{};
};
struct FSpatialCommandSizes
{
	std::size_t PayloadBytes = 0;
	std::size_t SnapshotBytes = 0;
};
struct FSpatialCommandReply
{
	ESpatialCommand Kind = ESpatialCommand::ReadTile;
	FSpatialServiceResult Result;
	std::uint64_t Tick = 0;
	FSpatialTileObservation Tile;
	FSpatialPublicationPin Pin;
	std::uint32_t TotalBytes = 0;
	std::uint32_t Offset = 0;
	std::span<const std::byte> Chunk;
};
struct FSpatialProviderRequest
{
	FProviderWireKey Key;
	std::uint64_t Capability = 0;
	std::uint32_t Schema = 0;
	std::uint64_t ExpiryTick = 0;
	Spatial::FSpatialRevision Revision;
	Spatial::FSpatialProjection Projection;
	std::span<const Spatial::FSpatialRay> Rays;
};
struct FSpatialProviderRequestScratch
{
	std::array<Spatial::FSpatialRay, SpatialMaxRaysPerDispatch> Rays{};
};
struct FSpatialProviderResultView
{
	Spatial::FSpatialNavLocation Projection;
	std::span<const Spatial::FSpatialRayHit> Hits;
};
// Decoded Samples/Rays borrow caller scratch until its next successful decode; failure preserves scratch and Out.
// Result and Chunk spans borrow the supplied input bytes, whose lifetime remains the caller's responsibility.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialCommand(const FSpatialCommandView& Command,
	std::span<std::byte> Payload, std::span<std::byte> Snapshot, FSpatialCommandSizes& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialCommand(std::span<const std::byte> Payload,
	std::span<const std::byte> Snapshot, FSpatialCommandScratch& Scratch, FSpatialCommandView& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialReply(const FSpatialCommandReply& Reply,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialReply(std::span<const std::byte> Bytes,
	FSpatialCommandReply& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialProviderRequest(const FSpatialProviderRequest& Request,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialProviderRequest(std::span<const std::byte> Bytes,
	FSpatialProviderRequestScratch& Scratch, FSpatialProviderRequest& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialProjectionResult(const Spatial::FSpatialNavLocation& Location,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialRayResults(std::span<const Spatial::FSpatialRayHit> Hits,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
}
