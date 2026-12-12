#include "AIRuntime/UtilityClientSession.h"
#include "AIRuntime/RuntimeInstance.h"
#include "../Utility/UtilityProfileFixture.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <cstdio>
#include <string_view>
#include <thread>
#include <atomic>
#include <algorithm>

namespace Nexus::Utility::Tests
{
using namespace AIRuntime;
using namespace AITransport;
struct FUtilityClientTestAccess
{
	static bool Hold(FUtilityClientSession& Session) noexcept { return !Session.Gate.test_and_set(std::memory_order_acquire); }
	static void Release(FUtilityClientSession& Session) noexcept { Session.Gate.clear(std::memory_order_release); }
};
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)

struct FFixture
{
	FRuntimeInstance Runtime;
	FRuntimeOwner Owner;
	FEndpointRegistry Registry;
	FUtilityClientSession Client;
	FUtilityClientPorts Ports;
	FUtilityRevisionPublisher Publisher;
	FUtilityRuntimeProfileLease Profile;
	FRequestReader Reader;
	FReplyWriter Writer;

	bool Prepare(std::uint32_t Agents = 4, std::uint32_t Outstanding = 4, bool bClient = true, bool bAttach = true)
	{
		FUtilityProfileFixture Definition;
		if (FUtilityRuntimeProfile::Cook(Definition.Definition(), Profile)) { return false; }
		FRuntimeConfig Config;
		Config.MaxAgents = Agents;
		Config.Utility.bEnabled = true;
		Config.Utility.NearPeriodTicks = 1;
		Config.Utility.Capture.MaxCaptures = 4;
		Config.Utility.Capture.MaxCapturesPerSource = 4;
		Config.Admission.MaxStreams = 1;
		Config.Admission.MaxPendingPerStream = Outstanding;
		Config.Admission.IntakePerStream = Outstanding;
		Config.Admission.StageAdmissionsPerStream = Outstanding;
		Config.Admission.MaxSnapshotBytes = UtilityProtocolMaxProfileBytes;
		Config.MaxReservedBytes = 128ULL * 1024 * 1024;
		FEndpointRegistryConfig Transport;
		Transport.MaxEndpoints = 2; Transport.MaxActivePairs = 1; Transport.PairStorageSlots = 1;
		Transport.bEnableSnapshots = true;
		Transport.Snapshots = {4, UtilityProtocolMaxProfileBytes, 128, 4 * 1024 * 1024};
		Transport.bEnableRequests = true;
		Transport.Requests.MaxOutstanding = Outstanding;
		Transport.Requests.RequestQueueSlots = Outstanding;
		Transport.Requests.CancelQueueSlots = Outstanding;
		Transport.Requests.TraceRecords = 0;
		Transport.Requests.MaxSnapshotBytes = UtilityProtocolMaxProfileBytes;
		Transport.Requests.InputSnapshotClones = 0;
		if (Runtime.Prepare(Config) != ERuntimeStatus::Ready || Runtime.Start(Owner) != ERuntimeStatus::Ready
			|| Runtime.AcquireUtilityPublisher(Owner, Publisher) != ERuntimeStatus::Ready
			|| Registry.Prepare(Transport) != ETransportStatus::Success) { return false; }
		FEndpointHandle External, Service; FPairHandle Pair; FDuplexPort Data, Other;
		if (Registry.RegisterEndpoint(10, External) != ETransportStatus::Success || Registry.RegisterEndpoint(20, Service) != ETransportStatus::Success
			|| Registry.Connect(External, Service, Pair, Data, Other) != ETransportStatus::Success
			|| Registry.OpenRequestRoles(Pair, External, Ports.Requests, Ports.Replies, Reader, Writer) != ETransportStatus::Success
			|| (bAttach && Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready)) { return false; }
		Ports.Snapshots = std::move(Data.Send);
		FUtilityClientConfig ClientConfig;
		ClientConfig.MaxAgents = Agents;
		ClientConfig.MaxCaptures = (std::min)(Agents, 4U);
		return !bClient || Client.Prepare(ClientConfig, std::move(Ports), std::move(Publisher)).Status == EUtilityClientStatus::Ready;
	}
	bool Step()
	{
		FUtilityClientProgress Progress;
		FRuntimeAdvanceResult Advance;
		return Client.Pump({}, Progress).Status == EUtilityClientStatus::Ready
			&& Runtime.StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready
			&& Client.Pump({}, Progress).Status == EUtilityClientStatus::Ready;
	}
	bool Register(FUtilityClientToken& Token)
	{
		if (Client.TryRegister({Profile, {}, false}, Token).Status != EUtilityClientStatus::Queued) { return false; }
		for (unsigned Index = 0; Index < 8; ++Index)
		{
			if (!Step()) { return false; }
			FUtilityClientMirror Mirror;
			if (Client.ReadMirror(Token, Mirror).Status == EUtilityClientStatus::Ready && Mirror.bRegistered) { return true; }
		}
		return false;
	}
};

