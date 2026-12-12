#include "RuntimeWorldFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Tests/AutomationEditorCommon.h"

namespace Nexus::AIRuntime::Tests
{
namespace
{
constexpr double PIEWatchdogSeconds = 15.0;
constexpr std::array<std::byte, 2> SnapshotBytes{std::byte{5}, std::byte{9}};

struct FRuntimePIEState
{
	RuntimeSupport::TShared<FUnrealRuntimeHost> FirstHost;
	RuntimeSupport::TShared<FUnrealRuntimeClientEndpoint> FirstClient;
	AITransport::FSnapshotLease FirstLease;
	RuntimeSupport::TShared<FUnrealRuntimeHost> SecondHost;
	RuntimeSupport::TShared<FUnrealRuntimeClientEndpoint> SecondClient;
	AITransport::FSnapshotLease SecondLease;
	std::uint64_t FirstRegistry = 0;
	bool bFailed = false;
};

class FWaitForRuntimePIE final : public IAutomationLatentCommand
{
public:
	FWaitForRuntimePIE(FAutomationTestBase& InTest, TSharedRef<FRuntimePIEState> InState, bool bInRestart)
		: Test(InTest), State(InState), bRestart(bInRestart) {}

	bool Update() override
	{
		if (State->bFailed)
		{
			return true;
		}
		if (Deadline == 0.0)
		{
			Deadline = FPlatformTime::Seconds() + PIEWatchdogSeconds;
		}
		UWorld* World = GEditor->PlayWorld;
		if (World && World->WorldType == EWorldType::PIE)
		{
			UNexusAIWorldSubsystem* Subsystem = World->GetSubsystem<UNexusAIWorldSubsystem>();
			if (Subsystem)
			{
				auto Host = Subsystem->GetHostHandle();
				auto Client = Subsystem->GetClientEndpoint();
				FRuntimeWorkerObservation Observation;
				if (Host && Client && Host->TryObserve(Observation) == ERuntimeWorkerStatus::Ready
					&& Observation.Runtime.Clock.Tick > 0)
				{
					if (!bChecked)
					{
						std::uint64_t Before = 0;
						std::uint64_t After = 0;
						const bool bProgress = ProveRuntimeProgressDuringStall(Host, Before, After) && After > Before;
						if (!Test.TestTrue(TEXT("Actual PIE host advances while the game thread is blocked"), bProgress))
						{
							State->bFailed = true;
							return true;
						}
						AITransport::FSnapshotLease Lease;
						if (!Test.TestTrue(TEXT("Actual PIE client retains a small immutable snapshot"),
							Client->Data.Send.TryPublishSnapshot(9, 1, SnapshotBytes) == AITransport::ETransportStatus::Success
							&& Client->Data.Send.TryAcquirePublishedSnapshot(Lease) == AITransport::ETransportStatus::Success))
						{
							State->bFailed = true;
							return true;
						}
						if (bRestart)
						{
							if (!Test.TestTrue(TEXT("PIE restart publishes a fresh endpoint generation"),
								Client->Requests.GetBinding().Pair.Registry != State->FirstRegistry))
							{
								State->bFailed = true;
								return true;
							}
							State->SecondHost = Host;
							State->SecondClient = Client;
							State->SecondLease = std::move(Lease);
						}
						else
						{
							State->FirstRegistry = Client->Requests.GetBinding().Pair.Registry;
							State->FirstHost = Host;
							State->FirstClient = Client;
							State->FirstLease = std::move(Lease);
						}
						bChecked = true;
						if (!Test.TestTrue(TEXT("PIE host accepts pause before editor teardown"),
							Host->RequestPause() == ERuntimeWorkerStatus::Ready))
						{
							State->bFailed = true;
							return true;
						}
					}
					if (Observation.Runtime.Clock.bPaused)
					{
						return true;
					}
				}
			}
		}
		if (FPlatformTime::Seconds() >= Deadline)
		{
			Test.AddError(TEXT("Actual PIE runtime readiness/pause exceeded its watchdog; no synthetic PIE fallback was used"));
			State->bFailed = true;
			return true;
		}
		return false;
	}
private:
	FAutomationTestBase& Test;
	TSharedRef<FRuntimePIEState> State;
	double Deadline = 0.0;
	bool bRestart;
	bool bChecked = false;
};

class FWaitForRuntimePIEEnd final : public IAutomationLatentCommand
{
public:
	FWaitForRuntimePIEEnd(FAutomationTestBase& InTest, TSharedRef<FRuntimePIEState> InState, bool bInFinal)
		: Test(InTest), State(InState), bFinal(bInFinal) {}
	bool Update() override
	{
		if (Deadline == 0.0)
		{
			Deadline = FPlatformTime::Seconds() + PIEWatchdogSeconds;
		}
		bool bPIEContext = false;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			bPIEContext |= Context.WorldType == EWorldType::PIE;
		}
		if (GEditor->PlayWorld == nullptr && !bPIEContext)
		{
			auto Host = bFinal ? State->SecondHost : State->FirstHost;
			auto Client = bFinal ? State->SecondClient : State->FirstClient;
			auto& Lease = bFinal ? State->SecondLease : State->FirstLease;
			if (Host && Client)
			{
				FRuntimeWorkerObservation Observation;
				AITransport::FRequestTicket Ticket;
				Test.TestTrue(TEXT("Actual PIE end retains joined readout and closes old external ports"),
					ObserveRuntimeHost(Host, Observation) && Observation.bJoined
					&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
					&& Client->Requests.TryRequest({1, 0, 77, 9, SnapshotBytes}, nullptr, Ticket) == AITransport::ETransportStatus::Closed
					&& Client->Data.Send.TrySend(9, SnapshotBytes) == AITransport::ETransportStatus::Closed
					&& Lease.IsValid() && Lease.GetBytes()[1] == SnapshotBytes[1]);
			}
			Host.reset();
			Client.reset();
			if (bFinal)
			{
				Test.TestTrue(TEXT("Retained first PIE host is released on a non-game management thread"),
					ReleaseRuntimeHandlesOffGameThread(State->FirstHost, State->FirstClient, State->FirstLease));
				Test.TestTrue(TEXT("Retained restarted PIE host is released on a non-game management thread"),
					ReleaseRuntimeHandlesOffGameThread(State->SecondHost, State->SecondClient, State->SecondLease));
			}
			return true;
		}
		if (FPlatformTime::Seconds() >= Deadline)
		{
			Test.AddError(TEXT("Actual editor PIE teardown exceeded its watchdog"));
			State->bFailed = true;
			GEditor->RequestEndPlayMap();
			return true;
		}
		return false;
	}
private:
	FAutomationTestBase& Test;
	TSharedRef<FRuntimePIEState> State;
	double Deadline = 0.0;
	bool bFinal;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeWorldPIETest, "NexusAI.Runtime.Unreal.PIERestart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeWorldPIETest::RunTest(const FString&)
{
	if (!TestNotNull(TEXT("Actual PIE automation requires the editor"), GEditor))
	{
		return false;
	}
	if (!TestNotNull(TEXT("Create transient editor map without an asset path"), FAutomationEditorCommonUtils::CreateNewMap()))
	{
		return false;
	}
	const TSharedRef<FRuntimePIEState> State = MakeShared<FRuntimePIEState>();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRuntimePIE(*this, State, false));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRuntimePIEEnd(*this, State, false));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRuntimePIE(*this, State, true));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRuntimePIEEnd(*this, State, true));
	return true;
}
}
#endif
