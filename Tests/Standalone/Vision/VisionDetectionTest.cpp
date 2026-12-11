#include "VisionFixture.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::Vision::Tests
{
class FVisionDetectionTest
{
public:
	[[nodiscard]] static bool Run()
	{
		return CheckPartial() && CheckDelayedPositionEstimate() && CheckCadence() && CheckRecognition() && CheckHold()
			&& CheckPromotionAtExpiry() && CheckPromotionDeadline();
	}

private:
	static constexpr FVisionTimeUs LongRefreshInterval = 10'000'000;
	static constexpr FVisionTimeUs ConsumeUs = 10'000;
	static void Configure(FVisionFixture& Fixture) noexcept;
	[[nodiscard]] static bool CheckPartial();
	[[nodiscard]] static bool CheckDelayedPositionEstimate();
	[[nodiscard]] static bool CheckCadence();
	[[nodiscard]] static bool CheckRecognition();
	[[nodiscard]] static bool CheckHold();
	[[nodiscard]] static bool CheckPromotionAtExpiry();
	[[nodiscard]] static bool CheckPromotionDeadline();
	[[nodiscard]] static std::vector<FVisionTransition> RunCadence(FVisionTimeUs Step);
	[[nodiscard]] static EVisionStage GetStage(const FVisionFixture& Fixture) noexcept;
};

void FVisionDetectionTest::Configure(FVisionFixture& Fixture) noexcept
{
	Fixture.Profile.EngagedRefreshUs = LongRefreshInterval;
	Fixture.Profile.IdentifiedRefreshUs = LongRefreshInterval;
	Fixture.Profile.NoticedRefreshUs = LongRefreshInterval;
	Fixture.Profile.UnseenRefreshUs = LongRefreshInterval;
	Fixture.Profile.FarRefreshUs = LongRefreshInterval;
}

EVisionStage FVisionDetectionTest::GetStage(const FVisionFixture& Fixture) noexcept
{
	const std::span<const FVisionObservation> Observations = Fixture.Vision.GetObservations();
	return Observations.empty() ? EVisionStage::None : Observations.front().Stage;
}

bool FVisionDetectionTest::CheckPartial()
{
	FVisionFixture Fixture(1, 1);
	Configure(Fixture);
	Fixture.Targets[0].PointMask = 3;
	Fixture.Targets[0].AngularSize = 2.0;
	const FVisionBox HeadBlocker{{14.9, -1.0, 0.2}, {15.1, 1.0, 0.4}, {}, 1};
	Fixture.Port.SetScene({&HeadBlocker, 1});
	Fixture.Port.SetRule({0, 0, EVisionRayOutcome::Clear, true, true});
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok || Fixture.Tick(ConsumeUs) != EVisionStatus::Ok)
	{
		return false;
	}
	// Chest weight .30, gain 2/s. It takes .15 / .60 = .25 s after consumption.
	constexpr FVisionTimeUs GlimpseUs = ConsumeUs + 250'000;
	if (!FVisionFixture::Require(
			Fixture.Tick(GlimpseUs - 1) == EVisionStatus::Ok && GetStage(Fixture) == EVisionStage::None
				&& Fixture.Tick(GlimpseUs) == EVisionStatus::Ok && GetStage(Fixture) == EVisionStage::Glimpse
				&& Fixture.Vision.GetObservations()[0].bHasFreshVisibility
				&& Fixture.Vision.GetObservations()[0].LastVisibleUs == 0,
			"Partial visibility reaches threshold using only chest evidence and starts at consumption"))
	{
		return false;
	}
	const FVisionTimeUs Expiry = Fixture.Profile.EvidenceTtlUs[0];
	return FVisionFixture::Require(Fixture.Tick(Expiry) == EVisionStatus::Ok
									   && GetStage(Fixture) == EVisionStage::Glimpse
									   && !Fixture.Vision.GetObservations()[0].bHasFreshVisibility,
		"Evidence expires exactly at its sample TTL");
}