bool Lifecycle()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	FUtilityClientToken Token;
	REQUIRE(Fixture.Register(Token));
	const FUtilityFactSample Fact{11, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	REQUIRE(Fixture.Client.TrySetFacts(Token, std::span{&Fact, 1}, true).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Step() && Fixture.Step());
	FUtilityClientMirror Mirror;
	REQUIRE(Fixture.Client.ReadMirror(Token, Mirror).Status == EUtilityClientStatus::Ready);
	REQUIRE(Mirror.bRegistered && Mirror.Observation.EvaluationCount > 0 && Mirror.Tick > 0);
	REQUIRE(Fixture.Client.TrySelectProfile(Token, {}).Status == EUtilityClientStatus::Queued && Fixture.Step());
	const auto RetiredKey = Mirror.Agent;
	for (unsigned Index = 0; Index < 64; ++Index)
	{
		REQUIRE(Fixture.Client.TryWake(Token).Status == EUtilityClientStatus::Queued);
	}
	REQUIRE(Fixture.Client.TryWake(Token).Status == EUtilityClientStatus::Full);
	FUtilityClientProgress Pressure;
	REQUIRE(Fixture.Client.Pump({0, 32}, Pressure).Status == EUtilityClientStatus::Ready && Pressure.Pending > 0);
	REQUIRE(Fixture.Client.RequestRetire(Token).Status == EUtilityClientStatus::Queued);
	for (unsigned Index = 0; Index < 8; ++Index) { REQUIRE(Fixture.Step()); }
	REQUIRE(Fixture.Client.ReadMirror(Token, Mirror).Status == EUtilityClientStatus::StaleToken);
	FAgentHandle Removed;
	REQUIRE(Fixture.Runtime.ResolveAgent(Fixture.Owner, RetiredKey, Removed) == ERuntimeStatus::StaleAgent);
	return true;
}

bool Retirement()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	FUtilityClientToken Before, Inflight;
	REQUIRE(Fixture.Client.TryRegister({Fixture.Profile}, Before).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Client.RequestRetire(Before).Status == EUtilityClientStatus::Queued);
	FUtilityClientProgress Progress;
	REQUIRE(Fixture.Client.Pump({}, Progress).Status == EUtilityClientStatus::Ready && Progress.LiveAgents == 0);
	REQUIRE(Fixture.Client.TryRegister({Fixture.Profile}, Inflight).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Client.Pump({0, 1}, Progress).Status == EUtilityClientStatus::Ready && Progress.Pending == 1);
	REQUIRE(Fixture.Client.RequestRetire(Inflight).Status == EUtilityClientStatus::Queued);
	for (unsigned Index = 0; Index < 8; ++Index) { REQUIRE(Fixture.Step()); }
	REQUIRE(Fixture.Client.Pump({}, Progress).Status == EUtilityClientStatus::Ready && Progress.LiveAgents == 0);
	FUtilityClientToken New;
	REQUIRE(Fixture.Register(New));
	REQUIRE(New.Generation > Inflight.Generation && New.Slot == Inflight.Slot);
	REQUIRE(Fixture.Client.RequestRetire(Inflight).Status == EUtilityClientStatus::StaleToken);
	std::atomic_bool Start{false};
	bool Pumped = true;
	std::thread ConcurrentPump([&]
	{
		while (!Start.load(std::memory_order_acquire)) { std::this_thread::yield(); }
		FUtilityClientProgress Concurrent;
		for (unsigned Index = 0; Index < 1000; ++Index)
		{
			const auto Status = Fixture.Client.Pump({0, 0}, Concurrent).Status;
			Pumped = Pumped && (Status == EUtilityClientStatus::Ready || Status == EUtilityClientStatus::Busy);
		}
	});
	Start.store(true, std::memory_order_release);
	bool Retired = true;
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		Retired = Retired && Fixture.Client.RequestRetire(New).Status == EUtilityClientStatus::Queued;
	}
	ConcurrentPump.join();
	REQUIRE(Pumped && Retired);
	for (unsigned Index = 0; Index < 8; ++Index) { REQUIRE(Fixture.Step()); }
	return true;
}

