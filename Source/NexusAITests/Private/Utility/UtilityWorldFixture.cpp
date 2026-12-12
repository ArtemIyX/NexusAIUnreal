#include "UtilityWorldFixture.h"
#include "Runtime/UnrealRuntimeHost.h"

#include "Utility/NexusUtilityProfile.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"

#include <thread>

namespace Nexus::Utility::Tests
{
namespace
{
constexpr double ClientWatchdogSeconds = 10.0;
}

FUtilityWorldFixture::~FUtilityWorldFixture()
{
	if (World)
	{
		World->EndPlay(EEndPlayReason::Quit);
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	}
}

bool FUtilityWorldFixture::Start()
{
	if (!GEngine || World)
	{
		return false;
	}
	const UWorld::InitializationValues Values = UWorld::InitializationValues()
		.CreateNavigation(false).CreateAISystem(false).AllowAudioPlayback(false)
		.ShouldSimulatePhysics(false).CreateFXSystem(false).SetTransactional(false);
	World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	if (!World)
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL{});
	World->BeginPlay();
	World->SetBegunPlay(true);
	Subsystem = World->GetSubsystem<UNexusAIWorldSubsystem>();
	return Subsystem && Subsystem->GetHostHandle() && Subsystem->GetClientSession();
}

UNexusUtilityAgentComponent* FUtilityWorldFixture::Spawn(UNexusUtilityProfile* Profile, bool bFar)
{
	AActor* Owner = World->SpawnActor<AActor>();
	if (!Owner)
	{
		return nullptr;
	}
	UNexusUtilityAgentComponent* Agent = NewObject<UNexusUtilityAgentComponent>(Owner);
	Agent->Profile = Profile;
	Agent->bUseFarCadence = bFar;
	Owner->AddInstanceComponent(Agent);
	Agent->RegisterComponent();
	if (!Owner->HasActorBegunPlay())
	{
		Owner->DispatchBeginPlay();
	}
	Agents.Add(Agent);
	return Agent;
}

void FUtilityWorldFixture::SampleAndPump()
{
	for (UNexusUtilityAgentComponent* Agent : Agents)
	{
		if (IsValid(Agent) && Agent->HasBegunPlay())
		{
			static_cast<UActorComponent*>(Agent)->TickComponent(0.0F, LEVELTICK_All, nullptr);
		}
	}
	FUtilityClientProgress Progress;
	static_cast<void>(Subsystem->GetClientSession()->Pump({}, Progress));
}

bool FUtilityWorldFixture::AwaitRegistered(UNexusUtilityAgentComponent& Agent)
{
	const FNexusUtilityClientHandle Handle = Agent.GetUtilityClientHandle();
	if (!Handle.Session)
	{
		return false;
	}
	const double Deadline = FPlatformTime::Seconds() + ClientWatchdogSeconds;
	while (FPlatformTime::Seconds() < Deadline)
	{
		SampleAndPump();
		FUtilityClientMirror Mirror;
		if (Handle.Session->ReadMirror(Handle.Token, Mirror).Status == EUtilityClientStatus::Ready && Mirror.bRegistered)
		{
			return true;
		}
		std::this_thread::yield();
	}
	return false;
}

bool FUtilityWorldFixture::AwaitEvaluation(UNexusUtilityAgentComponent& Agent, std::uint64_t AfterCount,
	std::uint64_t Revision, std::uint32_t Option)
{
	const double Deadline = FPlatformTime::Seconds() + ClientWatchdogSeconds;
	while (FPlatformTime::Seconds() < Deadline)
	{
		SampleAndPump();
		const FUtilityAgentObservation Observation = Agent.GetUtilityObservation();
		if (Observation.EvaluationCount > AfterCount && (Revision == 0 || Observation.Choice.Revision == Revision)
			&& (Option == 0 || Observation.Choice.Identity.Option == Option))
		{
			return true;
		}
		std::this_thread::yield();
	}
	return false;
}

bool FUtilityWorldFixture::ArmCaptureOnRevision(UNexusUtilityAgentComponent& Agent)
{
	auto Host = Subsystem->GetHostHandle();
	if (!Host || Host->RequestPause() != AIRuntime::ERuntimeWorkerStatus::Ready)
	{
		return false;
	}
	const double Deadline = FPlatformTime::Seconds() + ClientWatchdogSeconds;
	AIRuntime::FRuntimeWorkerObservation Observation;
	bool bPaused = false;
	while (FPlatformTime::Seconds() < Deadline)
	{
		if (Host->TryObserve(Observation) == AIRuntime::ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.bPaused)
		{
			bPaused = true;
			break;
		}
		std::this_thread::yield();
	}
	if (!bPaused)
	{
		static_cast<void>(Host->RequestResume());
		return false;
	}
	// All three commands are published while admissions are paused, before the next tick cutoff.
	static_cast<UActorComponent*>(&Agent)->TickComponent(0.0F, LEVELTICK_All, nullptr);
	const bool bArmed = Agent.RequestUtilityCapture();
	Agent.WakeUtility();
	FUtilityClientProgress Progress;
	const auto Pumped = Subsystem->GetClientSession()->Pump({}, Progress);
	const auto Resumed = Host->RequestResume();
	return bArmed && Pumped.Status == EUtilityClientStatus::Ready && Progress.Queued == 0
		&& Resumed == AIRuntime::ERuntimeWorkerStatus::Ready;
}

bool FUtilityWorldFixture::AwaitCapture(UNexusUtilityAgentComponent& Agent)
{
	const double Deadline = FPlatformTime::Seconds() + ClientWatchdogSeconds;
	FUtilityDecisionCapture Capture;
	while (FPlatformTime::Seconds() < Deadline)
	{
		SampleAndPump();
		if (Agent.CopyUtilityCapture(Capture))
		{
			return true;
		}
		std::this_thread::yield();
	}
	return false;
}
}
