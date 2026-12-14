#pragma once

#include "Spatial/NexusSpatialPhysicsProvider.h"
#include "SpatialWorldFixture.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
class ARecastNavMesh;

namespace Nexus::Spatial::Tests
{
class FSpatialNativeWorld
{
public:
	FSpatialNativeWorld() noexcept {}
	~FSpatialNativeWorld();
	static constexpr double DefaultWallHeightCm = 220.0;
	[[nodiscard]] bool Start(double WallHeightCm = DefaultWallHeightCm, EWorldType::Type Type = EWorldType::Game);
	[[nodiscard]] static bool BuildPackageGeometry(UWorld& InWorld);
	[[nodiscard]] bool StartOverwatch(EWorldType::Type Type = EWorldType::Game);
	void Step(int32 Count = 1);
	[[nodiscard]] bool StartRuntime(AIRuntime::EUnrealRuntimeHostMode Mode = AIRuntime::EUnrealRuntimeHostMode::Manual);
	[[nodiscard]] bool PumpIO(FSpatialUnrealClientProgress* OutNativeProgress = nullptr) { return Runtime.PumpIO(OutNativeProgress); }
	[[nodiscard]] AIRuntime::ERuntimeStatus AdvanceAI(std::uint64_t Count, AIRuntime::FRuntimeAdvanceResult& Out) { return Runtime.AdvanceAI(Count, Out); }
	[[nodiscard]] RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> GetClientSession() const noexcept { return Runtime.GetClientSession(); }
	[[nodiscard]] RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> GetRuntimeHost() const noexcept { return Runtime.GetRuntimeHost(); }
	[[nodiscard]] FSpatialUnrealClientHandle GetNativeClientHandle() const noexcept { return Runtime.GetNativeClientHandle(); }
	[[nodiscard]] AIRuntime::FSpatialRequestProviders GetCoverProviders() const noexcept { return Runtime.GetCoverProviders(); }
	[[nodiscard]] AIRuntime::FSpatialQueryProviders GetQueryProviders() const noexcept { return Runtime.GetQueryProviders(); }
	[[nodiscard]] UWorld* GetWorld() const { return World; }
	[[nodiscard]] ARecastNavMesh* GetMesh() const { return Mesh; }
	[[nodiscard]] std::uint64_t GetTileId(const FIntPoint& XY) const;
	[[nodiscard]] bool FindWallTile(FIntPoint& OutXY) const;
	void TrackPhysics(const RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Provider);
	void PausePhysicsPump(bool bPaused) { bIsPhysicsPumpPaused = bPaused; }
	[[nodiscard]] bool ReplaceNavigation();
	void Stop();
	[[nodiscard]] bool FindSourceRevision(FSpatialTileKey Key, FSpatialRevision& Out);
	[[nodiscard]] bool PublishSource(const FSpatialRevision& Revision);
	[[nodiscard]] bool AdvanceRuntimeIO(FSpatialUnrealClientProgress* OutNativeProgress = nullptr);
	[[nodiscard]] ESpatialStatus WaitForPublication(AIRuntime::FSpatialClientTileToken Tile,
		AIRuntime::ESpatialPublication Kind, const FSpatialRevision& Revision, AIRuntime::FSpatialClientArtifactLease& Out);
	[[nodiscard]] bool WaitForTileOperation(AIRuntime::FSpatialClientTileToken Tile, std::uint64_t Operation,
		AIRuntime::FSpatialClientResult& Out);
	[[nodiscard]] ESpatialStatus WaitForQuery(AIRuntime::FSpatialClientQueryToken Query,
		AIRuntime::FSpatialClientArtifactLease& Out, FSpatialQueryServiceStats* Totals = nullptr);

private:
	[[nodiscard]] bool StartWorld(double WallHeightCm, EWorldType::Type Type, bool bHasRidge);
	[[nodiscard]] bool BuildNavigation(double WallHeightCm, bool bHasRidge);
	[[nodiscard]] bool AddRidge();
	[[nodiscard]] static bool AddBox(AActor& Actor, const FVector& Position, const FVector& Extent, bool bIsObstacle,
		const FRotator& Rotation = FRotator::ZeroRotator);
	void PumpPhysics(UWorld* TickingWorld, ELevelTick TickType, float DeltaTime);

	UWorld* World = nullptr;
	ARecastNavMesh* Mesh = nullptr;
	FSpatialWorldFixture Runtime;
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> ProbedPhysics;
	FDelegateHandle PhysicsPump;
	bool bIsPhysicsPumpPaused = false;
};
}
#endif