bool Capacity()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(1024, 32));
	std::array<FUtilityClientToken, 1024> Tokens;
	for (auto& Token : Tokens) { REQUIRE(Fixture.Client.TryRegister({Fixture.Profile}, Token).Status == EUtilityClientStatus::Queued); }
	FUtilityClientToken Sentinel{55, 66, 77};
	REQUIRE(Fixture.Client.TryRegister({Fixture.Profile}, Sentinel).Status == EUtilityClientStatus::Full && Sentinel.Session == 55);
	for (unsigned Index = 0; Index < 256; ++Index) { REQUIRE(Fixture.Step()); }
	for (unsigned Index = 0; Index < 500; ++Index)
	{
		FUtilityClientMirror Mirror;
		REQUIRE(Fixture.Client.ReadMirror(Tokens[Index], Mirror).Status == EUtilityClientStatus::Ready && Mirror.bRegistered);
	}
	for (auto Token : Tokens) { REQUIRE(Fixture.Client.RequestRetire(Token).Status == EUtilityClientStatus::Queued); }
	for (unsigned Index = 0; Index < 256; ++Index) { REQUIRE(Fixture.Step()); }
	FUtilityClientProgress Progress;
	REQUIRE(Fixture.Client.Pump({}, Progress).Status == EUtilityClientStatus::Ready && Progress.LiveAgents == 0);
	return true;
}

bool Capture()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	FUtilityProfileFixture Definition;
	std::array<FUtilityProfileOption, 64> Options;
	for (std::size_t Index = 0; Index < Options.size(); ++Index)
	{
		Options[Index] = Definition.Options[0];
		Options[Index].Id = static_cast<std::uint32_t>(1000 + Index);
		Options[Index].HfsmStateId = static_cast<std::uint32_t>(10000 + Index);
		Options[Index].ConsiderationCount = 5;
		for (auto& Consideration : Options[Index].Considerations) { Consideration = Definition.Options[0].Considerations[0]; }
	}
	Options.back() = Definition.Options[1]; Options.back().Id = 1063;
	Definition.Settings.FallbackOptionId = 1063;
	REQUIRE(!FUtilityRuntimeProfile::Cook({Definition.Settings, Definition.Facts, Definition.Buckets, Options}, Fixture.Profile)
		&& Fixture.Profile->GetCooked().GetBytes().size() > 64 * 1024);
	FUtilityClientToken Token;
	REQUIRE(Fixture.Register(Token));
	REQUIRE(Fixture.Runtime.SetUtilityBudget(Fixture.Owner, 0).Status == ERuntimeStatus::Ready);
	std::uint64_t Generation = 0;
	REQUIRE(Fixture.Client.TryArmCapture(Token, Generation).Status == EUtilityClientStatus::Queued && Generation != 0);
	FUtilityCaptureArtifact Artifact;
	Artifact.DecisionInputs.Tick = 987;
	REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Pending && Artifact.DecisionInputs.Tick == 987);
	for (unsigned Index = 0; Index < 4; ++Index) { REQUIRE(Fixture.Step()); }
	FUtilityClientCaptureState State;
	REQUIRE(Fixture.Client.ReadCaptureState(Token, State).Status == EUtilityClientStatus::Ready && !State.bComplete && State.AssembledBytes == 0);
	REQUIRE(Fixture.Runtime.SetUtilityBudget(Fixture.Owner, 1).Status == ERuntimeStatus::Ready);
	for (unsigned Index = 0; Index < 200; ++Index)
	{
		REQUIRE(Fixture.Step());
		REQUIRE(Fixture.Client.ReadCaptureState(Token, State).Status == EUtilityClientStatus::Ready);
		if (State.bComplete) { break; }
	}
	REQUIRE(State.bComplete && State.TotalBytes > 64 * 1024);
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::AllocationFailure && Artifact.DecisionInputs.Tick == 987);
	}
	REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Ready);
	REQUIRE(Artifact.DecisionInputs.Profile.get() == Fixture.Profile.get() && Artifact.Token.Generation != 0
		&& Artifact.PostDecision.Observation.EvaluationCount > 0);
	const FUtilityCaptureArtifact Original = Artifact;
	REQUIRE(Fixture.Client.TryArmCapture(Token, Generation).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Ready && Artifact.Token == Original.Token);
	FUtilityClientProgress Progress;
	REQUIRE(Fixture.Client.Pump({}, Progress).Status == EUtilityClientStatus::Ready);
	REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Ready && Artifact.Token == Original.Token);
	REQUIRE(Fixture.Step());
	REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Pending && Artifact.Token == Original.Token);
	for (unsigned Index = 0; Index < 200; ++Index)
	{
		REQUIRE(Fixture.Step());
		REQUIRE(Fixture.Client.ReadCaptureState(Token, State).Status == EUtilityClientStatus::Ready);
		if (State.bComplete) { break; }
	}
	REQUIRE(State.bComplete && Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Ready
		&& Artifact.Token.Generation > Original.Token.Generation);
	FUtilityClientMirror Mirror;
	REQUIRE(Fixture.Client.ReadMirror(Token, Mirror).Status == EUtilityClientStatus::Ready
		&& Mirror.Tick > Artifact.PostDecision.Observation.LastEvaluation);
	REQUIRE(Fixture.Client.TryReleaseCapture(Token).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Client.TryArmCapture(Token, Generation).Status == EUtilityClientStatus::Busy);
	REQUIRE(Fixture.Step());
	REQUIRE(Fixture.Client.CopyCapture(Token, Artifact).Status == EUtilityClientStatus::Pending);
	REQUIRE(Original.DecisionInputs.Profile && Original.Token != Artifact.Token);

	FUtilityClientSession Survivor;
	FUtilityClientToken SurvivorToken;
	{
		FFixture Source;
		REQUIRE(Source.Prepare(4, 4, false));
		FUtilityClientConfig Config; Config.MaxAgents = 4;
		REQUIRE(Survivor.Prepare(Config, std::move(Source.Ports), std::move(Source.Publisher)).Status == EUtilityClientStatus::Ready);
		REQUIRE(Survivor.TryRegister({Source.Profile}, SurvivorToken).Status == EUtilityClientStatus::Queued);
		for (unsigned Index = 0; Index < 8; ++Index)
		{
			FRuntimeAdvanceResult Advance;
			REQUIRE(Survivor.Pump({}, Progress).Status == EUtilityClientStatus::Ready
				&& Source.Runtime.StepTicks(Source.Owner, 1, Advance) == ERuntimeStatus::Ready);
		}
		REQUIRE(Survivor.TryArmCapture(SurvivorToken, Generation).Status == EUtilityClientStatus::Queued);
		for (unsigned Index = 0; Index < 100; ++Index)
		{
			FRuntimeAdvanceResult Advance;
			REQUIRE(Survivor.Pump({}, Progress).Status == EUtilityClientStatus::Ready
				&& Source.Runtime.StepTicks(Source.Owner, 1, Advance) == ERuntimeStatus::Ready);
			REQUIRE(Survivor.ReadCaptureState(SurvivorToken, State).Status == EUtilityClientStatus::Ready);
			if (State.bComplete) { break; }
		}
		REQUIRE(State.bComplete);
	}
	REQUIRE(Survivor.CopyCapture(SurvivorToken, Artifact).Status == EUtilityClientStatus::Ready && Artifact.DecisionInputs.Profile);
	return true;
}

