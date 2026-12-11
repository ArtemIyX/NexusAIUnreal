#include "Beliefs/Beliefs.h"

#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefCoverageSample.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefReappearance.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTiming.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "Beliefs/BeliefUpdate.h"
#include "CoverageBoundaryCase.h"

#include <array>
#include <cmath>
#include <iostream>

namespace Nexus::Beliefs::Tests
{
class FCoverageBranch final : public IBeliefNavigation
{
public:
	explicit FCoverageBranch(const bool bInBlocked = false, const bool bInLongEdges = false) noexcept
		: bIsBlocked(bInBlocked)
		, bHasLongEdges(bInLongEdges)
	{
	}

	[[nodiscard]] std::uint64_t Revision() const noexcept override { return 1; }
	[[nodiscard]] EBeliefNavigationStatus Project(
		const FBeliefVector& PositionM, double RadiusM, FBeliefNavLocation& Out) const noexcept override;
	[[nodiscard]] FBeliefNavNeighbours Neighbours(
		const FBeliefNavLocation& From, std::span<FBeliefNavLocation> Out) const noexcept override;
	[[nodiscard]] EBeliefNavigationStatus Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
		double MaxDistanceM, FBeliefNavLocation& Out) const noexcept override;

private:
	static constexpr std::array<FBeliefNavLocation, 4> Points{FBeliefNavLocation{{-1.0, 0.0, 0.0}, 1, 1},
		FBeliefNavLocation{{-0.3, 0.0, 0.0}, 2, 1}, FBeliefNavLocation{{1.0, 0.0, 0.0}, 3, 2},
		FBeliefNavLocation{{0.3, 0.0, 0.0}, 4, 2}};
	bool bIsBlocked;
	bool bHasLongEdges;
};

EBeliefNavigationStatus FCoverageBranch::Project(
	const FBeliefVector& PositionM, const double RadiusM, FBeliefNavLocation& Out) const noexcept
{
	const FBeliefNavLocation& Point = PositionM.X < 0.0 ? Points[0] : Points[2];
	if (std::hypot(PositionM.X - Point.PositionM.X, PositionM.Y, PositionM.Z) > RadiusM)
	{
		return EBeliefNavigationStatus::Unknown;
	}
	Out = Point;
	return EBeliefNavigationStatus::Available;
}

FBeliefNavNeighbours FCoverageBranch::Neighbours(
	const FBeliefNavLocation& From, const std::span<FBeliefNavLocation> Out) const noexcept
{
	if (From.Node == 0 || From.Node > Points.size() || Out.empty())
	{
		return {};
	}
	Out.front() = Points[(From.Node - 1) ^ 1U];
	if (!bHasLongEdges && (Out.front().Node == 2 || Out.front().Node == 4))
	{
		Out.front().PositionM.X = std::copysign(0.65, Out.front().PositionM.X);
	}
	return {EBeliefNavigationStatus::Available, 1};
}

EBeliefNavigationStatus FCoverageBranch::Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
	const double MaxDistanceM, FBeliefNavLocation& Out) const noexcept
{
	if (From.Region != Toward.Region || (From.Destination != 0 && (From.Destination != Toward.Node || bIsBlocked)))
	{
		return EBeliefNavigationStatus::Blocked;
	}
	const double Delta = Toward.PositionM.X - From.PositionM.X;
	Out = std::abs(Delta) <= MaxDistanceM
			? Toward
			: FBeliefNavLocation{{From.PositionM.X + std::copysign(MaxDistanceM, Delta), 0.0, 0.0}, From.Node,
				  From.Region, Toward.Node};
	return EBeliefNavigationStatus::Available;
}

class FBeliefsCoverageTest final
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	static constexpr FBeliefAudienceId Audience = 24;
	static constexpr FBeliefTimeUs IntervalUs = 100'000;
	[[nodiscard]] static FBeliefSettings MakeSettings() noexcept;
	[[nodiscard]] static bool Seed(
		FBeliefs& Runtime, const FCoverageBranch& Navigation, const FBeliefSettings& Settings) noexcept;
	[[nodiscard]] static FBeliefCoverageSample Sample(FBeliefTimeUs Time, std::uint64_t Ordinal) noexcept;
	[[nodiscard]] static double Mass(std::span<const FBeliefMode> Modes, std::uint64_t Region) noexcept;
	[[nodiscard]] static bool VerifyCoverage() noexcept;
	[[nodiscard]] static bool VerifyExhaustion() noexcept;
	[[nodiscard]] static bool VerifyBoundaries(ECoverageBoundaryCase Case) noexcept;
	[[nodiscard]] static bool VerifyDeferredPrediction() noexcept;
	[[nodiscard]] static bool VerifyRollback() noexcept;
};

