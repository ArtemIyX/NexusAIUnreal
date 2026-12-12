#include "SpatialWorldFixture.h"
#include "SpatialTestNavFactory.h"
#include "SpatialTestPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Features/IModularFeatures.h"
#include "Misc/AutomationTest.h"
#include <array>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Spatial::Tests
{
class FSpatialTestFactories
{
public:
	explicit FSpatialTestFactories(FSpatialWorldProbe& Probe) : Nav(Probe), Physics(Probe) {}
	~FSpatialTestFactories();
	void Register();
	void ReRegisterPhysics();
	[[nodiscard]] static bool AreOtherFactoriesRegistered();
	[[nodiscard]] static ESpatialStatus TryAmbiguous(FSpatialWorldProbe& Probe, UNexusSpatialWorldSubsystem& Host,
		const FSpatialTileKey& Key, FSpatialTileHandle& Out);

private:
	IModularFeatures& Registry = IModularFeatures::Get();
	FSpatialTestNavFactory Nav;
	FSpatialTestPhysicsFactory Physics;
	bool bIsRegistered = false;
};

FSpatialTestFactories::~FSpatialTestFactories()
{
	if (bIsRegistered)
	{
		Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
		Registry.UnregisterModularFeature(Nav.GetFeatureName(), &Nav);
	}
}

void FSpatialTestFactories::Register()
{
	Registry.RegisterModularFeature(Nav.GetFeatureName(), &Nav);
	Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
	bIsRegistered = true;
}

void FSpatialTestFactories::ReRegisterPhysics()
{
	Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
	Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
}

bool FSpatialTestFactories::AreOtherFactoriesRegistered()
{
	IModularFeatures& Features = IModularFeatures::Get();
	return Features.GetModularFeatureImplementationCount(INexusSpatialNavFactory::GetFeatureName()) != 0
		|| Features.GetModularFeatureImplementationCount(INexusSpatialPhysicsFactory::GetFeatureName()) != 0;
}

ESpatialStatus FSpatialTestFactories::TryAmbiguous(FSpatialWorldProbe& Probe, UNexusSpatialWorldSubsystem& Host,
	const FSpatialTileKey& Key, FSpatialTileHandle& Out)
{
	IModularFeatures& Features = IModularFeatures::Get();
	FSpatialTestPhysicsFactory Second(Probe);
	Features.RegisterModularFeature(Second.GetFeatureName(), &Second);
	const ESpatialStatus Status = Host.RegisterTile(Key, Out);
	Features.UnregisterModularFeature(Second.GetFeatureName(), &Second);
	return Status;
}

class FSpatialHostTestData
{
public:
	static constexpr FSpatialTileKey Key{1, 9};
	static constexpr FSpatialRevision Initial{Key, 1, 1, 1};
	static constexpr FSpatialRevision Updated{Key, 2, 2, 2};
	static constexpr FSpatialRevision Superseded{Key, 3, 3, 3};
	static constexpr FSpatialRevision Final{Key, 4, 4, 4};
	static constexpr std::uint64_t Obstacle = 17;

	[[nodiscard]] static bool Publish(const FSpatialRevision& Revision, FSpatialWorldProbe& Probe, std::size_t Slot = 0)
	{
		const std::array<FSpatialBoundary, 1> Wall{{{1, 1, {0, -1, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle}}};
		return FSpatialNavSnapshot::Create(Revision, Wall, Probe.Snapshots[Slot]) == ESpatialStatus::Ready;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialWorldHostTest, "NexusAI.Spatial.WorldHost.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialWorldHostTest::RunTest(const FString&)
{
	using FData = FSpatialHostTestData;
	if (FSpatialTestFactories::AreOtherFactoriesRegistered())
	{
		AddInfo(TEXT("Run the isolated fake-provider fixture with native companion plugins disabled."));
		return true;
	}

	FSpatialWorldProbe Probe;
	FSpatialTestFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Isolated game world initializes spatial host"), World.Start()))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	const FSpatialTileHandle Sentinel{7, 42, FData::Key};
	FSpatialTileHandle Handle = Sentinel;
	TestTrue(TEXT("Missing providers preserve caller handle"),
		Host.RegisterTile(FData::Key, Handle) == ESpatialStatus::Unavailable && Handle == Sentinel);

	Factories.Register();
	TestTrue(TEXT("Ambiguous providers preserve caller handle"),
		Factories.TryAmbiguous(Probe, Host, FData::Key, Handle) == ESpatialStatus::Failed && Handle == Sentinel);
	{
		const RuntimeSupport::FAllocationFailureScope FailPhysicsFactory(2);
		TestTrue(TEXT("Partial factory creation failure preserves caller handle"),
			Host.RegisterTile(FData::Key, Handle) == ESpatialStatus::AllocationFailure && Handle == Sentinel);
	}

	if (!TestTrue(TEXT("Tile registration recovers after failure"),
			Host.RegisterTile(FData::Key, Handle) == ESpatialStatus::Ready)
		|| !TestTrue(TEXT("Initial navigation is available"), FData::Publish(FData::Initial, Probe)))
	{
		return false;
	}
	TestTrue(TEXT("Enqueue initial revision"), Host.RequestTile(Handle, FData::Initial) == ESpatialStatus::Pending);
	World.Step(3);
	FSpatialTileObservation Observation;
	if (!TestTrue(TEXT("World tick publishes wall cover through registered providers"),
		Host.ObserveTile(Handle, Observation) == ESpatialStatus::Ready && Observation.Status == ESpatialStatus::Ready
			&& Observation.Active && Observation.Active->GetRevision() == FData::Initial
			&& !Observation.Active->FindObstacle(FData::Obstacle).empty()))
	{
		return false;
	}
	const FSpatialCoverLease InitialLease = Observation.Active;

	Probe.Snapshots[0].reset();
	TestTrue(TEXT("Enqueue update before nav is ready"), Host.RequestTile(Handle, FData::Updated) == ESpatialStatus::Pending);
	World.Step();
	TestTrue(TEXT("Failed update preserves published cover"),
		Host.ObserveTile(Handle, Observation) == ESpatialStatus::Ready && Observation.Status == ESpatialStatus::Unavailable
			&& Observation.Active.get() == InitialLease.get());
	if (!TestTrue(TEXT("Retry after publication"), FData::Publish(FData::Updated, Probe)
		&& Host.RequestTile(Handle, FData::Updated) == ESpatialStatus::Pending))
	{
		return false;
	}

	World.Step(2);
	Probe.bHoldsResults = true;
	const std::uint32_t Pumps = Probe.Pumps;
	if (!TestTrue(TEXT("Enqueue newer revision during physics work"), FData::Publish(FData::Superseded, Probe)
		&& Host.RequestTile(Handle, FData::Superseded) == ESpatialStatus::Pending))
	{
		return false;
	}
	World.Step();
	TestTrue(TEXT("Physics pumps and stale work stays fenced while cancellation is pending"),
		Probe.Pumps == Pumps + 1 && Probe.Cancellations == 1
			&& Host.ObserveTile(Handle, Observation) == ESpatialStatus::Ready
			&& Observation.Status == ESpatialStatus::Pending && Observation.Active.get() == InitialLease.get());
	Probe.bHoldsResults = false;
	World.Step(3);
	TestTrue(TEXT("Only the newest requested revision replaces active cover"),
		Host.ObserveTile(Handle, Observation) == ESpatialStatus::Ready && Observation.Status == ESpatialStatus::Ready
			&& Observation.Active && Observation.Active->GetRevision() == FData::Superseded
			&& Host.RequestTile(Handle, FData::Updated) == ESpatialStatus::StaleRevision);

	if (!TestTrue(TEXT("Enqueue another rebuild"), FData::Publish(FData::Final, Probe)
		&& Host.RequestTile(Handle, FData::Final) == ESpatialStatus::Pending))
	{
		return false;
	}
	World.Step(2);
	Probe.bHoldsResults = true;
	TestTrue(TEXT("Retirement hides an in-flight tile immediately"), Host.RetireTile(Handle) == ESpatialStatus::Pending
		&& Host.ObserveTile(Handle, Observation) == ESpatialStatus::StaleRevision
		&& Observation.Active && Observation.Active->GetRevision() == FData::Superseded);
	FSpatialTileHandle Reused = Sentinel;
	TestTrue(TEXT("A draining tile cannot be reused"),
		Host.RegisterTile(FData::Key, Reused) == ESpatialStatus::Capacity && Reused == Sentinel);
	Probe.bHoldsResults = false;
	World.Step();
	if (!TestTrue(TEXT("Reuse after drain rejects the old handle"),
		Host.RegisterTile(FData::Key, Reused) == ESpatialStatus::Ready && Reused.Generation != Handle.Generation
			&& Host.ObserveTile(Handle, Observation) == ESpatialStatus::StaleRevision
			&& Host.RequestTile(Reused, FData::Final) == ESpatialStatus::Pending))
	{
		return false;
	}
	World.Step(2);
	Probe.bHoldsResults = true;
	const std::uint32_t Acknowledged = Probe.CancelledPolls;
	World.Stop();
	TestTrue(TEXT("World teardown detaches and drains before deleting the provider"),
		Probe.Shutdowns == 1 && Probe.CancelledPolls == Acknowledged + 1 && !Probe.bDestroyedWithPending);
	TestTrue(TEXT("Acquired cover leases outlive world teardown"),
		InitialLease->GetRevision() == FData::Initial && !InitialLease->GetBytes().empty());
	return true;
}

class FSpatialTestRegistryChange
{
public:
	FSpatialTestRegistryChange(FSpatialTestFactories& InFactories, UNexusSpatialWorldSubsystem& InHost,
		FSpatialTileHandle InHandle) : Factories(InFactories), Host(InHost), Handle(InHandle)
	{
	}

	static void Replace(void* Context) noexcept
	{
		FSpatialTestRegistryChange& Change = *static_cast<FSpatialTestRegistryChange*>(Context);
		Change.Factories.ReRegisterPhysics();
		Change.bRejectedReentry = Change.Host.RetireTile(Change.Handle) == ESpatialStatus::StaleRevision;
	}

	bool bRejectedReentry = false;

private:
	FSpatialTestFactories& Factories;
	UNexusSpatialWorldSubsystem& Host;
	FSpatialTileHandle Handle;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialWorldAdmissionTest, "NexusAI.Spatial.WorldHost.Admission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialWorldAdmissionTest::RunTest(const FString&)
{
	using FData = FSpatialHostTestData;
	if (FSpatialTestFactories::AreOtherFactoriesRegistered())
	{
		AddInfo(TEXT("Run the isolated fake-provider fixture with native companion plugins disabled."));
		return true;
	}
	FSpatialWorldProbe Probe;
	FSpatialTestFactories Factories(Probe);
	Factories.Register();
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Isolated game world initializes spatial host"), World.Start()))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	const FSpatialTileHandle Sentinel{7, 42, FData::Key};
	FSpatialTileHandle Rejected = Sentinel;
	FSpatialTestRegistryChange CreateChange(Factories, Host, Sentinel);
	Probe.OnNavCreate = &FSpatialTestRegistryChange::Replace;
	Probe.CallbackContext = &CreateChange;
	TestTrue(TEXT("Factory change during nav creation rejects the partial assembly and skips physics creation"),
		Host.RegisterTile(FData::Key, Rejected) == ESpatialStatus::Unavailable
			&& Rejected == Sentinel && Probe.PhysicsCreations == 0 && CreateChange.bRejectedReentry);
	Probe.OnNavCreate = nullptr;
	Probe.CallbackContext = nullptr;

	constexpr std::array<FSpatialRevision, FSpatialWorldProbe::MaxSnapshots> Revisions{{
		FData::Initial, {{1, 10}, 1, 1, 1}, {{1, 11}, 1, 1, 1}}};
	std::array<FSpatialTileHandle, Revisions.size()> Handles;
	for (std::size_t Index = 0; Index < Revisions.size(); ++Index)
	{
		if (!TestTrue(TEXT("Register and publish input"),
			Host.RegisterTile(Revisions[Index].Key, Handles[Index]) == ESpatialStatus::Ready
				&& FData::Publish(Revisions[Index], Probe, Index)))
		{
			return false;
		}
	}
	for (std::size_t Index = Revisions.size(); Index > 0; --Index)
	{
		TestTrue(TEXT("Queue in reverse slot order"),
			Host.RequestTile(Handles[Index - 1], Revisions[Index - 1]) == ESpatialStatus::Pending);
	}
	World.Step();
	TestTrue(TEXT("First tick admits two tiles in slot order"), Probe.Admissions == 2
		&& Probe.AdmissionOrder[0] == Revisions[0] && Probe.AdmissionOrder[1] == Revisions[1]);
	World.Step();
	TestTrue(TEXT("Next tick admits the remaining tile while a full provider defers submission"),
		Probe.Admissions == Revisions.size() && Probe.AdmissionOrder[2] == Revisions[2]
			&& Probe.Submissions == 1 && Probe.CapacityRejections == 1);
	World.Step(3);
	for (std::size_t Index = 0; Index < Revisions.size(); ++Index)
	{
		FSpatialTileObservation Observation;
		TestTrue(TEXT("Every deferred job publishes its own immutable tile"),
			Host.ObserveTile(Handles[Index], Observation) == ESpatialStatus::Ready && Observation.Status == ESpatialStatus::Ready
				&& Observation.Active && Observation.Active->GetRevision() == Revisions[Index]);
	}

	FSpatialTileObservation Saved;
	if (!TestTrue(TEXT("Keep the old lease through provider replacement"),
		Host.ObserveTile(Handles[0], Saved) == ESpatialStatus::Ready && Saved.Active
			&& FData::Publish(FData::Updated, Probe) && Host.RequestTile(Handles[0], FData::Updated) == ESpatialStatus::Pending))
	{
		return false;
	}
	World.Step(2);
	Probe.bHoldsResults = true;
	FSpatialTestRegistryChange Change(Factories, Host, Handles[0]);
	Probe.OnPump = &FSpatialTestRegistryChange::Replace;
	Probe.CallbackContext = &Change;
	const std::uint32_t Acknowledged = Probe.CancelledPolls;
	World.Step();
	Probe.OnPump = nullptr;
	Probe.CallbackContext = nullptr;
	Probe.bHoldsResults = false;
	TestTrue(TEXT("Provider replacement inside Pump defers shutdown and rejects reentry"),
		Change.bRejectedReentry && Probe.Shutdowns == 1 && !Probe.bDetachedInsidePump
			&& Probe.CancelledPolls == Acknowledged + 1 && !Probe.bDestroyedWithPending);
	TestTrue(TEXT("Prior handle is stale but its acquired cover lease survives"),
		Host.ObserveTile(Handles[0], Saved) == ESpatialStatus::StaleRevision
			&& Saved.Active && Saved.Active->GetRevision() == FData::Initial);
	FSpatialTileHandle Rebound;
	TestTrue(TEXT("Re-registering the role permits a new world-local host and generation"),
		Host.RegisterTile(FData::Key, Rebound) == ESpatialStatus::Ready && Rebound.Generation != Handles[0].Generation);
	return true;
}
}
#endif