bool Preparation()
{
	FUtilityClientConfig Config;
	std::uint64_t Bytes = 123;
	REQUIRE(FUtilityClientSession::Measure(Config, Bytes).Status == EUtilityClientStatus::Ready && Bytes > Config.Profiles.MaxRetainedProfileBytes);
	Config.MaxReservedBytes = Bytes - 1;
	REQUIRE(FUtilityClientSession::Measure(Config, Bytes).Status == EUtilityClientStatus::Full);
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(4, 4, false));
	FUtilityClientConfig Small; Small.MaxAgents = 4;
	REQUIRE(Fixture.Client.Prepare(Small, std::move(Fixture.Ports), std::move(Fixture.Publisher)).Status == EUtilityClientStatus::Ready);
	REQUIRE(Fixture.Client.Close().Status == EUtilityClientStatus::Ready);
	return true;
}

bool Failures()
{
	for (std::size_t Fault = 0; Fault < 8; ++Fault)
	{
		FFixture Fixture;
		REQUIRE(Fixture.Prepare(4, 4, false));
		const auto Binding = Fixture.Ports.Requests.GetBinding();
		FUtilityClientConfig Config; Config.MaxAgents = 4;
		FUtilityClientResult Result;
		{
			RuntimeSupport::FAllocationFailureScope Failure(Fault);
			Result = Fixture.Client.Prepare(Config, std::move(Fixture.Ports), std::move(Fixture.Publisher));
		}
		REQUIRE(Result.Status == EUtilityClientStatus::AllocationFailure
			|| (Result.Status == EUtilityClientStatus::PublicationFailure && Result.Publication == EUtilityPublicationStatus::AllocationFailure));
		REQUIRE(Fixture.Ports.Requests.GetBinding() == Binding && Fixture.Ports.Replies.GetBinding() == Binding);
		REQUIRE(Fixture.Client.Prepare(Config, std::move(Fixture.Ports), std::move(Fixture.Publisher)).Status == EUtilityClientStatus::Ready);
	}
	FFixture A, B;
	REQUIRE(A.Prepare(4, 4, false) && B.Prepare(4, 4, false));
	std::swap(A.Ports.Replies, B.Ports.Replies);
	FUtilityClientConfig Config; Config.MaxAgents = 4;
	REQUIRE(A.Client.Prepare(Config, std::move(A.Ports), std::move(A.Publisher)).Status == EUtilityClientStatus::InvalidConfiguration);
	std::swap(A.Ports.Replies, B.Ports.Replies);
	std::swap(A.Ports.Snapshots, B.Ports.Snapshots);
	REQUIRE(A.Client.Prepare(Config, std::move(A.Ports), std::move(A.Publisher)).Status == EUtilityClientStatus::InvalidConfiguration);
	std::swap(A.Ports.Snapshots, B.Ports.Snapshots);
	REQUIRE(A.Client.Prepare(Config, std::move(A.Ports), std::move(A.Publisher)).Status == EUtilityClientStatus::Ready);
	FUtilityClientToken Old, Fresh;
	REQUIRE(A.Register(Old) && A.Client.Close().Status == EUtilityClientStatus::Ready);
	REQUIRE(A.Client.Prepare(Config, std::move(B.Ports), std::move(B.Publisher)).Status == EUtilityClientStatus::Ready);
	REQUIRE(A.Client.TryRegister({B.Profile}, Fresh).Status == EUtilityClientStatus::Queued && Fresh.Generation > Old.Generation);
	REQUIRE(A.Client.RequestRetire(Old).Status == EUtilityClientStatus::StaleToken);
	FUtilityClientMirror Sentinel; Sentinel.Tick = 987;
	REQUIRE(A.Client.ReadMirror(Old, Sentinel).Status == EUtilityClientStatus::StaleToken && Sentinel.Tick == 987);
	return true;
}

