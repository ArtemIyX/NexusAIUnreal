#pragma once

#include "Spatial/NexusSpatialPhysicsProvider.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
class ARecastNavMesh;
class UNexusSpatialWorldSubsystem;

namespace Nexus::Spatial::Tests
{
class FSpatialNativeWorld
{
public:
	~FSpatialNativeWorld();
	static constexpr double DefaultWallHeightCm = 220.0;
	[[nodiscard]] bool Start(double WallHeightCm = DefaultWallHeightCm, EWorldType::Type Type = EWorldType::Game);
	void Step(int32 Count = 1);
	[[nodiscard]] UWorld* GetWorld() const { return World; }
	[[nodiscard]] ARecastNavMesh* GetMesh() const { return Mesh; }
	[[nodiscard]] UNexusSpatialWorldSubsystem* GetHost() const { return Host; }
	[[nodiscard]] std::uint64_t GetTileId(const FIntPoint& XY) const;
	[[nodiscard]] bool FindWallTile(FIntPoint& OutXY) const;
	void TrackPhysics(const RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Provider);
	void PausePhysicsPump(bool bPaused) { bIsPhysicsPumpPaused = bPaused; }
	[[nodiscard]] bool ReplaceNavigation();
	void Stop();

private:
	[[nodiscard]] bool BuildNavigation(double WallHeightCm);
	[[nodiscard]] static bool AddBox(AActor& Actor, const FVector& Position, const FVector& Extent, bool bIsObstacle);
	void PumpPhysics(UWorld* TickingWorld, ELevelTick TickType, float DeltaTime);

	UWorld* World = nullptr;
	ARecastNavMesh* Mesh = nullptr;
	UNexusSpatialWorldSubsystem* Host = nullptr;
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> ProbedPhysics;
	FDelegateHandle PhysicsPump;
	bool bIsPhysicsPumpPaused = false;
};
}
#endif
