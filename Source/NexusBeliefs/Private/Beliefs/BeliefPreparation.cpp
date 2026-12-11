#include "BeliefStorage.h"

#include <array>
#include <tuple>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefStorage::Measure(const FBeliefSettings& Settings, std::size_t& OutBytes) noexcept
{
	if (Settings.MaxTracks == 0 || Settings.MaxTracks > MaxTrackSlots || Settings.MaxEvidencePerUpdate == 0
		|| Settings.MaxEvidencePerUpdate > MaxInputRows || Settings.MaxRetainedEvidence == 0
		|| Settings.MaxRetainedEvidence > MaxStoredRows || Settings.MaxTransitions == 0
		|| Settings.MaxTransitions > MaxTransitionRows || Settings.MaxLatenessUs == 0
		|| Settings.FreshVisionUs > Settings.MaxLatenessUs)
	{
		return EBeliefStatus::InvalidSettings;
	}
	if (Settings.MaxPreparedBytes < sizeof(FBeliefStorage))
	{
		return EBeliefStatus::CapacityExceeded;
	}

	constexpr std::size_t StateCount = std::tuple_size_v<decltype(States)>;
	const std::array<std::size_t, 4> Counts{
		Settings.MaxTracks, Settings.MaxRetainedEvidence, Settings.MaxTransitions, Settings.MaxEvidencePerUpdate};
	const std::array<std::size_t, Counts.size()> Strides{StateCount * 2 * sizeof(FBeliefTrack),
		StateCount * sizeof(FBeliefEvidence), StateCount * sizeof(FBeliefTransition), sizeof(FBeliefEvidence)};
	std::size_t Remaining = Settings.MaxPreparedBytes - sizeof(FBeliefStorage);
	for (std::size_t Index = 0; Index < Counts.size(); ++Index)
	{
		if (Counts[Index] > Remaining / Strides[Index])
		{
			return EBeliefStatus::CapacityExceeded;
		}
		Remaining -= Counts[Index] * Strides[Index];
	}
	OutBytes = Settings.MaxPreparedBytes - Remaining;
	return EBeliefStatus::Ok;
}

bool FBeliefStorage::TryPrepare(const FBeliefAudienceId InAudience, const FBeliefSettings& InSettings,
	const std::size_t Bytes, const FBeliefStorage* const Previous) noexcept
{
	if (!Input.TryReserve(InSettings.MaxEvidencePerUpdate))
	{
		return false;
	}
	for (FBeliefState& State : States)
	{
		if (!State.TryPrepare(InSettings))
		{
			return false;
		}
		State.Counters.PreparedBytes = Bytes;
	}
	Settings = InSettings;
	Audience = InAudience;
	if (Previous != nullptr)
	{
		const FBeliefState& Old = Previous->GetActive();
		States[Active].LastGeneration = Old.LastGeneration;
		States[Active].NowUs = Old.NowUs;
		States[Active].bHasUpdated = Old.bHasUpdated;
		bHasSampleFloor = Old.bHasUpdated;
		SampleFloorUs = Old.NowUs;
	}
	return true;
}
}
