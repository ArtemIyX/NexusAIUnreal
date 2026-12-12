#include "UtilityWorldFixture.h"

#include "Utility/NexusUtilityProfile.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace Nexus::Utility::Tests
{
FUtilityWorldFixture::~FUtilityWorldFixture()
{
	if (World)
	{
		World->EndPlay(EEndPlayReason::Quit);
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	}
}

bool FUtilityWorldFixture::Start()
{
	if (!GEngine)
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
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL{});
	World->BeginPlay();
	World->SetBegunPlay(true);
	Subsystem = World->GetSubsystem<UNexusUtilityWorldSubsystem>();
	return Subsystem != nullptr;
}

UNexusUtilityAgentComponent* FUtilityWorldFixture::Spawn(UNexusUtilityProfile* Profile, bool bUseFar)
{
	AActor* Owner = World->SpawnActor<AActor>();
	if (!Owner)
	{
		return nullptr;
	}
	UNexusUtilityAgentComponent* Agent = NewObject<UNexusUtilityAgentComponent>(Owner);
	Agent->Profile = Profile;
	Agent->bUseFarCadence = bUseFar;
	Owner->AddInstanceComponent(Agent);
	Agent->RegisterComponent();
	if (!Owner->HasActorBegunPlay())
	{
		Owner->DispatchBeginPlay();
	}
	return Agent;
}

void FUtilityWorldFixture::Step(int32 Count)
{
	constexpr float Seconds = 1.0F / UNexusUtilityWorldSubsystem::TicksPerSecond;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		World->Tick(LEVELTICK_All, Seconds);
	}
}
}
