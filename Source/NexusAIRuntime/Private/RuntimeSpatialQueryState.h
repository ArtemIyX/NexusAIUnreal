#pragma once

#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeSpatialExposureCatalogState.h"
#include "Spatial/SpatialQueryWork.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "Spatial/SpatialOverwatchDefinitionCodec.h"
#include "Spatial/SpatialQueryDiagnosticsPublicationPool.h"

namespace Nexus::AIRuntime
{
struct FRuntimeSpatialState;
struct FInstanceState;
struct FRuntimeConfig;
struct FRuntimeSpatialQuerySlot
{
	Spatial::FSpatialQueryTicket Ticket;
	FProviderPeerKey Owner;
	FSpatialQueryProviders Providers;
	FSpatialSourceLease Source;
	FSpatialExposureCatalogLease Exposure;
	Spatial::FSpatialQueryDefinitionValue Definition;
	Spatial::FSpatialOverwatchDefinitionValue OverwatchDefinition;
	ESpatialQueryDefinitionKind DefinitionKind = ESpatialQueryDefinitionKind::Ordinary;
	FSpatialQueryObservation Observation;
	FSpatialRuntimeQueryResult Result;
	std::array<std::byte, SpatialQueryMaxArtifactBytes> Artifact{};
	std::uint32_t ArtifactBytes = 0;
	std::uint32_t Pins = 0;
	bool bUsed = false;
	bool bReleased = false;
};
struct FRuntimeSpatialQueryReply
{
	FSpatialQueryCommandReply Value;
	std::array<std::byte, SpatialQueryMaxChunkBytes> Chunk{};
};
struct FRuntimeSpatialQueryState
{
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Runtime, std::uint64_t Budget, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Runtime) noexcept;
	[[nodiscard]] bool HasExternalReferences() const noexcept;
	[[nodiscard]] FSpatialServiceResult Submit(FRuntimeSpatialState& SpatialState, FInstanceState& Instance, FProviderPeerKey Owner,
		const FSpatialRuntimeQueryRequest& Request, std::uint64_t Tick, FSpatialQueryHandle& Out) noexcept;
	[[nodiscard]] std::uint32_t Find(FSpatialQueryHandle Handle, const FInstanceState& Instance) const noexcept;
	[[nodiscard]] std::uint32_t Find(std::uint64_t Incarnation, FProviderPeerKey Owner) const noexcept;
	void Collect(std::uint64_t Tick) noexcept;
	void Cancel(std::uint32_t Index, std::uint64_t Tick) noexcept;
	void Release(std::uint32_t Index, std::uint64_t Tick) noexcept;
	void ClosePeer(FProviderPeerKey Peer, std::uint64_t Tick) noexcept;
	void Stop(std::uint64_t Tick) noexcept;
	FRuntimeSpatialQueryConfig Config;
	Spatial::FSpatialQueryWork Work;
	Spatial::FSpatialQueryDiagnosticsPublicationPool Diagnostics;
	RuntimeSupport::TShared<FSpatialExposureCatalogState> Exposures;
	RuntimeSupport::FBuffer<FRuntimeSpatialQuerySlot> Slots;
	RuntimeSupport::FBuffer<FRuntimeSpatialQueryReply> Replies;
	FSpatialQueryCommandScratch Scratch;
	std::array<std::byte, SpatialQueryMaxRequestBytes> LargeBytes{};
	std::array<std::byte, 20558> ExposureBytes{};
	std::array<Spatial::FSpatialPathResult, SpatialQueryMaxDestinations> PathResults{};
	std::array<Spatial::FSpatialRayHit, SpatialQueryMaxDispatchRays> HitResults{};
	std::uint64_t NextIncarnation = 1;
	std::uint64_t RetainedPortBytes = 0;
	std::uint32_t VisibleExposurePrefix = 0;
};
}