bool Demux()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	FUtilityClientToken A, B;
	REQUIRE(Fixture.Register(A) && Fixture.Register(B));
	const FUtilityFactSample Invalid{999, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	REQUIRE(Fixture.Client.TrySetFacts(A, std::span{&Invalid, 1}).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Step() && Fixture.Step());
	FUtilityClientMirror MA, MB;
	REQUIRE(Fixture.Client.ReadMirror(A, MA).Status == EUtilityClientStatus::Ready
		&& Fixture.Client.ReadMirror(B, MB).Status == EUtilityClientStatus::Ready);
	REQUIRE(MA.Agent.Id == A.Generation && MB.Agent.Id == B.Generation && MA.Agent != MB.Agent);
	REQUIRE(MA.LastUserStatus == ERuntimeStatus::UtilityFailure && MB.LastUserStatus == ERuntimeStatus::Ready);
	const auto FailedOperation = MA.LastUserOperation;
	for (unsigned Index = 0; Index < 8; ++Index) { REQUIRE(Fixture.Step()); }
	REQUIRE(Fixture.Client.ReadMirror(A, MA).Status == EUtilityClientStatus::Ready
		&& MA.LastUserOperation == FailedOperation && MA.LastUserStatus == ERuntimeStatus::UtilityFailure);
	REQUIRE(Fixture.Client.RequestRetire(A).Status == EUtilityClientStatus::Queued);
	for (unsigned Index = 0; Index < 8; ++Index) { REQUIRE(Fixture.Step()); }
	FUtilityClientToken Reused;
	REQUIRE(Fixture.Register(Reused) && Reused.Slot == A.Slot && Reused.Generation > A.Generation);
	REQUIRE(Fixture.Client.TryWake(A).Status == EUtilityClientStatus::StaleToken);
	REQUIRE(Fixture.Client.ReadMirror(Reused, MA).Status == EUtilityClientStatus::Ready && MA.Agent.Id == Reused.Generation);

	FFixture Direct;
	REQUIRE(Direct.Prepare(4, 4, true, false));
	FUtilityClientToken Token;
	REQUIRE(Direct.Client.TryRegister({Direct.Profile}, Token).Status == EUtilityClientStatus::Queued);
	FUtilityClientProgress Progress;
	REQUIRE(Direct.Client.Pump({0, 1}, Progress).Status == EUtilityClientStatus::Ready);
	FRequestCutoff Cutoff; FOwnedRequest Request;
	REQUIRE(Direct.Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success
		&& Direct.Reader.TryTakeThrough(Cutoff, Request) == ETransportStatus::Success);
	FUtilityCommandReply Forged;
	Forged.Kind = EUtilityCommand::Register;
	Forged.Decision.Key = {{999, 1, 1}, Token.Generation, 1};
	std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
	REQUIRE(EncodeUtilityReply(Forged, Bytes, Written) == ERuntimeStatus::Ready);
	REQUIRE(Direct.Writer.Complete(std::move(Request), {1, 1, 1, ERequestOutcome::Completed, static_cast<std::uint32_t>(EUtilityWireSchema::Reply)},
		std::span{Bytes}.first(Written)) == ETransportStatus::Success);
	REQUIRE(Direct.Client.Pump({8, 0}, Progress).Status == EUtilityClientStatus::Ready && Progress.StaleReplies == 1);
	REQUIRE(Direct.Client.ReadMirror(Token, MA).Status == EUtilityClientStatus::Ready && !MA.bRegistered);
	return true;
}

