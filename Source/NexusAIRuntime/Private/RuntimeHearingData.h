#pragma once
#include "RuntimeHearingState.h"
#include "Hearing/Hearing.h"
#include "Hearing/Data/Structs/HearingSound.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
struct FHearingOwnedSource
{
	FAgentSourceKey Key;
	bool bUsed = false;
};
struct FHearingOwnedListener
{
	FHearingListenerKey Key;
	bool bUsed = false;
};
struct FHearingOwnedSample
{
	FHearingListenerKey Listener;
	FHearingListenerSample Value;
	bool bUsed = false;
};
struct FHearingOwnedFact
{
	FHearingListenerKey Listener;
	FStimulusLogicalKey Sound;
	std::uint64_t InitialRevision = 0;
	Hearing::FHearingPathFacts Path;
	bool bUsed = false;
};
struct FHearingOwnedResult
{
	FHearingTerminalResult Value;
	bool bUsed = false, bTerminal = false;
};
struct FHearingOwnedWork
{
	FStimulusLogicalKey SoundKey;
	FHearingListenerKey Listener;
	Hearing::FHearingSound Sound;
	Hearing::FHearingPosition InitialPosition;
	Hearing::FHearingPropagationResult Propagation;
	Hearing::FHearingPathFacts Path;
	std::uint64_t ExpiryTick = 0, InitialRevision = 0, InitialSampleTimeUs = 0;
	std::uint32_t ResultSlot = 0;
	bool bUsed = false, bHasFacts = false, bEvaluated = false;
};
struct FHearingFrameCancel
{
	FStimulusLogicalKey Sound;
	FHearingListenerKey Listener;
	bool bAllListeners = false;
};
struct FHearingReadyPair
{
	std::size_t Work = 0, Sample = 0;
};
struct FRuntimeHearingData
{
	FRuntimeHearingConfig Config;
	FRuntimeHearingSeeds Seeds;
	FHearingCounters Counters;
	Hearing::FHearing Evaluator;
	std::uint64_t LastTick = 0;
	std::uint32_t Numerator = 0, Denominator = 0, WorkCursor = 0;
	bool bClosed = false, bPristine = true;
	RuntimeSupport::FBuffer<FHearingOwnedSource> Sources;
	RuntimeSupport::FBuffer<FHearingOwnedListener> Listeners;
	RuntimeSupport::FBuffer<FHearingOwnedSample> History;
	RuntimeSupport::FBuffer<FHearingOwnedFact> Facts;
	RuntimeSupport::FBuffer<FHearingOwnedWork> Work;
	RuntimeSupport::FBuffer<FHearingOwnedResult> Results;
	RuntimeSupport::FBuffer<FHearingReadyPair> Ready;
	RuntimeSupport::FBuffer<FAgentSourceKey> InputSources, OutputSources;
	RuntimeSupport::FBuffer<FStimulusFrameEvent> InputEvents;
	RuntimeSupport::FBuffer<FStimulusFrameAmbient> InputAmbient;
	RuntimeSupport::FBuffer<FHearingGroupDisposition> Groups;
	RuntimeSupport::FBuffer<FHearingTerminalResult> NewResults;
	RuntimeSupport::FBuffer<FHearingFrameCancel> CancelledFrameSounds;
	RuntimeSupport::FBuffer<std::byte> FrameBytes;
	std::size_t GroupCount = 0, NewResultCount = 0, OutputSourceCount = 0, CancelledFrameCount = 0;
	void BeginFrame() noexcept;
	[[nodiscard]] FHearingCommandReply Command(FAgentSourceKey Source, const FHearingCommandView&, std::uint64_t Tick,
											   std::span<const FStimulusFrameEvent> CurrentEvents = {}) noexcept;
	void Intake(const FStimulusFrameView&) noexcept;
	void Process(std::uint64_t Tick) noexcept;
	void Terminal(std::size_t WorkIndex, EHearingDisposition Disposition, std::uint64_t Tick,
				  const FHearingListenerSample* Sample = nullptr) noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus Publish(FStageContext&) noexcept;
	[[nodiscard]] std::size_t FindListener(FHearingListenerKey) const noexcept;
	[[nodiscard]] const FHearingListenerSample* LatestSample(FHearingListenerKey) const noexcept;
	[[nodiscard]] bool AddSource(FAgentSourceKey) noexcept;
	void AddOutputSource(FAgentSourceKey) noexcept;
};
} // namespace Nexus::AIRuntime
