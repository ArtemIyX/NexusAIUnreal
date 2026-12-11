#include "Beliefs/Beliefs.h"

#include "AttentionAllocationProbe.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefUpdate.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

namespace Nexus::Beliefs::Tests
{
class FBranchNavigation final : public IBeliefNavigation
{
public:
	explicit FBranchNavigation(std::uint64_t InRevision, bool bIsMissing = false) noexcept
		: NavigationRevision(InRevision)
		, bIsUnloaded(bIsMissing)
	{
	}

	[[nodiscard]] std::uint64_t Revision() const noexcept override { return NavigationRevision; }
	[[nodiscard]] EBeliefNavigationStatus Project(
		const FBeliefVector& PositionM, double RadiusM, FBeliefNavLocation& Out) const noexcept override;
	[[nodiscard]] FBeliefNavNeighbours Neighbours(
		const FBeliefNavLocation& From, std::span<FBeliefNavLocation> Out) const noexcept override;
	[[nodiscard]] EBeliefNavigationStatus Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
		double MaxDistanceM, FBeliefNavLocation& Out) const noexcept override;

private:
	static constexpr std::array<FBeliefNavLocation, 4> Points{FBeliefNavLocation{{-1.0, 0.0, 0.0}, 1, 1},
		FBeliefNavLocation{{-0.5, 0.0, 0.0}, 2, 1}, FBeliefNavLocation{{0.5, 0.0, 0.0}, 3, 2},
		FBeliefNavLocation{{1.0, 0.0, 0.0}, 4, 2}};
	std::uint64_t NavigationRevision;
	bool bIsUnloaded;
};

EBeliefNavigationStatus FBranchNavigation::Project(
	const FBeliefVector& PositionM, const double RadiusM, FBeliefNavLocation& Out) const noexcept
{
	const FBeliefNavLocation& Point = PositionM.X < 0.0 ? Points[0] : Points[3];
	if (bIsUnloaded || std::hypot(PositionM.X - Point.PositionM.X, PositionM.Y, PositionM.Z) > RadiusM)
	{
		return EBeliefNavigationStatus::Unknown;
	}
	Out = Point;
	return EBeliefNavigationStatus::Available;
}

FBeliefNavNeighbours FBranchNavigation::Neighbours(
	const FBeliefNavLocation& From, const std::span<FBeliefNavLocation> Out) const noexcept
{
	if (bIsUnloaded || From.Node == 0 || From.Node > Points.size() || Out.empty())
	{
		return {};
	}
	Out.front() = Points[(From.Node - 1) ^ 1U];
	return {EBeliefNavigationStatus::Available, 1};
}

EBeliefNavigationStatus FBranchNavigation::Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
	const double MaxDistanceM, FBeliefNavLocation& Out) const noexcept
{
	if (From.Region != Toward.Region || std::abs(From.PositionM.X - Toward.PositionM.X) > MaxDistanceM)
	{
		return EBeliefNavigationStatus::Blocked;
	}
	Out = Toward;
	return EBeliefNavigationStatus::Available;
}

class FModeNavigation final : public IBeliefNavigation
{
public:
	explicit FModeNavigation(
		const bool bInSpread = false, const bool bInMissingLeft = false, const bool bInFork = false) noexcept
		: bIsSpread(bInSpread)
		, bIsMissingLeft(bInMissingLeft)
		, bHasFork(bInFork)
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
	static constexpr FBeliefNavLocation Start{{0, 0, 0}, 1, 1};
	static constexpr FBeliefNavLocation End{{4, 0, 0}, 2, 1};
	bool bIsSpread;
	bool bIsMissingLeft;
	bool bHasFork;
};

EBeliefNavigationStatus FModeNavigation::Project(
	const FBeliefVector& PositionM, const double RadiusM, FBeliefNavLocation& Out) const noexcept
{
	if (bIsSpread)
	{
		constexpr double CellMultiplier = 8.0;
		constexpr double FarRegionCut = 0.6;
		const std::uint64_t Node = 1 + static_cast<std::uint64_t>((PositionM.X + 2.0) * CellMultiplier);
		Out = {PositionM, Node, PositionM.Y <= FarRegionCut ? 1ULL : 2ULL};
		return EBeliefNavigationStatus::Available;
	}
	if (bIsMissingLeft && PositionM.X < 0.0)
	{
		return EBeliefNavigationStatus::Unknown;
	}
	const FBeliefNavLocation& Point = bHasFork || PositionM.X <= 2.0 ? Start : End;
	if (std::hypot(PositionM.X - Point.PositionM.X, PositionM.Y, PositionM.Z) > RadiusM)
	{
		return EBeliefNavigationStatus::Blocked;
	}
	Out = Point;
	return EBeliefNavigationStatus::Available;
}

