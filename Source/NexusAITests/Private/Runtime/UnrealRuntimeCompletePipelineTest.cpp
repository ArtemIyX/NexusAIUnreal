#include "NexusRuntimeClient.h"
#include "Runtime/UnrealRuntimeHost.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include <array>
#include <atomic>
#include <thread>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
namespace
{
namespace CompleteExample = Nexus::PortableExample;
constexpr double CompletePipelineDeadlineSeconds = 30;
constexpr std::uint32_t CompletePipelineEventTimeoutMs = 31000;
struct FCompletePipelineEvent
{
	FEvent* Value = FPlatformProcess::GetSynchEventFromPool(true);
	~FCompletePipelineEvent()
	{
		if (Value)
		{
			FPlatformProcess::ReturnSynchEventToPool(Value);
		}
	}
};
bool CompletePipelineSemantics(FAutomationTestBase& Test, const CompleteExample::FSemanticSummary& Summary)
{
	constexpr std::array<std::uint64_t, 3> ExpectedActions{2601, 2602, 2603};
	return Test.TestTrue(TEXT("Observed selection and both plans determine the three action identities"),
						 Summary.SelectedOption == 75 && Summary.GoapAction == 71 && Summary.HtnPrimitive == 0 &&
							 Summary.HtnOperator == 72 && Summary.BegunActions == ExpectedActions &&
							 Summary.BeginCount == ExpectedActions.size() && Summary.AcknowledgedIntentions == ExpectedActions.size() &&
							 Summary.BeliefTrackHighWater > 0 && Summary.SpatialRows > 0 && Summary.IsExpected());
}
bool CompletePipelineArchive(FAutomationTestBase& Test, const CompleteExample::FArchive& Archive, CompleteExample::EVariant Variant)
{
	return CompletePipelineSemantics(Test, Archive.SemanticSummary()) &&
		   Test.TestTrue(TEXT("The complete archive includes a committed but never-visible revision"), Archive.HasNeverVisibleRevision()) &&
		   (Variant != CompleteExample::EVariant::AllEnabled ||
			Test.TestTrue(TEXT("All catalogs were exercised and exposure identities retain shared typed storage"),
						  Archive.HasExposureAliases() && Archive.Setup.Topology.SpatialSourceCount > 0 &&
							  Archive.Setup.Topology.SceneCount > 0 && Archive.Setup.Topology.NavigationCount > 0 &&
							  Archive.Setup.Topology.UtilityRevisionCount > 0 && Archive.Setup.Topology.ConditionBundleCount > 0 &&
							  Archive.Setup.Topology.HfsmProgramCount > 0 && Archive.Setup.Topology.PlanningProgramCount > 0));
}
bool CompletePipelinePause(FUnrealRuntimeHost& Host)
{
	if (Host.RequestPause() != ERuntimeWorkerStatus::Ready)
	{
		return false;
	}
	const double Deadline = FPlatformTime::Seconds() + CompletePipelineDeadlineSeconds;
	while (FPlatformTime::Seconds() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		if (Host.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.bPaused)
		{
			return Observation.Runtime.Lifecycle == ERuntimeLifecycle::Running;
		}
		std::this_thread::yield();
	}
	return false;
}
bool RecordCompletePipelineManual(FAutomationTestBase& Test, CompleteExample::EVariant Variant, CompleteExample::FArchive& Archive)
{
	auto Client = RuntimeSupport::TryMakeUnique<CompleteExample::FScenario>();
	RuntimeSupport::TShared<FRuntimeInstance> Instance;
	FRuntimeOwner Owner;
	if (!Test.TestTrue(TEXT("Prepared the shared manual value-client corpus"), Client && Client->Prepare(Variant, Instance, Owner)))
	{
		return false;
	}
	bool bGood = Instance->Resume(Owner) == ERuntimeStatus::Ready;
	for (std::size_t Tick = 0; bGood && Tick < CompleteExample::MaxClientTicks && !Client->IsComplete() && !Client->Failed(); ++Tick)
	{
		FRuntimeAdvanceResult Advanced;
		bGood = Client->Pump() && Instance->StepTicks(Owner, 1, Advanced) == ERuntimeStatus::Ready &&
				Advanced.FirstFailure == ERuntimeStatus::Ready && Client->Pump();
	}
	bGood = bGood && Client->IsComplete() && !Client->Failed();
	const auto PauseStatus = Instance->Pause(Owner);
	CompleteExample::FManualReader Reader(*Instance, Owner);
	bGood = bGood && PauseStatus == ERuntimeStatus::Ready && Client->PublishNeverVisible(Reader);
	const auto StopStatus = Instance->Stop();
	if (!Test.TestTrue(TEXT("Manual corpus completed and stopped"), bGood && StopStatus == ERuntimeStatus::Ready))
	{
		return false;
	}
	return Test.TestTrue(TEXT("Captured the same manual corpus consumed by automatic replay"), Client->CaptureStopped(Reader, Archive)) &&
		   CompletePipelineArchive(Test, Archive, Variant);
}
bool RecordCompletePipelineWorker(FAutomationTestBase& Test, CompleteExample::EVariant Variant, CompleteExample::FArchive& Archive)
{
	auto Client = RuntimeSupport::TryMakeUnique<CompleteExample::FScenario>();
	RuntimeSupport::TShared<FRuntimeInstance> Instance;
	FRuntimeOwner Owner;
	if (!Test.TestTrue(TEXT("Prepared the shared ordinary C++ value client"), Client && Client->Prepare(Variant, Instance, Owner)))
	{
		return false;
	}
	FCompletePipelineEvent Entered, Finished;
	if (!Test.TestTrue(TEXT("Prepared management barriers"), Entered.Value && Finished.Value))
	{
		return false;
	}
	FUnrealRuntimeHost Host;
	if (!Test.TestTrue(TEXT("Claimed a real automatic Unreal worker"), Host.Start(Instance, Owner) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	std::atomic_bool Cancel{false};
	bool bClientCompleted = false;
	std::thread ExternalClient(
		[&]
		{
			Entered.Value->Trigger();
			const double Deadline = FPlatformTime::Seconds() + CompletePipelineDeadlineSeconds;
			while (!Cancel.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline && !Client->IsComplete() &&
				   !Client->Failed())
			{
				if (!Client->Pump())
				{
					break;
				}
				std::this_thread::yield();
			}
			bClientCompleted = Client->IsComplete() && !Client->Failed();
			Finished.Value->Trigger();
		});
	// The game thread blocks here; only the automatic host advances AI.
	const bool bEntered = Entered.Value->Wait(CompletePipelineEventTimeoutMs);
	const bool bFinished = Finished.Value->Wait(CompletePipelineEventTimeoutMs);
	Cancel.store(true, std::memory_order_release);
	if (!bFinished)
	{
		static_cast<void>(Host.RequestStop());
	}
	ExternalClient.join();
	FRuntimeWorkerObservation Progress;
	const bool bProgress = Host.TryObserve(Progress) == ERuntimeWorkerStatus::Ready && Progress.Runtime.Clock.Tick > 0;
	const bool bPaused = bFinished && bClientCompleted && CompletePipelinePause(Host);
	const bool bPublished = bPaused && Client->PublishNeverVisible(Host);
	const auto StopStatus = Host.RequestStop();
	const auto JoinStatus = Host.Join();
	if (!Test.TestTrue(TEXT("Pure client completed while game thread was blocked; all threads joined"),
					   bEntered && bFinished && bClientCompleted && bProgress && bPaused && bPublished &&
						   StopStatus == ERuntimeWorkerStatus::Ready && JoinStatus == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	return CompletePipelineSemantics(Test, Client->SemanticSummary()) &&
		   Test.TestTrue(TEXT("Captured complete joined history"), Client->CaptureStopped(Host, Archive)) &&
		   CompletePipelineArchive(Test, Archive, Variant);
}
bool ReplayCompletePipelineWorker(FAutomationTestBase& Test, const CompleteExample::FArchive& Recorded, CompleteExample::EVariant Variant)
{
	auto Client = RuntimeSupport::TryMakeUnique<CompleteExample::FScenario>();
	auto Replayed = RuntimeSupport::TryMakeUnique<CompleteExample::FArchive>();
	RuntimeSupport::TShared<FRuntimeInstance> Instance;
	FRuntimeOwner Owner;
	if (!Test.TestTrue(TEXT("Prepared one complete replay candidate from owned inputs"),
					   Client && Replayed && Client->PrepareReplay(Recorded, Instance, Owner)))
	{
		return false;
	}
	FUnrealRuntimeHost Host;
	if (!Test.TestTrue(TEXT("Automatic Unreal host owns replay advancement"), Host.Start(Instance, Owner) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	std::atomic_bool Joined{false}, TimedOut{false};
	std::thread Watchdog(
		[&]
		{
			const double Deadline = FPlatformTime::Seconds() + CompletePipelineDeadlineSeconds;
			while (!Joined.load(std::memory_order_acquire))
			{
				if (FPlatformTime::Seconds() >= Deadline)
				{
					TimedOut.store(true, std::memory_order_release);
					static_cast<void>(Host.RequestStop());
					break;
				}
				std::this_thread::yield();
			}
		});
	const auto JoinStatus = Host.Join();
	Joined.store(true, std::memory_order_release);
	Watchdog.join();
	FRuntimeWorkerObservation Observation;
	if (!Test.TestTrue(TEXT("Replay reached recorded Stop and joined without client activity"),
					   !TimedOut.load(std::memory_order_acquire) && JoinStatus == ERuntimeWorkerStatus::Ready &&
						   Host.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.bJoined &&
						   Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped))
	{
		return false;
	}
	return Test.TestTrue(TEXT("Captured complete replay histories"), Client->CaptureStopped(Host, *Replayed)) &&
		   CompletePipelineArchive(Test, *Replayed, Variant) &&
		   Test.TestTrue(TEXT("Exact admitted bytes, replies, controls, publications, intentions and every catalog history"),
						 Recorded.Equivalent(*Replayed));
}
bool RunCompletePipeline(FAutomationTestBase& Test, CompleteExample::EVariant Variant)
{
	auto Recorded = RuntimeSupport::TryMakeUnique<CompleteExample::FArchive>();
	if (!Test.TestTrue(TEXT("Prepared bounded caller archive"), bool(Recorded)))
	{
		return false;
	}
	if (!RecordCompletePipelineManual(Test, Variant, *Recorded) || !ReplayCompletePipelineWorker(Test, *Recorded, Variant))
	{
		return false;
	}
	Recorded = RuntimeSupport::TryMakeUnique<CompleteExample::FArchive>();
	if (!Test.TestTrue(TEXT("Prepared an independent automatic-worker archive"), bool(Recorded)))
	{
		return false;
	}
	return RecordCompletePipelineWorker(Test, Variant, *Recorded) && ReplayCompletePipelineWorker(Test, *Recorded, Variant);
}
} // namespace
} // namespace Nexus::AIRuntime::Tests
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeCompletePipelineRequiredTest, "NexusAI.Runtime.CompletePipeline.Required",
								 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeCompletePipelineRequiredTest::RunTest(const FString&)
{
	return Nexus::AIRuntime::Tests::RunCompletePipeline(*this, Nexus::PortableExample::EVariant::RequiredOnly);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeCompletePipelineAllTest, "NexusAI.Runtime.CompletePipeline.AllEnabled",
								 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeCompletePipelineAllTest::RunTest(const FString&)
{
	return Nexus::AIRuntime::Tests::RunCompletePipeline(*this, Nexus::PortableExample::EVariant::AllEnabled);
}
#endif
