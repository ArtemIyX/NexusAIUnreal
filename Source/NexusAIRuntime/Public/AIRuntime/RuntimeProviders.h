#pragma once

#include "AIRuntime/RuntimeProviderData.h"

namespace Nexus::AIRuntime
{
enum class EProviderMode : std::uint8_t { LocalImmutable, ExternalAsync };
enum class EProviderUnits : std::uint8_t { Metres };
struct FProviderPeerKey
{
	std::uint64_t Source = 0;
	std::uint64_t Generation = 0;
	std::uint64_t Connection = 0;
	bool operator==(const FProviderPeerKey&) const = default;
};
struct FProviderWireKey
{
	std::uint64_t Provider = 0;
	std::uint64_t Incarnation = 0;
	std::uint64_t Sequence = 0;
	bool operator==(const FProviderWireKey&) const = default;
};
// Positions/distances are metres; directions are unitless. Capability bits are application contracts, not implementations.
// External peers must come from authenticated Runtime Request.Key fields, never a provider payload.
struct FProviderDescriptor
{
	std::uint64_t Id = 0;
	EProviderMode Mode = EProviderMode::LocalImmutable;
	std::uint64_t Capabilities = 0;
	EProviderUnits Units = EProviderUnits::Metres;
	FProviderPeerKey Peer;
	std::uint32_t RequestSchema = 0;
	std::uint32_t ResultSchema = 0;
	std::uint32_t MaxInFlight = 0;
};
struct FProviderLedgerConfig
{
	std::uint32_t MaxBindings = 8;
	std::uint32_t MaxTicketsPerBinding = 64;
	std::uint32_t MaxInputBytes = 4096;
	std::uint32_t MaxResultBytes = 4096;
	std::uint32_t MaxRetainedRevisions = 64;
	std::uint64_t MaxRetainedDataBytes = 16 * 1024 * 1024;
	std::uint64_t DefaultLifetimeTicks = 70;
	std::uint64_t MaxLifetimeTicks = 4096;
	std::uint64_t MaxReservedBytes = 64 * 1024 * 1024;
	bool operator==(const FProviderLedgerConfig&) const = default;
};
struct FProviderLedgerState;
namespace Tests { struct FProviderTestAccess; }
class FProviderBinding
{
public:
	FProviderBinding() noexcept = default;
	bool operator==(const FProviderBinding&) const = default;
private:
	friend class FProviderLedger;
	friend struct Tests::FProviderTestAccess;
	std::uint64_t Issuer = 0;
	std::uint32_t Slot = 0;
	std::uint64_t Generation = 0;
};
class FProviderTicket
{
public:
	FProviderTicket() noexcept = default;
	bool operator==(const FProviderTicket&) const = default;
private:
	friend class FProviderLedger;
	friend struct Tests::FProviderTestAccess;
	std::uint64_t Issuer = 0;
	std::uint32_t Slot = 0;
	std::uint64_t Generation = 0;
};
class FProviderReservation
{
public:
	FProviderReservation() noexcept = default;
	bool operator==(const FProviderReservation&) const = default;
private:
	friend class FProviderLedger;
	std::uint64_t Issuer = 0;
	std::uint32_t Slot = 0;
	std::uint64_t Nonce = 0;
};
struct FProviderSubmission
{
	std::uint64_t Capability = 0;
	std::uint32_t Schema = 0;
	std::uint64_t ExpiryTick = 0;
	std::span<const std::byte> Input;
	FProviderDataLease Revision;
};
// Every span expires on Commit/Abort. Copy the complete dispatch into independently owned transport storage first.
struct FProviderDispatchView
{
	FProviderWireKey Key;
	FProviderPeerKey Peer;
	std::uint64_t Capability = 0;
	std::uint32_t Schema = 0;
	std::uint64_t ExpiryTick = 0;
	std::span<const std::byte> Revision;
	std::span<const std::byte> Data;
	std::span<const std::byte> Input;
};
struct FProviderResult
{
	EProviderStatus Outcome = EProviderStatus::Empty;
	FProviderWireKey Key;
	std::uint64_t Capability = 0;
	std::uint32_t Schema = 0;
	std::uint64_t CompletionTick = 0;
	std::uint64_t ExpiryTick = 0;
	std::uint32_t ResultBytes = 0;
	std::array<std::byte, MaxProviderRevisionBytes> Revision{};
	std::size_t RevisionBytes = 0;
};
// One serialized execution owner. Prepare/Reset/destruction require quiescent callers; no backend callbacks or thread-affine data.
// A stage owns this ledger exclusively. Acquired caller leases have separate lifetime/budget responsibility.
class NEXUSAIRUNTIME_API FProviderLedger final
{
public:
	FProviderLedger() noexcept;
	~FProviderLedger() noexcept;
	FProviderLedger(const FProviderLedger&) = delete;
	FProviderLedger& operator=(const FProviderLedger&) = delete;
	FProviderLedger(FProviderLedger&&) = delete;
	FProviderLedger& operator=(FProviderLedger&&) = delete;
	[[nodiscard]] static EProviderStatus Measure(const FProviderLedgerConfig& Config, FProviderCapacity& Out) noexcept;
	[[nodiscard]] EProviderStatus Prepare(const FProviderLedgerConfig& Config, std::uint64_t InitialIncarnation = 0) noexcept;
	[[nodiscard]] std::uint64_t ReadNextIncarnation() const noexcept { return NextIncarnation; }
	[[nodiscard]] EProviderStatus Reset() noexcept;
	[[nodiscard]] EProviderStatus Bind(FProviderDescriptor Descriptor, FProviderDataLease LocalData, FProviderBinding& Out) noexcept;
	[[nodiscard]] EProviderStatus Replace(FProviderBinding Binding, FProviderDescriptor Descriptor, FProviderDataLease LocalData, FProviderBinding& Out) noexcept;
	[[nodiscard]] EProviderStatus RemoveBinding(FProviderBinding Binding) noexcept;
	[[nodiscard]] EProviderStatus AcquireLocal(FProviderBinding Binding, std::uint64_t Capability, std::uint32_t Schema,
		std::span<const std::byte> Revision, FProviderDataLease& Out) const noexcept;
	// Reserve owns input/revision/result credit before publication. Port Full requires Abort, then retry; aborted attempts consume no wire sequence.
	// Physical outbox pressure is not recorded here: replay composition must reproduce it or use deterministic logical credits/recorded pressure.
	[[nodiscard]] EProviderStatus Reserve(FProviderBinding Binding, std::uint64_t OwnerTick, const FProviderSubmission& Submission,
		FProviderReservation& OutReservation, FProviderDispatchView& OutDispatch) noexcept;
	// Valid current reservations commit without allocation or new data arguments. No owner operation may interleave successful publication and Commit.
	[[nodiscard]] EProviderStatus Commit(FProviderReservation Reservation, FProviderTicket& Out) noexcept;
	[[nodiscard]] EProviderStatus Abort(FProviderReservation Reservation) noexcept;
	// Backend outcomes: Ready, Empty, Failed, Unavailable, Unsupported or StaleRevision. Lifecycle outcomes are owner decisions.
	[[nodiscard]] EProviderStatus AdmitResult(std::uint64_t OwnerTick, FProviderPeerKey Peer, FProviderWireKey Key,
		std::uint64_t Capability, std::uint32_t Schema, std::span<const std::byte> Revision,
		EProviderStatus Outcome, std::span<const std::byte> Result) noexcept;
	[[nodiscard]] EProviderStatus RequestCancel(FProviderTicket Ticket, std::uint64_t OwnerTick) noexcept;
	// Owner ticks are monotonic, equal ticks allowed. Admit captured controls/results before expiry; a result at ExpiryTick is eligible.
	// Tick expires unresolved work only after that boundary. External completion timestamps cannot backdate admission.
	[[nodiscard]] EProviderStatus Tick(std::uint64_t OwnerTick) noexcept;
	// Terminal Poll copies and consumes exactly once; insufficient output, Pending and rejection preserve caller buffers and ticket storage.
	[[nodiscard]] EProviderStatus Poll(FProviderTicket Ticket, std::span<std::byte> Bytes, FProviderResult& Out) noexcept;
	// Stop terminalizes locally and detaches without provider/client acknowledgment; terminal tickets remain pollable.
	void Stop() noexcept;
	[[nodiscard]] FProviderCapacity ReadCapacity() const noexcept;
private:
	friend struct Tests::FProviderTestAccess;
	RuntimeSupport::TUnique<FProviderLedgerState> State;
	std::uint64_t NextIncarnation = 1;
};
}
