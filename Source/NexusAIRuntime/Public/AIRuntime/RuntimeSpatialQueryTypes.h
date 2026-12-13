#pragma once

#include "AIRuntime/RuntimeProviders.h"
#include "AIRuntime/RuntimeSpatialExposureCatalog.h"
#include "Spatial/SpatialQueryDefinition.h"
#include "Spatial/SpatialQueryResult.h"
#include "Spatial/SpatialOverwatchDefinition.h"
#include "Spatial/SpatialObservationSample.h"
#include "Spatial/SpatialPathProfile.h"

#include <optional>

namespace Nexus::AIRuntime
{
struct FRuntimeSpatialQueryConfig
{
	bool bEnabled = false;
	std::uint32_t MaxQueries = 16;
	std::uint32_t MaxQueriesPerSource = 4;
	std::uint32_t AdmissionsPerStep = 4;
	std::uint32_t NavigationSearchesPerStep = 2;
	std::uint32_t RaysPerStep = 64;
	std::uint32_t ProjectionsPerStep = 16;
	std::uint32_t DiagnosticsSlots = 32;
	std::uint64_t DefaultLifetimeTicks = 700;
	std::uint64_t MaxLifetimeTicks = 7000;
	std::uint64_t MaxReservedBytes = 128ULL * 1024 * 1024;
	std::uint64_t MaxRetainedPortBytes = 32ULL * 1024 * 1024;
	std::uint64_t DispatchTraceBytes = 8ULL * 1024 * 1024;
	FSpatialExposureCatalogConfig Exposures;
	bool operator==(const FRuntimeSpatialQueryConfig&) const = default;
};
enum class ESpatialQueryInputSource : std::uint8_t { Tile, NavigationFallback };
struct FSpatialQueryProviders
{
	std::uint64_t Projection = 0;
	std::uint64_t Navigation = 0;
	std::uint64_t Rays = 0;
	bool operator==(const FSpatialQueryProviders&) const = default;
};
struct FSpatialRuntimeOverwatch
{
	Spatial::FSpatialOverwatchDefinition Definition;
	std::span<const Spatial::FSpatialObservationSample> Samples;
};
struct FSpatialRuntimeQueryRequest
{
	ESpatialQueryInputSource Source = ESpatialQueryInputSource::Tile;
	Spatial::FSpatialTileKey Tile;
	std::uint64_t TileIncarnation = 0;
	Spatial::FSpatialRevision Revision;
	Spatial::FSpatialQueryDefinition Definition;
	Spatial::FSpatialNavLocation Origin;
	Spatial::FSpatialPoint Target;
	std::uint64_t TargetObstacle = 0;
	FSpatialQueryProviders Providers;
	Spatial::FSpatialPathProfile Path;
	FSpatialExposureKey Exposure;
	std::span<const Spatial::FSpatialCoverKey> Excluded;
	std::optional<FSpatialRuntimeOverwatch> Overwatch;
	std::uint64_t Sequence = 0;
	std::uint64_t LifetimeTicks = 0;
	std::uint8_t Priority = 0;
	double OriginProjectionDistance = 1.0;
	bool bProjectOrigin = true;
	bool bCollectDiagnostics = false;
};
struct FRuntimeSpatialState;
struct FRuntimeSpatialQueryState;
class FSpatialQueryHandle
{
public:
	FSpatialQueryHandle() noexcept = default;
	bool operator==(const FSpatialQueryHandle&) const = default;
private:
	friend class FRuntimeInstance;
	friend struct FRuntimeSpatialState;
	friend struct FRuntimeSpatialQueryState;
	std::uint64_t Instance = 0;
	std::uint64_t Epoch = 0;
	std::uint64_t Incarnation = 0;
	std::uint32_t Slot = 0;
};
struct FSpatialQueryObservation
{
	std::uint64_t Incarnation = 0;
	std::uint64_t Sequence = 0;
	std::uint64_t DefinitionId = 0;
	std::uint64_t DefinitionRevision = 0;
	std::uint64_t AcceptedTick = 0;
	std::uint64_t ExpiryTick = 0;
	std::uint64_t Tick = 0;
	Spatial::FSpatialRevision Revision;
	Spatial::FSpatialRevision TerrainRevision;
	FSpatialExposureKey Exposure;
	Spatial::ESpatialStatus Status = Spatial::ESpatialStatus::Pending;
	Spatial::FSpatialQueryStats Stats;
};
enum class ESpatialQueryDefinitionKind : std::uint8_t { Ordinary, Overwatch };
struct FSpatialRuntimeQueryResult
{
	ESpatialQueryDefinitionKind DefinitionKind = ESpatialQueryDefinitionKind::Ordinary;
	Spatial::FSpatialQueryResult Value;
	std::uint64_t DefinitionRevision = 0;
	FSpatialExposureKey Exposure;
};
inline constexpr std::size_t SpatialQueryMaxRequestBytes = 32768;
inline constexpr std::size_t SpatialQueryMaxResultBytes = 8192;
inline constexpr std::size_t SpatialQueryMaxArtifactBytes = 65536;
inline constexpr std::size_t SpatialQueryMaxDestinations = 256;
inline constexpr std::size_t SpatialQueryMaxDispatchRays = 64;
}
