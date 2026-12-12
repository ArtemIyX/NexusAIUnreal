#pragma once

#include "Spatial/SpatialWorldQueryTicket.h"
#include "Spatial/SpatialTerrainTile.h"
#include "Spatial/SpatialTileHandle.h"
#include "Spatial/SpatialTileObservation.h"
#include "Spatial/SpatialWorldAutomationTiming.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Subsystems/WorldSubsystem.h"
#include "NexusSpatialWorldSubsystem.generated.h"

class IModularFeature;

namespace Nexus::Spatial
{
class FSpatialWorldState;
struct FSpatialWorldTile;
struct FSpatialWorldQueryRequest;
struct FSpatialQueryResult;
struct FSpatialQueryServiceStats;
struct FSpatialQueryServiceRequest;
struct FSpatialEditorPreviewTileLease;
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

	// Terrain may publish independently of cover. A source change fences acquisition, and acquired leases retain their data.
	[[nodiscard]] Nexus::Spatial::ESpatialStatus PublishTerrain(Nexus::Spatial::FSpatialTileHandle Handle,
		const Nexus::Spatial::FSpatialTerrainLease& Terrain);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus AcquireTerrain(Nexus::Spatial::FSpatialTileHandle Handle,
		const Nexus::Spatial::FSpatialRevision& Source, Nexus::Spatial::FSpatialTerrainLease& Out) const;

	// Game thread only. Submit copies caller context and pins the exact currently announced tile revision.
	[[nodiscard]] Nexus::Spatial::ESpatialStatus SubmitQuery(const Nexus::Spatial::FSpatialWorldQueryRequest& Request,
		Nexus::Spatial::FSpatialWorldQueryTicket& Out);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus PollQuery(const Nexus::Spatial::FSpatialWorldQueryTicket& Ticket,
		Nexus::Spatial::FSpatialQueryResult& Out);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus CancelQuery(const Nexus::Spatial::FSpatialWorldQueryTicket& Ticket);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus GetQueryTickStats(Nexus::Spatial::FSpatialQueryServiceStats& Out) const;

#if WITH_DEV_AUTOMATION_TESTS
	void EnableAutomationTiming(bool bEnabled);
	[[nodiscard]] Nexus::Spatial::FSpatialWorldAutomationTiming GetAutomationTiming() const;
#endif

#if WITH_EDITOR
	[[nodiscard]] bool IsTickableInEditor() const override;
	[[nodiscard]] Nexus::Spatial::ESpatialStatus RegisterEditorPreviewTile(const Nexus::Spatial::FSpatialTileKey& Key,
		Nexus::Spatial::FSpatialTileHandle& Out);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus DiscardEditorQuery(const Nexus::Spatial::FSpatialWorldQueryTicket& Ticket);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus AcquireEditorPreviewTile(const Nexus::Spatial::FSpatialTileKey& Key,
		Nexus::Spatial::FSpatialEditorPreviewTileLease& Out);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus ReleaseEditorPreviewTile(const Nexus::Spatial::FSpatialEditorPreviewTileLease& Lease);
#endif

protected:
	[[nodiscard]] bool DoesSupportWorldType(EWorldType::Type Type) const override;

private:
	[[nodiscard]] Nexus::Spatial::ESpatialStatus RegisterTileInternal(const Nexus::Spatial::FSpatialTileKey& Key,
		Nexus::Spatial::FSpatialTileHandle& Out);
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
	[[nodiscard]] Nexus::Spatial::ESpatialStatus PrepareQueries();
	[[nodiscard]] Nexus::Spatial::ESpatialStatus ResolveQueryContext(const Nexus::Spatial::FSpatialWorldQueryRequest& Request,
		const Nexus::Spatial::FSpatialWorldTile& Tile, Nexus::Spatial::FSpatialQueryServiceRequest& Out);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus ValidateQueryTicket(const Nexus::Spatial::FSpatialWorldQueryTicket& Ticket) const;
	void TickQueries();
#if WITH_EDITOR
	void RetireDiscardedEditorTiles();
#endif
	void DrainQueries(Nexus::Spatial::FSpatialWorldState& Retiring);

	Nexus::RuntimeSupport::TShared<Nexus::Spatial::FSpatialWorldState> State;
	FDelegateHandle Registration;
	FDelegateHandle Unregistration;
	std::uint64_t NextGeneration = 1;
	std::uint64_t NextQueryGeneration = 1;
#if WITH_EDITOR
	std::uint64_t NextPreviewHolder = 1;
#endif
#if WITH_DEV_AUTOMATION_TESTS
	Nexus::Spatial::FSpatialWorldAutomationTiming AutomationTiming;
	bool bCollectAutomationTiming = false;
#endif
	bool bIsStopping = false;
	bool bIsCallingProviders = false;
	bool bIsProviderSetDirty = false;
};
