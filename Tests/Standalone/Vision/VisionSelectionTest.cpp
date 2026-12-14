#include "VisionFixture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace Nexus::Vision::Tests
{
class FVisionSelectionTest
{
public:
	[[nodiscard]] static bool Run()
	{
		return SelectAgainstSort() && BoundVisits() && CheckFov() && CheckReserve() && CheckPrepare()
			&& CheckFeasibleCadence() && CheckVisitRetirement() && CheckZones() && CheckInitialSpread();
	}

private:
	[[nodiscard]] static bool SelectAgainstSort();
	[[nodiscard]] static bool BoundVisits();
	[[nodiscard]] static bool CheckFov();
	[[nodiscard]] static bool CheckZones();
	[[nodiscard]] static bool CheckReserve();
	[[nodiscard]] static bool CheckPrepare();
	[[nodiscard]] static bool CheckFeasibleCadence();
	[[nodiscard]] static bool CheckVisitRetirement();
	[[nodiscard]] static bool CheckInitialSpread();
	[[nodiscard]] static bool IsHigherReferenceRank(const FVisionTarget& Lhs, const FVisionTarget& Rhs) noexcept;
};

bool FVisionSelectionTest::IsHigherReferenceRank(const FVisionTarget& Lhs, const FVisionTarget& Rhs) noexcept
{
	if (Lhs.Threat != Rhs.Threat)
	{
		return Lhs.Threat > Rhs.Threat;
	}
	if (Lhs.AngularSize != Rhs.AngularSize)
	{
		return Lhs.AngularSize > Rhs.AngularSize;
	}
	if (Lhs.Motion != Rhs.Motion)
	{
		return Lhs.Motion > Rhs.Motion;
	}
	return Lhs.Entity < Rhs.Entity;
}

bool FVisionSelectionTest::SelectAgainstSort()
{
	FVisionFixture Fixture(2, 19);
	Fixture.Profile.NearCandidates = 4;
	Fixture.Profile.FarCandidates = 2;
	Fixture.Observers[1].Tier = EVisionTier::Far;
	for (std::size_t Index = 0; Index < Fixture.Targets.size(); ++Index)
	{
		FVisionTarget& Target = Fixture.Targets[Index];
		Target.Threat = static_cast<double>(Index % 3);
		Target.AngularSize = static_cast<double>(Index % 2 + 1);
		Target.Motion = static_cast<double>(Index % 4);
	}
	std::reverse(Fixture.References.begin(), Fixture.References.end());
	std::vector<FVisionTarget> Ranked = Fixture.Targets;
	std::sort(Ranked.begin(), Ranked.end(), IsHigherReferenceRank);
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	const std::span<const FVisionRayRequest> Requests = Fixture.Port.GetLastRequests();
	if (!FVisionFixture::Require(Requests.size() == 6, "Tier caps"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Fixture.Observers.size(); ++Index)
	{
		std::vector<FVisionEntity> Found;
		for (const FVisionRayRequest& Ray : Requests)
		{
			if (Ray.Observer == Fixture.Observers[Index].Entity)
			{
				Found.push_back(Ray.Target);
			}
		}
		const std::size_t Cap = Index == 0 ? Fixture.Profile.NearCandidates : Fixture.Profile.FarCandidates;
		std::vector<FVisionEntity> Expected;
		for (std::size_t Position = 0; Position < Cap; ++Position)
		{
			Expected.push_back(Ranked[Position].Entity);
		}
		std::sort(Found.begin(), Found.end());
		std::sort(Expected.begin(), Expected.end());
		if (!FVisionFixture::Require(Found == Expected, "Bounded selection equals full reference sort"))
		{
			return false;
		}
	}
	return true;
}

bool FVisionSelectionTest::BoundVisits()
{
	FVisionFixture Fixture(2, 8);
	Fixture.Profile.Limits.MaxCandidateVisits = 3;
	Fixture.Profile.Limits.MaxPairs = 2;
	Fixture.Observers[1].Engaged = std::span<const FVisionCandidateRef>(Fixture.References).last(1);
	Fixture.References[0].Expected.Generation = 2;
	Fixture.References[1].Prefilter = EVisionPrefilter::Occluded;
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	const FVisionCounters Counters = Fixture.Vision.GetCounters();
	const std::span<const FVisionRayRequest> Requests = Fixture.Port.GetLastRequests();
	return FVisionFixture::Require(Counters.CandidateVisits == 3 && Counters.CandidateDeferred == 14
									   && Counters.CandidateRejected == 2 && Requests.size() == 1
									   && Requests.front().Observer == Fixture.Observers[1].Entity,
		"Visits bound all paths and preserve engaged entry");
}

bool FVisionSelectionTest::CheckFov()
{
	FVisionFixture Fixture(1, 6);
	Fixture.Profile.NearCandidates = 6;
	Fixture.Profile.RangeMetres = 40.0;
	constexpr double Radians = std::numbers::pi_v<double> / 180.0;
	constexpr double BoundaryRadius = 20.0;
	const std::array<double, 4> Angles{10.0, 30.0, 100.0, 100.00001};
	for (std::size_t Index = 0; Index < Angles.size(); ++Index)
	{
		Fixture.Targets[Index].Points[0] = {BoundaryRadius * std::cos(Angles[Index] * Radians),
			BoundaryRadius * std::sin(Angles[Index] * Radians), 0.0};
	}
	Fixture.Targets[4].Points[0] = {40.0, 0.0, 0.0};
	Fixture.Targets[5].Points[0] = {40.00001, 0.0, 0.0};
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	const std::span<const FVisionRayRequest> Requests = Fixture.Port.GetLastRequests();
	if (!FVisionFixture::Require(Requests.size() == 4 && Fixture.Vision.GetCounters().CandidateRejected == 2,
			"Inclusive distance and signed wide FOV boundaries"))
	{
		return false;
	}
	for (const FVisionRayRequest& Ray : Requests)
	{
		if (!FVisionFixture::Require(Ray.Target != Fixture.Targets[3].Entity && Ray.Target != Fixture.Targets[5].Entity,
				"Outside range or peripheral angle is rejected"))
		{
			return false;
		}
	}
	return true;
}

bool FVisionSelectionTest::CheckZones()
{
	constexpr double Radians = std::numbers::pi_v<double> / 180.0;
	constexpr double Radius = 20.0;
	constexpr double Outside = 0.00001;
	for (const double HalfAngle : {10.0, 30.0})
	{
		for (const double Sign : {-1.0, 1.0})
		{
			FVisionFixture Fixture(1, 2);
			Fixture.Profile.NearCandidates = 1;
			const double Beyond = Sign * (HalfAngle + Outside) * Radians;
			const double Boundary = Sign * HalfAngle * Radians;
			Fixture.Targets[0].Points[0] = {Radius * std::cos(Beyond), Radius * std::sin(Beyond), 0.0};
			Fixture.Targets[1].Points[0] = {Radius * std::cos(Boundary), Radius * std::sin(Boundary), 0.0};
			if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok)
			{
				return false;
			}
			const std::span<const FVisionRayRequest> Requests = Fixture.Port.GetLastRequests();
			if (!FVisionFixture::Require(Requests.size() == 1 && Requests[0].Target == Fixture.Targets[1].Entity,
					"Exact foveal and central boundary ranks above the next zone"))
			{
				return false;
			}
		}
	}
	return true;
}

bool FVisionSelectionTest::CheckReserve()
{
	FVisionFixture Fixture(1, 5);
	Fixture.Observers[0].Engaged = std::span<const FVisionCandidateRef>(Fixture.References).first(4);
	Fixture.Observers[0].Nearby = std::span<const FVisionCandidateRef>(Fixture.References).last(1);
	Fixture.Targets.back().Threat = 10.0;
	Fixture.Profile.Limits.MaxRaysPerFrame = 2;
	Fixture.Profile.Limits.EngagedReserve = 2;
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	const std::span<const FVisionRayRequest> First = Fixture.Port.GetLastRequests();
	const FVisionCounters Initial = Fixture.Vision.GetCounters();
	if (!FVisionFixture::Require(First.size() == 2 && First[0].Target == Fixture.Targets[0].Entity
									 && First[1].Target == Fixture.Targets[1].Entity && Initial.RaysDeferred == 3
									 && Initial.MissedDeadlines == 3 && Initial.MissedEngagedDeadlines == 2,
			"Deterministic engaged overload and telemetry"))
	{
		return false;
	}
	if (Fixture.Tick(Fixture.Profile.EngagedRefreshUs) != EVisionStatus::Ok)
	{
		return false;
	}
	const std::span<const FVisionRayRequest> Second = Fixture.Port.GetLastRequests();
	return FVisionFixture::Require(Second.size() == 2 && Second[0].Target == Fixture.Targets[2].Entity
									   && Second[1].Target == Fixture.Targets[3].Entity
									   && Fixture.Vision.GetCounters().RaysScheduled == 2,
		"Oldest engaged deadlines use reserve before refreshed pairs");
}

bool FVisionSelectionTest::CheckFeasibleCadence()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Observers[0].Engaged = Fixture.References;
	Fixture.Observers[0].Nearby = {};
	Fixture.Targets[0].PointMask = 7;
	Fixture.Targets[0].Points[2] = {30.0, 0.0, -0.5};
	Fixture.Port.SetRule({0, 0, EVisionRayOutcome::Blocked});
	if (!Fixture.Prepare())
	{
		return false;
	}
	constexpr FVisionTimeUs Frames = 120;
	constexpr FVisionTimeUs CadenceUs = 33'333;
	std::size_t Refreshes = 0;
	bool bHasVisitedPelvis = false;
	for (FVisionTimeUs Index = 0; Index < Frames; ++Index)
	{
		if (Fixture.Tick(Index * CadenceUs) != EVisionStatus::Ok)
		{
			return false;
		}
		const FVisionCounters Work = Fixture.Vision.GetCounters();
		if (Work.MissedEngagedDeadlines != 0)
		{
			return false;
		}
		Refreshes += Work.RaysScheduled == 2 ? 1U : 0U;
		for (const FVisionRayRequest& Ray : Fixture.Port.GetLastRequests())
		{
			bHasVisitedPelvis |= Ray.Point == EVisionPoint::Pelvis;
		}
	}
	const FVisionTimeUs Expected = 1 + (Frames - 1) * CadenceUs / Fixture.Profile.EngagedRefreshUs;
	if (!FVisionFixture::Require(Refreshes == Expected && bHasVisitedPelvis,
			"Feasible 25 Hz refresh at 30 Hz cadence rotates past occluded first-sight points"))
	{
		return false;
	}
	return FVisionFixture::Require(Fixture.Tick(4'400'000) == EVisionStatus::Ok
									   && Fixture.Vision.GetCounters().RaysScheduled == 2
									   && Fixture.Vision.GetCounters().MissedEngagedDeadlines == 10,
		"Long gap records skipped refresh periods without a catch-up burst");
}

