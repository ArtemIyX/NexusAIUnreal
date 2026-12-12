#pragma once

#include "Spatial/SpatialTileHandle.h"
#include "Spatial/SpatialTileObservation.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Subsystems/WorldSubsystem.h"
#include "NexusSpatialWorldSubsystem.generated.h"

class IModularFeature;

namespace Nexus::Spatial
{
class FSpatialWorldState;
struct FSpatialWorldTile;
}

UCLASS()
class NEXUSAI_API UNexusSpatialWorldSubsystem final : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UNexusSpatialWorldSubsystem();
	~UNexusSpatialWorldSubsystem() override;

	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	void Tick(float DeltaTime) override;
	[[nodiscard]] TStatId GetStatId() const override;

	// All calls belong to the game thread. Reentrant tile calls from providers are rejected.
	// The streamer owns the mapping between a tile lifetime and its handle.
	[[nodiscard]] Nexus::Spatial::ESpatialStatus RegisterTile(const Nexus::Spatial::FSpatialTileKey& Key,
		Nexus::Spatial::FSpatialTileHandle& Out);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus RequestTile(Nexus::Spatial::FSpatialTileHandle Handle,
		const Nexus::Spatial::FSpatialRevision& Revision);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus RetireTile(Nexus::Spatial::FSpatialTileHandle Handle);
	// Ready means the observation was copied. Its Status describes the requested build, and Active can be the prior good tile.
	[[nodiscard]] Nexus::Spatial::ESpatialStatus ObserveTile(Nexus::Spatial::FSpatialTileHandle Handle,
		Nexus::Spatial::FSpatialTileObservation& Out) const;

protected:
	[[nodiscard]] bool DoesSupportWorldType(EWorldType::Type Type) const override;

private:
	[[nodiscard]] Nexus::Spatial::ESpatialStatus ResolveProviders();
	[[nodiscard]] Nexus::Spatial::FSpatialWorldTile* FindTile(Nexus::Spatial::FSpatialTileHandle Handle) const;
	friend class Nexus::Spatial::FSpatialWorldState;
	[[nodiscard]] bool CanContinueProviderCalls() const;
	[[nodiscard]] Nexus::Spatial::ESpatialStatus SetPhysicsRevision(const Nexus::Spatial::FSpatialTileKey& Key,
		const Nexus::Spatial::FSpatialRevision* Current);
	void OnFactoryChanged(const FName& Type, IModularFeature* Feature);
	void FinishProviderCalls();
	void StopProviders();
	void AdvanceJobs();
	void AdmitJobs();

	Nexus::RuntimeSupport::TShared<Nexus::Spatial::FSpatialWorldState> State;
	FDelegateHandle Registration;
	FDelegateHandle Unregistration;
	std::uint64_t NextGeneration = 1;
	bool bIsStopping = false;
	bool bIsCallingProviders = false;
	bool bIsProviderSetDirty = false;
};
