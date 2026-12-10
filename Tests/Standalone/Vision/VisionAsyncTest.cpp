#include "VisionFixture.h"
#include "VisionScene.h"

#include <array>

namespace Nexus::Vision::Tests
{
class FVisionAsyncTest
{
public:
	[[nodiscard]] static bool Run()
	{
		return CheckGeometry() && CheckSuperseded() && CheckGeneration() && CheckCancellation() && CheckMalformed()
			&& CheckFailedSubmission() && CheckInvalidPoll();
	}

private:
	[[nodiscard]] static bool CheckGeometry();
	[[nodiscard]] static bool CheckSuperseded();
	[[nodiscard]] static bool CheckGeneration();
	[[nodiscard]] static bool CheckCancellation();
	[[nodiscard]] static bool CheckMalformed();
	[[nodiscard]] static bool CheckFailedSubmission();
	[[nodiscard]] static bool CheckInvalidPoll();
};

bool FVisionAsyncTest::CheckGeometry()
{
	FVisionRayRequest Ray;
	Ray.Observer = {1, 1};
	Ray.Target = {2, 1};
	Ray.To = {10.0, 0.0, 0.0};
	Ray.EndpointToleranceMetres = 0.125;
	const std::array<FVisionBox, 5> Ignored{{{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}, Ray.Observer, 1},
		{{2.0, -1.0, -1.0}, {3.0, 1.0, 1.0}, Ray.Target, 1}, {{4.0, -1.0, -1.0}, {5.0, 1.0, 1.0}, {}, 2},
		{{9.875, -1.0, -1.0}, {10.0, 1.0, 1.0}, {}, 1}, {{10.1, -1.0, -1.0}, {11.0, 1.0, 1.0}, {}, 1}}};
	const FVisionBox Before{{9.75, -1.0, -1.0}, {10.0, 1.0, 1.0}, {}, 1};
	const FVisionBox StartInside{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}, {}, 1};
	const bool bIsValid = FVisionScene::Trace(Ray, Ignored) == EVisionRayOutcome::Clear
					   && FVisionScene::Trace(Ray, {&Before, 1}) == EVisionRayOutcome::Blocked
					   && FVisionScene::Trace(Ray, {&StartInside, 1}) == EVisionRayOutcome::Blocked;
	Ray.To = Ray.From;
	return FVisionFixture::Require(bIsValid && FVisionScene::Trace(Ray, Ignored) == EVisionRayOutcome::Failed,
		"Finite segment, toleranced endpoint, categories, self/target, start-inside and degenerate fixture");
}

bool FVisionAsyncTest::CheckSuperseded()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Profile.UnseenRefreshUs = 10;
	if (!Fixture.Prepare())
	{
		return false;
	}
	Fixture.Port.SetRule({2});
	if (Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	Fixture.Port.SetRule({0, 0, EVisionRayOutcome::Blocked});
	return FVisionFixture::Require(Fixture.Tick(10) == EVisionStatus::Ok && Fixture.Tick(20) == EVisionStatus::Ok
									   && Fixture.Tick(30) == EVisionStatus::Ok
									   && Fixture.Vision.GetCounters().StaleResults == 1
									   && Fixture.Vision.GetObservations().empty(),
		"Delayed prior sample cannot overwrite newer blocked evidence");
}

bool FVisionAsyncTest::CheckGeneration()
{
	FVisionFixture Fixture(1, 1);
	if (!Fixture.Prepare())
	{
		return false;
	}
	Fixture.Port.SetRule({1});
	if (Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	++Fixture.Targets[0].Entity.Generation;
	Fixture.References[0].Expected = Fixture.Targets[0].Entity;
	Fixture.Port.SetRule({0, 0, EVisionRayOutcome::Blocked});
	return FVisionFixture::Require(Fixture.Tick(1) == EVisionStatus::Ok && Fixture.Tick(2) == EVisionStatus::Ok
									   && Fixture.Vision.GetCounters().ActivePairs == 1
									   && Fixture.Vision.GetCounters().StaleResults == 1,
		"Slot reused by a new entity generation rejects prior ticket");
}

bool FVisionAsyncTest::CheckCancellation()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Profile.Limits.MaxOutstandingBatches = 1;
	Fixture.Profile.BatchTimeoutUs = 10;
	Fixture.Profile.UnseenRefreshUs = 5;
	if (!Fixture.Prepare())
	{
		return false;
	}
	Fixture.Port.SetRule({99, 1, EVisionRayOutcome::Clear});
	if (!FVisionFixture::Require(
			Fixture.Tick(0) == EVisionStatus::Ok && Fixture.Vision.Prepare(Fixture.Profile) == EVisionStatus::Pending
				&& Fixture.Tick(10) == EVisionStatus::Backpressure && Fixture.Port.GetCancelCalls() == 1
				&& Fixture.Vision.GetCounters().InFlight == 1,
			"Timeout must retain buffer until adapter acknowledgement"))
	{
		return false;
	}
	return FVisionFixture::Require(
		Fixture.Tick(11) == EVisionStatus::Ok && Fixture.Vision.GetCounters().CancelledResults == 1
			&& Fixture.Vision.GetCounters().InFlight == 1
			&& Fixture.Vision.Shutdown(Fixture.Port) == EVisionStatus::Pending
			&& Fixture.Tick(12) == EVisionStatus::InvalidInput
			&& Fixture.Vision.Shutdown(Fixture.Port) == EVisionStatus::Ok && Fixture.Port.GetCancelCalls() == 2
			&& Fixture.Vision.GetCounters().InFlight == 0,
		"Shutdown is explicit and releases only acknowledged tickets");
}