bool FVisionSelectionTest::CheckInitialSpread()
{
	constexpr std::size_t ObserverCount = 16;
	constexpr FVisionTimeUs Window = 100'000;
	constexpr FVisionTimeUs TickUs = 10'000;
	FVisionFixture Fixture(ObserverCount, 1);
	Fixture.Profile.MaxInitialRefreshDelayUs = Window;
	Fixture.Profile.Limits.MaxCandidateVisits = ObserverCount + 1;
	Fixture.Profile.EngagedRefreshUs = Fixture.Profile.UnseenRefreshUs;
	Fixture.Targets[0].PointMask = FVisionPointMask{1};
	Fixture.Observers[0].Engaged = Fixture.References;
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	const std::span<const FVisionRayRequest> First = Fixture.Port.GetLastRequests();
	if (First.empty() || First.size() >= ObserverCount || First.front().Observer != Fixture.Observers[0].Entity)
	{
		return false;
	}
	std::size_t Scheduled = Fixture.Vision.GetCounters().RaysScheduled;
	for (FVisionTimeUs Now = TickUs; Now <= Window; Now += TickUs)
	{
		if (Fixture.Tick(Now) != EVisionStatus::Ok || Fixture.Vision.GetCounters().MissedDeadlines != 0)
		{
			return false;
		}
		Scheduled += Fixture.Vision.GetCounters().RaysScheduled;
	}
	return FVisionFixture::Require(Scheduled == ObserverCount, "Spread covers all first samples inside the configured window");
}