FBeliefNavNeighbours FModeNavigation::Neighbours(
	const FBeliefNavLocation& From, const std::span<FBeliefNavLocation> Out) const noexcept
{
	if (bIsSpread || Out.empty())
	{
		return {};
	}
	if (bHasFork && From.Node == Start.Node && Out.size() >= 2)
	{
		Out[0] = {{-0.5, 0.0, 0.0}, 3, 1};
		Out[1] = {{0.5, 0.0, 0.0}, 4, 1};
		return {EBeliefNavigationStatus::Available, 2};
	}
	Out.front() = From.Node == Start.Node ? End : Start;
	return {EBeliefNavigationStatus::Available, 1};
}

EBeliefNavigationStatus FModeNavigation::Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
	const double MaxDistanceM, FBeliefNavLocation& Out) const noexcept
{
	if (bIsSpread || std::abs(From.PositionM.X - Toward.PositionM.X) > MaxDistanceM)
	{
		return EBeliefNavigationStatus::Blocked;
	}
	Out = Toward;
	return EBeliefNavigationStatus::Available;
}

class FBeliefsParticleTest final
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	static constexpr FBeliefAudienceId Audience = 24;
	static constexpr FBeliefTimeUs IntervalUs = 100'000;
	[[nodiscard]] static FBeliefSettings MakeSettings() noexcept;
	[[nodiscard]] static bool VerifyPrediction() noexcept;
	[[nodiscard]] static bool VerifyLikelihoodAndReacquisition() noexcept;
	[[nodiscard]] static bool VerifyPool() noexcept;
	[[nodiscard]] static bool VerifyMovedModeAssociation() noexcept;
	[[nodiscard]] static bool VerifyNavMissRecovery() noexcept;
	[[nodiscard]] static bool VerifyRegionQuota() noexcept;
	[[nodiscard]] static bool VerifyMovingFork() noexcept;
	[[nodiscard]] static bool Seed(FBeliefs& Runtime, const IBeliefNavigation& Navigation) noexcept;
};

FBeliefSettings FBeliefsParticleTest::MakeSettings() noexcept
{
	FBeliefSettings Settings;
	Settings.Filter.LostSigmaM = 0.8;
	Settings.Particles.IntervalUs = IntervalUs;
	Settings.Particles.StayProbability = 0.0;
	Settings.Particles.ProjectionRadiusM = 3.0;
	return Settings;
}

bool FBeliefsParticleTest::Seed(FBeliefs& Runtime, const IBeliefNavigation& Navigation) noexcept
{
	const FBeliefEvidence Report{
		Audience, {1, 1, 0}, 0, 0, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 2.0}};
	return Runtime.Prepare(Audience, MakeSettings()) == EBeliefStatus::Ok
		&& Runtime.Update({0, {&Report, 1}, &Navigation}) == EBeliefStatus::Ok && Runtime.GetTracks().size() == 1;
}

