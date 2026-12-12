#include "SpatialWorldFixture.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace Nexus::Spatial::Tests
{
FSpatialWorldFixture::~FSpatialWorldFixture()
{
	Stop();
}

bool FSpatialWorldFixture::Start()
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
	Host = World->GetSubsystem<UNexusSpatialWorldSubsystem>();
	return Host != nullptr;
}

void FSpatialWorldFixture::Step(int32 Count)
{
	constexpr float StepSeconds = 1.0F / 60.0F;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		World->Tick(LEVELTICK_All, StepSeconds);
	}
}

void FSpatialWorldFixture::Stop()
{
	if (!World)
	{
		return;
	}
	World->EndPlay(EEndPlayReason::Quit);
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	World = nullptr;
	Host = nullptr;
}
}
