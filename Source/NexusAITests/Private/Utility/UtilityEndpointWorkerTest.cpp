#include "Utility/UtilityRevisionClient.h"
#include "UtilityLiveProfileFixture.h"
#include "Runtime/UnrealRuntimeHost.h"
#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "AITransport/EndpointRegistry.h"
#include "Misc/AutomationTest.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "UObject/GarbageCollection.h"

#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
namespace
{
using namespace AIRuntime;
using namespace AITransport;
constexpr auto EndpointWatchdog = std::chrono::seconds(10);
constexpr uint32 EndpointWatchdogMilliseconds = 10'000;

struct FUtilityEndpointGate
{
	FEvent* Start = FPlatformProcess::GetSynchEventFromPool(true);
	FEvent* Release = FPlatformProcess::GetSynchEventFromPool(true);

	~FUtilityEndpointGate()
	{
		if (Start)
		{
			FPlatformProcess::ReturnSynchEventToPool(Start);
		}
		if (Release)
		{
			FPlatformProcess::ReturnSynchEventToPool(Release);
		}
	}
};

struct FUtilityEndpointClient
{
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FProducerPort Snapshots;
	FUtilityPublishedRevision First;
	FUtilityPublishedRevision Replacement;
	std::uint64_t Sequence = 0;
	std::uint64_t SnapshotRevision = 0;
	std::chrono::steady_clock::time_point Deadline;
	std::atomic_bool* Abort = nullptr;

