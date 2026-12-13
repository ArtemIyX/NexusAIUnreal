#pragma once

#include "AIRuntime/RuntimeTypes.h"
#include "AIRuntime/RuntimeProviders.h"
#include "AIRuntime/RuntimeSpatialSourceCatalog.h"
#include "AIRuntime/RuntimeSpatialQueryTypes.h"
#include "Spatial/SpatialCoverTile.h"
#include "Spatial/SpatialQueryServiceStats.h"
#include "Spatial/SpatialCoverLimits.h"
#include "Spatial/SpatialTerrainTile.h"

#include <array>

namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t SpatialStageId = 2;
inline constexpr std::size_t SpatialMaxRaysPerDispatch = 32;
inline constexpr std::size_t SpatialFrameBytes = 52;
struct FSpatialMaterial
{
	std::uint64_t Material = 0;
	std::uint8_t Protection = 0;
	bool operator==(const FSpatialMaterial&) const = default;
};
struct FRuntimeSpatialConfig
{
	bool bEnabled = false;
	std::uint32_t MaxTiles = 16;
	std::uint32_t CoverAdmissionsPerStep = 2;
	std::uint32_t CoverPublicationSlots = 32;
	std::uint32_t TerrainPublicationSlots = 32;
	std::uint32_t MaxTerrainCells = 4096;
	std::uint32_t TerrainBuildsPerStep = 1;
	std::uint32_t ProjectionDispatchesPerStep = 16;
	std::uint32_t RaySegmentsPerStep = 256;
	std::uint32_t RaysPerDispatch = 32;
	std::uint32_t MaxProviderLinks = 8;
	std::uint32_t LogicalCreditsPerLink = 64;
	std::uint32_t MaxPins = 8;
	std::uint32_t MaxDispatchTraceRecords = 1024;
	std::uint64_t MaxReservedBytes = 128ULL * 1024 * 1024;
	double CoverSpacing = 0.75;
	double CoverStandOff = 0.35;
	double CoverMergeDistance = 0.35;
	double CoverCellSize = 2.0;
	std::array<FSpatialMaterial, Spatial::FSpatialCoverLimits::MaxMaterials> Materials{};
	std::uint32_t MaterialCount = 0;
	FSpatialSourceCatalogConfig Sources;
	FProviderLedgerConfig Providers;
	FRuntimeSpatialQueryConfig Queries;
	bool operator==(const FRuntimeSpatialConfig&) const = default;
};
struct FSpatialRequestProviders
{
	std::uint64_t ProjectionProvider = 0;
	std::uint64_t SolidRayProvider = 0;
	bool operator==(const FSpatialRequestProviders&) const = default;
};
struct FSpatialTileDefinition
{
	Spatial::FSpatialRevision InitialRevision;
	FSpatialRequestProviders Providers;
};
struct FRuntimeSpatialState;
class FSpatialTileHandle
{
public:
	FSpatialTileHandle() noexcept = default;
	bool operator==(const FSpatialTileHandle&) const = default;
private:
	friend class FRuntimeInstance;
	friend struct FRuntimeSpatialState;
	std::uint64_t Instance = 0;
	std::uint64_t Epoch = 0;
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
};
class FSpatialProviderHandle
{
public:
	FSpatialProviderHandle() noexcept = default;
	bool operator==(const FSpatialProviderHandle&) const = default;
private:
	friend class FRuntimeInstance;
	friend struct FRuntimeSpatialState;
	std::uint64_t Instance = 0;
	std::uint64_t Epoch = 0;
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
};
struct FSpatialServiceResult
{
	ERuntimeStatus Status = ERuntimeStatus::Ready;
	Spatial::ESpatialStatus Spatial = Spatial::ESpatialStatus::Ready;
	EProviderStatus Provider = EProviderStatus::Ready;
};
struct FSpatialTileObservation
{
	Spatial::FSpatialTileKey Key;
	std::uint64_t Incarnation = 0;
	Spatial::FSpatialRevision Requested;
	Spatial::FSpatialRevision CoverRevision;
	Spatial::FSpatialRevision TerrainRevision;
	FSpatialRequestProviders Providers;
	Spatial::ESpatialStatus CoverStatus = Spatial::ESpatialStatus::Unavailable;
	Spatial::ESpatialStatus TerrainStatus = Spatial::ESpatialStatus::Unavailable;
	EProviderStatus LastProviderStatus = EProviderStatus::Ready;
	std::uint64_t Tick = 0;
	bool bCoverQueued = false;
	bool bCoverBusy = false;
	bool bTerrainQueued = false;
};
struct FSpatialServiceFrame
{
	std::uint64_t Tick = 0;
	std::uint32_t Tiles = 0;
	std::uint32_t CoverAdmissions = 0;
	std::uint32_t Projections = 0;
	std::uint32_t Rays = 0;
	std::uint32_t TerrainBuilds = 0;
	std::uint32_t CoverPublications = 0;
	std::uint32_t TerrainPublications = 0;
	std::uint32_t Credits = 0;
	std::uint32_t Tombstones = 0;
	std::uint32_t StaleResults = 0;
	std::uint32_t DispatchFailures = 0;
	bool operator==(const FSpatialServiceFrame&) const = default;
};
// Copied counters describe the completed step. CoverAdvanceCalls counts busy tile visits.
struct FSpatialServiceDiagnostics
{
	std::uint64_t Tick = 0;
	FSpatialServiceFrame Frame;
	Spatial::FSpatialQueryServiceStats Queries;
	std::uint64_t CoverBeginCalls = 0;
	std::uint64_t CoverAdvanceCalls = 0;
};

enum class ESpatialPublication : std::uint8_t { Cover, Terrain };
struct FSpatialPublicationPin
{
	FProviderPeerKey Source;
	std::uint64_t Generation = 0;
	bool operator==(const FSpatialPublicationPin&) const = default;
};
struct FSpatialDispatchRecord
{
	std::uint64_t Tick = 0;
	FProviderWireKey Key;
	std::uint64_t Capability = 0;
	std::uint32_t Bytes = 0;
	std::uint32_t Elements = 0;
	bool operator==(const FSpatialDispatchRecord&) const = default;
};
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeSpatialFrame(const FSpatialServiceFrame& Frame,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
}
