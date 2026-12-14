#include "Runtime/UnrealRuntimeBootstrap.h"
#include "Runtime/NexusAIWorldSubsystem.h"
#include "Runtime/UnrealRuntimeHostTestHooks.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Features/IModularFeatures.h"
#include "UObject/GarbageCollection.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#include <chrono>
#include <thread>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
namespace
{
struct FBootstrapWorldFixture
{
	UWorld* World = nullptr;
	~FBootstrapWorldFixture() { Stop(); }
	bool Start()
	{
		if (!GEngine) { return false; }
		const auto Values = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false)
			.AllowAudioPlayback(false).ShouldSimulatePhysics(false).CreateFXSystem(false).SetTransactional(false);
		World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
		if (!World) { return false; }
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL{});
		World->BeginPlay();
		World->SetBegunPlay(true);
		return World->GetSubsystem<UNexusAIWorldSubsystem>() != nullptr;
	}
	void Stop()
	{
		if (World)
		{
			World->EndPlay(EEndPlayReason::Quit);
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
			World = nullptr;
		}
	}
};
class FBootstrapCollectingNavFactory final : public Spatial::INexusSpatialNavFactory
{
public:
	explicit FBootstrapCollectingNavFactory(UWorld*& InFixtureWorld) : FixtureWorld(InFixtureWorld)
	{
		auto& Features = IModularFeatures::Get();
		Originals = Features.GetModularFeatureImplementations<Spatial::INexusSpatialNavFactory>(GetFeatureName());
		for (auto* Factory : Originals) { Features.UnregisterModularFeature(GetFeatureName(), Factory); }
		Features.RegisterModularFeature(GetFeatureName(), this);
		bArmed = true;
	}
	~FBootstrapCollectingNavFactory()
	{
		auto& Features = IModularFeatures::Get();
		Features.UnregisterModularFeature(GetFeatureName(), this);
		for (auto* Factory : Originals) { Features.RegisterModularFeature(GetFeatureName(), Factory); }
	}
	Spatial::ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<Spatial::INavQuery>&) noexcept override
	{
		if (!bArmed) { return Spatial::ESpatialStatus::Unavailable; }
		bArmed = false;
		bInvoked = true;
		WorldWitness = &World;
		OwnerWitness = World.GetSubsystem<UNexusAIWorldSubsystem>();
		World.EndPlay(EEndPlayReason::Quit);
		World.DestroyWorld(false);
		GEngine->DestroyWorldContext(&World);
		FixtureWorld = nullptr;
		CollectGarbage(RF_NoFlags, true);
		bPinnedDuringCollection = !WorldWitness.IsStale(false) && !OwnerWitness.IsStale(false);
		return Spatial::ESpatialStatus::Unavailable;
	}
	TWeakObjectPtr<UWorld> WorldWitness;
	TWeakObjectPtr<UNexusAIWorldSubsystem> OwnerWitness;
	bool bInvoked = false;
	bool bPinnedDuringCollection = false;
private:
	UWorld*& FixtureWorld;
	TArray<Spatial::INexusSpatialNavFactory*> Originals;
	bool bArmed = false;
};

