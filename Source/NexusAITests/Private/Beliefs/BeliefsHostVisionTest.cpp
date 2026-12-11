#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Vision/VisionAutomationPort.h"
#include "Beliefs/BeliefTrack.h"
#include "Perception/Beliefs/BeliefHostFrame.h"
#include "Perception/Beliefs/BeliefHostSettings.h"
#include "Perception/Beliefs/NexusBeliefsHost.h"
#include "Vision/Vision.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionObservation.h"
#include "Vision/Data/Structs/VisionProfile.h"

#include <array>

namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostVisionTest, "NexusAI.Beliefs.HostVision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBeliefsHostVisionTest::RunTest(const FString& /*Parameters*/)
{
	using namespace Beliefs;
	using namespace Vision;
	constexpr FBeliefAudienceId Audience = 17;
	FNexusBeliefsHost Host;
	FBeliefHostSettings Settings;
	Settings.Audience = Audience;
	Settings.Listener = {42, 1};
	Settings.VisionEpoch = 1;
	Settings.Runtime.Filter.LostAfterUs = 900'000;
	if (!TestTrue(TEXT("Prepare audience"), Host.Prepare(Settings) == EBeliefStatus::Ok))
	{
		return false;
	}
	FVision Sensor;
	FVisionProfile Profile;
	Profile.Limits = {1, 1, 1, 1, 1, 0, 1, 1, 32 * 1024};
	Profile.PointWeights = {1.0, 0, 0, 0, 0, 0, 0, 0};
	Profile.UnseenRefreshUs = 1'000'000;
	Profile.NoticedRefreshUs = 1'000'000;
	Profile.IdentifiedRefreshUs = 1'000'000;
	Vision::Tests::FVisionAutomationPort Port(Profile.Limits.MaxRaysPerFrame);

	if (!TestTrue(TEXT("Prepare native Vision"), Sensor.Prepare(Profile) == EVisionStatus::Ok))
	{
		return false;
	}
	std::array<FVisionObserver, 1> Observers{};
	std::array<FVisionTarget, 1> Targets{};
	Observers[0].Entity = {1, 1};
	Observers[0].Audience = Audience;
	Targets[0].Entity = {2, 1};
	Targets[0].Points[0] = {30.0, 0.0, 0.0};
	Targets[0].AngularSize = 4.0;
	const std::array<FVisionCandidateRef, 1> References{{{Targets[0].Entity, 0}}};
	Observers[0].Nearby = References;
	const EVisionStatus Submitted = Sensor.Update({1, 0, Observers, Targets}, Port);
	Targets[0].Points[0].X = 64.0;
	const EVisionStatus Polled = Sensor.Update({2, 10, Observers, Targets}, Port);
	Targets[0].Points[0].X = 88.0;
	constexpr FBeliefTimeUs DetectionUs = 180'000;
	const EVisionStatus Published = Sensor.Update({3, DetectionUs, Observers, Targets}, Port);
	TestTrue(TEXT("Final observations from a replaced Vision producer cannot enter"),
		Host.Update({DetectionUs, Sensor.GetObservations(), {}, Settings.VisionEpoch + 1})
				== EBeliefStatus::InvalidEvidence
			&& Host.GetBeliefs().GetTracks().empty());
	const EBeliefStatus Applied = Host.Update({DetectionUs, Sensor.GetObservations(), {}, Settings.VisionEpoch});
	if (!TestTrue(TEXT("Accepted ray sample obtains identified belief through native Vision"),
			Submitted == EVisionStatus::Ok && Polled == EVisionStatus::Ok && Published == EVisionStatus::Ok
				&& Applied == EBeliefStatus::Ok && Host.GetBeliefs().GetTracks().size() == 1))
	{
		static_cast<void>(Sensor.Shutdown(Port));
		return false;
	}
	const FBeliefTrack Initial = Host.GetBeliefs().GetTracks().front();
	TestTrue(TEXT("Belief reflects sampled point while hidden current target moves"),
		Initial.State == EBeliefTrackState::Visible && Initial.Position.MeanM.X == 30.0 && Initial.Identity == 0);

	constexpr FBeliefTimeUs RecentUs = 600'000;
	TestTrue(TEXT("Expired visibility does not refresh the track"),
		Sensor.Update({4, RecentUs, Observers, Targets}, Port) == EVisionStatus::Ok
			&& Host.Update({RecentUs, Sensor.GetObservations(), {}, Settings.VisionEpoch}) == EBeliefStatus::Ok
			&& Host.GetBeliefs().GetTracks().front().State == EBeliefTrackState::Recent);
	constexpr FBeliefTimeUs RefreshUs = 1'000'000;
	Targets[0].Points[0].X = 31.0;
	TestTrue(TEXT("No usable observation lets the track go Lost"),
		Sensor.Update({5, RefreshUs, Observers, Targets}, Port) == EVisionStatus::Ok
			&& Host.Update({RefreshUs, Sensor.GetObservations(), {}, Settings.VisionEpoch}) == EBeliefStatus::Ok
			&& Host.GetBeliefs().GetTracks().front().State == EBeliefTrackState::Lost);
	TestTrue(TEXT("New accepted observation reacquires the same track"),
		Sensor.Update({6, RefreshUs + 10, Observers, Targets}, Port) == EVisionStatus::Ok
			&& Host.Update({RefreshUs + 10, Sensor.GetObservations(), {}, Settings.VisionEpoch}) == EBeliefStatus::Ok
			&& Host.GetBeliefs().GetTracks().front().Handle == Initial.Handle
			&& Host.GetBeliefs().GetTracks().front().State == EBeliefTrackState::Visible);
	TestTrue(TEXT("Drain native Vision"), Sensor.Shutdown(Port) == EVisionStatus::Ok);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostVisionIntegrityTest, "NexusAI.Beliefs.HostVisionIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBeliefsHostVisionIntegrityTest::RunTest(const FString& /*Parameters*/)
{
	using namespace Beliefs;
	using namespace Vision;
	FNexusBeliefsHost Host;
	FBeliefHostSettings Settings;
	Settings.Audience = 17;
	Settings.Listener = {42, 1};
	Settings.VisionEpoch = 1;
	const FVisionObservation Original{25, Settings.Audience, EVisionStage::Identified, 10, true,
		FVisionPositionEstimate{{30.0, 0.0, 0.0}, 1, 10, 500'000}};
	FVisionObservation Altered = Original;
	Altered.PositionEstimate->PositionM.X = 31.0;
	const std::array<FVisionObservation, 2> Forward{Original, Altered};
	const std::array<FVisionObservation, 2> Reverse{Altered, Original};
	const std::array<FVisionObservation, 2> Duplicates{Original, Original};
	if (!TestTrue(TEXT("A conflicting duplicate batch preserves the initial runtime regardless of input order"),
			Host.Prepare(Settings) == EBeliefStatus::Ok
				&& Host.Update({20, Forward, {}, 1}) == EBeliefStatus::InvalidEvidence
				&& Host.Update({20, Reverse, {}, 1}) == EBeliefStatus::InvalidEvidence
				&& Host.GetBeliefs().GetTracks().empty() && Host.Update({10, Duplicates, {}, 1}) == EBeliefStatus::Ok
				&& Host.GetBeliefs().GetTracks().size() == 1))
	{
		return false;
	}
	const FBeliefTrack* const Published = Host.GetBeliefs().GetTracks().data();
	Altered = Original;
	Altered.PositionEstimate->SampleUs = 11;
	TestTrue(TEXT("Retiming an existing raw key is rejected before duplicate suppression"),
		Host.Update({20, {&Altered, 1}, {}, 1}) == EBeliefStatus::InvalidEvidence);
	Altered = Original;
	++Altered.PositionEstimate->ExpiresUs;
	TestTrue(TEXT("Rewriting existing expiry preserves the view and accepted clock"),
		Host.Update({20, {&Altered, 1}, {}, 1}) == EBeliefStatus::InvalidEvidence
			&& Host.GetBeliefs().GetTracks().data() == Published
			&& Host.Update({10, Duplicates, {}, 1}) == EBeliefStatus::Ok
			&& Host.GetBeliefs().GetTracks().front().Position.MeanM.X == 30.0);
	return true;
}
}

#endif
