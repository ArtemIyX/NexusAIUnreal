#pragma once
#include "AIRuntime/RuntimeAttention.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefIntake.h"
#include "Beliefs/BeliefNavigationSnapshot.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefReappearance.h"
#include "Beliefs/BeliefTransition.h"
#include "Beliefs/BeliefCounters.h"
#include "Foliage/Data/Enums/TransmittanceStatus.h"
namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t BeliefsCommandSchema = 370, BeliefsReplySchema = 371, BeliefsFrameSchema = 372;
inline constexpr std::size_t RuntimeBeliefMaxTrackModes = 32, RuntimeBeliefMaxTrackReappearances = 32;
enum class EBeliefHearingPolicy : std::uint8_t
{
	ThroughAttention,
	Immediate,
	Disabled
};
enum class EBeliefSolidFact : std::uint8_t
{
	Unknown,
	Blocked,
	Clear
};
enum class EBeliefAbsenceClaim : std::uint8_t
{
	None,
	ConfirmedSearch
};
// Physical evidence only. Registered audience authority independently controls absence claims.
struct FRuntimeBeliefCoverageFact
{
	FRuntimeAudienceKey Audience;
	Beliefs::FBeliefEvidenceKey Evidence;
	Beliefs::FBeliefNavigationKey Navigation;
	std::uint64_t Node = 0, Region = 0, SampleUs = 0;
	Beliefs::FBeliefVector CentreM;
	double RadiusM = 0;
	EBeliefSolidFact Solid = EBeliefSolidFact::Unknown;
	Foliage::ETransmittanceStatus ActualMediaStatus = Foliage::ETransmittanceStatus::Unavailable;
	std::uint64_t ActualMediaRevision = 0, ActualMediaSequence = 0;
	double Transmittance = 0;
	std::uint64_t ExpectedMediaRevision = 0;
	EBeliefAbsenceClaim AbsenceClaim = EBeliefAbsenceClaim::None;
};
struct FRuntimeBeliefsConfig
{
	bool bEnabled = false;
	std::uint32_t MaxSources = 4, MaxAudiences = 8, MaxAudiencesPerSource = 2;
	EBeliefHearingPolicy HearingPolicy = EBeliefHearingPolicy::ThroughAttention;
	Beliefs::FBeliefSettings Settings;
	Beliefs::FBeliefIntakeSettings Intake;
	std::uint32_t VisionInputObservations = 64, VisionInputTransitions = 640;
	std::uint32_t MaxInputBytes = 65536, MaxPublicationBytes = 262144;
	std::uint32_t CoveragePerAudience = 32;
	std::uint64_t MaxReservedBytes = 64ULL * 1024 * 1024;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeBeliefsConfig&) const noexcept;
};
enum class ERuntimeBeliefsCommand : std::uint8_t
{
	SelectNavigation,
	SubmitCoverage,
	ReadAudience,
	ReadTrack,
	ReadCounters,
	Common
};
struct FRuntimeBeliefsCommand
{
	ERuntimeBeliefsCommand Kind = ERuntimeBeliefsCommand::ReadCounters;
	FRuntimeAudienceKey Audience;
	Beliefs::FBeliefNavigationKey Navigation;
	FRuntimeBeliefCoverageFact Coverage;
	Beliefs::FBeliefTrackHandle Track;
	// Common lifecycle aliases are supported only when Attention is disabled.
	FRuntimeAttentionCommand Common;
};
struct FRuntimeBeliefTrackRecord
{
	FRuntimeAudienceKey Audience;
	Beliefs::FBeliefTrack Track;
	std::uint32_t ModeOffset = 0, ModeCount = 0, ReappearanceOffset = 0, ReappearanceCount = 0;
};
struct FRuntimeBeliefTransition
{
	FRuntimeAudienceKey Audience;
	Beliefs::FBeliefTransition Transition;
};
struct FRuntimeBeliefAudience
{
	FRuntimeAudienceKey Key;
	Beliefs::FBeliefNavigationKey Navigation;
	Beliefs::FBeliefCounters Counters;
	Beliefs::EBeliefStatus LastStatus = Beliefs::EBeliefStatus::NotPrepared;
};
struct FRuntimeBeliefsReply
{
	ERuntimeBeliefsCommand Kind = ERuntimeBeliefsCommand::ReadCounters;
	ECognitionDisposition Disposition = ECognitionDisposition::Invalid;
	std::uint64_t Tick = 0;
	FRuntimeAudienceKey Audience;
	FRuntimeAttentionReply Common;
	FRuntimeBeliefAudience State;
	Beliefs::FBeliefTrack Track;
	std::uint32_t ModeCount = 0, ReappearanceCount = 0;
	std::array<Beliefs::FBeliefMode, RuntimeBeliefMaxTrackModes> Modes{};
	std::array<Beliefs::FBeliefReappearance, RuntimeBeliefMaxTrackReappearances> Reappearances{};
};
struct FRuntimeBeliefsFrame
{
	std::uint64_t Tick = 0;
	std::span<const FRuntimeBeliefAudience> Audiences;
	std::span<const FRuntimeBeliefTrackRecord> Tracks;
	std::span<const Beliefs::FBeliefMode> Modes;
	std::span<const Beliefs::FBeliefReappearance> Reappearances;
	std::span<const FRuntimeBeliefTransition> Transitions;
};
struct FRuntimeBeliefsFrameScratch
{
	std::span<FRuntimeBeliefAudience> Audiences;
	std::span<FRuntimeBeliefTrackRecord> Tracks;
	std::span<Beliefs::FBeliefMode> Modes;
	std::span<Beliefs::FBeliefReappearance> Reappearances;
	std::span<FRuntimeBeliefTransition> Transitions;
};
} // namespace Nexus::AIRuntime