bool FVisionSelectionTest::CheckVisitRetirement()
{
	FVisionFixture Fixture(1, 2);
	Fixture.Profile.Limits.MaxCandidateVisits = 1;
	Fixture.Targets[0].AngularSize = 100.0;
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok || Fixture.Tick(1) != EVisionStatus::Ok
		|| Fixture.Tick(10'000) != EVisionStatus::Ok || Fixture.Vision.GetObservations().empty())
	{
		return false;
	}
	const FVisionObservationId Seen = Fixture.Vision.GetObservations().front().Id;
	std::swap(Fixture.References[0], Fixture.References[1]);
	if (Fixture.Tick(20'000) != EVisionStatus::Ok || !Fixture.Vision.GetObservations().empty())
	{
		return false;
	}
	const std::span<const FVisionTransition> Changes = Fixture.Vision.GetTransitions();
	return FVisionFixture::Require(!Changes.empty() && Changes.back().Observation.Id == Seen
									   && Changes.back().Observation.Stage == EVisionStage::None
									   && !Changes.back().Observation.bHasFreshVisibility
									   && Fixture.Vision.GetCounters().CandidateDeferred == 1,
		"Rotating a deferred pair out does not transfer evidence");
}

bool FVisionSelectionTest::CheckPrepare()
{
	FVisionFixture Fixture(1, 1);
	if (!Fixture.Prepare())
	{
		return false;
	}
	const std::size_t Bytes = Fixture.Vision.GetReservedBytes();
	FVisionProfile Invalid = Fixture.Profile;
	Invalid.Limits.MaxCandidateVisits = (std::numeric_limits<std::size_t>::max)();
	if (!FVisionFixture::Require(Fixture.Vision.Prepare(Invalid) == EVisionStatus::CapacityExceeded
									 && Fixture.Vision.GetReservedBytes() == Bytes
									 && Fixture.Tick(0) == EVisionStatus::Ok,
			"Overflowing preparation preserves valid state"))
	{
		return false;
	}
	return FVisionFixture::Require(
		Fixture.Vision.Update({Fixture.Frame, 1, Fixture.Observers, Fixture.Targets}, Fixture.Port)
				== EVisionStatus::InvalidInput
			&& Fixture.Vision.GetCounters().InFlight == 1,
		"Duplicate frame cannot spend budget twice");
}
}

int main()
{
	return Nexus::Vision::Tests::FVisionSelectionTest::Run() ? 0 : 1;
}
