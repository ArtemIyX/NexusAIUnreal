#include "Runtime/NexusAIWorldSubsystem.h"

#include "Runtime/SpatialClientPump.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogNexusAIWorld, Log, All);

void UNexusAIWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world initialization requires the game-thread external client"));
		return;
	}
	Super::Initialize(Collection);
	if (LifecycleEpoch == UINT64_MAX)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world lifecycle identity exhausted"));
		return;
	}
	++LifecycleEpoch;
	bInitializedRuntime = true;
}
void UNexusAIWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (FParse::Param(FCommandLine::Get(), TEXT("NexusAISpatialSmoke")))
	{
		Nexus::AIRuntime::FUnrealRuntimeClientHandles Clients;
		static_cast<void>(AcquireClientSessions(Clients));
	}
}
void UNexusAIWorldSubsystem::Deinitialize()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world teardown requires the game-thread external client"));
		return;
	}
	bInitializedRuntime = false;
	if (LifecycleEpoch != UINT64_MAX) { ++LifecycleEpoch; }
	Nexus::AIRuntime::CloseWorldRuntimeClients({ClientGeneration, ClientSlot});
	ClientGeneration = 0;
	Session.reset();
	SpatialSession.reset();
	Host.reset();
	Super::Deinitialize();
}
Nexus::AIRuntime::ERuntimeStatus UNexusAIWorldSubsystem::EnsureRuntime() const
{
	using namespace Nexus::AIRuntime;
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Acquire AI clients from the game-thread external client"));
		return ERuntimeStatus::InvalidTransition;
	}
	if (!bInitializedRuntime) { return ERuntimeStatus::NotPrepared; }
	if (Host) { return ERuntimeStatus::Ready; }
	if (bPreparingRuntime) { return ERuntimeStatus::Busy; }
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown) { return ERuntimeStatus::NotPrepared; }
	// Native factory calls can tear down the world and collect garbage before returning.
	TStrongObjectPtr<UNexusAIWorldSubsystem> SelfAnchor(const_cast<UNexusAIWorldSubsystem*>(this));
	TStrongObjectPtr<UWorld> WorldAnchor(World);
	const auto Epoch = LifecycleEpoch;
	bPreparingRuntime = true;
	FUnrealRuntimeClientHandles Clients;
	Nexus::RuntimeSupport::TShared<FUnrealRuntimeHost> CandidateHost;
	FWorldRuntimeClientHandle Handle;
	auto Status = CreateWorldRuntimeClients(*World, Clients, CandidateHost, Handle);
	bPreparingRuntime = false;
	if (!bInitializedRuntime || LifecycleEpoch != Epoch || !IsValid(SelfAnchor.Get()) || !IsValid(WorldAnchor.Get())
		|| WorldAnchor->bIsTearingDown || GetWorld() != WorldAnchor.Get())
	{
		if (Status == ERuntimeStatus::Ready) { CloseWorldRuntimeClients(Handle); }
		return ERuntimeStatus::InvalidTransition;
	}
	if (Status != ERuntimeStatus::Ready)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot prepare shared AI world clients: status %u"), static_cast<unsigned>(Status));
		return Status;
	}
	Host = std::move(CandidateHost);
	Session = std::move(Clients.Utility);
	SpatialSession = std::move(Clients.Spatial);
	ClientGeneration = Handle.Generation;
	ClientSlot = Handle.Slot;
	return ERuntimeStatus::Ready;
}
Nexus::AIRuntime::ERuntimeStatus UNexusAIWorldSubsystem::AcquireClientSessions(Nexus::AIRuntime::FUnrealRuntimeClientHandles& Out)
{
	const auto Status = EnsureRuntime();
	if (Status != Nexus::AIRuntime::ERuntimeStatus::Ready) { return Status; }
	return Nexus::AIRuntime::ReadWorldRuntimeClients({ClientGeneration, ClientSlot}, Out);
}
bool UNexusAIWorldSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}
Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> UNexusAIWorldSubsystem::GetHostHandle() const
{
	if (EnsureRuntime() != Nexus::AIRuntime::ERuntimeStatus::Ready) { return {}; }
	return Host;
}
Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> UNexusAIWorldSubsystem::GetClientSession() const
{
	if (EnsureRuntime() != Nexus::AIRuntime::ERuntimeStatus::Ready) { return {}; }
	return Session;
}
Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FSpatialClientSession> UNexusAIWorldSubsystem::GetSpatialSession() const
{
	if (EnsureRuntime() != Nexus::AIRuntime::ERuntimeStatus::Ready) { return {}; }
	return SpatialSession;
}
