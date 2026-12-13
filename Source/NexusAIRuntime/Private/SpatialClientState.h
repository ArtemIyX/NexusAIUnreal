#pragma once
#include "AIRuntime/SpatialClientSession.h"
#include "AITransport/SnapshotStore.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
template <typename T> std::span<T> SpatialClientItems(RuntimeSupport::FBuffer<T>& Buffer) noexcept
{
	return Buffer.size() ? std::span<T>{Buffer.data(), Buffer.size()} : std::span<T>{};
}
template <typename T> std::span<const T> SpatialClientItems(const RuntimeSupport::FBuffer<T>& Buffer) noexcept
{
	return Buffer.size() ? std::span<const T>{Buffer.data(), Buffer.size()} : std::span<const T>{};
}
inline constexpr std::uint32_t SpatialClientNoSlot = std::numeric_limits<std::uint32_t>::max();
inline constexpr std::uint64_t SpatialClientMaxGeneration = std::numeric_limits<std::uint64_t>::max() >> 1;
enum class ESpatialClientLane : std::uint8_t
{
	Lifecycle,
	Mutation,
	Observation,
	Readback,
	Count
};
struct FSpatialClientTarget
{
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
	bool bQuery = false;
	bool operator==(const FSpatialClientTarget&) const = default;
};
struct FSpatialClientTile
{
	std::uint64_t Generation = 0;
	FSpatialTileDefinition Definition;
	FSpatialClientTileMirror Mirror;
	std::array<FSpatialClientArtifactLease, 2> Publications;
	bool bUsed = false, bRegisterSent = false;
};
struct FSpatialClientQuery
{
	std::uint64_t Generation = 0, Ordinal = 0;
	FSpatialClientQueryMirror Mirror;
	FSpatialClientArtifactLease Artifact;
	FSpatialClientResult ReadbackFailure;
	bool bUsed = false, bSubmitSent = false, bReadbackFailed = false;
};
struct FSpatialClientCommand
{
	std::array<std::byte, AITransport::MaxInlinePayloadBytes> Payload{};
	std::array<std::byte, SpatialClientSnapshotBytes> Snapshot{};
	FSpatialCommandSizes Sizes;
	FSpatialClientTarget Target;
	FSpatialClientTileToken Dependency;
	std::uint64_t Operation = 0;
	std::uint8_t Kind = 0;
	bool bQuery = false, bUsed = false, bNeedsTile = false;
	ESpatialClientLane Lane = ESpatialClientLane::Mutation;
};
struct FSpatialClientPending
{
	AITransport::FRequestTicket Ticket;
	FSpatialClientTarget Target;
	std::uint64_t Sequence = 0, Operation = 0;
	std::uint32_t Transfer = SpatialClientNoSlot;
	std::uint8_t Kind = 0;
	bool bQuery = false, bUsed = false;
};
struct FSpatialClientArtifactSlot
{
	RuntimeSupport::TShared<FSpatialClientArtifact> Value;
	bool bReserved = false;
};
struct FSpatialClientTransfer
{
	FSpatialClientTarget Target;
	ESpatialClientArtifact Kind = ESpatialClientArtifact::Query;
	FSpatialPublicationPin Pin;
	FSpatialQueryObservation Query;
	Spatial::FSpatialRevision Revision;
	std::uint64_t Operation = 0;
	std::uint32_t Artifact = SpatialClientNoSlot, Offset = 0, Total = 0, Requested = 0;
	bool bUsed = false, bPending = false, bCancelled = false, bFinished = false, bFailed = false;
};
struct FSpatialClientState
{
	FSpatialClientConfig Config;
	FSpatialClientPorts Ports;
	AITransport::FSnapshotStore Snapshots;
	AITransport::FSnapshotLease RetrySnapshot;
	RuntimeSupport::FBuffer<FSpatialClientTile> Tiles;
	RuntimeSupport::FBuffer<FSpatialClientQuery> Queries;
	RuntimeSupport::FBuffer<FSpatialClientCommand> Outbox;
	RuntimeSupport::FBuffer<FSpatialClientPending> Pending;
	RuntimeSupport::FBuffer<FSpatialClientArtifactSlot> Artifacts;
	RuntimeSupport::FBuffer<FSpatialClientTransfer> Transfers;
	FSpatialCommandScratch TileScratch;
	FSpatialQueryCommandScratch QueryScratch;
	std::array<std::byte, AITransport::MaxInlinePayloadBytes> PayloadScratch{};
	AITransport::FRequestReply ReplyScratch;
	std::atomic_uint64_t* TileMailboxes = nullptr;
	std::atomic_uint64_t* QueryMailboxes = nullptr;
	std::uint64_t Identity = 0, Sequence = 0, SnapshotRevision = 0;
	std::uint32_t RetryCommand = SpatialClientNoSlot, TileCursor = 0, QueryCursor = 0, TransferCursor = 0;
	std::array<std::uint32_t, static_cast<std::size_t>(ESpatialClientLane::Count)> CommandCursors{};
	std::uint32_t CleanupCursor = 0;
	ESpatialClientLane NextLane = ESpatialClientLane::Lifecycle;
	bool bClosed = false, bTileObservationFirst = false;
	[[nodiscard]] static bool Allocate(const FSpatialClientConfig&, const AITransport::FRequestLimits&,
									   RuntimeSupport::TUnique<FSpatialClientState>&) noexcept;
	void Close() noexcept;
	[[nodiscard]] bool CanReplaceStorage() const noexcept;
	[[nodiscard]] bool Valid(FSpatialClientTarget Target) const noexcept;
	[[nodiscard]] bool Retiring(FSpatialClientTarget Target) const noexcept;
	[[nodiscard]] std::uint32_t PendingCount() const noexcept;
	[[nodiscard]] bool HasPending(FSpatialClientTarget Target, std::uint8_t Kind, bool bQuery) const noexcept;
	[[nodiscard]] FSpatialClientResult Enqueue(const FSpatialCommandView& Command, FSpatialClientTarget Target, std::uint64_t Operation,
											   bool bNeedsTile = true) noexcept;
	[[nodiscard]] FSpatialClientResult Enqueue(const FSpatialQueryCommandView& Command, FSpatialClientTarget Target,
											   std::uint64_t Operation, FSpatialClientTileToken Dependency = {}) noexcept;
	[[nodiscard]] bool SendCleanup() noexcept;
	[[nodiscard]] bool Send(ESpatialClientLane Lane) noexcept;
	[[nodiscard]] bool SendBytes(std::span<const std::byte>, bool bQuery, std::uint8_t Kind, FSpatialClientTarget Target,
								 std::uint64_t Operation, std::uint32_t Transfer = SpatialClientNoSlot,
								 const AITransport::FSnapshotLease* Snapshot = nullptr) noexcept;
	void Lifecycle() noexcept;
	[[nodiscard]] bool Observe() noexcept;
	[[nodiscard]] bool Readback() noexcept;
	void Receive(FSpatialClientProgress&) noexcept;
	void Apply(FSpatialClientPending&, const FSpatialCommandReply&, FSpatialClientResult) noexcept;
	void Apply(FSpatialClientPending&, const FSpatialQueryCommandReply&, FSpatialClientResult) noexcept;
	[[nodiscard]] FSpatialClientResult StartTransfer(FSpatialClientTarget, ESpatialClientArtifact, std::uint64_t Operation = 0) noexcept;
	void TransferReply(FSpatialClientPending&, FSpatialPublicationPin, std::uint32_t Total, std::uint32_t Offset,
					   std::span<const std::byte> Chunk, Spatial::FSpatialRevision Revision, FSpatialClientResult) noexcept;
	void FailTransfer(FSpatialClientTransfer&, FSpatialClientResult) noexcept;
	void PublishTransfer(FSpatialClientTransfer&) noexcept;
	void Progress(FSpatialClientProgress&) const noexcept;
};
class FSpatialClientGate
{
public:
	FSpatialClientGate(std::atomic_flag& InGate, const RuntimeSupport::TUnique<FSpatialClientState>& InState,
					   const std::atomic_bool& InClose) noexcept
		: Gate(InGate), State(InState), CloseRequested(InClose), bHeld(!Gate.test_and_set(std::memory_order_acquire))
	{
	}
	~FSpatialClientGate() noexcept
	{
		if (bHeld)
		{
			if (CloseRequested.load(std::memory_order_acquire) && State)
			{
				State->Close();
			}
			Gate.clear(std::memory_order_release);
		}
	}
	[[nodiscard]] explicit operator bool() const noexcept
	{
		return bHeld;
	}

private:
	std::atomic_flag& Gate;
	const RuntimeSupport::TUnique<FSpatialClientState>& State;
	const std::atomic_bool& CloseRequested;
	bool bHeld;
};
} // namespace Nexus::AIRuntime