FBeliefSettings FBeliefsCoverageTest::MakeSettings() noexcept
{
	FBeliefSettings Settings;
	Settings.Filter.LostSigmaM = 0.8;
	Settings.Filter.MaxSpeedMps = 2.0;
	Settings.Particles.IntervalUs = IntervalUs;
	Settings.Particles.StayProbability = 0.0;
	Settings.Particles.ProjectionRadiusM = 3.0;
	return Settings;
}

bool FBeliefsCoverageTest::Seed(
	FBeliefs& Runtime, const FCoverageBranch& Navigation, const FBeliefSettings& Settings) noexcept
{
	const FBeliefEvidence Report{
		Audience, {1, 1, 0}, 0, 0, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 2.0}};
	return Runtime.Prepare(Audience, Settings) == EBeliefStatus::Ok
		&& Runtime.Update({0, {&Report, 1}, &Navigation}) == EBeliefStatus::Ok && Runtime.GetTracks().size() == 1
		&& Runtime.GetModes(Runtime.GetTracks().front().Handle).size() == 2;
}

FBeliefCoverageSample FBeliefsCoverageTest::Sample(const FBeliefTimeUs Time, const std::uint64_t Ordinal) noexcept
{
	return {Audience, {3, 1, Ordinal}, 1, 1, 1, Time, {-1.0, 0.0, 0.0}, 0.05, 0.5, EBeliefCoverageKind::ConfirmedEmpty};
}

double FBeliefsCoverageTest::Mass(const std::span<const FBeliefMode> Modes, const std::uint64_t Region) noexcept
{
	double Total = 0.0;
	for (const FBeliefMode& Mode : Modes)
	{
		if (Mode.Region == Region)
		{
			Total += Mode.Weight;
		}
	}
	return Total;
}