bool FVisionDetectionTest::CheckDelayedPositionEstimate()
{
	FVisionFixture Fixture(1, 1);
	Configure(Fixture);
	Fixture.Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Fixture.Port.SetRule({1});
	constexpr FVisionTimeUs SampleUs = 1'000;
	constexpr FVisionTimeUs AppliedUs = 20'000;
	constexpr FVisionTimeUs GlimpseUs = AppliedUs + 150'001;
	const FVisionVector SampledPosition = Fixture.Targets[0].Points[0];
	if (!Fixture.Prepare() || Fixture.Tick(SampleUs) != EVisionStatus::Ok)
	{
		return false;
	}
	const FVisionSequence Sequence = Fixture.Port.GetLastRequests().front().Sequence;
	Fixture.Targets[0].Points[0].X += 20.0;
	if (Fixture.Tick(ConsumeUs) != EVisionStatus::Ok || Fixture.Tick(AppliedUs) != EVisionStatus::Ok
		|| Fixture.Tick(GlimpseUs) != EVisionStatus::Ok || GetStage(Fixture) != EVisionStage::Glimpse)
	{
		return false;
	}

	const FVisionObservation Delayed = Fixture.Vision.GetObservations().front();
	const FVisionTimeUs ExpiryUs = SampleUs + Fixture.Profile.EvidenceTtlUs[0];
	return FVisionFixture::Require(Delayed.PositionEstimate && Delayed.PositionEstimate->PositionM.X == SampledPosition.X
			&& Delayed.PositionEstimate->SampleUs == SampleUs && Delayed.PositionEstimate->Sequence == Sequence
			&& Delayed.PositionEstimate->ExpiresUs == ExpiryUs && Fixture.Tick(ExpiryUs) == EVisionStatus::Ok
			&& !Fixture.Vision.GetObservations().empty() && !Fixture.Vision.GetObservations().front().PositionEstimate,
		"Delayed vision estimates retain their accepted ray geometry and expire with the sample");
}

std::vector<FVisionTransition> FVisionDetectionTest::RunCadence(const FVisionTimeUs Step)
{
	FVisionFixture Fixture(1, 1);
	Configure(Fixture);
	Fixture.Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Fixture.Profile.EvidenceTtlUs.fill(1'200'000);
	Fixture.Targets[0].bHasRecognitionCue = true;
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok || Fixture.Tick(ConsumeUs) != EVisionStatus::Ok)
	{
		return {};
	}
	std::vector<FVisionTransition> Transitions;
	constexpr FVisionTimeUs EndUs = 6'200'000;
	for (FVisionTimeUs AtUs = ConsumeUs; AtUs < EndUs;)
	{
		AtUs = std::min(AtUs + Step, EndUs);
		if (Fixture.Tick(AtUs) != EVisionStatus::Ok)
		{
			return {};
		}
		const std::span<const FVisionTransition> Changes = Fixture.Vision.GetTransitions();
		Transitions.insert(Transitions.end(), Changes.begin(), Changes.end());
	}
	return Transitions;
}

