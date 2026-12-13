#pragma once

#include "BeliefAssociationGrid.h"
#include "BeliefEvidenceIndex.h"
#include "BeliefParticleAdmission.h"
#include "BeliefState.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefStatus.h"

#include <array>
#include <optional>
#include <span>

namespace Nexus::Beliefs
{
class IBeliefNavigation;
struct FBeliefUpdate;

class FBeliefStorage final
{
public:
	FBeliefStorage() noexcept = default;

	[[nodiscard]] static EBeliefStatus Measure(const FBeliefSettings& Settings, std::size_t& OutBytes) noexcept;
	[[nodiscard]] bool TryPrepare(FBeliefAudienceId InAudience, const FBeliefSettings& InSettings, std::size_t Bytes,
		const FBeliefStorage* Previous) noexcept;
	[[nodiscard]] EBeliefStatus Update(const FBeliefUpdate& Update) noexcept;
	[[nodiscard]] EBeliefStatus ResetForAudience(FBeliefAudienceId InAudience) noexcept;
	[[nodiscard]] const FBeliefState& GetActive() const noexcept { return States[Active]; }

private:
	static constexpr double MaxPositionM = 1.0e9;
	static constexpr double MaxSigmaM = 1.0e9;
	static constexpr double MinSigmaM = 0.001;
	static constexpr std::size_t MaxTrackSlots = 4096;
	static constexpr std::size_t MaxInputRows = 4096;
	static constexpr std::size_t MaxStoredRows = 65536;
	static constexpr std::size_t MaxTransitionRows = 65536;

	static constexpr std::size_t MaxParticlesPerTrack = 64;
	static constexpr std::size_t MaxNavNeighbours = 8;

	[[nodiscard]] static bool ValidateFilter(const FBeliefSettings& Settings) noexcept;
	[[nodiscard]] static bool ValidateParticles(const FBeliefParticleSettings& Settings) noexcept;
	[[nodiscard]] static bool ValidateCoverageLimits(const FBeliefCoverageSettings& Limits) noexcept;
	[[nodiscard]] EBeliefStatus StageCoverage(const FBeliefUpdate& Update) noexcept;
	[[nodiscard]] EBeliefStatus ApplyCoverage(FBeliefState& Candidate, const IBeliefNavigation* Navigation) noexcept;
	void PruneCoverage(FBeliefState& Candidate) const noexcept;
	[[nodiscard]] EBeliefStatus AdmitCoverage(
		FBeliefState& Candidate, const FBeliefCoverageSample& Sample, const IBeliefNavigation& Navigation) noexcept;
	[[nodiscard]] bool ApplyCoverageToTrack(FBeliefState& Candidate, FBeliefTrackRecord& Record,
		const FBeliefCoverageSample& Sample, const IBeliefNavigation& Navigation) noexcept;
	void ReinjectOrExhaust(
		FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation) const noexcept;
	[[nodiscard]] static bool Covers(const FBeliefCoverageSample& Sample, const FBeliefNavLocation& Location) noexcept;
	[[nodiscard]] static bool LessCoverage(const FBeliefCoverageSample& A, const FBeliefCoverageSample& B) noexcept;
	[[nodiscard]] bool HasEligibleCoverageView(const FBeliefState& Candidate) const noexcept;
	void PublishReappearance(FBeliefState& Candidate, const IBeliefNavigation* Navigation) const noexcept;
	void CollectReappearance(
		FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation) const noexcept;
	[[nodiscard]] bool HasBoundary(
		FBeliefState& Candidate, const FBeliefNavLocation& From, const FBeliefNavLocation& Exit) const noexcept;
	[[nodiscard]] bool SupportsBoundary(FBeliefState& Candidate, const FBeliefCoverageSample& Origin,
		const FBeliefNavLocation& From, const FBeliefNavLocation& Exit) const noexcept;
	[[nodiscard]] static bool IsCurrentCoverage(
		const FBeliefState& Candidate, const FBeliefCoverageSample& Sample) noexcept;
	[[nodiscard]] bool FindExit(FBeliefState& Candidate, const IBeliefNavigation& Navigation,
		const FBeliefNavLocation& From, FBeliefNavLocation& Exit) const noexcept;
	static void AddReappearance(std::span<FBeliefReappearance> Out, FBeliefTrackRecord& Record,
		const FBeliefNavLocation& Exit, double Weight) noexcept;
	void BeginParticles(FBeliefState& Candidate, const IBeliefNavigation* Navigation) noexcept;
	void FinishParticles(FBeliefState& Candidate, const IBeliefNavigation* Navigation) noexcept;
	void ChooseParticleTracks(FBeliefState& Candidate, const IBeliefNavigation& Navigation) noexcept;
	void SeedParticles(FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation,
		double SpreadScale = 1.0) const noexcept;
	[[nodiscard]] bool PredictParticles(
		FBeliefState& Candidate, FBeliefTrackRecord& Record, const IBeliefNavigation& Navigation) const noexcept;
	[[nodiscard]] bool StepParticle(FBeliefState& Candidate, FBeliefTrackRecord& Record, FBeliefParticle& Particle,
		const IBeliefNavigation& Navigation) const noexcept;

