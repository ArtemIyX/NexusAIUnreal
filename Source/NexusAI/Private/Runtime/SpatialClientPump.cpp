#include "Runtime/SpatialClientPump.h"
#include "Runtime/SpatialPackageSmoke.h"
#include "Runtime/UtilityClientPump.h"
#include "Spatial/SpatialUnrealProviderClient.h"

#include "HAL/PlatformProcess.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include <array>
#include <utility>

DEFINE_LOG_CATEGORY_STATIC(LogNexusAIRuntimeClients, Log, All);

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::size_t WorldRuntimeClientSlots = 32;
struct FWorldRuntimeClientEntry
{
	std::uint64_t Generation = 0;
	RuntimeSupport::TShared<FUnrealRuntimeBootstrap> Bootstrap;
	RuntimeSupport::TShared<FUnrealRuntimeHost> Host;
	FUnrealRuntimeClientHandles Clients;
	Spatial::FSpatialUnrealClientHandle Native;
	bool bPreparing = false;
};
std::array<FWorldRuntimeClientEntry, WorldRuntimeClientSlots> WorldRuntimeClients;
std::uint64_t NextWorldRuntimeGeneration = 1;
FDelegateHandle WorldRuntimePumpDelegate;

void CloseWorldRuntimeEntry(FWorldRuntimeClientEntry& Entry) noexcept
{
	if (Entry.Clients.Utility)
	{
		Utility::UnregisterUtilityClient(Entry.Clients.Utility);
		static_cast<void>(Entry.Clients.Utility->Close());
	}
	if (Entry.Clients.Spatial) { static_cast<void>(Entry.Clients.Spatial->Close()); }
	if (Entry.Native.IsValid()) { Spatial::BeginCloseSpatialUnrealClient(Entry.Native); }
	if (Entry.Bootstrap)
	{
		ERuntimeWorkerStatus Status;
		do
		{
			Status = Entry.Bootstrap->Close();
			if (Status == ERuntimeWorkerStatus::Busy) { FPlatformProcess::YieldThread(); }
		} while (Status == ERuntimeWorkerStatus::Busy);
		if (Status != ERuntimeWorkerStatus::Ready && Status != ERuntimeWorkerStatus::NotStarted)
		{
			UE_LOG(LogNexusAIRuntimeClients, Error, TEXT("Shared AI host shutdown reported status %u"), static_cast<unsigned>(Status));
		}
	}
	if (Entry.Native.IsValid()) { Spatial::FinishCloseSpatialUnrealClientAfterRuntimeStopped(Entry.Native); }
	Entry = {};
}
void PumpWorldRuntimeClients()
{
	for (std::size_t Index = 0; Index < WorldRuntimeClients.size(); ++Index)
	{
		auto& Entry = WorldRuntimeClients[Index];
		if (Entry.Generation == 0 || Entry.bPreparing || !Entry.Host || !Entry.Clients.Spatial) { continue; }
		const auto Generation = Entry.Generation;
		auto Host = Entry.Host;
		auto Client = Entry.Clients.Spatial;
		const auto Native = Entry.Native;
		const auto CoverProviders = Entry.Clients.CoverProviders;
		const auto QueryProviders = Entry.Clients.QueryProviders;
		FSpatialClientProgress Progress;
		static_cast<void>(Client->Pump({}, Progress));
		FRuntimeWorkerObservation Observation;
		if (Host->TryObserve(Observation) != ERuntimeWorkerStatus::Ready) { continue; }
		Spatial::FSpatialUnrealClientProgress NativeProgress;
		static_cast<void>(Spatial::PumpSpatialUnrealNativeIO(Native, Observation.Runtime.Clock.Tick, NativeProgress));
		if (WorldRuntimeClients[Index].Generation != Generation) { continue; }
		if (FParse::Param(FCommandLine::Get(), TEXT("NexusAISpatialSmoke")))
		{
			PumpSpatialPackageSmoke(Client, Native, CoverProviders, QueryProviders, Observation.Runtime.Clock.Tick);
		}
	}
}
struct FWorldRuntimeReservation
{
	std::size_t Index;
	std::uint64_t Generation;
	bool bCommitted = false;
	~FWorldRuntimeReservation() noexcept
	{
		if (!bCommitted && WorldRuntimeClients[Index].Generation == Generation) { WorldRuntimeClients[Index] = {}; }
	}
};
}

