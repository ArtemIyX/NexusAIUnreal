#include "BeliefLiveWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "AI/NavigationSystemBase.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"

namespace Nexus::Perception::Tests
{
FBeliefLiveWorld::~FBeliefLiveWorld() { Reset(); }
void FBeliefLiveWorld::Reset()
{
	if (World != nullptr)
	{
		World->DestroyWorld(false);
		World = nullptr;
	}
}

bool FBeliefLiveWorld::Build()
{
	const FWorldInitializationValues Init = FWorldInitializationValues()
												.AllowAudioPlayback(false)
												.RequiresHitProxies(false)
												.CreateAISystem(false)
												.ShouldSimulatePhysics(false)
												.EnableTraceCollision(true)
												.SetTransactional(false)
												.CreateFXSystem(false);
	World = UWorld::CreateWorld(EWorldType::Editor, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (World == nullptr)
	{
		return false;
	}
	FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
	UNavigationSystemV1* const Navigation = UNavigationSystemV1::GetCurrent(World);
	AActor* const Floor = World->SpawnActor<AActor>();
	ANavMeshBoundsVolume* const Volume = World->SpawnActor<ANavMeshBoundsVolume>();
	constexpr double FloorExtentCm = 1000.0;
	constexpr double FloorHeightCm = 20.0;
	constexpr double VolumeExtentCm = 800.0;
	constexpr double VolumeHeightCm = 250.0;
	if (Navigation == nullptr || Floor == nullptr || Volume == nullptr
		|| !AddBox(*Floor, FloorExtentCm, FloorHeightCm, true)
		|| !AddBox(*Volume, VolumeExtentCm, VolumeHeightCm, false))
	{
		return false;
	}
	Navigation->OnNavigationBoundsUpdated(Volume);
	constexpr float SetupDeltaSeconds = 1.0F / 60.0F;
	Navigation->Tick(SetupDeltaSeconds);
	Navigation->Build();
	return Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) != nullptr;
}

bool FBeliefLiveWorld::AddBox(AActor& Actor, const double ExtentCm, const double HeightCm, const bool bIsFloor)
{
	UBoxComponent* const Box = NewObject<UBoxComponent>(&Actor);
	if (Box == nullptr)
	{
		return false;
	}
	Box->SetBoxExtent(FVector(ExtentCm, ExtentCm, HeightCm));
	Box->SetMobility(EComponentMobility::Static);
	Box->SetCanEverAffectNavigation(bIsFloor);
	Box->SetCollisionProfileName(
		bIsFloor ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	if (bIsFloor)
	{
		Actor.SetRootComponent(Box);
		Box->SetWorldLocation(FVector(0, 0, -HeightCm));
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
}
#endif