FUtilityRuntimeProfileLease Alternate(std::uint32_t Id)
{
	FUtilityProfileFixture Definition; Definition.Settings.Id = Id;
	FUtilityRuntimeProfileLease Out;
	if (FUtilityRuntimeProfile::Cook(Definition.Definition(), Out)) { return {}; }
	return Out;
}
bool Profiles()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(4, 4, false));
	FUtilityClientConfig Config; Config.MaxAgents = 4; Config.MaxOutbox = 1; Config.Profiles.MaxRevisions = 2;
	REQUIRE(Fixture.Client.Prepare(Config, std::move(Fixture.Ports), std::move(Fixture.Publisher)).Status == EUtilityClientStatus::Ready);
	FUtilityClientToken Token;
	REQUIRE(Fixture.Register(Token));
	FUtilityRuntimeProfileLease Duplicate;
	REQUIRE(!FUtilityRuntimeProfile::LoadScalar(Fixture.Profile->GetCooked().GetBytes(), Duplicate));
	REQUIRE(Duplicate.get() != Fixture.Profile.get());
	REQUIRE(Fixture.Client.TrySelectProfile(Token, Duplicate).Status == EUtilityClientStatus::Queued && Fixture.Step());
	const auto B = Alternate(301), C = Alternate(302);
	REQUIRE(B && C);
	REQUIRE(Fixture.Client.TryWake(Token).Status == EUtilityClientStatus::Queued);
	REQUIRE(Fixture.Client.TrySelectProfile(Token, B).Status == EUtilityClientStatus::Full);
	REQUIRE(Fixture.Step());
	REQUIRE(Fixture.Client.TrySelectProfile(Token, C).Status == EUtilityClientStatus::Queued && Fixture.Step());
	const auto Full = Fixture.Client.TrySelectProfile(Token, B);
	REQUIRE(Full.Status == EUtilityClientStatus::PublicationFailure && Full.Publication == EUtilityPublicationStatus::Full);

	FFixture Tight;
	REQUIRE(Tight.Prepare(4, 4, false));
	Config.Profiles.MaxRetainedProfileBytes = Tight.Profile->GetRetainedStorageBytes() - 1;
	REQUIRE(Tight.Client.Prepare(Config, std::move(Tight.Ports), std::move(Tight.Publisher)).Status == EUtilityClientStatus::Ready);
	FUtilityClientToken Sentinel{99, 88, 77};
	const auto Failure = Tight.Client.TryRegister({Tight.Profile}, Sentinel);
	REQUIRE(Failure.Status == EUtilityClientStatus::PublicationFailure && Failure.Publication == EUtilityPublicationStatus::ByteCapacity
		&& Sentinel == (FUtilityClientToken{99, 88, 77}));
	return true;
}

