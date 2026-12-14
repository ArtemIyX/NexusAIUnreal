#pragma once

#include "Beliefs/BeliefStatus.h"
#include "Beliefs/BeliefTypes.h"
#include "Beliefs/BeliefsApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <cstddef>
#include <span>

namespace Nexus::Beliefs
{
struct FBeliefCounters;
struct FBeliefMode;
struct FBeliefReappearance;
struct FBeliefSettings;
struct FBeliefTrack;
struct FBeliefTrackHandle;
struct FBeliefTransition;
struct FBeliefUpdate;
class FBeliefStorage;

// Single-writer runtime for one audience. Handles are scoped to this instance.
class FBeliefs final
{
public:
	NEXUSBELIEFS_API FBeliefs() noexcept;
	NEXUSBELIEFS_API ~FBeliefs();
	FBeliefs(const FBeliefs&) = delete;
	FBeliefs& operator=(const FBeliefs&) = delete;

	[[nodiscard]] static NEXUSBELIEFS_API EBeliefStatus MeasurePreparation(
		const FBeliefSettings& Settings, std::size_t& OutBytes) noexcept;
	// Reprepare invalidates handles and views. Samples at or before the previous clock are then expired.
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus Prepare(
		FBeliefAudienceId Audience, const FBeliefSettings& Settings) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus ResetForAudience(FBeliefAudienceId Audience) noexcept;
	// Failures preserve the prior clock, tracks, handles, and views.
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus Update(const FBeliefUpdate& Update) noexcept;

	// Synchronize with updates and preparation. Copy data needed beyond the next successful mutation.
	[[nodiscard]] NEXUSBELIEFS_API std::span<const FBeliefTrack> GetTracks() const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API const FBeliefTrack* FindTrack(FBeliefTrackHandle Handle) const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API std::span<const FBeliefTransition> GetTransitions() const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API std::span<const FBeliefMode> GetModes(FBeliefTrackHandle Handle) const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API std::span<const FBeliefReappearance> GetReappearance(
		FBeliefTrackHandle Handle) const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API FBeliefCounters GetCounters() const noexcept;

private:
	RuntimeSupport::TUnique<FBeliefStorage> Storage;
};
}
