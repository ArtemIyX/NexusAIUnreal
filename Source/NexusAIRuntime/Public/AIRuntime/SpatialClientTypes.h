#pragma once
#include "AIRuntime/SpatialClientArtifact.h"
#include "AITransport/RequestPorts.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t MaxSpatialClientEntries = 256;
inline constexpr std::size_t SpatialClientSnapshotBytes = 40 + 9 * 4096;
enum class ESpatialClientStatus : std::uint8_t
{
	Ready,
	Queued,
	Pending,
	Busy,
	Full,
	Closed,
	NotPrepared,
	InvalidConfiguration,
	InvalidInput,
	StaleToken,
	IdentityExhausted,
	AllocationFailure,
	ProtocolFailure,
	RequestFailed
};
struct FSpatialClientResult
{
	ESpatialClientStatus Status = ESpatialClientStatus::Ready;
	FSpatialServiceResult Server;
	AITransport::ERequestOutcome Outcome = AITransport::ERequestOutcome::Completed;
	std::uint64_t Operation = 0;
};
struct FSpatialClientTileToken
{
	std::uint64_t Session = 0, Generation = 0;
	std::uint32_t Slot = 0;
	bool operator==(const FSpatialClientTileToken&) const = default;
};
struct FSpatialClientQueryToken
{
	std::uint64_t Session = 0, Generation = 0;
	std::uint32_t Slot = 0;
	bool operator==(const FSpatialClientQueryToken&) const = default;
};
struct FSpatialClientConfig
{
	std::uint32_t MaxTiles = 16, MaxQueries = 4, MaxOutbox = 32, MaxPending = 16;
	std::uint32_t ArtifactSlots = 8, MaxTransfers = 2;
	std::uint64_t MaxReservedBytes = 16 * 1024 * 1024;
	bool operator==(const FSpatialClientConfig&) const = default;
};
struct FSpatialClientCapacity
{
	// Session object and prepared owned storage; excludes allocator metadata and caller-owned outer shared control.
	std::uint64_t OwnedBytes = 0;
	// Structural flow bytes only, not the transitive snapshot graph. Bootstrap registries already account for this flow.
	std::uint64_t RetainedFlowBytes = 0;
	std::uint64_t ReservedBytes = 0;
	// Cold allocations performed by this session; the supplied flow is already prepared.
	std::uint64_t AllocationCount = 0;
	bool operator==(const FSpatialClientCapacity&) const = default;
};
struct FSpatialClientPorts
{
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
};
struct FSpatialClientTileMirror
{
	FSpatialTileObservation Observation;
	FSpatialClientResult LastResult;
	std::uint64_t LastOperation = 0;
	bool bRegistered = false, bRetiring = false;
};
struct FSpatialClientQueryMirror
{
	FSpatialQueryObservation Observation;
	FSpatialClientResult LastResult;
	std::uint64_t LastOperation = 0;
	bool bSubmitted = false, bReleasing = false, bResultReady = false;
};
struct FSpatialClientPumpLimits
{
	std::uint32_t Receive = 64, Submit = 32;
};
struct FSpatialClientProgress
{
	std::uint32_t Received = 0, Submitted = 0, StaleReplies = 0, ProtocolFailures = 0;
	std::uint32_t LiveTiles = 0, LiveQueries = 0, Queued = 0, Pending = 0, Transfers = 0;
	bool bClosed = false;
};
} // namespace Nexus::AIRuntime
