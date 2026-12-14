#pragma once

#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "Spatial/SpatialPathResult.h"

namespace Nexus::AIRuntime
{
enum class ESpatialQueryWireSchema : std::uint32_t
{
	Command = 0x4E530201, Reply = 0x4E530202, Input = 0x4E530203,
	ProviderRequest = 0x4E530204, ProviderResult = 0x4E530205, Artifact = 0x4E530206
};
enum class ESpatialQueryCommand : std::uint8_t
{
	Submit, Read, Cancel, Release, PinResult, ReadChunk, ReleasePin, ProviderResult, ProviderAck
};
enum class ESpatialProviderWork : std::uint8_t
{
	CoverProjection, CoverRays, QueryOriginProjection, QueryCandidateProjection, QueryNavigation, QueryRays
};
inline constexpr std::size_t SpatialQueryCommandHeaderBytes = 108;
inline constexpr std::size_t SpatialQueryReplyHeaderBytes = 286;
inline constexpr std::size_t SpatialQueryProviderHeaderBytes = 469;
inline constexpr std::size_t SpatialQueryMaxChunkBytes = 3800;
struct FSpatialQueryCommandView
{
	ESpatialQueryCommand Kind = ESpatialQueryCommand::Read;
	FSpatialRuntimeQueryRequest Query;
	std::uint64_t Incarnation = 0;
	std::uint64_t Pin = 0;
	std::uint32_t Offset = 0;
	std::uint16_t Length = 0;
	FProviderWireKey ProviderKey;
	std::uint64_t Capability = 0;
	std::uint32_t ProviderSchema = 0;
	Spatial::FSpatialRevision Revision;
	EProviderStatus Outcome = EProviderStatus::Ready;
	std::span<const std::byte> Result;
};
struct FSpatialQueryCommandScratch
{
	std::array<Spatial::FSpatialCoverKey, Spatial::FSpatialQueryLimits::MaxExcluded> Excluded{};
	std::array<Spatial::FSpatialObservationSample, Spatial::FSpatialOverwatchDefinition::MaxSamples> Samples{};
};
struct FSpatialQueryCommandReply
{
	ESpatialQueryCommand Kind = ESpatialQueryCommand::Read;
	FSpatialServiceResult Result;
	std::uint64_t Tick = 0;
	FSpatialQueryObservation Query;
	FSpatialPublicationPin Pin;
	std::uint32_t TotalBytes = 0;
	std::uint32_t Offset = 0;
	std::span<const std::byte> Chunk;
};
struct FSpatialLargeProviderRequest
{
	ESpatialProviderWork Kind = ESpatialProviderWork::QueryNavigation;
	FProviderWireKey Key;
	std::uint64_t Capability = 0;
	std::uint32_t Schema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest);
	std::uint64_t ExpiryTick = 0;
	Spatial::FSpatialRevision Revision;
	FSpatialExposureKey Exposure;
	Spatial::FSpatialNavLocation Origin;
	double ProjectionDistance = 1.0;
	double MaxCost = 0.0;
	std::uint32_t MaxSearchNodes = 0;
	Spatial::FSpatialPathProfile Path;
	std::span<const Spatial::FSpatialNavLocation> Destinations;
	std::span<const Spatial::FSpatialRay> Rays;
	std::span<const std::byte> ExposureBytes;
};
struct FSpatialLargeProviderScratch
{
	std::array<Spatial::FSpatialNavLocation, SpatialQueryMaxDestinations> Destinations{};
	std::array<Spatial::FSpatialRay, SpatialQueryMaxDispatchRays> Rays{};
};
struct FSpatialQueryArtifactView
{
	ESpatialQueryDefinitionKind DefinitionKind = ESpatialQueryDefinitionKind::Ordinary;
	Spatial::FSpatialRevision Revision;
	Spatial::FSpatialRevision TerrainRevision;
	FSpatialExposureKey Exposure;
	std::uint64_t DefinitionId = 0;
	std::uint64_t DefinitionRevision = 0;
	Spatial::FSpatialQueryStats Stats;
	std::span<const Spatial::FSpatialQueryRow> Rows;
	std::span<const Spatial::FSpatialQueryCandidateDiagnostic> Candidates;
	std::span<const Spatial::FSpatialQueryRayDiagnostic> Rays;
	std::uint32_t OmittedRays = 0;
};
struct FSpatialQueryArtifactScratch
{
	std::array<Spatial::FSpatialQueryRow, Spatial::FSpatialQueryLimits::MaxResults> Rows{};
	std::array<Spatial::FSpatialQueryCandidateDiagnostic, Spatial::FSpatialQueryLimits::MaxCandidates> Candidates{};
	std::array<Spatial::FSpatialQueryRayDiagnostic, Spatial::FSpatialQueryDiagnostics::MaxRecordedRays> Rays{};
};
// Successful decodes borrow scratch/input until its next successful decode; failure preserves prior views.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialQueryCommand(const FSpatialQueryCommandView& Command,
	std::span<std::byte> Payload, std::span<std::byte> Snapshot, FSpatialCommandSizes& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialQueryCommand(std::span<const std::byte> Payload,
	std::span<const std::byte> Snapshot, FSpatialQueryCommandScratch& Scratch, FSpatialQueryCommandView& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialQueryReply(const FSpatialQueryCommandReply& Reply,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialQueryReply(std::span<const std::byte> Bytes,
	FSpatialQueryCommandReply& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialLargeProviderRequest(const FSpatialLargeProviderRequest& Request,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialLargeProviderRequest(std::span<const std::byte> Bytes,
	FSpatialLargeProviderScratch& Scratch, FSpatialLargeProviderRequest& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialNavigationResults(std::span<const Spatial::FSpatialPathResult> Results,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialQueryRayResults(std::span<const Spatial::FSpatialRayHit> Results,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialQueryArtifact(const FSpatialRuntimeQueryResult& Result,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeSpatialQueryArtifact(std::span<const std::byte> Bytes,
	FSpatialQueryArtifactScratch& Scratch, FSpatialQueryArtifactView& Out) noexcept;
}