bool FVisionDetectionTest::CheckCadence()
{
	const std::vector<FVisionTransition> Coarse = RunCadence(1'000'000);
	const std::vector<FVisionTransition> Fine = RunCadence(17'000);
	const std::vector<FVisionTransition> Replay = RunCadence(17'000);
	const std::array<EVisionStage, 8> Stages{EVisionStage::Glimpse, EVisionStage::Noticed, EVisionStage::Identified,
		EVisionStage::Recognized, EVisionStage::Identified, EVisionStage::Noticed, EVisionStage::Glimpse,
		EVisionStage::None};
	const std::array<FVisionTimeUs, 4> GainBoundaries{160'000, 360'000, 710'000, 910'000};
	if (!FVisionFixture::Require(
			Fine.size() == Stages.size() && Coarse.size() == Fine.size() && Replay.size() == Fine.size(),
			"Staged gain and decay integrate across slow or staggered clocks"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Stages.size(); ++Index)
	{
		const FVisionTransition& A = Coarse[Index];
		const FVisionTransition& B = Fine[Index];
		const FVisionTransition& C = Replay[Index];
		if (!FVisionFixture::Require(A.Observation.Stage == Stages[Index] && A.Observation.Stage == B.Observation.Stage
										 && B.Previous == C.Previous && B.Observation.Stage == C.Observation.Stage
										 && B.Observation.Id == C.Observation.Id && A.ChangedUs == B.ChangedUs
										 && B.ChangedUs == C.ChangedUs
										 && (Index >= GainBoundaries.size() || A.ChangedUs == GainBoundaries[Index]),
				"Replay and elapsed-time detection equal golden stage boundaries"))
		{
			return false;
		}
	}
	return true;
}

bool FVisionDetectionTest::CheckRecognition()
{
	FVisionFixture Fixture(1, 2);
	Configure(Fixture);
	Fixture.Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Fixture.Profile.EvidenceTtlUs.fill(2'000'000);
	for (FVisionTarget& Target : Fixture.Targets)
	{
		Target.bHasRecognitionCue = true;
		Target.Points[0] = {Fixture.Profile.RecognitionRangeMetres, 0.0, 0.0};
	}
	Fixture.Targets.back().Points[0].X += 0.001;
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok || Fixture.Tick(ConsumeUs) != EVisionStatus::Ok
		|| Fixture.Tick(1'000'000) != EVisionStatus::Ok)
	{
		return false;
	}
	const std::span<const FVisionObservation> Observations = Fixture.Vision.GetObservations();
	return FVisionFixture::Require(Observations.size() == 2 && Observations[0].Stage == EVisionStage::Recognized
									   && Observations[1].Stage == EVisionStage::Identified,
		"Recognition requires evidence and inclusive recognition distance");
}

bool FVisionDetectionTest::CheckPromotionAtExpiry()
{
	FVisionFixture Fixture(1, 1);
	Configure(Fixture);
	Fixture.Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Fixture.Profile.Thresholds[1] = 0.25;
	Fixture.Targets[0].AngularSize = 0.5;
	return FVisionFixture::Require(
		Fixture.Prepare() && Fixture.Tick(0) == EVisionStatus::Ok && Fixture.Tick(0) == EVisionStatus::Ok
			&& Fixture.Tick(Fixture.Profile.EvidenceTtlUs[0]) == EVisionStatus::Ok
			&& GetStage(Fixture) == EVisionStage::None && Fixture.Vision.GetTransitions().empty(),
		"Threshold reached at expiry does not promote without fresh evidence");
}

bool FVisionDetectionTest::CheckPromotionDeadline()
{
	FVisionFixture Fixture(1, 1);
	Fixture.Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Fixture.Profile.NoticedRefreshUs = 40'000;
	return FVisionFixture::Require(
		Fixture.Prepare() && Fixture.Tick(0) == EVisionStatus::Ok && Fixture.Tick(1) == EVisionStatus::Ok
			&& Fixture.Tick(190'000) == EVisionStatus::Ok && GetStage(Fixture) == EVisionStage::Glimpse
			&& Fixture.Vision.GetCounters().RaysScheduled == 1 && Fixture.Vision.GetCounters().MissedDeadlines == 0,
		"Faster stage cadence begins at promotion without backdating missed periods");
}

bool FVisionDetectionTest::CheckHold()
{
	FVisionFixture Fixture(1, 1);
	Configure(Fixture);
	Fixture.Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Fixture.Profile.EvidenceTtlUs.fill(200'000);
	Fixture.Profile.MinimumHoldUs = 1'000'000;
	Fixture.Profile.DecayPerSecond.fill(10.0);
	if (!Fixture.Prepare() || Fixture.Tick(0) != EVisionStatus::Ok || Fixture.Tick(ConsumeUs) != EVisionStatus::Ok)
	{
		return false;
	}
	return FVisionFixture::Require(
		Fixture.Tick(1'159'999) == EVisionStatus::Ok && GetStage(Fixture) == EVisionStage::Glimpse
			&& Fixture.Tick(1'160'000) == EVisionStatus::Ok && GetStage(Fixture) == EVisionStage::None,
		"Minimum stage hold and decay");
}
}

int main()
{
	return Nexus::Vision::Tests::FVisionDetectionTest::Run() ? 0 : 1;
}