	bool Exchange(FUtilityCommandView Command, FUtilityCommandReply& Out)
	{
		std::array<std::byte, MaxInlinePayloadBytes> Payload;
		std::array<std::byte, UtilityProtocolMaxProfileBytes> Snapshot;
		FUtilityCommandSizes Sizes;
		if (EncodeUtilityCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready)
		{
			return false;
		}
		FSnapshotLease Lease;
		if (Sizes.SnapshotBytes != 0)
		{
			const EUtilityWireSchema Schema = Command.Kind == EUtilityCommand::ReplaceTargets
				? EUtilityWireSchema::Targets : EUtilityWireSchema::Profile;
			if (Snapshots.TryPublishSnapshot(static_cast<std::uint32_t>(Schema), ++SnapshotRevision,
				std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success
				|| Snapshots.TryAcquirePublishedSnapshot(Lease) != ETransportStatus::Success)
			{
				return false;
			}
		}
		const FRequestSubmission Submission{++Sequence, 0, UtilityStageId,
			static_cast<std::uint32_t>(EUtilityWireSchema::Command), std::span{Payload}.first(Sizes.PayloadBytes)};
		FRequestTicket Ticket;
		for (;;)
		{
			if (Abort->load() || std::chrono::steady_clock::now() >= Deadline)
			{
				return false;
			}
			const ETransportStatus Status = Producer.TryRequest(Submission, Lease.IsValid() ? &Lease : nullptr, Ticket);
			if (Status == ETransportStatus::Success)
			{
				break;
			}
			if (Status != ETransportStatus::Full && Status != ETransportStatus::Busy)
			{
				return false;
			}
			std::this_thread::yield();
		}
		Lease.Reset();
		for (;;)
		{
			if (Abort->load() || std::chrono::steady_clock::now() >= Deadline)
			{
				return false;
			}
			FRequestReply Reply;
			const ETransportStatus Status = Replies.TryReceive(Reply);
			if (Status == ETransportStatus::Success)
			{
				return Reply.Metadata.Ticket == Ticket && Reply.Completion.Outcome == ERequestOutcome::Completed
					&& Reply.Completion.Schema == static_cast<std::uint32_t>(EUtilityWireSchema::Reply)
					&& DecodeUtilityReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
			}
			if (Status != ETransportStatus::Empty && Status != ETransportStatus::Busy)
			{
				return false;
			}
			std::this_thread::yield();
		}
	}
};

struct FUtilityEndpointResult
{
	bool bDecision = false;
	bool bReplacement = false;
	bool bInvalidFallback = false;
	bool bReuse = false;
	bool bStaleRejected = false;
	std::uint64_t FirstTick = 0;
	std::uint64_t LaterTick = 0;
};

FUtilityEndpointResult ObserveUtility(FUtilityEndpointClient& Client)
{
	FUtilityEndpointResult Result;
	Client.Deadline = std::chrono::steady_clock::now() + EndpointWatchdog;
	constexpr std::uint64_t LogicalId = 401;
	const std::array<std::uint32_t, 4> Bindings{10, 20, 30, 40};
	FUtilityCommandView Command;
	Command.Kind = EUtilityCommand::Register;
	Command.LogicalId = LogicalId;
	Command.Revision = Client.First.Key;
	Command.ProfileBytes = Client.First.Profile->GetCooked().GetBytes();
	Command.Bindings = Bindings;
	FUtilityCommandReply Reply;
	if (!Client.Exchange(Command, Reply) || Reply.Status != ERuntimeStatus::Ready)
	{
		return Result;
	}
	const FAgentLogicalKey InitialKey = Reply.Decision.Key;
	const FRequestBinding Binding = Client.Producer.GetBinding();
	if (InitialKey.Id != LogicalId || InitialKey.Incarnation == 0
		|| InitialKey.Source != FAgentSourceKey{Binding.Requester.Id, Binding.Requester.Generation, Binding.Pair.Generation})
	{
		return Result;
	}
	Command = {};
	Command.LogicalId = LogicalId;
	Command.Incarnation = InitialKey.Incarnation;
	const FUtilityFactSample Health{FUtilityLiveProfileFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.2};
	Command.Kind = EUtilityCommand::SetFacts;
	Command.Facts = std::span{&Health, 1};
	if (!Client.Exchange(Command, Reply) || Reply.Status != ERuntimeStatus::Ready)
	{
		return Result;
	}
	const FUtilityFactSample Ready{FUtilityLiveProfileFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0};
	const FUtilityTargetSample Target{{21, 3}, 100'000, 1.0F, std::span{&Ready, 1}};
	Command.Facts = {};
	Command.Kind = EUtilityCommand::ReplaceTargets;
	Command.TargetSequence = 1;
	Command.Targets = std::span{&Target, 1};
	if (!Client.Exchange(Command, Reply) || Reply.Status != ERuntimeStatus::Ready)
	{
		return Result;
	}
	Command.Targets = {};
	Command.Kind = EUtilityCommand::ReadObservation;
	if (!Client.Exchange(Command, Reply))
	{
		return Result;
	}
	const auto& First = Reply.Decision.Observation;
	Result.FirstTick = Reply.Tick;
	Result.bDecision = Reply.Status == ERuntimeStatus::Ready && Reply.Decision.Key == InitialKey
		&& First.Choice.Identity.Option == FUtilityLiveProfileFixture::TargetOption
		&& First.Choice.Identity.Target == Target.Key && First.Choice.Revision == Client.First.Key.Revision
		&& First.EvaluationCount > 0 && First.LastEvaluation == Reply.Tick;
	const std::uint64_t FirstCount = First.EvaluationCount;
	const FUtilityCommandReply Retained = Reply;
	Command.Kind = EUtilityCommand::SelectRevision;
	Command.Revision = Client.Replacement.Key;
	Command.ProfileBytes = Client.Replacement.Profile->GetCooked().GetBytes();
	if (!Client.Exchange(Command, Reply) || Reply.Status != ERuntimeStatus::Ready)
	{
		return Result;
	}
	Command.Kind = EUtilityCommand::ReadObservation;
	Command.ProfileBytes = {};
	if (!Client.Exchange(Command, Reply))
	{
		return Result;
	}
	Result.LaterTick = Reply.Tick;
	Result.bReplacement = Reply.Status == ERuntimeStatus::Ready && Reply.Tick > Result.FirstTick
		&& Reply.Decision.Observation.EvaluationCount > FirstCount
		&& Reply.Decision.Observation.Choice.Revision == Client.Replacement.Key.Revision
		&& Reply.Decision.Observation.Choice.Identity.Target == Target.Key
		&& Retained.Decision.Observation.Choice.Revision == Client.First.Key.Revision;
	Command.Kind = EUtilityCommand::SelectRevision;
	++Command.Revision.Revision;
	Command.ProfileBytes = Client.First.Profile->GetCooked().GetBytes();
	if (!Client.Exchange(Command, Reply) || Reply.Status == ERuntimeStatus::Ready)
	{
		return Result;
	}
	Command.Kind = EUtilityCommand::ReadObservation;
	Command.ProfileBytes = {};
	if (!Client.Exchange(Command, Reply))
	{
		return Result;
	}
	Result.bInvalidFallback = Reply.Status == ERuntimeStatus::Ready
		&& Reply.Decision.Observation.Choice.Revision == Client.Replacement.Key.Revision;
	Command.Kind = EUtilityCommand::Remove;
	if (!Client.Exchange(Command, Reply) || Reply.Status != ERuntimeStatus::Ready)
	{
		return Result;
	}
	Command.Kind = EUtilityCommand::Register;
	Command.Incarnation = 0;
	Command.Revision = Client.First.Key;
	Command.ProfileBytes = Client.First.Profile->GetCooked().GetBytes();
	Command.Bindings = Bindings;
	if (!Client.Exchange(Command, Reply) || Reply.Status != ERuntimeStatus::Ready)
	{
		return Result;
	}
	const FAgentLogicalKey NewKey = Reply.Decision.Key;
	Result.bReuse = NewKey.Id == InitialKey.Id && NewKey.Source == InitialKey.Source
		&& NewKey.Incarnation > InitialKey.Incarnation && Retained.Decision.Key != NewKey;
	Command = {};
	Command.LogicalId = LogicalId;
	Command.Incarnation = InitialKey.Incarnation;
	Command.Kind = EUtilityCommand::Wake;
	if (!Client.Exchange(Command, Reply) || Reply.Status == ERuntimeStatus::Ready)
	{
		return Result;
	}
	Command.Incarnation = NewKey.Incarnation;
	Command.Kind = EUtilityCommand::ReadObservation;
	Result.bStaleRejected = Client.Exchange(Command, Reply) && Reply.Status == ERuntimeStatus::Ready
		&& Reply.Decision.Key == NewKey && Retained.Decision.Key != Reply.Decision.Key;
	return Result;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEndpointWorkerTest, "NexusAI.Utility.Publication.EndpointWorker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEndpointWorkerTest::RunTest(const FString&)
{
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	auto Registry = RuntimeSupport::TryMakeUnique<FEndpointRegistry>();
	FRuntimeConfig Config;
	Config.MaxAgents = 1;
	Config.Utility.bEnabled = true;
	Config.Utility.NearPeriodTicks = 1;
	Config.Admission.MaxStreams = 1;
	Config.Admission.MaxPendingPerStream = 4;
	Config.Admission.IntakePerStream = 4;
	Config.Admission.StageAdmissionsPerStream = 4;
	Config.Admission.MaxSnapshotBytes = UtilityProtocolMaxProfileBytes;
	FEndpointRegistryConfig RegistryConfig;
	RegistryConfig.MaxEndpoints = 2;
	RegistryConfig.MaxActivePairs = 1;
	RegistryConfig.PairStorageSlots = 1;
	RegistryConfig.bEnableSnapshots = true;
	RegistryConfig.Snapshots.MaxBytes = UtilityProtocolMaxProfileBytes;
	RegistryConfig.bEnableRequests = true;
	RegistryConfig.Requests.MaxOutstanding = 4;
	RegistryConfig.Requests.RequestQueueSlots = 4;
	RegistryConfig.Requests.CancelQueueSlots = 4;
	RegistryConfig.Requests.TraceRecords = 0;
	RegistryConfig.Requests.MaxSnapshotBytes = UtilityProtocolMaxProfileBytes;
	FRuntimeOwner Owner;
	if (!TestTrue(TEXT("Real Utility and registry prepare"), Instance && Registry
		&& Instance->Prepare(Config) == ERuntimeStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready
		&& Registry->Prepare(RegistryConfig) == ETransportStatus::Success))
	{
		return false;
	}
	FEndpointHandle External, Runtime;
	FPairHandle Pair;
	FDuplexPort ExternalPort, RuntimePort;
	FRequestReader Reader;
	FReplyWriter Writer;
	FUtilityEndpointClient Client;
	if (!TestTrue(TEXT("Public endpoint roles attach to real Utility"), Registry->RegisterEndpoint(20, External) == ETransportStatus::Success
		&& Registry->RegisterEndpoint(99, Runtime) == ETransportStatus::Success
		&& Registry->Connect(External, Runtime, Pair, ExternalPort, RuntimePort) == ETransportStatus::Success
		&& Registry->OpenRequestRoles(Pair, External, Client.Producer, Client.Replies, Reader, Writer) == ETransportStatus::Success
		&& Instance->AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready))
	{
		return false;
	}
	Client.Snapshots = std::move(ExternalPort.Send);
	AIRuntime::FUtilityRevisionPublisher Publisher;
	UNexusUtilityProfile* Asset = &FUtilityLiveProfileFixture::Make();
	if (!TestTrue(TEXT("Actual asset publishes initial profile"), !Asset->RecookAuthoring()
		&& Instance->AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& PublishUtilityAssetRevision(Asset, Publisher, Client.First).Status == EUtilityAssetPublicationStatus::Ready))
	{
		return false;
	}
	Asset->Options[0].Weight = 0.5F;
	if (!TestTrue(TEXT("Actual asset publishes replacement"), !Asset->RecookAuthoring()
		&& PublishUtilityAssetRevision(Asset, Publisher, Client.Replacement).Status == EUtilityAssetPublicationStatus::Ready))
	{
		return false;
	}
	TWeakObjectPtr<UNexusUtilityProfile> WeakAsset(Asset);
	Asset = nullptr;
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("Endpoint input owns no asset lifetime"), WeakAsset.IsValid());
	if (!TestTrue(TEXT("Registry transfers before host execution"), Instance->Pause(Owner) == ERuntimeStatus::Ready
		&& Instance->AdoptEndpointRegistry(Owner, std::move(Registry)) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("FRunnable starts real Utility"), Host.Start(Instance, Owner) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	FUtilityEndpointGate Gate;
	if (!TestTrue(TEXT("Stall synchronization prepares"), Gate.Start && Gate.Release))
	{
		return false;
	}
	std::atomic_bool Abort{false};
	Client.Abort = &Abort;
	FUtilityEndpointResult Result;
	std::thread Observer([OwnedClient = std::move(Client), Start = Gate.Start, Release = Gate.Release, &Result]() mutable
	{
		if (Start->Wait(EndpointWatchdogMilliseconds))
		{
			Result = ObserveUtility(OwnedClient);
		}
		Release->Trigger();
	});
	// The observer cannot submit until this stall handshake. No game-thread work runs inside the barrier.
	Gate.Start->Trigger();
	const bool bCompletedBeforeRelease = Gate.Release->Wait(EndpointWatchdogMilliseconds + 2'000);
	Abort.store(true);
	const ERuntimeWorkerStatus StopStatus = Host.RequestStop();
	const ERuntimeWorkerStatus JoinStatus = Host.Join();
	Observer.join();
	TestTrue(TEXT("Watchdog released the game-thread barrier after endpoint completion"), bCompletedBeforeRelease);
	TestTrue(TEXT("A real option, target, revision and evaluation return before barrier release"), Result.bDecision);
	TestTrue(TEXT("Later decision ticks and replacement continue during the same game-thread stall"),
		Result.bReplacement && Result.LaterTick > Result.FirstTick);
	TestTrue(TEXT("Invalid revision preserves the prior decision"), Result.bInvalidFallback);
	TestTrue(TEXT("Retained old reply cannot match a reused incarnation"), Result.bReuse);
	TestTrue(TEXT("Stale command fails while current incarnation still returns a decision"), Result.bStaleRejected);
	TestTrue(TEXT("Host stops and joins independently of external clients"),
		StopStatus == ERuntimeWorkerStatus::Ready && JoinStatus == ERuntimeWorkerStatus::Ready);
	return true;
}
}
#endif
