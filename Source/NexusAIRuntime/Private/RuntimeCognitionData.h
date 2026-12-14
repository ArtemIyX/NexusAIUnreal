#pragma once
#include "RuntimeCognitionState.h"
#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "AIRuntime/RuntimeVisionProtocol.h"
#include "Attention/Attention.h"
#include "Attention/AttentionListener.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionListenerConfig.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Beliefs/Beliefs.h"
#include "Beliefs/BeliefCoverageSample.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
namespace Nexus::AIRuntime
{
struct FRuntimeCognitionCue
{
	FRuntimeCueRecord Value;
	Beliefs::FBeliefIntakeCueKey IntakeKey;
	std::optional<Beliefs::FBeliefWedge> Wedge;
	std::uint64_t ExpiryUs = 0;
	double SnrDb = 0, Confidence = 0;
	bool bUsed = false, bSubmitted = false, bBeliefCaptured = false;
};
struct FRuntimeCognitionAudience
{
	FRuntimeAudienceKey Key;
	FHearingListenerKey HearingListener;
	FRuntimeAttentionSample Sample;
	EBeliefAbsenceAuthority AbsenceAuthority = EBeliefAbsenceAuthority::None;
	std::uint32_t KernelGeneration = 1;
	std::uint64_t RegistrationUs = 0, VisionFenceDomain = 0, VisionFenceFrame = 0, BoundVisionEpoch = 0;
	bool bUsed = false;
	Attention::FAttentionListener Listener;
	Beliefs::FBeliefs Kernel;
	Beliefs::FBeliefIntake Intake;
	Beliefs::FBeliefNavigationLease Navigation;
	Beliefs::EBeliefStatus LastStatus = Beliefs::EBeliefStatus::NotPrepared;
	RuntimeSupport::FBuffer<FRuntimeCognitionCue> Cues;
	RuntimeSupport::FBuffer<Attention::FAttentionCue> Submit;
	RuntimeSupport::FBuffer<Attention::FAttentionReflex> Reflex;
	RuntimeSupport::FBuffer<Attention::FAttentionCognitive> Cognitive;
	RuntimeSupport::FBuffer<Beliefs::FBeliefIntakeRelease> Released;
	RuntimeSupport::FBuffer<Beliefs::FBeliefIntakeVisual> Visual;
	RuntimeSupport::FBuffer<Beliefs::FBeliefCoverageSample> Coverage;
	std::uint32_t CoverageCount = 0;
};
struct FRuntimeCognitionData
{
	FRuntimeAttentionConfig A;
	FRuntimeBeliefsConfig B;
	FRuntimeCognitionSeeds Seeds;
	std::uint64_t LastTick = 0, NowUs = 0, LastHearingRevision = 0;
	std::uint32_t Numerator = 0, Denominator = 0, NavigationPrefix = 0;
	bool bPristine = true, bClosed = false;
	FRuntimeBeliefNavigationCatalogState* Catalog = nullptr;
	Attention::FAttention Evaluator;
	RuntimeSupport::FBuffer<RuntimeSupport::TUnique<FRuntimeCognitionAudience>> Audiences;
	FRuntimeCognitionCounters Counters;
	RuntimeSupport::FBuffer<FAgentSourceKey> HearingSources;
	RuntimeSupport::FBuffer<FHearingGroupDisposition> HearingGroups;
	RuntimeSupport::FBuffer<FHearingTerminalResult> HearingReceptions;
	RuntimeSupport::FBuffer<Vision::FVisionObservation> VisionObservations;
	RuntimeSupport::FBuffer<Vision::FVisionTransition> VisionTransitions;
	FRuntimeVisionOutputView VisionFrame;
	RuntimeSupport::FBuffer<FRuntimeCueAdmission> Admissions;
	RuntimeSupport::FBuffer<FRuntimeAttentionReflex> ReflexOutput;
	RuntimeSupport::FBuffer<FRuntimeAttentionCognitive> CognitiveOutput;
	std::uint32_t AdmissionCount = 0, ReflexCount = 0, CognitiveCount = 0;
	RuntimeSupport::FBuffer<FRuntimeBeliefAudience> BeliefAudiences;
	RuntimeSupport::FBuffer<FRuntimeBeliefTrackRecord> Tracks;
	RuntimeSupport::FBuffer<Beliefs::FBeliefMode> Modes;
	RuntimeSupport::FBuffer<Beliefs::FBeliefReappearance> Reappearances;
	RuntimeSupport::FBuffer<FRuntimeBeliefTransition> Transitions;
	RuntimeSupport::FBuffer<std::byte> AttentionBytes, BeliefsBytes;
	[[nodiscard]] std::uint32_t Find(FRuntimeAudienceKey) const noexcept;
	[[nodiscard]] FRuntimeAttentionReply Command(FAgentSourceKey, const FRuntimeAttentionCommand&) noexcept;
	[[nodiscard]] FRuntimeBeliefsReply Command(FAgentSourceKey, const FRuntimeBeliefsCommand&) noexcept;
	void Retire(std::uint32_t) noexcept;
	void Cancel(FRuntimeCognitionAudience&, FRuntimeCognitionCue&) noexcept;
	void Prune() noexcept;
	void Capture(const FHearingFrameView&) noexcept;
	[[nodiscard]] ERuntimeStatus AttentionStep() noexcept;
	[[nodiscard]] ERuntimeStatus BeliefsStep() noexcept;
	[[nodiscard]] ERuntimeStatus ReadVision(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus ReadHearing(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus PublishAttention(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus PublishBeliefs(FStageContext&) noexcept;
};
[[nodiscard]] Attention::FAttentionProfile CognitionProfileView(const FRuntimeAttentionProfile&) noexcept;
} // namespace Nexus::AIRuntime
