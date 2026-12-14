#pragma once

#include "AITransport/SnapshotTypes.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::AITransport
{
struct FSnapshotState;
namespace Tests { struct FSnapshotTestAccess; }

// Views expire when this lease resets or moves. Distinct leases may be used on arbitrary threads;
// mutation or movement of the same lease object requires its operations to be quiescent.
class NEXUSAITRANSPORT_API FSnapshotLease final
{
public:
	FSnapshotLease() noexcept = default;
	~FSnapshotLease() noexcept;
	FSnapshotLease(FSnapshotLease&& Other) noexcept;
	FSnapshotLease& operator=(FSnapshotLease&& Other) noexcept;
	FSnapshotLease(const FSnapshotLease&) = delete;
	FSnapshotLease& operator=(const FSnapshotLease&) = delete;
	[[nodiscard]] bool IsValid() const noexcept;
	[[nodiscard]] FSnapshotKey GetKey() const noexcept;
	[[nodiscard]] std::uint32_t GetSchema() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept;
	[[nodiscard]] ETransportStatus TryClone(FSnapshotLease& Out) const noexcept;
	void Reset() noexcept;

private:
	friend class FSnapshotStore;
	FSnapshotLease(RuntimeSupport::TShared<FSnapshotState> InState, std::uint32_t InSlot) noexcept;
	RuntimeSupport::TShared<FSnapshotState> State;
	std::uint32_t Slot = 0;
};

// One publisher, concurrent readers. Close may overlap publication/acquisition; it does not prove quiescence.
// Prepare, reset and destruction require all store operations quiescent. Leases may outlive the store.
// No new pool is prepared while old leases exist, preventing chains of retained pools.
// Pool storage contains only metadata, atomics and copied bytes; final release has no callbacks or thread affinity.
// Contended quota/pin acquisition has bounded retries and may return Busy without changing caller output.
// Close preserves existing readable/cloneable leases within their quota.
class NEXUSAITRANSPORT_API FSnapshotStore final
{
public:
	FSnapshotStore() noexcept = default;
	~FSnapshotStore() noexcept;
	FSnapshotStore(const FSnapshotStore&) = delete;
	FSnapshotStore& operator=(const FSnapshotStore&) = delete;
	FSnapshotStore(FSnapshotStore&&) = delete;
	FSnapshotStore& operator=(FSnapshotStore&&) = delete;
	[[nodiscard]] static ETransportStatus Measure(const FSnapshotConfig& Config, FChannelCapacity& Out) noexcept;
	[[nodiscard]] ETransportStatus Prepare(const FSnapshotConfig& Config) noexcept;
	// Immutable pool configuration; may overlap Close and preserves Out when unprepared.
	[[nodiscard]] ETransportStatus Describe(FSnapshotConfig& Out) const noexcept;
	[[nodiscard]] ETransportStatus TryPublish(std::uint32_t Schema, std::uint64_t Revision, std::span<const std::byte> Bytes) noexcept;
	[[nodiscard]] ETransportStatus TryAcquireLatest(FSnapshotLease& Out) const noexcept;
	void Close() noexcept;
	// These control observations/reset require all store operations quiescent; retained leases are detected atomically.
	[[nodiscard]] bool HasExternalReferences() const noexcept;
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept;

private:
	friend struct Tests::FSnapshotTestAccess;
	struct FPublicationReservation
	{
		std::uint64_t ExpectedLatest = 0;
		std::uint64_t Revision = 0;
		std::uint32_t Slot = 0;
		bool bReady = false;
	};
	[[nodiscard]] ETransportStatus PreparePublish(std::uint32_t Schema, std::uint64_t Revision,
		std::span<const std::byte> Bytes, FPublicationReservation& Out) noexcept;
	[[nodiscard]] ETransportStatus CommitPublish(FPublicationReservation& Reservation) noexcept;
	RuntimeSupport::TShared<FSnapshotState> State;
};
}
