#pragma once

#include "BeliefPendingHearing.h"
#include "BeliefPendingVision.h"
#include "Beliefs/BeliefStatus.h"
#include "Perception/Beliefs/BeliefCaptureStatus.h"
#include "Perception/Beliefs/BeliefHostCounters.h"
#include "Perception/Beliefs/BeliefHostSettings.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Attention
{
struct FAttentionCognitive;
}
namespace Nexus::Vision
{
struct FVisionObservation;
}

namespace Nexus::Perception
{
struct FBeliefAcousticSample;
struct FBeliefHostFrame;

class FBeliefHostStorage final
{
public:
	FBeliefHostStorage() noexcept = default;

	[[nodiscard]] static Beliefs::EBeliefStatus Measure(
		const FBeliefHostSettings& Settings, std::size_t& OutBytes) noexcept;
	[[nodiscard]] bool TryPrepare(const FBeliefHostSettings& Settings, std::size_t Bytes) noexcept;
	[[nodiscard]] EBeliefCaptureStatus CaptureHearing(const FBeliefAcousticSample& Sample) noexcept;
	[[nodiscard]] bool CancelHearing(const FBeliefAcousticKey& Key) noexcept;
	[[nodiscard]] Beliefs::EBeliefStatus Stage(const FBeliefHostFrame& Frame) noexcept;
	void Commit(Beliefs::FBeliefTimeUs NowUs) noexcept;

	FBeliefHostSettings Settings{};
	FBeliefHostCounters Counters{};
	RuntimeSupport::FBuffer<Beliefs::FBeliefEvidence> Batch;
	Beliefs::FBeliefTimeUs LastAttemptUs = 0;

private:
	[[nodiscard]] bool Expired(Beliefs::FBeliefTimeUs SampleUs, Beliefs::FBeliefTimeUs NowUs) const noexcept;
	[[nodiscard]] FBeliefPendingHearing* FindHearing(const FBeliefAcousticKey& Key) noexcept;
	void PruneHearing(Beliefs::FBeliefTimeUs NowUs) noexcept;
	void MarkReleased(const Attention::FAttentionCognitive& Release, Beliefs::FBeliefTimeUs NowUs) noexcept;
	void AppendReadyHearing(Beliefs::FBeliefTimeUs NowUs) noexcept;
	[[nodiscard]] static bool LessHearing(const FBeliefPendingHearing& A, const FBeliefPendingHearing& B) noexcept;
	[[nodiscard]] static bool Localize(const FBeliefAcousticSample& Sample, Beliefs::FBeliefEvidence& Out) noexcept;
	[[nodiscard]] Beliefs::EBeliefStatus StageVision(const FBeliefHostFrame& Frame) noexcept;
	[[nodiscard]] bool ValidateVisualSamples() const noexcept;
	[[nodiscard]] static bool IsSameVisualSource(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept;
	[[nodiscard]] static bool IsSameVisualGeometry(
		const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept;
	[[nodiscard]] bool StageObservation(
		const Vision::FVisionObservation& Observation, Beliefs::FBeliefTimeUs NowUs) noexcept;
	[[nodiscard]] bool RetainObservation(FBeliefPendingVision Observation, std::uint64_t& NextOrdinal) noexcept;
	void AppendReadyVision() noexcept;
	[[nodiscard]] static bool LessPendingVision(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept;
	[[nodiscard]] static bool LessVisual(const FBeliefPendingVision& A, const FBeliefPendingVision& B) noexcept;

	RuntimeSupport::FBuffer<FBeliefPendingHearing> HearingCues;
	RuntimeSupport::FBuffer<FBeliefPendingVision> VisionRoutes;
	RuntimeSupport::FBuffer<FBeliefPendingVision> CandidateVision;
	RuntimeSupport::FBuffer<FBeliefPendingVision> VisualInput;
	std::uint64_t NextVisionOrdinal = 0;
};
}