bool BootstrapObserve(const RuntimeSupport::TShared<FUnrealRuntimeHost>& Host, FRuntimeWorkerObservation& Out)
{
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	do
	{
		if (Host->TryObserve(Out) == ERuntimeWorkerStatus::Ready) { return true; }
		std::this_thread::yield();
	} while (std::chrono::steady_clock::now() < Deadline);
	return false;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeBootstrapCapacityTest, "NexusAI.Runtime.Unreal.BootstrapCapacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeBootstrapCapacityTest::RunTest(const FString&)
{
	for (bool bPreview : {false, true})
	{
		auto Config = bPreview ? MakePreviewRuntimeBootstrapConfig() : MakeGameplayRuntimeBootstrapConfig();
		FUnrealRuntimeBootstrapCapacity Capacity;
		if (!TestTrue(TEXT("Measure complete prepared graph"), FUnrealRuntimeBootstrap::Measure(Config, Capacity) == ERuntimeStatus::Ready)) { return false; }
		Config.MaxReservedBytes = Capacity.ReservedBytes;
		TestTrue(TEXT("Exact total reservation succeeds"), FUnrealRuntimeBootstrap::Measure(Config, Capacity) == ERuntimeStatus::Ready);
		const auto Exact = Capacity.ReservedBytes;
		--Config.MaxReservedBytes;
		Capacity.ReservedBytes = 999;
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		FUnrealRuntimeBootstrap Rejected;
		FUnrealRuntimeClientHandles Clients;
		FUnrealRuntimeBridgePorts Bridge;
		TestTrue(TEXT("Byte-minus-one fails before allocation and preserves outputs"),
			FUnrealRuntimeBootstrap::Measure(Config, Capacity) == ERuntimeStatus::CapacityExceeded && Capacity.ReservedBytes == 999
			&& Rejected.Prepare(Config, Clients, Bridge) == ERuntimeStatus::CapacityExceeded && !Clients.Spatial
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
		Config.MaxReservedBytes = Exact;
		FUnrealRuntimeBootstrap Bootstrap;
		if (!TestTrue(TEXT("Exact-bound cold candidate prepares"), Bootstrap.Prepare(Config, Clients, Bridge) == ERuntimeStatus::Ready)) { return false; }
		const auto* PreservedClient = Clients.Spatial.get();
		const auto* PreservedController = Bridge.Ports.Navigation.Controller.get();
		const auto PreservedBinding = Bridge.Ports.Navigation.Requests.GetBinding();
		AITransport::FChannelCapacity Lane;
		if (!TestTrue(TEXT("Measure actual unique provider lane storage"), AITransport::FOwnedMessageLane::Measure(Config.ProviderLane, Lane) == AITransport::ETransportStatus::Success)) { return false; }
		const auto LaneBytes = 2 * static_cast<std::uint64_t>(Lane.ReservedBytes);
		for (const auto Limit : {std::uint64_t{0}, LaneBytes - 1})
		{
			auto Bad = Config;
			Bad.Runtime.Spatial.Queries.MaxRetainedPortBytes = Limit;
			FUnrealRuntimeBootstrap RejectedPorts;
			FUnrealRuntimeBootstrapCapacity PreservedCapacity; PreservedCapacity.ReservedBytes = 999;
			const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			TestTrue(TEXT("Aggregate lane quota rejects before allocation and preserves old candidate outputs"),
				FUnrealRuntimeBootstrap::Measure(Bad, PreservedCapacity) == ERuntimeStatus::CapacityExceeded && PreservedCapacity.ReservedBytes == 999
				&& RejectedPorts.Prepare(Bad, Clients, Bridge) == ERuntimeStatus::CapacityExceeded
				&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts
				&& Clients.Spatial.get() == PreservedClient && Bridge.Ports.Navigation.Controller.get() == PreservedController
				&& Bridge.Ports.Navigation.Requests.GetBinding() == PreservedBinding);
		}
		auto ExactPorts = Config;
		ExactPorts.Runtime.Spatial.Queries.MaxRetainedPortBytes = LaneBytes;
		{
			FUnrealRuntimeBootstrap ExactPortBootstrap;
			FUnrealRuntimeClientHandles ExactClients;
			FUnrealRuntimeBridgePorts ExactBridge;
			TestTrue(TEXT("Exact aggregate two-lane quota prepares and retains actual bytes"),
				ExactPortBootstrap.Prepare(ExactPorts, ExactClients, ExactBridge) == ERuntimeStatus::Ready
				&& ExactBridge.Ports.Navigation.Controller->GetRetainedStorageBytes()
					+ ExactBridge.Ports.Rays.Controller->GetRetainedStorageBytes() == LaneBytes
				&& ExactPortBootstrap.Close() == ERuntimeWorkerStatus::Ready);
		}
		RuntimeSupport::TShared<FUnrealRuntimeHost> Host;
		TestTrue(TEXT("Candidate starts explicit manual host"), Bootstrap.StartHost(EUnrealRuntimeHostMode::Manual, Host) == ERuntimeWorkerStatus::Ready);
		FRuntimeAdvanceResult Advanced;
		TestTrue(TEXT("All configured stages execute"), Host->AdvanceTicks(1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready);
		TestTrue(TEXT("Bootstrap stop needs no bridge pumping or result acknowledgements"), Bootstrap.Close() == ERuntimeWorkerStatus::Ready);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeBootstrapFaultTest, "NexusAI.Runtime.Unreal.BootstrapFaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeBootstrapFaultTest::RunTest(const FString&)
{
	const auto Config = MakePreviewRuntimeBootstrapConfig();
	std::size_t Allocations = 0;
	{
		FUnrealRuntimeBootstrap Measured;
		FUnrealRuntimeClientHandles Clients;
		FUnrealRuntimeBridgePorts Bridge;
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		if (!TestTrue(TEXT("Measure actual preparation allocation sites"), Measured.Prepare(Config, Clients, Bridge) == ERuntimeStatus::Ready)) { return false; }
		Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	FUnrealRuntimeBootstrap Preserved;
	FUnrealRuntimeClientHandles Clients;
	FUnrealRuntimeBridgePorts Bridge;
	if (!TestTrue(TEXT("Prepare sentinel outputs"), Preserved.Prepare(Config, Clients, Bridge) == ERuntimeStatus::Ready)) { return false; }
	const auto* Client = Clients.Spatial.get();
	const auto* Controller = Bridge.Ports.Navigation.Controller.get();
	const auto Binding = Bridge.Ports.Navigation.Requests.GetBinding();
	for (std::size_t Fault = 0; Fault < Allocations; ++Fault)
	{
		FUnrealRuntimeBootstrap Candidate;
		ERuntimeStatus Status;
		{
			RuntimeSupport::FAllocationFailureScope Failure(Fault);
			Status = Candidate.Prepare(Config, Clients, Bridge);
		}
		if (!TestTrue(TEXT("Every cold fault preserves caller handles"), Status == ERuntimeStatus::AllocationFailure
			&& Clients.Spatial.get() == Client && Bridge.Ports.Navigation.Controller.get() == Controller
			&& Bridge.Ports.Navigation.Requests.GetBinding() == Binding)) { return false; }
	}
	AddInfo(FString::Printf(TEXT("Bootstrap allocation sites: %llu"), static_cast<unsigned long long>(Allocations)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeWorldPrepareReentryTest, "NexusAI.Runtime.Unreal.WorldPrepareGCReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeWorldPrepareReentryTest::RunTest(const FString&)
{
	FBootstrapWorldFixture Fixture;
	if (!TestTrue(TEXT("Create lazy world before installing destructive factory"), Fixture.Start())) { return false; }
	const auto Before = FUnrealRuntimeHostTestAccess::ReadResources();
	UNexusAIWorldSubsystem* Owner = Fixture.World->GetSubsystem<UNexusAIWorldSubsystem>();
	FUnrealRuntimeClientHandles Clients;
	TWeakObjectPtr<UWorld> WorldWitness;
	TWeakObjectPtr<UNexusAIWorldSubsystem> OwnerWitness;
	{
		FBootstrapCollectingNavFactory Factory(Fixture.World);
		const auto Status = Owner->AcquireClientSessions(Clients);
		TestTrue(TEXT("Factory teardown plus full GC retains active GT call anchors"),
			Factory.bInvoked && Factory.bPinnedDuringCollection);
		TestTrue(TEXT("Retired lifecycle cannot publish handles after native preparation"),
			Status == ERuntimeStatus::InvalidTransition && !Clients.Utility && !Clients.Spatial
			&& FUnrealRuntimeHostTestAccess::ReadResources() == Before);
		WorldWitness = Factory.WorldWitness;
		OwnerWitness = Factory.OwnerWitness;
	}
	CollectGarbage(RF_NoFlags, true);
	TestTrue(TEXT("Local anchors release after preparation returns"),
		WorldWitness.IsStale(false) && OwnerWitness.IsStale(false));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeSharedWorldTest, "NexusAI.Runtime.Unreal.SharedWorldLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeSharedWorldTest::RunTest(const FString&)
{
	const auto Before = FUnrealRuntimeHostTestAccess::ReadResources();
	FBootstrapWorldFixture First, Second;
	if (!TestTrue(TEXT("Create independent lifecycle owners"), First.Start() && Second.Start())) { return false; }
	TestTrue(TEXT("World initialization creates no host"), FUnrealRuntimeHostTestAccess::ReadResources() == Before);
	auto* FirstOwner = First.World->GetSubsystem<UNexusAIWorldSubsystem>();
	auto* SecondOwner = Second.World->GetSubsystem<UNexusAIWorldSubsystem>();
	FUnrealRuntimeClientHandles Failed;
	AddExpectedError(TEXT("Cannot prepare shared AI world clients"), EAutomationExpectedErrorFlags::Contains, 1);
	ERuntimeStatus Failure;
	{
		RuntimeSupport::FAllocationFailureScope Allocation(0);
		Failure = FirstOwner->AcquireClientSessions(Failed);
	}
	TestTrue(TEXT("Failed lazy preparation publishes nothing and permits retry"), Failure == ERuntimeStatus::AllocationFailure && !Failed.Spatial);
	auto SpatialFirst = FirstOwner->GetSpatialSession();
	auto UtilityFirst = SecondOwner->GetClientSession();
	auto HostFirst = FirstOwner->GetHostHandle();
	auto HostSecond = SecondOwner->GetHostHandle();
	FUnrealRuntimeClientHandles FirstClients, RepeatedClients, SecondClients;
	if (!TestTrue(TEXT("Either first feature prepares one complete shared host"), SpatialFirst && UtilityFirst && HostFirst && HostSecond
		&& FirstOwner->AcquireClientSessions(FirstClients) == ERuntimeStatus::Ready
		&& FirstOwner->AcquireClientSessions(RepeatedClients) == ERuntimeStatus::Ready
		&& SecondOwner->AcquireClientSessions(SecondClients) == ERuntimeStatus::Ready
		&& FirstClients.Spatial.get() == SpatialFirst.get() && FirstClients.Utility.get() == RepeatedClients.Utility.get()
		&& HostFirst.get() != HostSecond.get() && FirstClients.Spatial.get() != SecondClients.Spatial.get())) { return false; }
	FRuntimeWorkerObservation Observation;
	TestTrue(TEXT("Gameplay starts every feature with legacy query capacity"), BootstrapObserve(HostFirst, Observation)
		&& Observation.Runtime.Config.Utility.bEnabled && Observation.Runtime.Config.Spatial.bEnabled
		&& Observation.Runtime.Config.Spatial.Queries.bEnabled && Observation.Runtime.Config.Spatial.Queries.MaxQueries == 16
		&& Observation.Runtime.Config.Spatial.Queries.MaxQueriesPerSource == 16);
	First.Stop();
	Second.Stop();
	TestTrue(TEXT("World teardown joins without native responses"), HostFirst->TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.bJoined && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped);
	FSpatialClientProgress Progress;
	TestTrue(TEXT("Retained spatial session is closed"), SpatialFirst->Pump({}, Progress).Status == ESpatialClientStatus::Closed);
	std::thread Release([FirstHost = std::move(HostFirst), SecondHost = std::move(HostSecond), Client = std::move(SpatialFirst),
		Utility = std::move(UtilityFirst), FirstHandles = std::move(FirstClients), SecondHandles = std::move(SecondClients),
		Repeated = std::move(RepeatedClients)]() mutable
	{
		FirstHandles = {}; SecondHandles = {}; Repeated = {}; Client.reset(); Utility.reset(); FirstHost.reset(); SecondHost.reset();
	});
	Release.join();
	TestTrue(TEXT("Pure final release off game thread retains no native host resource"), FUnrealRuntimeHostTestAccess::ReadResources() == Before);
	return true;
}
}
#endif
