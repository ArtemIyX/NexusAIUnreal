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
		|| Settings.FreshVisionUs > Settings.MaxLatenessUs || !ValidateFilter(Settings)
		|| !ValidateParticles(Settings.Particles) || !ValidateCoverageLimits(Settings.Coverage))
	{
		return EBeliefStatus::InvalidSettings;
	}
	if (Settings.MaxPreparedBytes < sizeof(FBeliefStorage))
	{
		return EBeliefStatus::CapacityExceeded;
	}

	constexpr std::size_t StateCount = std::tuple_size_v<decltype(States)>;
	const FBeliefParticleSettings& Particles = Settings.Particles;
	const std::size_t ParticleTracks = Particles.MaxParticles == 0 ? 0 : Settings.MaxTracks;
	const std::size_t ResampleCount = Particles.MaxParticles == 0 ? 0 : Particles.PerTrack;
	const std::array<std::size_t, 11> Counts{Settings.MaxTracks, Settings.MaxRetainedEvidence, Settings.MaxTransitions,
		Settings.MaxEvidencePerUpdate, Particles.MaxParticles, Particles.MaxParticles / Particles.PerTrack,
		ParticleTracks, ResampleCount, Settings.Coverage.MaxSamplesPerUpdate, Settings.Coverage.MaxRetainedSamples,
		FBeliefEvidenceIndex::EntryCount(Settings.MaxRetainedEvidence)};
	const std::array<std::size_t, Counts.size()> Strides{
		StateCount
			* (sizeof(FBeliefTrackRecord) + sizeof(FBeliefTrack)
				+ FBeliefState::MaxModes * (sizeof(FBeliefMode) + sizeof(FBeliefReappearance))),
		StateCount * sizeof(FBeliefRetainedEvidence), StateCount * sizeof(FBeliefTransition), sizeof(FBeliefEvidence),
		StateCount * sizeof(FBeliefParticle), StateCount * sizeof(std::size_t), sizeof(FBeliefParticleAdmission),
		sizeof(FBeliefParticle), sizeof(FBeliefCoverageSample), StateCount * sizeof(FBeliefCoverageSample),
		sizeof(std::uint32_t)};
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

bool FBeliefStorage::ValidateFilter(const FBeliefSettings& Settings) noexcept
{
	const FBeliefFilterSettings& Filter = Settings.Filter;
	constexpr double MaxTuningFactor = 1000.0;
	constexpr double MaxDecaySeconds = 86400.0;
	return Filter.LostAfterUs > Settings.FreshVisionUs && Filter.StaleAfterUs > Filter.LostAfterUs
		&& Filter.RetireAfterUs > Filter.StaleAfterUs && Filter.MaxSpeedMps > 0.0
		&& Filter.MaxSpeedMps <= MaxTuningFactor && Filter.SigmaGrowthMps >= 0.0
		&& Filter.SigmaGrowthMps <= MaxTuningFactor && Filter.LostSigmaM >= MinSigmaM && Filter.LostSigmaM <= MaxSigmaM
		&& Filter.ConfidenceDecaySeconds > 0.0 && Filter.ConfidenceDecaySeconds <= MaxDecaySeconds
		&& Filter.TravelSigmas > 0.0 && Filter.TravelSigmas <= MaxTuningFactor
		&& Filter.MinimumLogLikelihood >= -MaxTuningFactor && Filter.MinimumLogLikelihood <= 0.0
		&& Filter.AmbiguityMargin >= 0.0 && Filter.AmbiguityMargin <= MaxTuningFactor && Filter.IdentityBonus >= 0.0
		&& Filter.IdentityBonus <= MaxTuningFactor && Filter.DescriptorBonus >= 0.0
		&& Filter.DescriptorBonus <= MaxTuningFactor && Filter.VisualContinuityBonus >= 0.0
		&& Filter.VisualContinuityBonus <= MaxTuningFactor && Filter.RecognizedMergeDistanceM >= 0.0
		&& Filter.RecognizedMergeDistanceM <= MaxPositionM;
}

bool FBeliefStorage::TryPrepare(const FBeliefAudienceId InAudience, const FBeliefSettings& InSettings,
	const std::size_t Bytes, const FBeliefStorage* const Previous) noexcept
{
	const FBeliefParticleSettings& Particles = InSettings.Particles;
	const std::size_t ParticleTracks = Particles.MaxParticles == 0 ? 0 : InSettings.MaxTracks;
	const std::size_t ResampleCount = Particles.MaxParticles == 0 ? 0 : Particles.PerTrack;
	if (!Input.TryReserve(InSettings.MaxEvidencePerUpdate) || !EvidenceIndex.TryPrepare(InSettings.MaxRetainedEvidence)
		|| !ParticlePriority.TryReserve(ParticleTracks) || !ResampleScratch.TryResize(ResampleCount)
		|| !CoverageInput.TryReserve(InSettings.Coverage.MaxSamplesPerUpdate))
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