bool Chunks()
{
	FFixture Direct;
	REQUIRE(Direct.Prepare(4, 4, true, false));
	FUtilityClientProgress Progress;
	FUtilityClientToken Token;
	REQUIRE(Direct.Client.TryRegister({Direct.Profile}, Token).Status == EUtilityClientStatus::Queued);
	const auto Binding = Direct.Reader.GetBinding();
	const FAgentLogicalKey Key{{Binding.Requester.Id, Binding.Requester.Generation, Binding.Pair.Generation}, Token.Generation, 1};
	const auto Take = [&](FOwnedRequest& Out) -> bool
	{
		FRequestCutoff Cutoff;
		return Direct.Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success
			&& Direct.Reader.TryTakeThrough(Cutoff, Out) == ETransportStatus::Success;
	};
	const auto Answer = [&](FOwnedRequest&& Request, FUtilityCommandReply Reply) -> bool
	{
		Reply.Decision.Key = Key; Reply.Tick = 1;
		std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
		return EncodeUtilityReply(Reply, Bytes, Written) == ERuntimeStatus::Ready
			&& Direct.Writer.Complete(std::move(Request), {1, 1, 1, ERequestOutcome::Completed, static_cast<std::uint32_t>(EUtilityWireSchema::Reply)},
				std::span{Bytes}.first(Written)) == ETransportStatus::Success;
	};
	const auto TakeKind = [&](EUtilityCommand Kind, FOwnedRequest& Out) -> bool
	{
		for (unsigned Attempt = 0; Attempt < 8; ++Attempt)
		{
			if (Direct.Client.Pump({0, 1}, Progress).Status != EUtilityClientStatus::Ready) { return false; }
			FOwnedRequest Candidate;
			if (!Take(Candidate)) { return false; }
			FUtilityCommandScratch Scratch;
			FUtilityCommandView Command;
			if (DecodeUtilityCommand(Candidate.GetPayload(), Candidate.GetSnapshotBytes(), Scratch, Command) != ERuntimeStatus::Ready) { return false; }
			if (Command.Kind == Kind) { Out = std::move(Candidate); return true; }
			if (Command.Kind != EUtilityCommand::ReadObservation) { return false; }
			FUtilityCommandReply Observation;
			Observation.Kind = Command.Kind;
			if (!Answer(std::move(Candidate), Observation)
				|| Direct.Client.Pump({8, 0}, Progress).Status != EUtilityClientStatus::Ready) { return false; }
		}
		return false;
	};
	FOwnedRequest Request;
	REQUIRE(TakeKind(EUtilityCommand::Register, Request));
	FUtilityCommandReply Reply; Reply.Kind = EUtilityCommand::Register;
	REQUIRE(Answer(std::move(Request), Reply) && Direct.Client.Pump({8, 0}, Progress).Status == EUtilityClientStatus::Ready);
	std::uint64_t FirstGeneration = 0;
	REQUIRE(Direct.Client.TryArmCapture(Token, FirstGeneration).Status == EUtilityClientStatus::Queued
		&& TakeKind(EUtilityCommand::ArmCapture, Request));
	Reply.Kind = EUtilityCommand::ArmCapture; Reply.Capture.Generation = 5;
	REQUIRE(Answer(std::move(Request), Reply) && Direct.Client.Pump({8, 0}, Progress).Status == EUtilityClientStatus::Ready);
	FOwnedRequest LateChunk;
	REQUIRE(TakeKind(EUtilityCommand::ReadCaptureChunk, LateChunk));
	std::uint64_t NewGeneration = 0;
	REQUIRE(Direct.Client.TryArmCapture(Token, NewGeneration).Status == EUtilityClientStatus::Queued && NewGeneration > FirstGeneration
		&& TakeKind(EUtilityCommand::ArmCapture, Request));
	Reply.Capture.Generation = 6;
	REQUIRE(Answer(std::move(Request), Reply) && Direct.Client.Pump({8, 0}, Progress).Status == EUtilityClientStatus::Ready);
	const std::byte Byte{7};
	Reply.Kind = EUtilityCommand::ReadCaptureChunk;
	Reply.Capture = {5, EUtilityCaptureState::Ready, 1024, 0, std::span{&Byte, 1}};
	REQUIRE(Answer(std::move(LateChunk), Reply) && Direct.Client.Pump({8, 0}, Progress).Status == EUtilityClientStatus::Ready
		&& Progress.StaleReplies == 1);
	FUtilityClientCaptureState State;
	REQUIRE(Direct.Client.ReadCaptureState(Token, State).Status == EUtilityClientStatus::Ready
		&& State.LocalGeneration == NewGeneration && State.ServerGeneration == 6 && State.AssembledBytes == 0);
	REQUIRE(TakeKind(EUtilityCommand::ReadCaptureChunk, Request));
	Reply.Capture = {6, EUtilityCaptureState::Ready, 1024, 2, std::span{&Byte, 1}};
	REQUIRE(Answer(std::move(Request), Reply) && Direct.Client.Pump({8, 0}, Progress).Status == EUtilityClientStatus::Ready);
	REQUIRE(Direct.Client.ReadCaptureState(Token, State).Status == EUtilityClientStatus::Ready
		&& State.AssembledBytes == 0 && State.LastResult.Status == EUtilityClientStatus::ProtocolFailure);
	FUtilityCaptureArtifact Sentinel; Sentinel.DecisionInputs.Tick = 876;
	REQUIRE(Direct.Client.CopyCapture(Token, Sentinel).Status == EUtilityClientStatus::Pending && Sentinel.DecisionInputs.Tick == 876);
	return true;
}

bool CloseControl()
{
	FFixture Fixture, Fresh;
	REQUIRE(Fixture.Prepare(4, 4, true, false) && Fresh.Prepare(4, 4, false));
	FUtilityClientToken Token;
	REQUIRE(Fixture.Client.TryRegister({Fixture.Profile}, Token).Status == EUtilityClientStatus::Queued);
	REQUIRE(FUtilityClientTestAccess::Hold(Fixture.Client));
	const auto Closed = Fixture.Client.Close();
	FUtilityClientMirror Sentinel; Sentinel.Tick = 987;
	const auto Read = Fixture.Client.ReadMirror(Token, Sentinel);
	FUtilityClientProgress Progress; Progress.Pending = 876;
	const auto Pumped = Fixture.Client.Pump({}, Progress);
	FUtilityClientTestAccess::Release(Fixture.Client);
	REQUIRE(Closed.Status == EUtilityClientStatus::Ready && Read.Status == EUtilityClientStatus::Closed && Sentinel.Tick == 987
		&& Pumped.Status == EUtilityClientStatus::Closed && Progress.Pending == 876);
	FRequestCutoff Cutoff; FOwnedRequest Request;
	REQUIRE(Fixture.Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success && Cutoff.IsClosed()
		&& Fixture.Reader.TryTakeThrough(Cutoff, Request) != ETransportStatus::Success);
	REQUIRE(Fixture.Client.TryWake(Token).Status == EUtilityClientStatus::Closed);
	FUtilityClientConfig Config; Config.MaxAgents = 4;
	REQUIRE(Fixture.Client.Prepare(Config, std::move(Fresh.Ports), std::move(Fresh.Publisher)).Status == EUtilityClientStatus::Ready);
	FUtilityClientToken New;
	REQUIRE(Fixture.Client.TryRegister({Fresh.Profile}, New).Status == EUtilityClientStatus::Queued && New.Generation > Token.Generation);
	REQUIRE(Fixture.Client.RequestRetire(Token).Status == EUtilityClientStatus::StaleToken);
	return true;
}