bool FBeliefsCoverageTest::VerifyCoverage() noexcept
{
	const FCoverageBranch Navigation;
	FBeliefs Runtime;
	if (!Seed(Runtime, Navigation, MakeSettings()))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	const double Initial = Mass(Runtime.GetModes(Handle), 1);
	FBeliefCoverageSample Unknown = Sample(1, 1);
	Unknown.Kind = EBeliefCoverageKind::Unknown;
	if (Runtime.Update({1, {}, &Navigation, {&Unknown, 1}}) != EBeliefStatus::Ok
		|| Mass(Runtime.GetModes(Handle), 1) != Initial)
	{
		return false;
	}
	const FBeliefCoverageSample Confirmed = Sample(2, 2);
	if (Runtime.Update({2, {}, &Navigation, {&Confirmed, 1}}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const double Discounted = Mass(Runtime.GetModes(Handle), 1);
	FBeliefCoverageSample StaleRevision = Sample(2, 3);
	StaleRevision.NavigationRevision = 2;
	if (Runtime.Update({2, {}, &Navigation, {&StaleRevision, 1}}) != EBeliefStatus::Ok
		|| Runtime.GetCounters().CoverageApplied != 0 || Mass(Runtime.GetModes(Handle), 1) != Discounted)
	{
		return false;
	}
	return Discounted > 0.0 && Discounted < Initial
		&& Runtime.Update({2, {}, &Navigation, {&Confirmed, 1}}) == EBeliefStatus::Ok
		&& Runtime.GetCounters().CoverageDuplicates == 1 && Mass(Runtime.GetModes(Handle), 1) == Discounted
		&& Runtime.Update({3, {}, &Navigation, {&Confirmed, 1}}) == EBeliefStatus::Ok
		&& Mass(Runtime.GetModes(Handle), 1) == Discounted;
}

bool FBeliefsCoverageTest::VerifyExhaustion() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Coverage.MaxReinjections = 1;
	const FCoverageBranch Navigation;
	FBeliefs Runtime;
	if (!Seed(Runtime, Navigation, Settings))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	FBeliefCoverageSample Full = Sample(1, 1);
	Full.NavNode = 0;
	Full.NavRegion = 0;
	Full.CentreM = {};
	Full.RadiusM = 3.0;
	Full.Strength = 1.0;
	const FBeliefEvidence Positive{
		Audience, {1, 1, 1}, 1, 1, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 2.0}};
	if (Runtime.Update({1, {&Positive, 1}, &Navigation, {&Full, 1}}) != EBeliefStatus::Ok
		|| Runtime.GetCounters().Reinjections != 0 || Runtime.GetModes(Handle).empty())
	{
		return false;
	}
	++Full.SampleUs;
	++Full.Key.Sequence;
	if (Runtime.Update({2, {}, &Navigation, {&Full, 1}}) != EBeliefStatus::Ok || Runtime.GetCounters().Reinjections != 1
		|| Runtime.FindTrack(Handle)->State != EBeliefTrackState::Lost)
	{
		return false;
	}
	++Full.SampleUs;
	++Full.Key.Sequence;
	if (Runtime.Update({3, {}, &Navigation, {&Full, 1}}) != EBeliefStatus::Ok || Runtime.GetCounters().Exhaustions != 1
		|| Runtime.FindTrack(Handle)->State != EBeliefTrackState::Stale
		|| Runtime.GetTransitions().back().Reason != EBeliefTransitionReason::SearchExhausted
		|| !Runtime.GetModes(Handle).empty())
	{
		return false;
	}
	const FBeliefEvidence Sight{
		Audience, {2, 1, 1}, 4, 4, EBeliefEvidenceKind::Identified, FBeliefPosition{{0.0, 0.0, 0.0}, 0.1}};
	return Runtime.Update({4, {&Sight, 1}, &Navigation}) == EBeliefStatus::Ok
		&& Runtime.FindTrack(Handle)->State == EBeliefTrackState::Visible;
}