bool FBeliefsParticleTest::VerifyPrediction() noexcept
{
	using Nexus::Attention::Tests::FAttentionAllocationProbe;
	const FBranchNavigation Graph(1);
	const FBranchNavigation Missing(2, true);
	FBeliefs First;
	FBeliefs Second;
	if (!Seed(First, Graph) || !Seed(Second, Graph) || !FAttentionAllocationProbe::Calibrate())
	{
		return false;
	}
	const FBeliefTrackHandle Handle = First.GetTracks().front().Handle;
	const std::span<const FBeliefMode> Initial = First.GetModes(Handle);
	if (Initial.size() != 2 || Initial[0].Region == Initial[1].Region
		|| std::abs(Initial[0].Weight + Initial[1].Weight - 1.0) > 1.0e-12)
	{
		return false;
	}
	const std::array<FBeliefMode, 2> Cached{Initial[0], Initial[1]};
	if (First.Update({IntervalUs / 2, {}, &Graph}) != EBeliefStatus::Ok || First.GetCounters().ModeGroupingVisits != 0
		|| !std::equal(Cached.begin(), Cached.end(), First.GetModes(Handle).begin(), First.GetModes(Handle).end()))
	{
		return false;
	}
	const std::size_t AllocCount = FAttentionAllocationProbe::GetCount();
	const std::size_t FallibleCount = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (First.Update({IntervalUs, {}, &Graph}) != EBeliefStatus::Ok
		|| Second.Update({IntervalUs, {}, &Graph}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const std::span<const FBeliefMode> Moved = First.GetModes(Handle);
	const std::span<const FBeliefMode> Replay = Second.GetModes(Handle);
	if (Moved.size() != 2 || !std::equal(Moved.begin(), Moved.end(), Replay.begin(), Replay.end())
		|| std::abs(Moved[0].PositionM.X) != 0.5 || std::abs(Moved[1].PositionM.X) != 0.5
		|| AllocCount != FAttentionAllocationProbe::GetCount()
		|| FallibleCount != RuntimeSupport::FFallibleAllocation::AllocationAttempts())
	{
		return false;
	}
	return First.Update({2 * IntervalUs, {}, &Missing}) == EBeliefStatus::Ok && First.GetModes(Handle).size() == 1
		&& First.GetModes(Handle).front().Node == 0 && First.GetCounters().NavFallbacks == 1;
}

bool FBeliefsParticleTest::VerifyLikelihoodAndReacquisition() noexcept
{
	const FBranchNavigation Graph(1);
	FBeliefs Runtime;
	if (!Seed(Runtime, Graph))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	const FBeliefEvidence Hearing{Audience, {2, 1, 0}, IntervalUs, IntervalUs, EBeliefEvidenceKind::Hearing,
		FBeliefWedge{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 0.04, 0.4, 0.7}};
	if (Runtime.Update({IntervalUs, {&Hearing, 1}, &Graph}) != EBeliefStatus::Ok || Runtime.GetModes(Handle).size() != 1
		|| Runtime.GetModes(Handle).front().Region != 2)
	{
		return false;
	}
	const FBeliefEvidence Sight{Audience, {3, 1, 0}, 2 * IntervalUs, 2 * IntervalUs, EBeliefEvidenceKind::Identified,
		FBeliefPosition{{0.5, 0.0, 0.0}, 0.25}};
	return Runtime.Update({2 * IntervalUs, {&Sight, 1}, &Graph}) == EBeliefStatus::Ok
		&& Runtime.FindTrack(Handle)->State == EBeliefTrackState::Visible && Runtime.GetModes(Handle).empty()
		&& Runtime.GetCounters().ParticleTracks == 0;
}

bool FBeliefsParticleTest::VerifyPool() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Particles.MaxParticles = Settings.Particles.PerTrack;
	const FBranchNavigation Graph(1);
	FBeliefs Runtime;
	const std::array<FBeliefEvidence, 2> Rows{FBeliefEvidence{Audience, {1, 1, 1}, 0, 0, EBeliefEvidenceKind::Noticed,
												  FBeliefPosition{{-0.3, 0.0, 0.0}, 1.0}, 0.3},
		FBeliefEvidence{
			Audience, {1, 1, 2}, 0, 0, EBeliefEvidenceKind::Noticed, FBeliefPosition{{0.3, 0.0, 0.0}, 1.0}, 0.9}};
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Runtime.Update({0, Rows, &Graph}) != EBeliefStatus::Ok || Runtime.GetTracks().size() != 2)
	{
		return false;
	}
	const std::span<const FBeliefTrack> Tracks = Runtime.GetTracks();
	return Runtime.GetCounters().ParticleTracks == 1 && Runtime.GetCounters().ParticlePoolFallbacks == 1
		&& Runtime.GetModes(Tracks[0].Handle).front().Node == 0 && Runtime.GetModes(Tracks[1].Handle).front().Node != 0;
}

bool FBeliefsParticleTest::VerifyMovedModeAssociation() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Filter.SigmaGrowthMps = 0.0;
	Settings.Filter.LostSigmaM = 0.01;
	constexpr FBeliefTimeUs StepUs = 1'000'000;
	Settings.Particles.IntervalUs = StepUs;
	const FBeliefEvidence Report{
		Audience, {1, 1, 0}, 0, 0, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 0.02}};
	constexpr FBeliefTimeUs DelayedSampleUs = StepUs - IntervalUs;
	const FBeliefEvidence Sight{Audience, {2, 1, 0}, DelayedSampleUs, StepUs, EBeliefEvidenceKind::Identified,
		FBeliefPosition{{4.0, 0.0, 0.0}, 0.05}};
	FBeliefs Runtime;
	FBeliefs Gaussian;
	const FModeNavigation Navigation;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Gaussian.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Runtime.Update({0, {&Report, 1}, &Navigation}) != EBeliefStatus::Ok
		|| Gaussian.Update({0, {&Report, 1}}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const FBeliefTrackHandle Initial = Runtime.GetTracks().front().Handle;
	if (Runtime.Update({StepUs, {&Sight, 1}, &Navigation}) != EBeliefStatus::Ok
		|| Gaussian.Update({StepUs, {&Sight, 1}}) != EBeliefStatus::Ok || Gaussian.GetTracks().size() != 2)
	{
		return false;
	}
	const FBeliefTrack* const Visible = Runtime.FindTrack(Initial);
	return Runtime.GetTracks().size() == 1 && Visible != nullptr && Visible->State == EBeliefTrackState::Visible
		&& Visible->LatestSampleUs == DelayedSampleUs && Visible->Position.MeanM.X >= 4.0
		&& Visible->Position.MeanM.X <= 4.0 + Settings.Filter.MaxSpeedMps * 0.1 && Runtime.GetModes(Initial).empty();
}

