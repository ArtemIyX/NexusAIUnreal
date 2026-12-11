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

	[[nodiscard]] EBeliefStatus AddTrack(FBeliefState& Candidate, const FBeliefEvidence& Evidence) const noexcept;
	[[nodiscard]] static FBeliefPosition SeedPosition(const FBeliefEvidence& Evidence) noexcept;
	[[nodiscard]] static bool IsStrongVisual(EBeliefEvidenceKind Kind) noexcept;
	[[nodiscard]] static std::size_t SelectSlot(const FBeliefState& Candidate) noexcept;
	static void PublishTracks(FBeliefState& Candidate) noexcept;
	static void Emit(FBeliefState& Candidate, const FBeliefTransition& Transition) noexcept;

	FBeliefSettings Settings{};
	FBeliefAudienceId Audience = 0;
	FBeliefTimeUs SampleFloorUs = 0;
	bool bHasSampleFloor = false;
	std::array<FBeliefState, 2> States{};
	std::size_t Active = 0;
	RuntimeSupport::FBuffer<FBeliefEvidence> Input;
};
}