	[[nodiscard]] static bool ReadNeighbours(const IBeliefNavigation& Navigation, const FBeliefNavLocation& From,
		std::span<FBeliefNavLocation> Buffer, std::span<const FBeliefNavLocation>& Out) noexcept;
	[[nodiscard]] static FBeliefNavLocation ChooseNeighbour(const FBeliefTrackRecord& Record,
		std::span<const FBeliefNavLocation> Neighbours, double Draw, const FBeliefNavLocation& From) noexcept;
	void ApplyParticleMeasurement(
		FBeliefState& Candidate, FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static double ParticleLikelihood(const FBeliefParticle& Particle, const FBeliefEvidence& Evidence,
		const FBeliefPosition& Estimate, double TravelM) noexcept;
	[[nodiscard]] static double WedgeLikelihood(
		const FBeliefWedge& Wedge, const FBeliefVector& PositionM, double TravelM) noexcept;
	[[nodiscard]] std::optional<double> ParticleTravelTolerance(const FBeliefState& Candidate,
		const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) const noexcept;
	[[nodiscard]] static double Normalize(std::span<FBeliefParticle> Particles) noexcept;
	void Resample(std::span<FBeliefParticle> Particles, FBeliefTrackRecord& Record) noexcept;
	void PublishModes(FBeliefState& Candidate, const FBeliefState& Previous) const noexcept;
	void GroupModes(std::span<const FBeliefParticle> Particles, std::span<FBeliefMode> Out,
		FBeliefTrackRecord& Record) const noexcept;
	void ReleaseParticles(FBeliefState& Candidate, FBeliefTrackRecord& Record) const noexcept;
	void ReleaseAllParticles(FBeliefState& Candidate) const noexcept;
	[[nodiscard]] std::span<FBeliefParticle> GetParticles(
		FBeliefState& Candidate, const FBeliefTrackRecord& Record) const noexcept;
	[[nodiscard]] static bool LessParticleAdmission(
		const FBeliefParticleAdmission& A, const FBeliefParticleAdmission& B) noexcept;
	[[nodiscard]] static bool LessNavNode(const FBeliefNavLocation& A, const FBeliefNavLocation& B) noexcept;
	[[nodiscard]] static bool GreaterModeWeight(const FBeliefMode& A, const FBeliefMode& B) noexcept;
	[[nodiscard]] static bool HasRepresentedGroup(
		std::span<const FBeliefMode> Selected, const FBeliefMode& Group, bool bByRegion) noexcept;
	[[nodiscard]] static bool IsNavLocationValid(const FBeliefNavLocation& Location) noexcept;
	[[nodiscard]] static double RandomUnit(FBeliefTrackRecord& Record) noexcept;

	[[nodiscard]] EBeliefStatus StageEvidence(const FBeliefUpdate& Update) noexcept;
	[[nodiscard]] bool ValidateEvidence(const FBeliefEvidence& Evidence, FBeliefTimeUs NowUs) const noexcept;
	static void CanonicalizeCoordinates(FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static FBeliefVector CanonicalizeZero(const FBeliefVector& Position) noexcept;
	[[nodiscard]] static bool IsPositionValid(const FBeliefVector& Position) noexcept;
	[[nodiscard]] static bool IsWedgeValid(const FBeliefWedge& Wedge) noexcept;
	[[nodiscard]] static bool LessEvidence(const FBeliefEvidence& A, const FBeliefEvidence& B) noexcept;
	[[nodiscard]] static bool IsSameSample(const FBeliefRetainedEvidence& A, const FBeliefRetainedEvidence& B) noexcept;
	void PruneSeen(FBeliefState& Candidate) const noexcept;
	[[nodiscard]] EBeliefStatus Admit(FBeliefState& Candidate, const FBeliefEvidence& Evidence) noexcept;

	void BuildAssociationGrid(const FBeliefState& Candidate) noexcept;
	void IndexAssociationTrack(const FBeliefTrackRecord& Record) noexcept;
	[[nodiscard]] std::size_t AssociationBin(double PositionX) const noexcept;
	[[nodiscard]] EBeliefStatus Associate(FBeliefState& Candidate, const FBeliefEvidence& Evidence) noexcept;
	void ApplyRepeatedVisual(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept;
	[[nodiscard]] double Score(FBeliefState& Candidate, const FBeliefTrackRecord& Record,
		const FBeliefEvidence& Evidence, const FBeliefPosition& Measurement) const noexcept;
	[[nodiscard]] double ParticleScore(FBeliefState& Candidate, const FBeliefTrackRecord& Record,
		const FBeliefEvidence& Evidence, const FBeliefPosition& Measurement) const noexcept;
	[[nodiscard]] static bool IsSameVisualRoute(
		const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static bool IsSameVisualSample(
		const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static bool IsVisual(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static bool IsStrongVisual(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static EBeliefProvenance GetProvenance(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static EBeliefProvenance Combine(EBeliefProvenance A, EBeliefProvenance B) noexcept;

	[[nodiscard]] EBeliefStatus AddTrack(FBeliefState& Candidate, const FBeliefEvidence& Evidence) noexcept;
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
	FBeliefEvidenceIndex EvidenceIndex;
	FBeliefAssociationGrid AssociationGrid;
	RuntimeSupport::FBuffer<FBeliefParticleAdmission> ParticlePriority;
	RuntimeSupport::FBuffer<FBeliefParticle> ResampleScratch;
	RuntimeSupport::FBuffer<FBeliefCoverageSample> CoverageInput;
};
}
