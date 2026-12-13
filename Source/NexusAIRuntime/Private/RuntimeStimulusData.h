#pragma once
#include "RuntimeStimulusState.h"
#include "RuntimeStimulusWire.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t StimulusNoIndex = UINT32_MAX;
struct FRuntimeStimulusSource
{
	FAgentSourceKey Key;
	FStimulusCounters Counters;
	std::uint64_t SnapshotSequence = 0;
	std::uint32_t SnapshotBytes = 0, BusGeneration = 0, FrameEvents = 0, FramePayload = 0, FrameAmbient = 0;
	bool bUsed = false, bClosing = false, bBad = false;
	EStimulusDisposition Failure = EStimulusDisposition::Invalid;
};
struct FRuntimeStimulusEmitter
{
	std::uint64_t Id = 0, Generation = 0, Sequence = 0;
};
struct FRuntimeStimulusAmbientState
{
	std::uint64_t Id = 0, Generation = 0, Sequence = 0, StopEmissionTick = 0;
	FRuntimeStimulusAmbient Desired, Published;
	bool bDesired = false, bPublished = false, bRetired = false;
	std::array<std::byte, 123> LastInput{};
	std::uint32_t LastInputBytes = 0;
};
struct FRuntimeStimulusPlan
{
	FRuntimeRequestKey Key;
	FStimulusCommandView Command;
	std::array<std::byte, 123> Canonical{};
	std::span<const std::byte> Snapshot;
	std::uint32_t CanonicalBytes = 0, Source = 0, Event = StimulusNoIndex;
	EStimulusDisposition Disposition = EStimulusDisposition::Invalid;
	bool bCommitRecent = false;
};
struct FRuntimeStimulusPendingEvent
{
	FStimulusFrameEvent Value;
	std::uint32_t Source = 0, Plan = 0, Emitter = 0;
	bool bSelected = false;
};
struct FRuntimeStimulusPendingAmbient
{
	FStimulusFrameAmbient Value;
	std::uint32_t Source = 0, Ambient = 0;
};
struct FRuntimeStimulusRecent
{
	FAgentSourceKey Source;
	std::uint64_t Id = 0, Generation = 0, Sequence = 0;
	std::array<std::byte, 123> Canonical{};
	std::uint32_t CanonicalBytes = 0, PayloadOffset = 0, PayloadBytes = 0;
	std::uint8_t Namespace = 0;
};
struct FRuntimeStimulusBank
{
	std::uint64_t Tick = 0;
	std::uint32_t Bytes = 0, References = 0;
	bool bPublished = false;
};
struct FRuntimeStimulusPin
{
	FAgentSourceKey Source;
	FStimulusFramePin Value;
	std::uint64_t Expiry = 0;
	std::uint32_t Bank = StimulusNoIndex;
};
struct FRuntimeStimulusData
{
	FRuntimeStimulusConfig Config;
	StimulusBus::FStimulusBus Bus;
	RuntimeSupport::FBuffer<FRuntimeStimulusSource> Sources, WorkingSources;
	RuntimeSupport::FBuffer<FRuntimeStimulusEmitter> Emitters, WorkingEmitters;
	RuntimeSupport::FBuffer<FRuntimeStimulusAmbientState> Ambient, WorkingAmbient;
	RuntimeSupport::FBuffer<FRuntimeStimulusPlan> Plans;
	RuntimeSupport::FBuffer<FRuntimeStimulusPendingEvent> PendingEvents;
	RuntimeSupport::FBuffer<FRuntimeStimulusPendingAmbient> PendingAmbient;
	RuntimeSupport::FBuffer<FStimulusFrameEvent> FrameEvents;
	RuntimeSupport::FBuffer<FStimulusFrameAmbient> FrameAmbient;
	RuntimeSupport::FBuffer<FAgentSourceKey> FrameSources;
	RuntimeSupport::FBuffer<FRuntimeStimulusAmbient> DecodeAmbient, PlanAmbient;
	RuntimeSupport::FBuffer<FRuntimeStimulusRecent> Recent;
	RuntimeSupport::FBuffer<FRuntimeStimulusBank> Banks;
	RuntimeSupport::FBuffer<FRuntimeStimulusPin> Pins;
	RuntimeSupport::FBuffer<std::byte> RecentPayload, BankBytes, SnapshotCanonical, WorkingSnapshotCanonical, TempSnapshot;
	FRuntimeStimulusSeeds Seeds;
	std::uint64_t Tick = 0, TimeUs = 0;
	std::uint32_t RateNumerator = 0, RateDenominator = 0, Latest = StimulusNoIndex;
	std::uint32_t RecentHead = 0, RecentCount = 0, RecentPayloadTail = 0, RecentPayloadUsed = 0;
	bool bPristine = true, bStopped = false;

	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeStimulusConfig& Config, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeStimulusConfig& Config) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext& Context) noexcept;
	[[nodiscard]] ERuntimeStatus Intake(FStageContext& Context) noexcept;
	[[nodiscard]] EStimulusDisposition ValidateSourceGroup(FStageContext& Context, FAgentSourceKey Source) noexcept;
	void BuildAmbient(std::uint64_t& NextOrdinal) noexcept;
	void CommitAmbient() noexcept;
	void CommitRecent(const FRuntimeStimulusPlan& Plan) noexcept;
	[[nodiscard]] EStimulusDisposition RecentDisposition(const FRuntimeStimulusPlan& Plan) const noexcept;
	[[nodiscard]] EStimulusDisposition ApplyAmbient(FRuntimeStimulusPlan& Plan) noexcept;
	[[nodiscard]] std::uint32_t FindSource(FAgentSourceKey Key, bool bCreate) noexcept;
	[[nodiscard]] std::uint32_t FindEmitter(std::uint32_t Source, std::uint64_t Id, bool bCreate) noexcept;
	[[nodiscard]] std::uint32_t FindAmbient(std::uint32_t Source, std::uint64_t Id, bool bCreate) noexcept;
	void CloseSource(FAgentSourceKey Key, std::uint64_t AtTick) noexcept;
	void ExpirePins() noexcept;
	void ClearBorrows() noexcept;
	[[nodiscard]] ERuntimeStatus Reply(FStageContext& Context, const FRuntimeRequestView& Request, FStimulusCommandReply& Value) noexcept;
};
[[nodiscard]] StimulusBus::FStimulusBusConfig RuntimeStimulusBusConfig(const FRuntimeStimulusConfig& Config) noexcept;
}
