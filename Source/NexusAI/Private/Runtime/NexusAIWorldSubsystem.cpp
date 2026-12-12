#include "Runtime/NexusAIWorldSubsystem.h"

#include "Runtime/UnrealRuntimeHost.h"
#include "Runtime/UtilityClientPump.h"
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/UtilityClientSession.h"
#include <thread>
#include <utility>

DEFINE_LOG_CATEGORY_STATIC(LogNexusAIWorld, Log, All);

namespace
{
constexpr std::uint64_t ClientEndpointId = 1;
constexpr std::uint64_t RuntimeEndpointId = 2;
constexpr std::uint32_t QueueSlots = 32;
constexpr std::size_t PayloadBytes = 4096;
constexpr std::size_t ProfileBytes = 256 * 1024;
constexpr std::size_t RuntimeReservedBytes = 128 * 1024 * 1024;
constexpr std::size_t RegistryReservedBytes = 8 * 1024 * 1024;
constexpr std::size_t ChannelReservedBytes = 2 * 1024 * 1024;
constexpr std::size_t SnapshotReservedBytes = 4 * 1024 * 1024;

void StopHost(const Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost>& Host)
{
	if (!Host)
	{
		return;
	}
	const auto Stop = Host->RequestStop();
	auto Joined = Host->Join();
	while (Joined == Nexus::AIRuntime::ERuntimeWorkerStatus::Busy)
	{
		std::this_thread::yield();
		Joined = Host->Join();
	}
	if ((Stop != Nexus::AIRuntime::ERuntimeWorkerStatus::Ready && Stop != Nexus::AIRuntime::ERuntimeWorkerStatus::NotStarted)
		|| (Joined != Nexus::AIRuntime::ERuntimeWorkerStatus::Ready && Joined != Nexus::AIRuntime::ERuntimeWorkerStatus::NotStarted))
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI host shutdown reported stop %u, join %u"),
			static_cast<unsigned>(Stop), static_cast<unsigned>(Joined));
	}
}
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
	auto CandidateSession = RuntimeSupport::TryMakeShared<Utility::FUtilityClientSession>();
	if (!Instance || !Registry || !CandidateHost || !CandidateSession)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot allocate the portable AI world host"));
		return;
	}
	FRuntimeConfig Runtime;
	Runtime.MaxStages = 1;
	Runtime.MaxStageDependencies = 0;
	Runtime.MaxStageOutputBytes = UtilityFrameBytes;
	Runtime.MaxReservedBytes = RuntimeReservedBytes;
	Runtime.Utility.bEnabled = true;
	Runtime.Admission.MaxStreams = 1;
	Runtime.Admission.MaxPendingPerStream = QueueSlots;
	Runtime.Admission.IntakePerStream = QueueSlots;
	Runtime.Admission.StageAdmissionsPerStream = QueueSlots;
	Runtime.Admission.MaxRequestBytes = PayloadBytes;
	Runtime.Admission.MaxReplyBytes = PayloadBytes;
	Runtime.Admission.MaxSnapshotBytes = ProfileBytes;
	AITransport::FEndpointRegistryConfig Transport;
	Transport.MaxEndpoints = 2;
	Transport.MaxActivePairs = 1;
	Transport.PairStorageSlots = 1;
	Transport.MaxReservedBytes = RegistryReservedBytes;
	Transport.Channel = {QueueSlots, PayloadBytes, ChannelReservedBytes};
	Transport.bEnableSnapshots = true;
	Transport.Snapshots = {8, ProfileBytes, 256, SnapshotReservedBytes};
	Transport.bEnableRequests = true;
	Transport.Requests.MaxOutstanding = QueueSlots;
	Transport.Requests.RequestQueueSlots = QueueSlots;
	Transport.Requests.CancelQueueSlots = QueueSlots;
	Transport.Requests.TraceRecords = 0;
	Transport.Requests.MaxRequestBytes = PayloadBytes;
	Transport.Requests.MaxReplyBytes = PayloadBytes;
	Transport.Requests.MaxSnapshotBytes = ProfileBytes;
	Transport.Requests.MaxReservedBytes = ChannelReservedBytes;
	AITransport::FEndpointHandle External;
	AITransport::FEndpointHandle Service;
	AITransport::FPairHandle Pair;
	AITransport::FDuplexPort ClientData;
	AITransport::FDuplexPort ServiceData;
	Utility::FUtilityClientPorts Ports;
	AITransport::FRequestReader Reader;
	AITransport::FReplyWriter Writer;
	if (Instance->Prepare(Runtime) != ERuntimeStatus::Ready
		|| Registry->Prepare(Transport) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(ClientEndpointId, External) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(RuntimeEndpointId, Service) != AITransport::ETransportStatus::Success
		|| Registry->Connect(External, Service, Pair, ClientData, ServiceData) != AITransport::ETransportStatus::Success
		|| Registry->OpenRequestRoles(Pair, External, Ports.Requests, Ports.Replies, Reader, Writer) != AITransport::ETransportStatus::Success)
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot prepare bounded Utility world endpoints"));
		return;
	}
	Ports.Snapshots = std::move(ClientData.Send);
	FRuntimeOwner Owner;
	FUtilityRevisionPublisher Publisher;
	if (Instance->Start(Owner) != ERuntimeStatus::Ready
		|| Instance->AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready
		|| Instance->Pause(Owner) != ERuntimeStatus::Ready
		|| Instance->AdoptEndpointRegistry(Owner, std::move(Registry)) != ERuntimeStatus::Ready
		|| Instance->AcquireUtilityPublisher(Owner, Publisher) != ERuntimeStatus::Ready
		|| CandidateSession->Prepare({}, std::move(Ports), std::move(Publisher)).Status != Utility::EUtilityClientStatus::Ready)
	{
		static_cast<void>(CandidateSession->Close());
		static_cast<void>(Instance->Stop());
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot bind portable Utility execution ownership"));
		return;
	}
	if (!Utility::RegisterUtilityClient(CandidateSession))
	{
		static_cast<void>(CandidateSession->Close());
		static_cast<void>(Instance->Stop());
		UE_LOG(LogNexusAIWorld, Error, TEXT("Utility external client pump capacity exhausted"));
		return;
	}
	const ERuntimeWorkerStatus Started = CandidateHost->Start(Instance, Owner);
	if (Started != ERuntimeWorkerStatus::Ready)
	{
		Utility::UnregisterUtilityClient(CandidateSession);
		static_cast<void>(CandidateSession->Close());
		StopHost(CandidateHost);
		static_cast<void>(Instance->Stop());
		UE_LOG(LogNexusAIWorld, Error, TEXT("Cannot start Utility host: status %u"), static_cast<unsigned>(Started));
		return;
	}
	Host = std::move(CandidateHost);
	Session = std::move(CandidateSession);
}

void UNexusAIWorldSubsystem::Deinitialize()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("AI world teardown requires the game-thread external client"));
		return;
	}
	if (Session)
	{
		static_cast<void>(Session->Close());
		Nexus::Utility::UnregisterUtilityClient(Session);
	}
	StopHost(Host);
	Session.reset();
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
		UE_LOG(LogNexusAIWorld, Error, TEXT("Acquire AI host handles from the game-thread external client"));
		return {};
	}
	return Host;
}

Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> UNexusAIWorldSubsystem::GetClientSession() const
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusAIWorld, Error, TEXT("Acquire Utility session handles from the game-thread external client"));
		return {};
	}
	return Session;
}
