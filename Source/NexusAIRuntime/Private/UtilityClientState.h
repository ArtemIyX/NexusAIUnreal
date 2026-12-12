#pragma once

#include "AIRuntime/UtilityClientSession.h"
#include "RuntimeUtilityCatalogState.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::Utility
{
inline constexpr std::uint32_t UtilityClientNoSlot = std::numeric_limits<std::uint32_t>::max();
enum class EUtilityClientLane : std::uint8_t { Lifecycle, Command, Capture, Observation, Count };

class FUtilityClientGate
{
public:
	explicit FUtilityClientGate(std::atomic_flag& InGate) noexcept : Gate(InGate), bHeld(!Gate.test_and_set(std::memory_order_acquire)) {}
	~FUtilityClientGate() noexcept { if (bHeld) { Gate.clear(std::memory_order_release); } }
	[[nodiscard]] explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Gate;
	bool bHeld;
};

struct FUtilityClientAgent
{
	std::uint64_t Generation = 0;
	std::uint64_t RegisterOperation = 0;
	FUtilityRuntimeProfileLease Profile;
	AIRuntime::FUtilityRevisionKey Revision;
	std::array<std::uint32_t, AIRuntime::UtilityProtocolMaxFacts> Bindings{};
	std::uint32_t BindingCount = 0;
	FUtilityClientMirror Mirror;
	bool bUsed = false;
	bool bFar = false;
	bool bRegisterSent = false;
	bool bRegisterFailed = false;
	bool bRemoveSent = false;
	bool bObservationSent = false;
};

struct FUtilityClientCommand
{
	FUtilityClientToken Token;
	std::uint64_t Operation = 0;
	AIRuntime::EUtilityCommand Kind = AIRuntime::EUtilityCommand::Wake;
	FUtilityRuntimeProfileLease Profile;
	AIRuntime::FUtilityRevisionKey Revision;
	std::array<FUtilityFactSample, AIRuntime::UtilityProtocolMaxFacts> Facts{};
	std::array<FUtilityTargetSample, AIRuntime::UtilityProtocolMaxTargets> Targets{};
	std::array<std::array<FUtilityFactSample, AIRuntime::UtilityProtocolMaxFacts>, AIRuntime::UtilityProtocolMaxTargets> TargetFacts{};
	std::uint32_t FactCount = 0;
	std::uint32_t TargetCount = 0;
	std::uint64_t TargetSequence = 0;
	std::uint64_t CaptureLocalGeneration = 0;
	bool bFar = false;
	bool bWake = false;
	bool bUsed = false;
};

struct FUtilityClientPending
{
	AITransport::FRequestTicket Ticket;
	FUtilityClientToken Token;
	AIRuntime::EUtilityCommand Kind = AIRuntime::EUtilityCommand::Wake;
	std::uint64_t Sequence = 0;
	std::uint64_t Operation = 0;
	std::uint64_t Incarnation = 0;
	std::uint64_t CaptureLocalGeneration = 0;
	std::uint64_t CaptureServerGeneration = 0;
	std::uint32_t CaptureOffset = 0;
	bool bUsed = false;
	bool bAutomatic = false;
};

struct FUtilityClientCapture
{
	std::array<std::byte, AIRuntime::MaxUtilityCaptureBytes> Bytes{};
	AIRuntime::FUtilityCaptureArtifact Artifact;
	FUtilityClientCaptureState View;
	std::uint64_t AgentGeneration = 0;
	std::uint64_t PendingGeneration = 0;
	std::uint64_t NextReadPump = 0;
	std::uint32_t AgentSlot = UtilityClientNoSlot;
	bool bChunkSent = false;
	bool bReleaseQueued = false;
	bool bUsed = false;
};

struct FUtilityClientState
{
	FUtilityClientState() noexcept = default;
	FUtilityClientConfig Config;
	FUtilityClientPorts Ports;
	AIRuntime::FUtilityRevisionPublisher Publisher;
	RuntimeSupport::TShared<AIRuntime::FUtilityCatalogState> Profiles;
	RuntimeSupport::FBuffer<FUtilityClientAgent> Agents;
	RuntimeSupport::FBuffer<FUtilityClientCommand> Outbox;
	RuntimeSupport::FBuffer<FUtilityClientPending> Pending;
	RuntimeSupport::FBuffer<FUtilityClientCapture> Captures;
	RuntimeSupport::FBuffer<std::byte> SnapshotScratch;
	std::array<std::byte, AITransport::MaxInlinePayloadBytes> PayloadScratch{};
	std::atomic_uint64_t* Mailboxes = nullptr;
	std::atomic_bool* CloseRequested = nullptr;
	AITransport::FRequestBinding Binding;
	std::uint64_t Identity = 0;
	std::uint64_t Sequence = 0;
	std::uint64_t SnapshotRevision = 0;
	std::uint64_t PumpOrdinal = 0;
	std::uint64_t NextCaptureGeneration = 1;
	std::uint32_t AgentCursor = 0;
	std::uint32_t CaptureCursor = 0;
	EUtilityClientLane NextLane = EUtilityClientLane::Lifecycle;
	bool bClosed = false;

	[[nodiscard]] bool Valid(FUtilityClientToken Token) const noexcept;
	[[nodiscard]] bool Retiring(std::uint32_t Slot) const noexcept;
	[[nodiscard]] FUtilityClientCapture* Capture(std::uint32_t Slot) noexcept;
	[[nodiscard]] const FUtilityClientCapture* Capture(std::uint32_t Slot) const noexcept;
	[[nodiscard]] std::uint32_t PendingCount() const noexcept;
	[[nodiscard]] FUtilityClientResult CacheProfile(const FUtilityRuntimeProfileLease& Profile,
		AIRuntime::FUtilityCatalogTransaction& Out) noexcept;
	[[nodiscard]] FUtilityClientResult Enqueue(FUtilityClientToken Token, AIRuntime::FUtilityCommandView Command,
		const FUtilityRuntimeProfileLease& Profile, std::uint64_t Operation, std::uint64_t CaptureGeneration = 0) noexcept;
	void DropAgent(std::uint32_t Slot) noexcept;
	void Receive(FUtilityClientPumpLimits Limits, FUtilityClientProgress& Progress) noexcept;
	void ApplyReply(FUtilityClientPending PendingRecord, const AIRuntime::FUtilityCommandReply& Reply, FUtilityClientProgress& Progress) noexcept;
	void ApplyCapture(const FUtilityClientPending& PendingRecord, const AIRuntime::FUtilityCommandReply& Reply) noexcept;
	[[nodiscard]] bool Submit(std::uint32_t Slot, AIRuntime::FUtilityCommandView Command, std::uint64_t Operation,
		bool bAutomatic, std::uint64_t CaptureGeneration, FUtilityClientProgress& Progress) noexcept;
	[[nodiscard]] bool SubmitLifecycle(FUtilityClientProgress& Progress) noexcept;
	[[nodiscard]] bool SubmitCommand(FUtilityClientProgress& Progress) noexcept;
	[[nodiscard]] bool SubmitCapture(FUtilityClientProgress& Progress) noexcept;
	[[nodiscard]] bool SubmitObservation(FUtilityClientProgress& Progress) noexcept;
};

[[nodiscard]] inline FUtilityClientResult UtilityClientPublication(AIRuntime::EUtilityPublicationStatus Status) noexcept
{
	return {Status == AIRuntime::EUtilityPublicationStatus::Ready ? EUtilityClientStatus::Ready
		: EUtilityClientStatus::PublicationFailure, AIRuntime::ERuntimeStatus::Ready, Status};
}
}
