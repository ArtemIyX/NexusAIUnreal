#include "UtilityWorldFixture.h"
#include "UtilityLiveProfileFixture.h"
#include "../Runtime/RuntimeWorldFixture.h"
#include "Misc/AutomationTest.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"

#include <chrono>
#include <thread>

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityComponentStallTest, "NexusAI.Utility.Runtime.ComponentGameThreadStall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityComponentStallTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	FUtilityWorldFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset);
	if (!TestNotNull(TEXT("Actual Game component spawns"), Agent)
		|| !TestTrue(TEXT("Component registration acknowledges"), World.AwaitRegistered(*Agent)))
	{
		return false;
	}
	const FUtilityFactSample Health{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	const FUtilityFactSample Ready{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0};
	const FUtilityTargetSample Target{{21, 3}, 100000, 1.0F, std::span{&Ready, 1}};
	if (Agent->SetOwnBodyFacts(std::span{&Health, 1}) || Agent->PublishTargets(1, std::span{&Target, 1}))
	{
		return false;
	}
	const FNexusUtilityClientHandle Handle = Agent->GetUtilityClientHandle();
	const std::uint64_t Revision = Asset.AcquireRevision()->GetCooked().GetRevision();
	FEvent* Begin = FPlatformProcess::GetSynchEventFromPool(true);
	FEvent* Release = FPlatformProcess::GetSynchEventFromPool(true);
	if (!Begin || !Release)
	{
		if (Begin) { FPlatformProcess::ReturnSynchEventToPool(Begin); }
		if (Release) { FPlatformProcess::ReturnSynchEventToPool(Release); }
		return false;
	}
	Begin->Reset();
	Release->Reset();
	bool bPassed = false;
	std::uint64_t FirstTick = 0;
	std::uint64_t LaterTick = 0;
	std::thread Observer([Session = Handle.Session, Token = Handle.Token, Revision, TargetKey = Target.Key,
		Begin, Release, &bPassed, &FirstTick, &LaterTick] {
		if (!Begin->Wait(10000))
		{
			Release->Trigger();
			return;
		}
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		std::uint64_t FirstCount = 0;
		while (std::chrono::steady_clock::now() < Deadline)
		{
			FUtilityClientProgress Progress;
			static_cast<void>(Session->Pump({}, Progress));
			FUtilityClientMirror Mirror;
			if (Session->ReadMirror(Token, Mirror).Status == EUtilityClientStatus::Ready && Mirror.bRegistered
				&& Mirror.Observation.Choice.Identity.Option == FFixture::TargetOption
				&& Mirror.Observation.Choice.Identity.Target == TargetKey
				&& Mirror.Observation.Choice.Revision == Revision && Mirror.Observation.EvaluationCount > 0)
			{
				if (FirstCount == 0)
				{
					FirstCount = Mirror.Observation.EvaluationCount;
					FirstTick = Mirror.Tick;
					static_cast<void>(Session->TryWake(Token));
				}
				else if (Mirror.Observation.EvaluationCount > FirstCount && Mirror.Tick > FirstTick
					&& Mirror.Observation.LastEvaluation > FirstTick)
				{
					LaterTick = Mirror.Tick;
					bPassed = true;
					break;
				}
			}
			std::this_thread::yield();
		}
		Release->Trigger();
	});
	// Observer captures only pure session/token/values: no UObject, world, host, instance or task pump.
	Begin->Trigger();
	const bool bReleased = Release->Wait(11000);
	Observer.join();
	FPlatformProcess::ReturnSynchEventToPool(Begin);
	FPlatformProcess::ReturnSynchEventToPool(Release);
	return TestTrue(TEXT("Real component Utility option/target/revision/count advances before game-thread release"),
		bReleased && bPassed && LaterTick > FirstTick);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityCaptureCadenceTest, "NexusAI.Utility.Runtime.ComponentCaptureNoWake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityCaptureCadenceTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Asset = FUtilityLiveProfileFixture::Make();
	FUtilityWorldFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset, true);
	if (!Agent || !World.AwaitRegistered(*Agent) || !World.AwaitEvaluation(*Agent, 0))
	{
		return false;
	}
	const FUtilityAgentObservation Before = Agent->GetUtilityObservation();
	auto Host = World.GetSubsystem()->GetHostHandle();
	AIRuntime::FRuntimeWorkerObservation Paused;
	if (!TestTrue(TEXT("Pause actual worker before arming"),
		Host->RequestPause() == AIRuntime::ERuntimeWorkerStatus::Ready
		&& AIRuntime::Tests::ObserveRuntimeHost(Host, Paused, true)))
	{
		return false;
	}
	const bool bArmed = Agent->RequestUtilityCapture();
	const FNexusUtilityClientHandle Handle = Agent->GetUtilityClientHandle();
	FUtilityClientProgress Progress;
	static_cast<void>(Handle.Session->Pump({}, Progress));
	FUtilityDecisionCapture Unreadable;
	const bool bUnavailable = !Agent->CopyUtilityCapture(Unreadable);
	const auto Resumed = Host->RequestResume();
	if (!TestTrue(TEXT("Armed capture remains unreadable before natural admission"),
		bArmed && bUnavailable && Resumed == AIRuntime::ERuntimeWorkerStatus::Ready)
		|| !TestTrue(TEXT("Far agent naturally completes capture without a wake"), World.AwaitCapture(*Agent)))
	{
		return false;
	}
	AIRuntime::FUtilityCaptureArtifact Artifact;
	return TestTrue(TEXT("Capture did not create an immediate wake or change the prior decision"),
		Handle.Session->CopyCapture(Handle.Token, Artifact).Status == EUtilityClientStatus::Ready
		&& !Artifact.PostDecision.Observation.bLastEvaluationWoke && Artifact.DecisionInputs.Tick > Before.LastEvaluation
		&& Artifact.PostDecision.Observation.Choice == Before.Choice);
}
}
#endif