bool FBeliefsParticleTest::VerifyNavMissRecovery() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Filter.LostSigmaM = 0.2;
	const FModeNavigation Navigation(false, true);
	const FBeliefEvidence Report{
		Audience, {1, 1, 0}, 0, 0, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 0.5}};
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Runtime.Update({0, {&Report, 1}, &Navigation}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const FBeliefTrackHandle Initial = Runtime.GetTracks().front().Handle;
	constexpr FBeliefTimeUs SeenUs = 1'000'000;
	const FBeliefEvidence Sight{
		Audience, {2, 1, 0}, SeenUs, SeenUs, EBeliefEvidenceKind::Identified, FBeliefPosition{{2.0, 0.0, 0.0}, 0.1}};
	return Runtime.GetModes(Initial).front().Node == 0
		&& Runtime.Update({SeenUs, {&Sight, 1}, &Navigation}) == EBeliefStatus::Ok
		&& Runtime.FindTrack(Initial)->State == EBeliefTrackState::Visible
		&& Runtime.Update({SeenUs + Settings.FreshVisionUs + 1, {}, &Navigation}) == EBeliefStatus::Ok
		&& !Runtime.GetModes(Initial).empty() && Runtime.GetModes(Initial).front().Node != 0;
}

bool FBeliefsParticleTest::VerifyRegionQuota() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Particles.PerTrack = 64;
	const FModeNavigation Navigation(true);
	const FBeliefEvidence Report{
		Audience, {1, 1, 0}, 0, 0, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 1.0}};
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Runtime.Update({0, {&Report, 1}, &Navigation}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const std::span<const FBeliefMode> Modes = Runtime.GetModes(Runtime.GetTracks().front().Handle);
	std::size_t MinorModes = 0;
	for (const FBeliefMode& Mode : Modes)
	{
		MinorModes += Mode.Region == 2 ? 1 : 0;
	}
	return Modes.size() == 4 && MinorModes == 1;
}

bool FBeliefsParticleTest::VerifyMovingFork() noexcept
{
	FBeliefSettings Settings = MakeSettings();
	Settings.Filter.LostSigmaM = 0.2;
	Settings.FreshVisionUs = 50'000;
	Settings.Particles.PerTrack = 64;
	const FModeNavigation Navigation(false, false, true);
	const FBeliefEvidence First{
		Audience, {1, 1, 0}, 0, 0, EBeliefEvidenceKind::Identified, FBeliefPosition{{0.0, 0.0, 0.0}, 0.1}};
	const FBeliefEvidence Second{Audience, {1, 1, 1}, IntervalUs, IntervalUs, EBeliefEvidenceKind::Identified,
		FBeliefPosition{{0.2, 0.0, 0.0}, 0.1}};
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Runtime.Update({0, {&First, 1}, &Navigation}) != EBeliefStatus::Ok
		|| Runtime.Update({IntervalUs, {&Second, 1}, &Navigation}) != EBeliefStatus::Ok
		|| Runtime.Update({4 * IntervalUs, {}, &Navigation}) != EBeliefStatus::Ok || Runtime.GetTracks().size() != 1
		|| Runtime.GetTracks().front().VelocityMps.X <= 0.0)
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	if (Runtime.Update({5 * IntervalUs, {}, &Navigation}) != EBeliefStatus::Ok)
	{
		return false;
	}
	const std::span<const FBeliefMode> Modes = Runtime.GetModes(Handle);
	return Modes.size() == 2 && Modes[0].Node == 4 && Modes[1].Node == 3 && Modes[0].Weight > Modes[1].Weight;
}

bool FBeliefsParticleTest::Run() noexcept
{
	const bool bPrediction = VerifyPrediction();
	const bool bLikelihood = VerifyLikelihoodAndReacquisition();
	const bool bPool = VerifyPool();
	if (!(bPrediction && bLikelihood && bPool))
	{
		std::cerr << "Particle prediction=" << bPrediction << " likelihood=" << bLikelihood << " pool=" << bPool
				  << '\n';
	}
	const bool bMoved = VerifyMovedModeAssociation();
	const bool bRecovery = VerifyNavMissRecovery();
	const bool bQuota = VerifyRegionQuota();
	const bool bFork = VerifyMovingFork();
	if (!(bMoved && bRecovery && bQuota && bFork))
	{
		std::cerr << "Moved association=" << bMoved << " same revision recovery=" << bRecovery
				  << " region quota=" << bQuota << " moving fork=" << bFork << '\n';
	}
	return bPrediction && bLikelihood && bPool && bMoved && bRecovery && bQuota && bFork;
}
}

int main()
{
	return Nexus::Beliefs::Tests::FBeliefsParticleTest::Run() ? 0 : 1;
}
