#pragma once

#include "BeliefState.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefStatus.h"

#include <array>

namespace Nexus::Beliefs
{
struct FBeliefUpdate;

class FBeliefStorage final
{
public:
	FBeliefStorage() noexcept = default;

	[[nodiscard]] static EBeliefStatus Measure(const FBeliefSettings& Settings, std::size_t& OutBytes) noexcept;
	[[nodiscard]] bool TryPrepare(FBeliefAudienceId InAudience, const FBeliefSettings& InSettings, std::size_t Bytes,
		const FBeliefStorage* Previous) noexcept;
	[[nodiscard]] EBeliefStatus Update(const FBeliefUpdate& Update) noexcept;
	[[nodiscard]] const FBeliefState& GetActive() const noexcept { return States[Active]; }

private:
	static constexpr double MaxPositionM = 1.0e9;
	static constexpr double MaxSigmaM = 1.0e9;
	static constexpr double MinSigmaM = 0.001;
	static constexpr std::size_t MaxTrackSlots = 4096;
	static constexpr std::size_t MaxInputRows = 4096;
	static constexpr std::size_t MaxStoredRows = 65536;
	static constexpr std::size_t MaxTransitionRows = 65536;

	[[nodiscard]] static bool ValidateFilter(const FBeliefSettings& Settings) noexcept;

	[[nodiscard]] EBeliefStatus StageEvidence(const FBeliefUpdate& Update) noexcept;
	[[nodiscard]] bool ValidateEvidence(const FBeliefEvidence& Evidence, FBeliefTimeUs NowUs) const noexcept;
	static void CanonicalizeCoordinates(FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static FBeliefVector CanonicalizeZero(const FBeliefVector& Position) noexcept;
	[[nodiscard]] static bool IsPositionValid(const FBeliefVector& Position) noexcept;
	[[nodiscard]] static bool IsWedgeValid(const FBeliefWedge& Wedge) noexcept;
	[[nodiscard]] static bool LessEvidence(const FBeliefEvidence& A, const FBeliefEvidence& B) noexcept;
	[[nodiscard]] static bool IsSameSample(const FBeliefEvidence& A, const FBeliefEvidence& B) noexcept;
	void PruneSeen(FBeliefState& Candidate) const noexcept;
	[[nodiscard]] EBeliefStatus Admit(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept;

	[[nodiscard]] EBeliefStatus Associate(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept;
	void ApplyRepeatedVisual(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept;
	[[nodiscard]] double Score(const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence,
		const FBeliefPosition& Measurement) const noexcept;
	[[nodiscard]] static bool IsSameVisualRoute(
		const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static bool IsSameVisualSample(
		const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static bool IsVisual(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static bool IsStrongVisual(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static EBeliefProvenance GetProvenance(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static EBeliefProvenance Combine(EBeliefProvenance A, EBeliefProvenance B) noexcept;

	[[nodiscard]] EBeliefStatus AddTrack(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept;
	[[nodiscard]] static FBeliefPosition SeedPosition(const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] std::size_t SelectSlot(const FBeliefState& Candidate) const noexcept;
	void PublishTracks(FBeliefState& Candidate) const noexcept;
	static void Emit(FBeliefState& Candidate, const FBeliefTransition& Transition) noexcept;

	void ApplyMeasurement(
		FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence, FBeliefTimeUs NowUs) const noexcept;
	[[nodiscard]] FBeliefTrack Predict(const FBeliefTrackRecord& Record, FBeliefTimeUs AtUs) const noexcept;
	[[nodiscard]] FBeliefPosition PredictPosition(const FBeliefTrackRecord& Record, FBeliefTimeUs AtUs) const noexcept;
	[[nodiscard]] FBeliefVector EstimateVelocity(const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence,
		const FBeliefPosition& Measurement) const noexcept;
	[[nodiscard]] double AgeConfidence(const FBeliefTrackRecord& Record, FBeliefTimeUs AtUs) const noexcept;
	[[nodiscard]] double WeightEvidence(const FBeliefEvidence& Evidence, FBeliefTimeUs NowUs) const noexcept;
	[[nodiscard]] static double Seconds(FBeliefTimeUs Elapsed) noexcept;
	[[nodiscard]] static double DistanceSquared(const FBeliefVector& A, const FBeliefVector& B) noexcept;
	void ApplyVisual(
		FBeliefState& Candidate, FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) const noexcept;
	void AdvanceLifecycle(FBeliefState& Candidate) const noexcept;
	void AgeTrack(FBeliefState& Candidate, FBeliefTrackRecord& Record) const noexcept;
	static void SetState(FBeliefState& Candidate, FBeliefTrackRecord& Record, EBeliefTrackState State,
		EBeliefTransitionReason Reason) noexcept;
	void MergeRecognized(FBeliefState& Candidate) const noexcept;
	void MergeRecognizedTrack(FBeliefState& Candidate, FBeliefTrackRecord& Matched) const noexcept;
	[[nodiscard]] bool CanMerge(
		const FBeliefTrackRecord& A, const FBeliefTrackRecord& B, FBeliefTimeUs NowUs) const noexcept;
	[[nodiscard]] static bool PreferMergeSurvivor(const FBeliefTrackRecord& A, const FBeliefTrackRecord& B) noexcept;
	void CombineRecognizedTracks(
		FBeliefState& Candidate, FBeliefTrackRecord& Survivor, FBeliefTrackRecord& Other) const noexcept;

	FBeliefSettings Settings{};
	FBeliefAudienceId Audience = 0;
	FBeliefTimeUs SampleFloorUs = 0;
	bool bHasSampleFloor = false;
	std::array<FBeliefState, 2> States{};
	std::size_t Active = 0;
	RuntimeSupport::FBuffer<FBeliefEvidence> Input;
};
}