bool FVisionAsyncTest::CheckMalformed()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Targets[0].PointMask = 3;
	if (!Fixture.Prepare())
	{
		return false;
	}
	Fixture.Port.SetRule({0, 0, EVisionRayOutcome::Clear, false, true, false, true});
	return FVisionFixture::Require(Fixture.Tick(0) == EVisionStatus::Ok && Fixture.Tick(1) == EVisionStatus::Ok
									   && Fixture.Vision.GetCounters().FailedResults == 2
									   && Fixture.Vision.GetCounters().StaleResults == 1
									   && Fixture.Vision.GetObservations().empty(),
		"Conflicting duplicate and missing results give no evidence");
}

bool FVisionAsyncTest::CheckInvalidPoll()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Profile.Limits.MaxOutstandingBatches = 1;
	Fixture.Profile.UnseenRefreshUs = 1;
	if (!Fixture.Prepare())
	{
		return false;
	}
	Fixture.Port.SetRule({0, 1, EVisionRayOutcome::Clear, false, false, false, false, true});
	if (Fixture.Tick(0) != EVisionStatus::Ok)
	{
		return false;
	}
	Fixture.Port.SetRule({});
	return FVisionFixture::Require(
		Fixture.Tick(1) == EVisionStatus::Backpressure && Fixture.Port.GetCancelCalls() == 1
			&& Fixture.Tick(2) == EVisionStatus::Backpressure && Fixture.Vision.GetCounters().InFlight == 1
			&& Fixture.Tick(3) == EVisionStatus::Ok && Fixture.Vision.GetCounters().CancelledResults == 1,
		"Unknown poll status cannot authorize reuse without completion or cancellation acknowledgement");
}

bool FVisionAsyncTest::CheckFailedSubmission()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Targets[0].PointMask = 3;
	Fixture.Profile.Limits.MaxRaysPerFrame = 1;
	Fixture.Profile.Limits.EngagedReserve = 0;
	if (!Fixture.Prepare())
	{
		return false;
	}
	Fixture.Port.SetSubmitStatus(EVisionSubmitStatus::Unavailable);
	if (!FVisionFixture::Require(
			Fixture.Tick(0) == EVisionStatus::AdapterUnavailable && Fixture.Vision.GetCounters().RaysScheduled == 0
				&& Fixture.Vision.GetCounters().RaysDeferred == 2 && Fixture.Vision.GetCounters().InFlight == 0,
			"Failed submission admits no rays"))
	{
		return false;
	}
	Fixture.Port.SetSubmitStatus(EVisionSubmitStatus::Accepted);
	if (!FVisionFixture::Require(Fixture.Tick(1) == EVisionStatus::Ok
									 && Fixture.Port.GetLastRequests()[0].Point == EVisionPoint::Chest
									 && Fixture.Vision.GetCounters().RaysDeferred == 1,
			"Failed submit preserves chest-first cursor"))
	{
		return false;
	}
	return FVisionFixture::Require(Fixture.Tick(2) == EVisionStatus::Ok
									   && Fixture.Port.GetLastRequests()[0].Point == EVisionPoint::Head
									   && Fixture.Vision.GetCounters().RaysDeferred == 0,
		"Deferred second point remains due");
}
}

int main()
{
	return Nexus::Vision::Tests::FVisionAsyncTest::Run() ? 0 : 1;
}