bool Fairness()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	FUtilityClientToken Producer, Observer, Retiring;
	REQUIRE(Fixture.Register(Producer) && Fixture.Register(Observer) && Fixture.Register(Retiring));
	std::uint64_t CaptureGeneration = 0;
	REQUIRE(Fixture.Client.TryArmCapture(Producer, CaptureGeneration).Status == EUtilityClientStatus::Queued);
	FUtilityClientCaptureState CaptureState;
	bool Armed = false;
	for (unsigned Index = 0; Index < 16; ++Index)
	{
		FUtilityClientProgress Progress;
		FRuntimeAdvanceResult Advance;
		REQUIRE(Fixture.Client.Pump({64, 1}, Progress).Status == EUtilityClientStatus::Ready
			&& Fixture.Runtime.StepTicks(Fixture.Owner, 1, Advance) == ERuntimeStatus::Ready);
		REQUIRE(Fixture.Client.ReadCaptureState(Producer, CaptureState).Status == EUtilityClientStatus::Ready);
		if (CaptureState.ServerGeneration != 0) { Armed = true; break; }
	}
	REQUIRE(Armed && CaptureState.AssembledBytes == 0 && !CaptureState.bComplete);
	FUtilityClientMirror Before;
	REQUIRE(Fixture.Client.ReadMirror(Observer, Before).Status == EUtilityClientStatus::Ready);
	REQUIRE(Fixture.Client.RequestRetire(Retiring).Status == EUtilityClientStatus::Queued);
	constexpr std::uint32_t MaxChunks = static_cast<std::uint32_t>(
		(MaxUtilityCaptureBytes + MaxUtilityCaptureChunkBytes - 1) / MaxUtilityCaptureChunkBytes);
	constexpr std::uint32_t PumpBound = 4 * (MaxChunks + 16);
	for (std::uint32_t Index = 0; Index < PumpBound; ++Index)
	{
		const auto Queued = Fixture.Client.TryWake(Producer).Status;
		REQUIRE(Queued == EUtilityClientStatus::Queued || Queued == EUtilityClientStatus::Full);
		FUtilityClientProgress Progress;
		FRuntimeAdvanceResult Advance;
		REQUIRE(Fixture.Client.Pump({64, 1}, Progress).Status == EUtilityClientStatus::Ready && Progress.Submitted <= 1
			&& Fixture.Runtime.StepTicks(Fixture.Owner, 1, Advance) == ERuntimeStatus::Ready
			&& Advance.FirstFailure == ERuntimeStatus::Ready);
	}
	REQUIRE(Fixture.Client.ReadCaptureState(Producer, CaptureState).Status == EUtilityClientStatus::Ready && CaptureState.bComplete);
	FUtilityClientMirror After;
	REQUIRE(Fixture.Client.ReadMirror(Observer, After).Status == EUtilityClientStatus::Ready
		&& After.Tick > Before.Tick + PumpBound / 2 && After.Observation.EvaluationCount > Before.Observation.EvaluationCount);
	REQUIRE(Fixture.Client.ReadMirror(Retiring, After).Status == EUtilityClientStatus::StaleToken);
	return true;
}

bool Hot()
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	FUtilityClientToken Token;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::size_t Heap = 1;
	bool Good = true;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		Good = Fixture.Register(Token);
		const FUtilityFactSample Fact{11, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
		std::uint64_t CaptureGeneration = 0;
		Good = Good && Fixture.Client.TrySetFacts(Token, std::span{&Fact, 1}, true).Status == EUtilityClientStatus::Queued
			&& Fixture.Client.TryArmCapture(Token, CaptureGeneration).Status == EUtilityClientStatus::Queued;
		for (unsigned Index = 0; Index < 20 && Good; ++Index) { Good = Fixture.Step(); }
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::Utility::Tests;
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	const bool Passed = Case == "preparation" ? Preparation() : Case == "retirement" ? Retirement()
		: Case == "capacity" ? Capacity() : Case == "capture" ? Capture() : Case == "lifecycle" ? Lifecycle()
		: Case == "failures" ? Failures() : Case == "demux" ? Demux() : Case == "profiles" ? Profiles()
		: Case == "chunks" ? Chunks() : Case == "close" ? CloseControl() : Case == "fairness" ? Fairness() : Case == "hot" ? Hot() : false;
	return Passed ? 0 : 1;
}
