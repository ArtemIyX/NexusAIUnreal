#include "BeliefStorage.h"

#include "BeliefTrace.h"

#include "Beliefs/BeliefNavigation.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace Nexus::Beliefs
{
bool FBeliefStorage::ValidateParticles(const FBeliefParticleSettings& Limits) noexcept
{
	constexpr std::size_t MaxPreparedParticles = 65'536;
	constexpr std::size_t MaxWork = 1'048'576;
	constexpr std::size_t MaxCatchup = 64;
	constexpr FBeliefTimeUs MaxIntervalUs = 60'000'000;
	return Limits.PerTrack > 0 && Limits.PerTrack <= MaxParticlesPerTrack && Limits.MaxParticles <= MaxPreparedParticles
		&& Limits.MaxParticles % Limits.PerTrack == 0 && Limits.MaxNavQueries > 0 && Limits.MaxNavQueries <= MaxWork
		&& Limits.MaxParticleWork > 0 && Limits.MaxParticleWork <= MaxWork && Limits.MaxCatchupSteps > 0
		&& Limits.MaxCatchupSteps <= MaxCatchup && Limits.IntervalUs > 0 && Limits.IntervalUs <= MaxIntervalUs
		&& Limits.ProjectionRadiusM > 0.0 && Limits.ProjectionRadiusM <= MaxPositionM && Limits.StayProbability >= 0.0
		&& Limits.StayProbability <= 1.0 && Limits.ResampleFraction > 0.0 && Limits.ResampleFraction <= 1.0;
}

void FBeliefStorage::BeginParticles(FBeliefState& Candidate, const IBeliefNavigation* const Navigation) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_ParticlePrediction);
	const FBeliefTimer Prediction(Candidate.bMeasuresTiming ? &Candidate.Timing.PredictionNs : nullptr);
	const std::uint64_t Revision = Navigation != nullptr ? Navigation->Revision() : 0;
	if (Revision != Candidate.NavigationRevision)
	{
		ReleaseAllParticles(Candidate);
		Candidate.NavigationRevision = Revision;
	}
	if (Revision == 0 || Navigation == nullptr || Candidate.BlockOwners.empty())
	{
		return;
	}
	ParticlePriority.clear();
	for (const std::size_t Owner : Candidate.BlockOwners)
	{
		if (Owner == Candidate.Slots.size())
		{
			continue;
		}
		FBeliefTrackRecord& Record = Candidate.Slots[Owner];
		if (Record.Filtered.State != EBeliefTrackState::Lost)
		{
			ReleaseParticles(Candidate, Record);
		}
		else if (Candidate.NowUs - Record.ParticleTimeUs >= Settings.Particles.IntervalUs)
		{
			ParticlePriority.push_back({Owner, 0.0});
		}
	}
	std::sort(ParticlePriority.begin(), ParticlePriority.end(), LessParticleAdmission);
	for (const FBeliefParticleAdmission& Due : ParticlePriority)
	{
		FBeliefTrackRecord& Record = Candidate.Slots[Due.TrackSlot];
		if (!PredictParticles(Candidate, Record, *Navigation))
		{
			Record.NavMissRevision = Revision;
			ReleaseParticles(Candidate, Record);
		}
	}
}

void FBeliefStorage::FinishParticles(FBeliefState& Candidate, const IBeliefNavigation* const Navigation) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_ParticleAdmission);
	if (Navigation != nullptr && Candidate.NavigationRevision != 0 && !Candidate.BlockOwners.empty()
		&& Candidate.NavigationRevision == Navigation->Revision())
	{
		ChooseParticleTracks(Candidate, *Navigation);
	}
	if (Navigation == nullptr || Candidate.NavigationRevision != Navigation->Revision())
	{
		ReleaseAllParticles(Candidate);
		Candidate.NavigationRevision = 0;
	}
}

void FBeliefStorage::ChooseParticleTracks(FBeliefState& Candidate, const IBeliefNavigation& Navigation) noexcept
{
	ParticlePriority.clear();
	for (FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.Filtered.State == EBeliefTrackState::Lost && Record.NavMissRevision != Candidate.NavigationRevision)
		{
			ParticlePriority.push_back({Record.Filtered.Handle.Slot, AgeConfidence(Record, Candidate.NowUs)});
		}
		else
		{
			ReleaseParticles(Candidate, Record);
		}
	}
	std::sort(ParticlePriority.begin(), ParticlePriority.end(), LessParticleAdmission);
	const std::size_t Chosen = (std::min)(ParticlePriority.size(), Candidate.BlockOwners.size());
	for (std::size_t Index = Chosen; Index < ParticlePriority.size(); ++Index)
	{
		ReleaseParticles(Candidate, Candidate.Slots[ParticlePriority[Index].TrackSlot]);
		++Candidate.Counters.ParticlePoolFallbacks;
	}
	for (std::size_t Index = 0; Index < Chosen; ++Index)
	{
		FBeliefTrackRecord& Record = Candidate.Slots[ParticlePriority[Index].TrackSlot];
		if (!Record.ParticleBlock)
		{
			SeedParticles(Candidate, Record, Navigation);
		}
	}
}

