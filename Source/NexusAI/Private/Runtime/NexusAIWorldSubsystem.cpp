#include "Runtime/NexusAIWorldSubsystem.h"

#include "Runtime/UnrealRuntimeHost.h"
#include "AIRuntime/RuntimeInstance.h"
#include <thread>
#include <utility>

DEFINE_LOG_CATEGORY_STATIC(LogNexusAIWorld, Log, All);

namespace
{
constexpr std::uint64_t ClientEndpointId = 1;
constexpr std::uint64_t RuntimeEndpointId = 2;
constexpr std::uint32_t QueueSlots = 8;
constexpr std::size_t PayloadBytes = 256;
constexpr std::size_t RuntimeReservedBytes = 2 * 1024 * 1024;
constexpr std::size_t RegistryReservedBytes = 512 * 1024;
constexpr std::size_t ChannelReservedBytes = 128 * 1024;
constexpr std::size_t SnapshotReservedBytes = 16 * 1024;
constexpr std::uint32_t SnapshotSlots = 3;
constexpr std::uint32_t SnapshotLeases = 64;
}

void UNexusAIWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world initialization requires the game-thread external client"));
		return;
	}
	Super::Initialize(Collection);
	using namespace Nexus;
	using namespace AIRuntime;
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	auto Registry = RuntimeSupport::TryMakeUnique<AITransport::FEndpointRegistry>();
	auto CandidateHost = RuntimeSupport::TryMakeShared<FUnrealRuntimeHost>();
	auto CandidateClient = RuntimeSupport::TryMakeShared<FUnrealRuntimeClientEndpoint>();
	if (!Instance || !Registry || !CandidateHost || !CandidateClient)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot allocate the portable AI world host"));
		return;
	}
	FRuntimeConfig Runtime;
	Runtime.MaxAgents = 0;
	Runtime.MaxStages = 1;
	Runtime.MaxStageDependencies = 0;
	Runtime.MaxStageOutputBytes = 0;
	Runtime.MaxReservedBytes = RuntimeReservedBytes;
	Runtime.Admission.MaxStreams = 1;
	Runtime.Admission.MaxPendingPerStream = QueueSlots;
	Runtime.Admission.IntakePerStream = QueueSlots;
	Runtime.Admission.StageAdmissionsPerStream = QueueSlots;
	Runtime.Admission.MaxRequestBytes = PayloadBytes;
	Runtime.Admission.MaxReplyBytes = PayloadBytes;
	Runtime.Admission.MaxSnapshotBytes = PayloadBytes;
	AITransport::FEndpointRegistryConfig Transport;
	Transport.MaxEndpoints = 2;
	Transport.MaxActivePairs = 1;
	Transport.PairStorageSlots = 1;
	Transport.MaxReservedBytes = RegistryReservedBytes;
	Transport.Channel = {QueueSlots, PayloadBytes, ChannelReservedBytes};
	Transport.bEnableSnapshots = true;
	Transport.Snapshots = {SnapshotSlots, PayloadBytes, SnapshotLeases, SnapshotReservedBytes};
	Transport.bEnableRequests = true;
	Transport.Requests.MaxOutstanding = QueueSlots;
	Transport.Requests.RequestQueueSlots = QueueSlots;
	Transport.Requests.CancelQueueSlots = QueueSlots;
	Transport.Requests.TraceRecords = 0;
	Transport.Requests.MaxRequestBytes = PayloadBytes;
	Transport.Requests.MaxReplyBytes = PayloadBytes;
	Transport.Requests.MaxSnapshotBytes = PayloadBytes;
	Transport.Requests.MaxReservedBytes = ChannelReservedBytes;
	AITransport::FEndpointHandle External;
	AITransport::FEndpointHandle Service;
	AITransport::FPairHandle Pair;
	AITransport::FDuplexPort ServiceData;
	AITransport::FRequestReader Reader;
	AITransport::FReplyWriter Writer;
	if (Instance->Prepare(Runtime) != ERuntimeStatus::Ready
		|| Registry->Prepare(Transport) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(ClientEndpointId, External) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(RuntimeEndpointId, Service) != AITransport::ETransportStatus::Success
		|| Registry->Connect(External, Service, Pair, CandidateClient->Data, ServiceData) != AITransport::ETransportStatus::Success
		|| Registry->OpenRequestRoles(Pair, External, CandidateClient->Requests, CandidateClient->Replies, Reader, Writer) != AITransport::ETransportStatus::Success)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot prepare the bounded portable AI world endpoints"));
		return;
	}
	FRuntimeOwner Owner;
	if (Instance->Start(Owner) != ERuntimeStatus::Ready
		|| Instance->AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready
		|| Instance->Pause(Owner) != ERuntimeStatus::Ready
		|| Instance->AdoptEndpointRegistry(Owner, std::move(Registry)) != ERuntimeStatus::Ready)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot bind portable AI execution ownership"));
		return;
	}
	const ERuntimeWorkerStatus Started = CandidateHost->Start(Instance, Owner);
	if (Started != ERuntimeWorkerStatus::Ready)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot start the portable AI world host: status %u"), static_cast<unsigned>(Started));
		return;
	}
	Host = std::move(CandidateHost);
	Client = std::move(CandidateClient);
}

void UNexusAIWorldSubsystem::Deinitialize()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world teardown requires the game-thread external client"));
		return;
	}
	if (Host)
	{
		const auto Stop = Host->RequestStop();
		auto Joined = Host->Join();
		while (Joined == Nexus::AIRuntime::ERuntimeWorkerStatus::Busy)
		{
			std::this_thread::yield();
			Joined = Host->Join();
		}
		const bool bStopped = Stop == Nexus::AIRuntime::ERuntimeWorkerStatus::Ready || Stop == Nexus::AIRuntime::ERuntimeWorkerStatus::NotStarted;
		const bool bJoined = Joined == Nexus::AIRuntime::ERuntimeWorkerStatus::Ready || Joined == Nexus::AIRuntime::ERuntimeWorkerStatus::NotStarted;
		if (!bStopped || !bJoined)
		{
			UE_LOG(LogNexusAIWorld, Error, TEXT("AI world host shutdown reported stop %u, join %u"),
				static_cast<unsigned>(Stop), static_cast<unsigned>(Joined));
		}
	}
	Client.reset();
	Host.reset();
	Super::Deinitialize();
}

bool UNexusAIWorldSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}

Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> UNexusAIWorldSubsystem::GetHostHandle() const
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world host handles must be acquired by the game-thread external client"));
		return {};
	}
	return Host;
}

Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeClientEndpoint> UNexusAIWorldSubsystem::GetClientEndpoint() const
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world endpoint handles must be acquired by the game-thread external client"));
		return {};
	}
	return Client;
}
