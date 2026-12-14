#pragma once
#include "AIRuntime/SpatialClientTypes.h"
#include <atomic>

namespace Nexus::AIRuntime
{
struct FSpatialClientState;
namespace Tests
{
struct FSpatialClientTestAccess;
}

// Serialized nonblocking I/O role, any external thread. No simulation clock, engine object or callback.
// Prepare/destruction require quiescent callers. Close/retirement remain available during ordinary contention.
class NEXUSAIRUNTIME_API FSpatialClientSession final
{
public:
	FSpatialClientSession() noexcept;
	~FSpatialClientSession() noexcept;
	FSpatialClientSession(const FSpatialClientSession&) = delete;
	FSpatialClientSession& operator=(const FSpatialClientSession&) = delete;
	[[nodiscard]] static FSpatialClientResult Measure(const FSpatialClientConfig& Config, const AITransport::FRequestLimits& Limits,
													  FSpatialClientCapacity& Out) noexcept;
	// Requires a fresh unissued flow. Port identities, history, closure and capacities are validated before moving either role.
	[[nodiscard]] FSpatialClientResult Prepare(const FSpatialClientConfig& Config, FSpatialClientPorts&& Ports) noexcept;
	[[nodiscard]] FSpatialClientResult TryRegisterTile(FSpatialTileDefinition Definition, FSpatialClientTileToken& Out) noexcept;
	[[nodiscard]] FSpatialClientResult TryRequestRevision(FSpatialClientTileToken Tile, Spatial::FSpatialRevision Revision,
														  FSpatialRequestProviders Providers) noexcept;
	[[nodiscard]] FSpatialClientResult TryQueueTerrain(FSpatialClientTileToken Tile, Spatial::FSpatialRevision Revision,
													   Spatial::FSpatialTerrainGrid Grid,
													   std::span<const Spatial::FSpatialTerrainSample> Samples) noexcept;
	[[nodiscard]] FSpatialClientResult RequestRetireTile(FSpatialClientTileToken Tile) noexcept;
	[[nodiscard]] FSpatialClientResult ReadTileMirror(FSpatialClientTileToken Tile, FSpatialClientTileMirror& Out) const noexcept;
	// Both overloads require Sequence==0; the client assigns a distinct query ordinal. Nested spans are copied.
	// Token form derives wire tile/incarnation; caller supplies zero Tile/TileIncarnation, including typed navigation-fallback.
	[[nodiscard]] FSpatialClientResult TrySubmitQuery(FSpatialClientTileToken Tile, const FSpatialRuntimeQueryRequest& Request,
													  FSpatialClientQueryToken& Out) noexcept;
	[[nodiscard]] FSpatialClientResult TrySubmitQuery(const FSpatialRuntimeQueryRequest& Request, FSpatialClientQueryToken& Out) noexcept;
	// Coalesces outstanding reads and terminal Ready/Empty observations; terminal polling adds no wire work.
	[[nodiscard]] FSpatialClientResult TryReadQuery(FSpatialClientQueryToken Query) noexcept;
	[[nodiscard]] FSpatialClientResult TryCancelQuery(FSpatialClientQueryToken Query) noexcept;
	[[nodiscard]] FSpatialClientResult RequestReleaseQuery(FSpatialClientQueryToken Query) noexcept;
	[[nodiscard]] FSpatialClientResult ReadQueryMirror(FSpatialClientQueryToken Query, FSpatialClientQueryMirror& Out) const noexcept;
	[[nodiscard]] FSpatialClientResult TryReadPublication(FSpatialClientTileToken Tile, ESpatialPublication Kind) noexcept;
	[[nodiscard]] FSpatialClientResult AcquireOwnedPublication(FSpatialClientTileToken Tile, ESpatialPublication Kind,
															   FSpatialClientArtifactLease& Out) const noexcept;
	[[nodiscard]] FSpatialClientResult AcquireOwnedResult(FSpatialClientQueryToken Query, FSpatialClientArtifactLease& Out) const noexcept;
	// Counter exhaustion receives within the supplied budget, then closes/detaches remaining work; Out stays unchanged.
	[[nodiscard]] FSpatialClientResult Pump(FSpatialClientPumpLimits Limits, FSpatialClientProgress& Out) noexcept;
	[[nodiscard]] FSpatialClientResult Close() noexcept;
	// Conservative true on contention. After Close, detects retained result/input backing before cold replacement.
	// Callers must still ensure wrapper uniqueness and quiescence before replacing or destroying the session.
	[[nodiscard]] bool HasRetainedArtifacts() const noexcept;

private:
	friend struct FSpatialClientState;
	friend struct Tests::FSpatialClientTestAccess;
	[[nodiscard]] FSpatialClientResult SubmitQuery(FSpatialClientTileToken Tile, bool bHasTile, const FSpatialRuntimeQueryRequest& Request,
												   FSpatialClientQueryToken& Out) noexcept;
	RuntimeSupport::TUnique<FSpatialClientState> State;
	const std::uint64_t Identity;
	std::uint64_t NextGeneration = 1, NextOperation = 1, NextQueryOrdinal = 1;
	std::array<std::atomic_uint64_t, MaxSpatialClientEntries> TileMailboxes{}, QueryMailboxes{};
	std::atomic_bool CloseRequested{false};
	mutable std::atomic_flag Gate = ATOMIC_FLAG_INIT;
};
} // namespace Nexus::AIRuntime