void FBeliefStorage::SeedParticles(FBeliefState& Candidate, FBeliefTrackRecord& Record,
	const IBeliefNavigation& Navigation, const double SpreadScale) const noexcept
{
	const FBeliefParticleSettings& Limits = Settings.Particles;
	const std::size_t Free = Candidate.Slots.size();
	std::size_t* const Owner = std::find(Candidate.BlockOwners.begin(), Candidate.BlockOwners.end(), Free);
	if (Owner == Candidate.BlockOwners.end() || Limits.PerTrack > Limits.MaxNavQueries - Candidate.Counters.NavQueries
		|| Limits.PerTrack > Limits.MaxParticleWork - Candidate.Counters.ParticleWork)
	{
		++Candidate.Counters.ParticlePoolFallbacks;
		return;
	}

	const std::size_t Block = static_cast<std::size_t>(Owner - Candidate.BlockOwners.begin());
	const FBeliefPosition Prior = PredictPosition(Record, Candidate.NowUs);
	const double ProjectionLimit = (std::min)(MaxPositionM, Limits.ProjectionRadiusM * SpreadScale);
	const double Spread = (std::min)(Prior.SigmaM * SpreadScale, ProjectionLimit);
	Record.RandomState = Limits.Seed ^ std::rotl(Audience, 17) ^ std::rotl(Candidate.NavigationRevision, 31)
					   ^ Record.Filtered.Handle.Generation ^ Record.Filtered.LatestSampleUs
					   ^ std::rotl(static_cast<std::uint64_t>(Record.ReinjectionCount), 9);
	for (std::size_t Index = 0; Index < Limits.PerTrack; ++Index)
	{
		const double FirstX = RandomUnit(Record);
		const double OffsetX = (FirstX + RandomUnit(Record) - 1.0) * Spread;
		const double FirstY = RandomUnit(Record);
		const double OffsetY = (FirstY + RandomUnit(Record) - 1.0) * Spread;
		const FBeliefVector Point{Prior.MeanM.X + OffsetX, Prior.MeanM.Y + OffsetY, Prior.MeanM.Z};
		FBeliefNavLocation Projected;
		++Candidate.Counters.NavQueries;
		++Candidate.Counters.ParticleWork;
		if (Navigation.Project(Point, ProjectionLimit, Projected) != EBeliefNavigationStatus::Available
			|| !IsNavLocationValid(Projected) || Projected.Destination != 0
			|| DistanceSquared(Point, Projected.PositionM) > ProjectionLimit * ProjectionLimit)
		{
			++Candidate.Counters.NavFallbacks;
			Record.NavMissRevision = Candidate.NavigationRevision;
			return;
		}
		Candidate.Particles[Block * Limits.PerTrack + Index] = {Projected, 1.0 / static_cast<double>(Limits.PerTrack)};
	}

	*Owner = Record.Filtered.Handle.Slot;
	Record.ParticleBlock = Block;
	Record.bAreParticleModesDirty = true;
	Record.bIsCoverageMembershipDirty = true;
	Record.ParticleTimeUs = Candidate.NowUs;
}

void FBeliefStorage::ReleaseParticles(FBeliefState& Candidate, FBeliefTrackRecord& Record) const noexcept
{
	if (Record.ParticleBlock)
	{
		Candidate.BlockOwners[*Record.ParticleBlock] = Candidate.Slots.size();
		Record.ParticleBlock.reset();
	}
}

void FBeliefStorage::ReleaseAllParticles(FBeliefState& Candidate) const noexcept
{
	for (const std::size_t Owner : Candidate.BlockOwners)
	{
		if (Owner != Candidate.Slots.size())
		{
			ReleaseParticles(Candidate, Candidate.Slots[Owner]);
		}
	}
}

std::span<FBeliefParticle> FBeliefStorage::GetParticles(
	FBeliefState& Candidate, const FBeliefTrackRecord& Record) const noexcept
{
	if (!Record.ParticleBlock)
	{
		return {};
	}
	const std::size_t Count = Settings.Particles.PerTrack;
	return {Candidate.Particles.data() + *Record.ParticleBlock * Count, Count};
}

bool FBeliefStorage::LessParticleAdmission(
	const FBeliefParticleAdmission& A, const FBeliefParticleAdmission& B) noexcept
{
	return A.Importance == B.Importance ? A.TrackSlot < B.TrackSlot : A.Importance > B.Importance;
}

bool FBeliefStorage::IsNavLocationValid(const FBeliefNavLocation& Location) noexcept
{
	return Location.Node != 0 && Location.Region != 0 && IsPositionValid(Location.PositionM)
		&& Location.Destination != Location.Node;
}

double FBeliefStorage::RandomUnit(FBeliefTrackRecord& Record) noexcept
{
	std::uint64_t Draw = (Record.RandomState += 0x9e3779b97f4a7c15ULL);
	Draw = (Draw ^ (Draw >> 30)) * 0xbf58476d1ce4e5b9ULL;
	Draw = (Draw ^ (Draw >> 27)) * 0x94d049bb133111ebULL;
	return static_cast<double>((Draw ^ (Draw >> 31)) >> 11) * 0x1p-53;
}
}
