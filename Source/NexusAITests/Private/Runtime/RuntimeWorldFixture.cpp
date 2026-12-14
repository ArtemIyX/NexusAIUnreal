#include "RuntimeWorldFixture.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include <atomic>
#include <thread>
#include <utility>

namespace Nexus::AIRuntime::Tests
{
namespace
{
constexpr double WatchdogSeconds = 5.0;
constexpr uint32 WatchdogMilliseconds = 5000;
constexpr uint32 ReleaseWatchdogMilliseconds = 6000;

class FStallObserver final : public FRunnable
{
public:
	RuntimeSupport::TShared<FUnrealRuntimeHost> Host;
	FEvent* Begin = nullptr;
	FEvent* Release = nullptr;
	bool bAdvanced = false;
	std::uint64_t Before = 0;
	std::uint64_t After = 0;

	uint32 Run() override
	{
		if (!Begin->Wait(WatchdogMilliseconds))
		{
			Release->Trigger();
			return 0;
		}
		const double Deadline = FPlatformTime::Seconds() + WatchdogSeconds;
		FRuntimeWorkerObservation Observation;
		bool bBaseline = false;
		while (FPlatformTime::Seconds() < Deadline)
		{
			if (Host->TryObserve(Observation) == ERuntimeWorkerStatus::Ready)
			{
				if (!bBaseline)
				{
					Before = Observation.Runtime.Clock.Tick;
					bBaseline = true;
				}
				else if (Observation.Runtime.Clock.Tick > Before)
				{
					After = Observation.Runtime.Clock.Tick;
					bAdvanced = true;
					break;
				}
			}
			std::this_thread::yield();
		}
		// Commit the strict progress result before the blocked game thread can resume.
		Release->Trigger();
		return 0;
	}
};

class FManagementRelease final : public FRunnable
{
public:
	RuntimeSupport::TShared<FUnrealRuntimeHost> Host;
	RuntimeSupport::TShared<Utility::FUtilityClientSession> Client;
	FUtilityCaptureArtifact Capture;
	bool bReleased = false;
	uint32 Run() override
	{
		Host.reset();
		Client.reset();
		Capture = {};
		bReleased = !IsInGameThread();
		return 0;
	}
};
}

FRuntimeWorldFixture::~FRuntimeWorldFixture() { Stop(); }
bool FRuntimeWorldFixture::Start(EWorldType::Type Type)
{
	if (!GEngine || World)
	{
		return false;
	}
	const UWorld::InitializationValues Values = UWorld::InitializationValues()
		.CreateNavigation(false).CreateAISystem(false).AllowAudioPlayback(false)
		.ShouldSimulatePhysics(false).CreateFXSystem(false).SetTransactional(false);
	World = UWorld::CreateWorld(Type, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	if (!World)
	{
		return false;
	}
	GEngine->CreateNewWorldContext(Type).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL{});
	World->BeginPlay();
	World->SetBegunPlay(true);
	Subsystem = World->GetSubsystem<UNexusAIWorldSubsystem>();
	return Subsystem != nullptr && static_cast<bool>(Subsystem->GetHostHandle())
		&& static_cast<bool>(Subsystem->GetClientSession());
}
void FRuntimeWorldFixture::Stop()
{
	if (World)
	{
		World->EndPlay(EEndPlayReason::Quit);
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		World = nullptr;
		Subsystem = nullptr;
	}
}

bool CaptureRuntimeClient(RuntimeSupport::TShared<Utility::FUtilityClientSession> Client,
	Utility::FUtilityClientToken& OutToken, FUtilityCaptureArtifact& OutCapture)
{
	if (!Client)
	{
		return false;
	}
	const Utility::FUtilityProfileSettings Settings{.Id = 717, .FallbackOptionId = 99, .LayoutAbi = 1, .LayoutHash = 1};
	const std::array<Utility::FUtilityProfileBucket, 1> Buckets{{{1, 0, 0.0}}};
	const std::array<Utility::FUtilityProfileOption, 1> Options{{{.Id = 99, .BucketId = 1, .HfsmStateId = 99}}};
	Utility::FUtilityRuntimeProfileLease Profile;
	if (Utility::FUtilityRuntimeProfile::Cook({Settings, {}, Buckets, Options}, Profile))
	{
		return false;
	}
	const std::array<std::uint32_t, 1> Bindings{99};
	Utility::FUtilityClientToken Token;
	if (Client->TryRegister({Profile, Bindings, true}, Token).Status != Utility::EUtilityClientStatus::Queued)
	{
		return false;
	}
	const double Deadline = FPlatformTime::Seconds() + WatchdogSeconds;
	bool bArmed = false;
	while (FPlatformTime::Seconds() < Deadline)
	{
		Utility::FUtilityClientProgress Progress;
		static_cast<void>(Client->Pump({}, Progress));
		Utility::FUtilityClientMirror Mirror;
		if (Client->ReadMirror(Token, Mirror).Status == Utility::EUtilityClientStatus::Ready
			&& Mirror.bRegistered && !bArmed)
		{
			std::uint64_t Generation = 0;
			bArmed = Client->TryArmCapture(Token, Generation).Status == Utility::EUtilityClientStatus::Queued;
		}
		FUtilityCaptureArtifact Candidate;
		if (bArmed && Client->CopyCapture(Token, Candidate).Status == Utility::EUtilityClientStatus::Ready)
		{
			OutToken = Token;
			OutCapture = std::move(Candidate);
			return true;
		}
		std::this_thread::yield();
	}
	static_cast<void>(Client->RequestRetire(Token));
	return false;
}

bool ObserveRuntimeHost(RuntimeSupport::TShared<FUnrealRuntimeHost> Host, FRuntimeWorkerObservation& Out, bool bRequirePaused)
{
	if (!Host)
	{
		return false;
	}
	const double Deadline = FPlatformTime::Seconds() + WatchdogSeconds;
	FRuntimeWorkerObservation Candidate;
	while (FPlatformTime::Seconds() < Deadline)
	{
		if (Host->TryObserve(Candidate) == ERuntimeWorkerStatus::Ready
			&& (!bRequirePaused || Candidate.Runtime.Clock.bPaused))
		{
			Out = Candidate;
			return true;
		}
		std::this_thread::yield();
	}
	return false;
}

bool ProveRuntimeProgressDuringStall(RuntimeSupport::TShared<FUnrealRuntimeHost> Host,
	std::uint64_t& Before, std::uint64_t& After)
{
	if (!Host)
	{
		return false;
	}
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
	FStallObserver Observer;
	Observer.Host = std::move(Host);
	Observer.Begin = Begin;
	Observer.Release = Release;
	FRunnableThread* Thread = FRunnableThread::Create(&Observer, TEXT("NexusAI.Runtime.StallObserver"));
	if (!Thread)
	{
		FPlatformProcess::ReturnSynchEventToPool(Begin);
		FPlatformProcess::ReturnSynchEventToPool(Release);
		return false;
	}
	// No UObject lookup, world tick or task pump occurs between this handshake and release.
	Begin->Trigger();
	const bool bReleased = Release->Wait(ReleaseWatchdogMilliseconds);
	Thread->WaitForCompletion();
	delete Thread;
	const bool bPassed = bReleased && Observer.bAdvanced && Observer.After > Observer.Before;
	if (bPassed)
	{
		Before = Observer.Before;
		After = Observer.After;
	}
	FPlatformProcess::ReturnSynchEventToPool(Begin);
	FPlatformProcess::ReturnSynchEventToPool(Release);
	return bPassed;
}

bool ReleaseRuntimeHandlesOffGameThread(RuntimeSupport::TShared<FUnrealRuntimeHost>& Host,
	RuntimeSupport::TShared<Utility::FUtilityClientSession>& Client, FUtilityCaptureArtifact& Capture)
{
	FManagementRelease Release;
	Release.Host = std::move(Host);
	Release.Client = std::move(Client);
	Release.Capture = std::move(Capture);
	FRunnableThread* Thread = FRunnableThread::Create(&Release, TEXT("NexusAI.Runtime.ManagementRelease"));
	if (!Thread)
	{
		Host = std::move(Release.Host);
		Client = std::move(Release.Client);
		Capture = std::move(Release.Capture);
		return false;
	}
	Thread->WaitForCompletion();
	delete Thread;
	return Release.bReleased;
}
}
