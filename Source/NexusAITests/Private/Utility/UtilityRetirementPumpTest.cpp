#include "UtilityWorldFixture.h"
#include "UtilityLiveProfileFixture.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
namespace
{
struct FRetirementFixture
{
	TUniquePtr<FUtilityWorldFixture> World = MakeUnique<FUtilityWorldFixture>();
	RuntimeSupport::TShared<FUtilityClientSession> Session;
	FUtilityClientToken Token;
	double Deadline = 0.0;
};

class FAwaitLastComponentRetirement final : public IAutomationLatentCommand
{
public:
	FAwaitLastComponentRetirement(FAutomationTestBase& InTest, TSharedRef<FRetirementFixture> InState)
		: Test(InTest), State(InState) {}

	bool Update() override
	{
		FUtilityClientMirror Mirror;
		const auto Result = State->Session->ReadMirror(State->Token, Mirror);
		if (Result.Status == EUtilityClientStatus::StaleToken)
		{
			Test.TestTrue(TEXT("Module end-frame I/O retires the last component without component/world pumping"), true);
			return true;
		}
		if (FPlatformTime::Seconds() >= State->Deadline)
		{
			Test.AddError(TEXT("Last-component retirement did not drain through the module external I/O pump"));
			return true;
		}
		return false;
	}
private:
	FAutomationTestBase& Test;
	TSharedRef<FRetirementFixture> State;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityRetirementPumpTest, "NexusAI.Utility.Runtime.LastComponentRetirementPump",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityRetirementPumpTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Asset = FUtilityLiveProfileFixture::Make();
	const TSharedRef<FRetirementFixture> State = MakeShared<FRetirementFixture>();
	if (Asset.RecookAuthoring() || !State->World->Start())
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = State->World->Spawn(Asset);
	if (!TestNotNull(TEXT("Last component queues registration"), Agent))
	{
		return false;
	}
	const FNexusUtilityClientHandle Handle = Agent->GetUtilityClientHandle();
	State->Session = Handle.Session;
	State->Token = Handle.Token;
	FUtilityClientMirror Before;
	TestTrue(TEXT("Register has not acknowledged before immediate EndPlay"),
		State->Session->ReadMirror(State->Token, Before).Status == EUtilityClientStatus::Ready && !Before.bRegistered);
	std::uint32_t Queued = 0;
	for (; Queued < 128; ++Queued)
	{
		if (State->Session->TryWake(State->Token).Status == EUtilityClientStatus::Full)
		{
			break;
		}
	}
	TestTrue(TEXT("Ordinary user outbox is saturated"), Queued < 128);
	if (!TestTrue(TEXT("Destroy last component before Register acknowledgement"), Agent->GetOwner()->Destroy()))
	{
		return false;
	}
	State->Deadline = FPlatformTime::Seconds() + 10.0;
	ADD_LATENT_AUTOMATION_COMMAND(FAwaitLastComponentRetirement(*this, State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityComponentBackpressureTest, "NexusAI.Utility.Runtime.ComponentBackpressureWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityComponentBackpressureTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Asset = FUtilityLiveProfileFixture::Make();
	FUtilityWorldFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset);
	if (!TestNotNull(TEXT("Component queues registration before I/O is pumped"), Agent))
	{
		return false;
	}
	const FNexusUtilityClientHandle Handle = Agent->GetUtilityClientHandle();
	std::uint32_t Queued = 0;
	for (; Queued < 128; ++Queued)
	{
		const auto Result = Handle.Session->TryWake(Handle.Token);
		if (Result.Status == EUtilityClientStatus::Full)
		{
			break;
		}
		if (!TestTrue(TEXT("Saturating calls are accepted until the bounded outbox is full"),
			Result.Status == EUtilityClientStatus::Queued))
		{
			return false;
		}
	}
	if (!TestTrue(TEXT("Pure-session user outbox is saturated"), Queued > 0 && Queued < 128))
	{
		return false;
	}
	FUtilityClientProgress Before;
	static_cast<void>(Handle.Session->Pump({0, 0}, Before));
	AddExpectedMessagePlain(FString::Printf(TEXT("%s rejected Utility client input: status %u"),
		*Agent->GetPathName(), static_cast<unsigned>(EUtilityClientStatus::Full)),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	for (std::uint32_t Attempt = 0; Attempt < 4; ++Attempt)
	{
		Agent->WakeUtility();
		const auto Wake = Agent->GetLastUtilitySubmission();
		TestTrue(TEXT("Wake reports Full without an accepted operation"), Wake.Status == EUtilityClientStatus::Full
			&& Wake.Operation == 0);
		Agent->CompleteUtilityOption();
		const auto Complete = Agent->GetLastUtilitySubmission();
		TestTrue(TEXT("Completion reports the same Full rejection without retry"), Complete.Status == EUtilityClientStatus::Full
			&& Complete.Operation == 0);
	}
	FUtilityClientProgress After;
	static_cast<void>(Handle.Session->Pump({0, 0}, After));
	TestTrue(TEXT("Rejected facade calls neither queue retries nor consume pending request slots"),
		After.Queued == Before.Queued && After.Pending == Before.Pending && After.Submitted == 0);
	return true;
}
}
#endif
