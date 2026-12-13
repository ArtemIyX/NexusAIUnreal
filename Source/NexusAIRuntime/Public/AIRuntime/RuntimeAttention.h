#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeAgents.h"
#include "AIRuntime/RuntimeHearing.h"
#include "Attention/AttentionProfileLease.h"
#include "Attention/Data/Structs/AttentionCategory.h"
#include "Attention/Data/Structs/AttentionLatency.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"
#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Enums/AttentionQuadrant.h"
#include <array>
namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t AttentionStageId = 6, BeliefsStageId = 7;
inline constexpr std::uint32_t AttentionCommandSchema = 360, AttentionReplySchema = 361, AttentionFrameSchema = 362;
struct FRuntimeAudienceKey
{
	FAgentSourceKey Source;
	std::uint64_t Id = 0, Incarnation = 0;
	bool operator==(const FRuntimeAudienceKey&) const = default;
};
struct FRuntimeCueKey
{
	FRuntimeAudienceKey Audience;
	std::uint64_t Ordinal = 0;
	bool operator==(const FRuntimeCueKey&) const = default;
};
enum class ECognitionDisposition : std::uint8_t
{
	Ready,
	Pending,
	Duplicate,
	Capacity,
	StaleAudience,
	Forbidden,
	NotFound,
	Cancelled,
	AlreadyDelivered,
	Invalid,
	Unsupported,
	IdentityExhausted
};
enum class EBeliefAbsenceAuthority : std::uint8_t
{
	None,
	ConfirmedSearch
};
using FRuntimeAttentionProfile = Attention::FAttentionProfileLease;
struct FRuntimeAttentionConfig
{
	bool bEnabled = false;
	std::uint32_t MaxSources = 4, MaxAudiences = 8, MaxAudiencesPerSource = 2;
	std::uint32_t InputPerAudience = 64, ReflexPerAudience = 16, CognitivePerAudience = 16, RetainedCuesPerAudience = 64;
	std::uint32_t HearingInputReceptions = 128, HearingInputGroups = 1024, HearingInputSources = 4;
	std::uint32_t MaxInputBytes = 65536, MaxPublicationBytes = 65536;
	std::uint64_t MaxReservedBytes = 16ULL * 1024 * 1024;
	FRuntimeAttentionProfile Profile;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeAttentionConfig&) const noexcept;
};
struct FRuntimeCognitionSeeds
{
	std::uint64_t NextAudience = 1, NextCue = 1, NextVisionEvidence = 1;
	bool operator==(const FRuntimeCognitionSeeds&) const = default;
};
struct FRuntimeAttentionSample
{
	std::uint64_t Tick = 0;
	Attention::EAttentionTier Tier = Attention::EAttentionTier::Near;
	double Arousal = 0, FocusStrength = 0, CognitiveLoad = 0;
	double ReflexDelayFactor = 1.0 / 3.0, CognitiveDelayFactor = 3.0 / 14.0;
	std::optional<Attention::FAttentionDirection> FocusDirection, Heading;
};
enum class ERuntimeAttentionCommand : std::uint8_t
{
	RegisterAudience,
	UpdateAttention,
	BindHearing,
	CancelCue,
	CancelSound,
	ReleaseCue,
	RemoveAudience,
	ReadCue,
	ReadCounters
};
struct FRuntimeAttentionCommand
{
	ERuntimeAttentionCommand Kind = ERuntimeAttentionCommand::ReadCounters;
	FRuntimeAudienceKey Audience;
	FHearingListenerKey HearingListener;
	FRuntimeAttentionSample Sample;
	FRuntimeCueKey Cue;
	FStimulusLogicalKey Sound;
	EBeliefAbsenceAuthority AbsenceAuthority = EBeliefAbsenceAuthority::None;
};
struct FRuntimeAttentionReflex
{
	FRuntimeCueKey Cue;
	std::uint64_t ArrivalUs = 0, ReadyUs = 0;
	Attention::EAttentionBand Band = Attention::EAttentionBand::None;
	Attention::EAttentionQuadrant Quadrant = Attention::EAttentionQuadrant::Unknown;
	double Salience = 0;
	bool bMayInterrupt = false;
};
// Emitted once when attention is ready. Pending does not imply a Beliefs commit;
// ReadCue retains the terminal outcome without emitting a second ready notice.
struct FRuntimeAttentionCognitive
{
	FRuntimeCueKey Cue;
	std::uint64_t ArrivalUs = 0, ReadyUs = 0;
	Attention::EAttentionBand Band = Attention::EAttentionBand::None;
	double Salience = 0;
	ECognitionDisposition Disposition = ECognitionDisposition::Pending;
};
struct FRuntimeCueRecord
{
	FRuntimeCueKey Key;
	FStimulusLogicalKey Sound;
	FHearingListenerKey HearingListener;
	std::uint64_t HearingResult = 0, SampleUs = 0, ArrivalUs = 0, ReceptionUs = 0;
	Hearing::FHearingCategoryId AcousticCategory = 0;
	ECognitionDisposition Disposition = ECognitionDisposition::Pending;
	bool bHasReflex = false, bHasCognitive = false, bCommitted = false;
	FRuntimeAttentionReflex Reflex;
	FRuntimeAttentionCognitive Cognitive;
};
struct FRuntimeCognitionCounters
{
	std::uint64_t Captured = 0, Rejected = 0, Capacity = 0, Cancelled = 0, Delivered = 0, Pending = 0, Failures = 0;
};
struct FRuntimeAttentionReply
{
	ERuntimeAttentionCommand Kind = ERuntimeAttentionCommand::ReadCounters;
	ECognitionDisposition Disposition = ECognitionDisposition::Invalid;
	std::uint64_t Tick = 0;
	FRuntimeAudienceKey Audience;
	FRuntimeCueRecord Cue;
	FRuntimeCognitionCounters Counters;
};
struct FRuntimeCueAdmission
{
	FRuntimeCueKey Cue;
	ECognitionDisposition Disposition = ECognitionDisposition::Invalid;
};
struct FRuntimeAttentionFrame
{
	std::uint64_t Tick = 0;
	FRuntimeCognitionCounters Counters;
	std::span<const FRuntimeCueAdmission> Admissions;
	std::span<const FRuntimeAttentionReflex> Reflex;
	std::span<const FRuntimeAttentionCognitive> Cognitive;
};
struct FRuntimeAttentionFrameScratch
{
	std::span<FRuntimeCueAdmission> Admissions;
	std::span<FRuntimeAttentionReflex> Reflex;
	std::span<FRuntimeAttentionCognitive> Cognitive;
};
} // namespace Nexus::AIRuntime
