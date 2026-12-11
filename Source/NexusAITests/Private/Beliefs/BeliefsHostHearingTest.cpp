#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Attention/Attention.h"
#include "Attention/AttentionListener.h"
#include "Attention/Data/Structs/AttentionListenerConfig.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "Beliefs/BeliefTrack.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Perception/Beliefs/BeliefAcousticSample.h"
#include "Perception/Beliefs/BeliefHostCounters.h"
#include "Perception/Beliefs/BeliefHostFrame.h"
#include "Perception/Beliefs/BeliefHostSettings.h"
#include "Perception/Beliefs/NexusBeliefsHost.h"
#include "Vision/Data/Structs/VisionObservation.h"

#include <array>

namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostHearingTest, "NexusAI.Beliefs.HostHearing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBeliefsHostHearingTest::RunTest(const FString& /*Parameters*/)
{
	using namespace Attention;
	using namespace Beliefs;

	FNexusBeliefsHost Host;
	FBeliefHostSettings Settings;
	Settings.Audience = 9;
	Settings.Listener = {42, 1};
	Settings.VisionEpoch = 1;
	Settings.Runtime.MaxRetainedEvidence = 1;
	const Vision::FVisionObservation First{25, Settings.Audience, Vision::EVisionStage::Glimpse, 1, true,
		Vision::FVisionPositionEstimate{{200.0, 0.0, 0.0}, 1, 1, 500'000}};
	if (!TestTrue(TEXT("Prepare and fill admissible evidence history"),
			Host.Prepare(Settings) == EBeliefStatus::Ok
				&& Host.Update({1, {&First, 1}, {}, Settings.VisionEpoch}) == EBeliefStatus::Ok
				&& Host.GetBeliefs().GetTracks().size() == 1))
	{
		return false;
	}
	const FBeliefTrack* const Published = Host.GetBeliefs().GetTracks().data();
	constexpr FBeliefTimeUs SampleUs = 500'000;
	constexpr FBeliefTimeUs ArrivalUs = SampleUs + 10'000;
	constexpr FBeliefTimeUs ReleaseUs = ArrivalUs + 1'000'000;
	FBeliefAcousticSample Sample{{Settings.Listener, {EAttentionModality::Hearing, 0}, ArrivalUs}, FVector(100, 0, 0),
		FVector(2000, 0, 0), SampleUs, ArrivalUs, 24.0};
	if (!TestTrue(
			TEXT("Capture the sampled heard wedge"), Host.CaptureHeardSound(Sample) == EBeliefCaptureStatus::Captured))
	{
		return false;
	}

	FAttention Evaluator;
	constexpr FAttentionCategoryId Category = 1;
	std::array<FAttentionCategory, 1> Categories{};
	Categories[0].Id = Category;
	FAttentionProfile Profile;
	Profile.Categories = Categories;
	FAttentionListener Listener;
	if (!TestTrue(TEXT("Prepare actual Attention listener"),
			Evaluator.Prepare(Profile) == EAttentionStatus::Ok
				&& Listener.Prepare(Evaluator, {Settings.Listener}).Status == EAttentionStatus::Ok))
	{
		return false;
	}
	FAttentionSnapshot Snapshot;
	Snapshot.Binding = {Settings.Listener, Evaluator.GetRevision()};
	Snapshot.SampleUs = ArrivalUs;
	FAttentionCue Cue;
	Cue.Key = Sample.Key.Cue;
	Cue.Category = Category;
	Cue.ArrivalUs = ArrivalUs;
	Cue.SnrDb = Sample.SnrDb;
	std::array<FAttentionCognitive, 1> Released{};
	if (!TestTrue(TEXT("Release the cognitive lane from Attention"),
			Listener.Submit({Snapshot, {&Cue, 1}}).Status == EAttentionStatus::Ok
				&& Listener.Release({Snapshot.Binding, ReleaseUs, false, true, {}, Released}).Cognitive.Released == 1))
	{
		return false;
	}

	const FBeliefTimeUs InvalidFutureUs = ReleaseUs + Settings.Runtime.MaxLatenessUs;
	TestTrue(TEXT("A future frame from the wrong Vision epoch does not touch hearing or clock"),
		Host.Update({InvalidFutureUs, {&First, 1}, Released, Settings.VisionEpoch + 1})
				== EBeliefStatus::InvalidEvidence
			&& Host.GetBeliefs().GetTracks().data() == Published);
	Sample.SampledListenerCm = FVector(80'000, 0, 0);
	Sample.PerceivedEndpointCm = FVector(100'000, 0, 0);
	TestTrue(TEXT("Duplicate capture cannot replace the original geometry"),
		Host.CaptureHeardSound(Sample) == EBeliefCaptureStatus::Duplicate);
	if (!TestTrue(TEXT("A failed belief update preserves both active view and released cue"),
			Host.Update({ReleaseUs, {}, Released}) == EBeliefStatus::CapacityExceeded
				&& Host.GetBeliefs().GetTracks().data() == Published))
	{
		return false;
	}

	const FBeliefTimeUs RetryUs = Settings.Runtime.MaxLatenessUs + 2;
	if (!TestTrue(TEXT("Retry needs no second upstream release"),
			Host.Update({RetryUs, {}, {}}) == EBeliefStatus::Ok && Host.GetBeliefs().GetTracks().size() == 2))
	{
		return false;
	}
	const FBeliefTrack Sound = Host.GetBeliefs().GetTracks().back();
	TestTrue(TEXT("Heard belief uses old origin in metres with no identity"),
		Sound.Provenance == EBeliefProvenance::Hearing && Sound.Identity == 0 && Sound.LatestSampleUs == SampleUs
			&& Sound.Position.MeanM.X > 5.0 && Sound.Position.MeanM.X < 40.0 && Sound.Position.SigmaM > 3.0);
	TestTrue(
		TEXT("Duplicate progress is idempotent"), Host.Update({RetryUs, {}, Released}) == EBeliefStatus::Ok
													  && Host.GetBeliefs().GetTracks().back().Handle == Sound.Handle
													  && Host.GetBeliefs().GetTransitions().empty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostCueLifetimeTest, "NexusAI.Beliefs.HostCueLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBeliefsHostCueLifetimeTest::RunTest(const FString& /*Parameters*/)
{
	using namespace Attention;
	using namespace Beliefs;
	FNexusBeliefsHost Host;
	FBeliefHostSettings Settings;
	Settings.Audience = 3;
	Settings.Listener = {37, 1};
	Settings.VisionEpoch = 1;
	Settings.Runtime.MaxLatenessUs = 100;
	Settings.Runtime.FreshVisionUs = 50;
	if (!TestTrue(TEXT("Prepare host"), Host.Prepare(Settings) == EBeliefStatus::Ok))
	{
		return false;
	}

	FBeliefAcousticSample Sample{{Settings.Listener, {EAttentionModality::Hearing, 1}, 11}, FVector::ZeroVector,
		FVector(1000, 0, 0), 10, 11, 12.0};
	FAttentionCognitive Release{Settings.Listener, Sample.Key.Cue, Sample.Key.ArrivalUs, 20};
	TestTrue(TEXT("Cancelled payload stays closed through a matching release"),
		Host.CaptureHeardSound(Sample) == EBeliefCaptureStatus::Captured && Host.CancelHearing(Sample.Key)
			&& Host.Update({20, {}, {&Release, 1}}) == EBeliefStatus::Ok && Host.GetBeliefs().GetTracks().empty());
	++Sample.Key.Cue.Ordinal;
	Release.Cue = Sample.Key.Cue;
	TestTrue(TEXT("An expired cue never appears as a belief"),
		Host.CaptureHeardSound(Sample) == EBeliefCaptureStatus::Captured
			&& Host.Update({111, {}, {&Release, 1}}) == EBeliefStatus::Ok && Host.GetBeliefs().GetTracks().empty()
			&& Host.GetCounters().HearingExpired == 1);

	constexpr FBeliefTimeUs NextSampleUs = 120;
	++Sample.Key.Cue.Ordinal;
	Sample.SampleUs = NextSampleUs;
	Sample.Key.ArrivalUs = NextSampleUs;
	Sample.ReceptionUs = NextSampleUs;
	Release = {Settings.Listener, Sample.Key.Cue, NextSampleUs, NextSampleUs};
	if (!TestTrue(TEXT("Retain old-generation cue before attempting replacement"),
			Host.CaptureHeardSound(Sample) == EBeliefCaptureStatus::Captured))
	{
		return false;
	}
	FBeliefHostSettings DifferentListener = Settings;
	++DifferentListener.Listener.Id;
	++DifferentListener.VisionEpoch;
	TestTrue(TEXT("One host cannot cycle through listener IDs and reuse a previous generation"),
		Host.Prepare(DifferentListener) == EBeliefStatus::InvalidSettings);
	++Settings.Listener.Generation;
	++Settings.VisionEpoch;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		TestTrue(TEXT("Failed replacement retains the previous binding and captures"),
			Host.Prepare(Settings) == EBeliefStatus::AllocationFailure && Host.GetCounters().HearingCaptured == 3);
	}
	TestTrue(TEXT("Successful rebind cannot deliver old-generation cues"),
		Host.Prepare(Settings) == EBeliefStatus::Ok
			&& Host.Update({NextSampleUs, {}, {&Release, 1}}) == EBeliefStatus::Ok
			&& Host.GetBeliefs().GetTracks().empty() && Host.GetCounters().HearingUnmatched == 1);
	return true;
}
}

#endif
