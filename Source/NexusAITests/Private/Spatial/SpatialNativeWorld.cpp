#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "AI/NavigationSystemBase.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "Templates/UnrealTemplate.h"

namespace Nexus::Spatial::Tests
{
FSpatialNativeWorld::~FSpatialNativeWorld()
{
	Stop();
}

bool FSpatialNativeWorld::Start(double WallHeightCm, EWorldType::Type Type)
{
	return StartWorld(WallHeightCm, Type, false);
}

bool FSpatialNativeWorld::StartOverwatch(EWorldType::Type Type)
{
	constexpr double LowWallHeightCm = 90.0;
	return StartWorld(LowWallHeightCm, Type, true);
}

bool FSpatialNativeWorld::StartWorld(double WallHeightCm, EWorldType::Type Type, bool bHasRidge)
{
	if (!GEngine || World)
	{
		return false;
	}
	const FWorldInitializationValues Init = FWorldInitializationValues()
		.CreateNavigation(false).CreateAISystem(false).AllowAudioPlayback(false).RequiresHitProxies(false)
		.ShouldSimulatePhysics(false).EnableTraceCollision(true).SetTransactional(false).CreateFXSystem(false);
	World = UWorld::CreateWorld(Type, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (!World)
	{
		return false;
	}
	GEngine->CreateNewWorldContext(Type).SetCurrentWorld(World);
	if (!BuildNavigation(WallHeightCm, bHasRidge))
	{
		return false;
	}
	if (Type != EWorldType::Editor)
	{
		World->InitializeActorsForPlay(FURL{});
		World->BeginPlay();
		World->SetBegunPlay(true);
	}
	Host = World->GetSubsystem<UNexusSpatialWorldSubsystem>();
	return Host != nullptr;
}

bool FSpatialNativeWorld::BuildNavigation(double WallHeightCm, bool bHasRidge)
{
	// Bootstrap transient geometry using the editor build path without changing the project's runtime generation policy.
	const TGuardValue<decltype(World->WorldType), EWorldType::Type> Building(World->WorldType, EWorldType::Editor);
	FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	AActor* Floor = World->SpawnActor<AActor>();
	AActor* Wall = World->SpawnActor<AActor>();
	AActor* Island = World->SpawnActor<AActor>();
	ANavMeshBoundsVolume* Volume = World->SpawnActor<ANavMeshBoundsVolume>();
	if (!Navigation || !Floor || !Wall || !Island || !Volume)
	{
		return false;
	}
	const double WallHalfHeight = WallHeightCm * 0.5;
	if (!AddBox(*Floor, FVector(0, 0, -20), FVector(900, 900, 20), true)
		|| !AddBox(*Wall, FVector(0, 0, WallHalfHeight), FVector(15, 350, WallHalfHeight), true)
		|| !AddBox(*Island, FVector(1350, 0, -20), FVector(160, 160, 20), true)
		|| !AddBox(*Volume, FVector(0), FVector(1600, 1000, 280), false)
		|| (bHasRidge && !AddRidge()))
	{
		return false;
	}
	Navigation->OnNavigationBoundsUpdated(Volume);
	constexpr float SetupDeltaSeconds = 1.0F / 60.0F;
	Navigation->Tick(SetupDeltaSeconds);
	Navigation->Build();
	Mesh = Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
	return Mesh && Mesh->GetNavMeshTilesCount() != 0;
}

bool FSpatialNativeWorld::ReplaceNavigation()
{
	if (!World || !Mesh)
	{
		return false;
	}
	const TGuardValue<decltype(World->WorldType), EWorldType::Type> Building(World->WorldType, EWorldType::Editor);
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	if (!Navigation || !World->DestroyActor(Mesh, true))
	{
		return false;
	}
	Navigation->Build();
	Mesh = Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
	return IsValid(Mesh) && Mesh->GetNavMeshTilesCount() != 0;
}

bool FSpatialNativeWorld::AddRidge()
{
	constexpr double CrestXCm = -400.0;
	constexpr double CrestHeightCm = 60.0;
	constexpr double RunCm = 250.0;
	constexpr double RidgeHalfWidthCm = 260.0;
	constexpr double RampHalfThicknessCm = 8.0;
	constexpr double SeamOverlapCm = 2.0;
	const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(CrestHeightCm, RunCm));
	const double RampHalfLength = FMath::Sqrt(RunCm * RunCm + CrestHeightCm * CrestHeightCm) * 0.5;
	const FVector Extent(RampHalfLength + SeamOverlapCm, RidgeHalfWidthCm, RampHalfThicknessCm);
	for (const double Face : {-1.0, 1.0})
	{
		AActor* Ramp = World->SpawnActor<AActor>();
		const FRotator Rotation(-Face * Pitch, 0.0, 0.0);
		const FVector Top(CrestXCm + Face * RunCm * 0.5, 0.0, CrestHeightCm * 0.5);
		const FVector Centre = Top - Rotation.RotateVector(FVector(0.0, 0.0, RampHalfThicknessCm));
		if (!Ramp || !AddBox(*Ramp, Centre, Extent, true, Rotation))
		{
			return false;
		}
	}
	return true;
}

bool FSpatialNativeWorld::AddBox(AActor& Actor, const FVector& Position, const FVector& Extent, bool bIsObstacle,
	const FRotator& Rotation)
{
	UBoxComponent* Box = NewObject<UBoxComponent>(&Actor);
	if (!Box)
	{
		return false;
	}
	Box->SetBoxExtent(Extent);
	Box->SetMobility(EComponentMobility::Static);
	Box->SetCanEverAffectNavigation(bIsObstacle);
	Box->SetCollisionProfileName(
		bIsObstacle ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	if (bIsObstacle)
	{
		Actor.SetRootComponent(Box);
		Box->SetWorldLocationAndRotation(Position, Rotation);
	}
	else
	{
		Box->SetupAttachment(Actor.GetRootComponent());
	}
	Actor.AddInstanceComponent(Box);
	Box->RegisterComponent();
	FNavigationSystem::UpdateComponentData(*Box);
	return true;
}

bool FSpatialNativeWorld::FindWallTile(FIntPoint& OutXY) const
{
	const FVector NearWall(-120, 110, 30);
	return Mesh && Mesh->GetNavMeshTileXY(NearWall, OutXY.X, OutXY.Y) && GetTileId(OutXY) != 0;
}

std::uint64_t FSpatialNativeWorld::GetTileId(const FIntPoint& XY) const
{
	TArray<FNavTileRef> Tiles;
	Mesh->GetNavMeshTilesAt(XY.X, XY.Y, Tiles);
	for (FNavTileRef Tile : Tiles)
	{
		if (Tile.IsValid())
		{
			return static_cast<std::uint64_t>(Tile);
		}
	}
	return 0;
}

void FSpatialNativeWorld::Step(int32 Count)
{
	constexpr float StepSeconds = 1.0F / 60.0F;
	const ELevelTick TickKind = World->WorldType == EWorldType::Editor ? LEVELTICK_ViewportsOnly : LEVELTICK_All;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		World->Tick(TickKind, StepSeconds);
	}
}

void FSpatialNativeWorld::TrackPhysics(const RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Provider)
{
	ProbedPhysics = Provider;
	PhysicsPump = FWorldDelegates::OnWorldPreActorTick.AddRaw(this, &FSpatialNativeWorld::PumpPhysics);
}

void FSpatialNativeWorld::PumpPhysics(UWorld* TickingWorld, ELevelTick, float)
{
	if (TickingWorld == World && ProbedPhysics && !bIsPhysicsPumpPaused)
	{
		ProbedPhysics->Pump();
	}
}

void FSpatialNativeWorld::Stop()
{
	if (!World)
	{
		return;
	}
	if (PhysicsPump.IsValid())
	{
		FWorldDelegates::OnWorldPreActorTick.Remove(PhysicsPump);
		PhysicsPump.Reset();
		ProbedPhysics->BeginShutdown();
		ProbedPhysics.reset();
	}
	World->EndPlay(EEndPlayReason::Quit);
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	World = nullptr;
	Mesh = nullptr;
	Host = nullptr;
}
}
#endif
