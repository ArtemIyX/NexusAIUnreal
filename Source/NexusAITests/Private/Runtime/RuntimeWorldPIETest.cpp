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

struct FRuntimePIEState
{
	RuntimeSupport::TShared<FUnrealRuntimeHost> FirstHost;
	RuntimeSupport::TShared<Utility::FUtilityClientSession> FirstClient;
	FUtilityCaptureArtifact FirstCapture;
	Utility::FUtilityClientToken FirstToken;
	RuntimeSupport::TShared<FUnrealRuntimeHost> SecondHost;
	RuntimeSupport::TShared<Utility::FUtilityClientSession> SecondClient;
	FUtilityCaptureArtifact SecondCapture;
	Utility::FUtilityClientToken SecondToken;
	std::uint64_t FirstSession = 0;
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
				auto Client = Subsystem->GetClientSession();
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
						FUtilityCaptureArtifact Capture;
						Utility::FUtilityClientToken Token;
						if (!Test.TestTrue(TEXT("Actual PIE session retains a self-contained Utility capture"),
							CaptureRuntimeClient(Client, Token, Capture)))
						{
							State->bFailed = true;
							return true;
						}
						if (bRestart)
						{
							if (!Test.TestTrue(TEXT("PIE restart publishes a fresh endpoint generation"),
								Token.Session != State->FirstSession))
							{
								State->bFailed = true;
								return true;
							}
							State->SecondHost = Host;
							State->SecondClient = Client;
							State->SecondCapture = std::move(Capture);
							State->SecondToken = Token;
						}
						else
						{
							State->FirstSession = Token.Session;
							State->FirstHost = Host;
							State->FirstClient = Client;
							State->FirstCapture = std::move(Capture);
							State->FirstToken = Token;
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
			auto& Capture = bFinal ? State->SecondCapture : State->FirstCapture;
			const auto Token = bFinal ? State->SecondToken : State->FirstToken;
			if (Host && Client)
			{
				FRuntimeWorkerObservation Observation;
				Test.TestTrue(TEXT("Actual PIE end joins host, closes local session and retains owned capture"),
					ObserveRuntimeHost(Host, Observation) && Observation.bJoined
					&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
					&& Client->TryWake(Token).Status == Utility::EUtilityClientStatus::Closed
					&& Capture.DecisionInputs.Profile && Capture.DecisionInputs.Tick == Capture.PostDecision.Observation.LastEvaluation);
			}
			Host.reset();
			Client.reset();
			if (bFinal)
			{
				Test.TestTrue(TEXT("Retained first PIE host is released on a non-game management thread"),
					ReleaseRuntimeHandlesOffGameThread(State->FirstHost, State->FirstClient, State->FirstCapture));
				Test.TestTrue(TEXT("Retained restarted PIE host is released on a non-game management thread"),
					ReleaseRuntimeHandlesOffGameThread(State->SecondHost, State->SecondClient, State->SecondCapture));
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