bool FBeliefsCoverageTest::VerifyBoundaries(const ECoverageBoundaryCase Case) noexcept
{
	const bool bHasLongEdges = Case == ECoverageBoundaryCase::LongEdge;
	const FCoverageBranch Navigation(Case == ECoverageBoundaryCase::Blocked, bHasLongEdges);
	FBeliefs Runtime;
	if (!Seed(Runtime, Navigation, MakeSettings()))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	FBeliefCoverageSample Occluded = Sample(IntervalUs, 1);
	Occluded.Kind = EBeliefCoverageKind::Occluded;
	Occluded.CentreM.X = -0.8;
	FBeliefCoverageSample Observed = Sample(IntervalUs, 2);
	Observed.Kind = EBeliefCoverageKind::Observed;
	Observed.CentreM.X = bHasLongEdges ? -0.3 : -0.65;
	Observed.NavNode = 2;
	if (Case == ECoverageBoundaryCase::DifferentView)
	{
		++Observed.Key.Stream;
	}
	FBeliefCoverageSample Conflict;
	if (Case == ECoverageBoundaryCase::Contradictory)
	{
		Conflict = Occluded;
		Conflict.Key.Sequence = 3;
		Conflict.Kind = EBeliefCoverageKind::Observed;
	}
	const std::array<FBeliefCoverageSample, 3> Rows{Occluded, Observed, Conflict};
	if (Runtime.Update({IntervalUs, {}, &Navigation, Rows}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const std::span<const FBeliefReappearance> Exits = Runtime.GetReappearance(Handle);
	if (Case != ECoverageBoundaryCase::Valid)
	{
		return Exits.empty();
	}
	if (Exits.size() != 1 || Exits.front().Node != 2)
	{
		return false;
	}
	return Runtime.Update({IntervalUs, {}, &Navigation}) == EBeliefStatus::Ok
		&& Runtime.GetReappearance(Handle).empty();
}

bool FBeliefsCoverageTest::VerifyDeferredPrediction() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Particles.MaxNavQueries = Settings.Particles.PerTrack;
	const FCoverageBranch Navigation;
	FBeliefs Runtime;
	if (!Seed(Runtime, Navigation, Settings))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	const double InitialMass = Mass(Runtime.GetModes(Handle), 1);
	FBeliefCoverageSample Coverage = Sample(IntervalUs, 1);
	Coverage.Strength = 1.0;
	return Runtime.Update({IntervalUs, {}, &Navigation, {&Coverage, 1}}) == EBeliefStatus::Ok
		&& Runtime.GetCounters().NavQueries == 0 && Runtime.GetCounters().CoverageChecks == 0
		&& Mass(Runtime.GetModes(Handle), 1) == InitialMass;
}

bool FBeliefsCoverageTest::VerifyRollback() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Coverage.MaxRetainedSamples = 1;
	const FCoverageBranch Navigation;
	FBeliefs Runtime;
	if (!Seed(Runtime, Navigation, Settings))
	{
		return false;
	}
	const FBeliefTrack* const Published = Runtime.GetTracks().data();
	const FBeliefMode* const Modes = Runtime.GetModes(Published->Handle).data();
	const std::array<FBeliefCoverageSample, 2> Contradiction{Sample(1, 1), Sample(2, 1)};
	if (Runtime.Update({2, {}, &Navigation, Contradiction}) != EBeliefStatus::InvalidEvidence
		|| Runtime.GetTracks().data() != Published)
	{
		return false;
	}
	const std::array<FBeliefCoverageSample, 2> Rows{Sample(1, 1), Sample(1, 2)};
	const FBeliefTrackHandle Handle = Published->Handle;
	const double Initial = Mass(Runtime.GetModes(Handle), 1);
	constexpr std::uint64_t TimingSentinel = 1;
	FBeliefTiming Timing;
	Timing.UpdateNs = TimingSentinel;
	if (Runtime.Update({1, {}, &Navigation, Rows, &Timing}) != EBeliefStatus::CapacityExceeded
		|| Runtime.GetTracks().data() != Published || Runtime.GetModes(Handle).data() != Modes
		|| Runtime.GetCounters().CoverageApplied != 0 || Timing.UpdateNs != TimingSentinel)
	{
		return false;
	}
	const std::span<const FBeliefCoverageSample> Retry = std::span<const FBeliefCoverageSample>{Rows}.first(1);
	if (Runtime.Update({1, {}, &Navigation, Retry, &Timing}) != EBeliefStatus::Ok
		|| Runtime.GetCounters().CoverageApplied != 1 || Timing.UpdateNs <= TimingSentinel)
	{
		return false;
	}
	const double Applied = Mass(Runtime.GetModes(Handle), 1);
	const double Expected = Initial * 0.5 / (1.0 - Initial * 0.5);
	return std::abs(Applied - Expected) < 1.0e-12 && Runtime.Update({1, {}, &Navigation, Retry}) == EBeliefStatus::Ok
		&& Runtime.GetCounters().CoverageDuplicates == 1 && Mass(Runtime.GetModes(Handle), 1) == Applied;
}

bool FBeliefsCoverageTest::Run() noexcept
{
	const bool bCoverage = VerifyCoverage();
	const bool bExhaustion = VerifyExhaustion();
	const bool bBoundaries =
		VerifyBoundaries(ECoverageBoundaryCase::Valid) && VerifyBoundaries(ECoverageBoundaryCase::Blocked)
		&& VerifyBoundaries(ECoverageBoundaryCase::LongEdge) && VerifyBoundaries(ECoverageBoundaryCase::DifferentView)
		&& VerifyBoundaries(ECoverageBoundaryCase::Contradictory);
	const bool bDeferred = VerifyDeferredPrediction();
	const bool bRollback = VerifyRollback();
	if (!(bCoverage && bExhaustion && bBoundaries && bRollback && bDeferred))
	{
		std::cerr << "Coverage=" << bCoverage << " exhaustion=" << bExhaustion << " boundaries=" << bBoundaries
				  << " rollback=" << bRollback << " deferred=" << bDeferred << '\n';
	}
	return bCoverage && bExhaustion && bBoundaries && bRollback && bDeferred;
}
}

int main()
{
	return Nexus::Beliefs::Tests::FBeliefsCoverageTest::Run() ? 0 : 1;
}