ERuntimeStatus CreateWorldRuntimeClients(UWorld& World, FUnrealRuntimeClientHandles& OutClients,
	RuntimeSupport::TShared<FUnrealRuntimeHost>& OutHost, FWorldRuntimeClientHandle& OutHandle) noexcept
{
	if (!IsInGameThread()) { return ERuntimeStatus::InvalidTransition; }
	std::size_t Free = WorldRuntimeClients.size();
	for (std::size_t Index = 0; Index < WorldRuntimeClients.size(); ++Index)
	{
		if (WorldRuntimeClients[Index].Generation == 0) { Free = Index; break; }
	}
	if (Free == WorldRuntimeClients.size()) { return ERuntimeStatus::CapacityExceeded; }
	if (NextWorldRuntimeGeneration == UINT64_MAX) { return ERuntimeStatus::GenerationExhausted; }
	const auto Generation = NextWorldRuntimeGeneration++;
	WorldRuntimeClients[Free].Generation = Generation;
	WorldRuntimeClients[Free].bPreparing = true;
	FWorldRuntimeReservation Reservation{Free, Generation};
	FWorldRuntimeClientEntry Candidate;
	Candidate.Generation = Generation;
	Candidate.Bootstrap = RuntimeSupport::TryMakeShared<FUnrealRuntimeBootstrap>();
	if (!Candidate.Bootstrap) { return ERuntimeStatus::AllocationFailure; }
	FUnrealRuntimeBridgePorts Bridge;
	auto Status = Candidate.Bootstrap->Prepare(MakeGameplayRuntimeBootstrapConfig(), Candidate.Clients, Bridge);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	const auto NativeStatus = Spatial::PrepareSpatialUnrealClient(World, {Generation},
		std::move(Bridge.Ports), std::move(Bridge.Sources), std::move(Bridge.Exposures), Candidate.Native);
	if (NativeStatus != Spatial::ESpatialStatus::Ready)
	{
		CloseWorldRuntimeEntry(Candidate);
		return NativeStatus == Spatial::ESpatialStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::SpatialFailure;
	}
	if (Candidate.Clients.Utility && !Utility::RegisterUtilityClient(Candidate.Clients.Utility))
	{
		CloseWorldRuntimeEntry(Candidate);
		return ERuntimeStatus::CapacityExceeded;
	}
	const auto Started = Candidate.Bootstrap->StartHost(EUnrealRuntimeHostMode::AutomaticWorker, Candidate.Host);
	if (Started != ERuntimeWorkerStatus::Ready)
	{
		CloseWorldRuntimeEntry(Candidate);
		return Started == ERuntimeWorkerStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidTransition;
	}
	WorldRuntimeClients[Free] = std::move(Candidate);
	Reservation.bCommitted = true;
	if (!WorldRuntimePumpDelegate.IsValid()) { WorldRuntimePumpDelegate = FCoreDelegates::OnEndFrame.AddStatic(&PumpWorldRuntimeClients); }
	OutClients = WorldRuntimeClients[Free].Clients;
	OutHost = WorldRuntimeClients[Free].Host;
	OutHandle = {Generation, static_cast<std::uint32_t>(Free)};
	return ERuntimeStatus::Ready;
}
ERuntimeStatus ReadWorldRuntimeClients(FWorldRuntimeClientHandle Handle, FUnrealRuntimeClientHandles& OutClients) noexcept
{
	if (!IsInGameThread()) { return ERuntimeStatus::InvalidTransition; }
	if (Handle.Generation == 0 || Handle.Slot >= WorldRuntimeClients.size()) { return ERuntimeStatus::NotPrepared; }
	const auto& Entry = WorldRuntimeClients[Handle.Slot];
	if (Entry.Generation != Handle.Generation || Entry.bPreparing) { return ERuntimeStatus::NotPrepared; }
	OutClients = Entry.Clients;
	return ERuntimeStatus::Ready;
}
void CloseWorldRuntimeClients(FWorldRuntimeClientHandle Handle) noexcept
{
	if (!IsInGameThread() || Handle.Generation == 0 || Handle.Slot >= WorldRuntimeClients.size()) { return; }
	auto& Entry = WorldRuntimeClients[Handle.Slot];
	if (Entry.Generation != Handle.Generation) { return; }
	auto Released = std::move(Entry);
	Entry = {};
	CloseWorldRuntimeEntry(Released);
}
void ShutdownWorldRuntimeClients() noexcept
{
	FCoreDelegates::OnEndFrame.Remove(WorldRuntimePumpDelegate);
	WorldRuntimePumpDelegate.Reset();
	for (std::size_t Index = 0; Index < WorldRuntimeClients.size(); ++Index)
	{
		CloseWorldRuntimeClients({WorldRuntimeClients[Index].Generation, static_cast<std::uint32_t>(Index)});
	}
}
}
