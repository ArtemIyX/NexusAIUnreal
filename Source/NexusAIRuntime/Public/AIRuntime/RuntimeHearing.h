#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeStimulus.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingPathFacts.h"
#include "Hearing/Data/Structs/HearingReceptionSnapshot.h"
#include "Hearing/Data/Structs/HearingReceptionConfig.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"
#include "Hearing/Data/Structs/HearingLocalizationWedge.h"
#include <array>
#include <optional>

namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t HearingStageId = 4;
inline constexpr std::uint32_t HearingCommandSchema = 320, HearingReplySchema = 321, HearingFrameSchema = 322;
enum class EHearingPathPolicy : std::uint8_t
{
	RequireFacts,
	Flat
};
// Positions use metres/Z-up, SPL and losses use dB. Categories are immutable for a prepared session.
struct FRuntimeHearingConfig
{
	bool bEnabled = false;
	std::uint32_t MaxSources = 4, MaxListeners = 32, MaxListenersPerSource = 8;
	std::uint32_t MaxSampleHistoryPerListener = 256, MaxSampleAgeTicks = 140;
	std::uint32_t MaxPendingPairs = 256, MaxPathFacts = 256, MaxResults = 128, MaxResultsPerSource = 32;
	// Propagation work limits eligibility; only evaluated, due pairs with a valid receiver sample enter the sorted reception cohort.
	std::uint32_t WorkPerTick = 64, ArrivalsPerTick = 64, DefaultLifetimeTicks = 700, MaxLifetimeTicks = 7000;
	std::uint32_t MaxInputEvents = 256, MaxInputAmbientControls = 64, MaxFrameBytes = 65536;
	std::uint64_t MaxReservedBytes = 16ULL * 1024 * 1024;
	EHearingPathPolicy PathPolicy = EHearingPathPolicy::RequireFacts;
	Hearing::FHearingConfig Domain;
	Hearing::FHearingReceptionConfig Reception;
	std::array<Hearing::FHearingCategory, 256> Categories{};
	std::uint32_t CategoryCount = 0;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeHearingConfig& Other) const noexcept;
};
struct FRuntimeHearingSeeds
{
	std::uint64_t NextListener = 1, NextResult = 1;
	bool operator==(const FRuntimeHearingSeeds&) const = default;
};
// Logical managed identity; the authenticated request source, not payload data, selects its owning connection.
struct FHearingListenerKey
{
	FAgentSourceKey Source;
	std::uint64_t Id = 0, Incarnation = 0;
	bool operator==(const FHearingListenerKey&) const = default;
};
// The supplied tick is the actual sample time, never an update/reception timestamp.
struct FHearingListenerSample
{
	std::uint64_t Tick = 0, Revision = 0;
	Hearing::FHearingPosition Position;
	Hearing::FHearingReceptionSnapshot Reception;
};
struct FHearingAcousticPayload
{
	Hearing::FHearingCategoryId Category = 0;
	double SourceDbAtReference = 0;
};
enum class EHearingDisposition : std::uint8_t
{
	Ready,
	Pending,
	Invalid,
	UnknownListener,
	StaleListener,
	UnknownSound,
	UnknownResult,
	Capacity,
	Conflict,
	Duplicate,
	Closed,
	IdentityExhausted,
	AlreadyTerminal,
	Heard,
	Masked,
	OutOfRange,
	Cancelled,
	Expired,
	InvalidSound,
	UnknownCategory
};
// ReadResult copies without consumption. ReleaseResult explicitly returns its reserved owner credit.
struct FHearingTerminalResult
{
	std::uint64_t Ordinal = 0, TerminalTick = 0, InitialSampleRevision = 0, ReceptionSampleRevision = 0;
	// Receiver sample time remains distinct from geometry capture and terminal processing.
	std::uint64_t ReceptionSampleUs = 0;
	FStimulusLogicalKey Sound;
	FHearingListenerKey Listener;
	// Acoustic payload category; independent of the generic stimulus event category.
	Hearing::FHearingCategoryId AcousticCategory = 0;
	EHearingDisposition Disposition = EHearingDisposition::Invalid;
	Hearing::FHearingPropagationResult Propagation;
	Hearing::FHearingReceptionResult Reception;
	std::optional<Hearing::FHearingLocalizationWedge> Localization;
};
// Diagnostic totals saturate; listener/result identity counters instead reject exhaustion and never reuse an ordinal.
struct FHearingCounters
{
	std::uint64_t Accepted = 0, Heard = 0, Masked = 0, Cancelled = 0, Expired = 0;
	std::uint64_t Invalid = 0, Capacity = 0, Pending = 0;
	bool operator==(const FHearingCounters&) const = default;
};
enum class EHearingCommand : std::uint8_t
{
	RegisterListener,
	UpdateListener,
	RemoveListener,
	SetPathFacts,
	CancelSound,
	ReadResult,
	ReleaseResult,
	ReadCounters
};
struct FHearingCommandView
{
	EHearingCommand Kind = EHearingCommand::ReadCounters;
	std::uint64_t ListenerId = 0, ListenerIncarnation = 0, ResultOrdinal = 0, InitialSampleRevision = 0;
	FHearingListenerSample Sample;
	FStimulusLogicalKey Sound;
	Hearing::FHearingPathFacts Path;
};
struct FHearingCommandReply
{
	EHearingCommand Kind = EHearingCommand::ReadCounters;
	EHearingDisposition Disposition = EHearingDisposition::Invalid;
	std::uint64_t Tick = 0;
	FHearingListenerKey Listener;
	FHearingTerminalResult Result;
	FHearingCounters Counters;
};
struct FHearingGroupDisposition
{
	FStimulusLogicalKey Sound;
	FAgentSourceKey ListenerOwner;
	EHearingDisposition Disposition = EHearingDisposition::Invalid;
};
struct FHearingFrameView
{
	std::uint64_t Tick = 0;
	FHearingCounters Counters;
	std::span<const FAgentSourceKey> Sources;
	std::span<const FHearingGroupDisposition> Groups;
	// Reception evidence only; terminal cancellation/expiry/range outcomes remain in the owned read/release queue.
	std::span<const FHearingTerminalResult> Receptions;
};
struct FHearingFrameScratch
{
	std::span<FAgentSourceKey> Sources;
	std::span<FHearingGroupDisposition> Groups;
	std::span<FHearingTerminalResult> Receptions;
};
} // namespace Nexus::AIRuntime
