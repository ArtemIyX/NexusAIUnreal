#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "AIRuntime/RuntimeWorker.h"
#include "RuntimeInstanceState.h"
#include <chrono>
#include "../Utility/UtilityProfileFixture.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
struct FRuntimeAgentTestAccess
{
	static void Arm(FRuntimeInstance& Instance) noexcept { Instance.State->TestCutoffGate.store(1, std::memory_order_release); }
	static bool Reached(const FRuntimeInstance& Instance) noexcept { return Instance.State->TestCutoffGate.load(std::memory_order_acquire) == 2; }
	static void Release(FRuntimeInstance& Instance) noexcept { Instance.State->TestCutoffGate.store(3, std::memory_order_release); }
	static std::uint64_t CaptureOrdinal(const FRuntimeInstance& Instance) noexcept { return Instance.State->Utility->Captures->NextOrdinal; }
	static void ExhaustCapture(FRuntimeInstance& Instance) noexcept { Instance.State->Utility->Captures->NextOrdinal = UINT64_MAX; }
	static const Utility::FUtilityRuntimeProfile* Preferred(const FRuntimeInstance& Instance, FAgentHandle Handle) noexcept
	{
		return Instance.State->Utility->Slots[Handle.Slot].Preferred.get();
	}
};
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
constexpr std::array<Utility::FUtilityFactSample, 2> Body{{{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::OwnBody, 0.25},
	{14, Utility::EUtilityFactType::Bool, Utility::EUtilityFactSource::OwnBody, 0}}};
FRuntimeConfig Config(bool bReplay = false)
{
	FRuntimeConfig Config;
	Config.MaxAgents = 4; Config.MaxStages = 2; Config.StageBudget = 0;
	Config.MaxReservedBytes = 128ULL * 1024 * 1024;
	Config.Utility.bEnabled = true; Config.Utility.Catalog.MaxRevisions = 4;
	Config.Utility.Catalog.MaxRetainedProfileBytes = 8ULL * 1024 * 1024;
	Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = 4;
	Config.Admission.IntakePerStream = 4; Config.Admission.StageAdmissionsPerStream = 4;
	Config.Admission.MaxRequestBytes = 4096; Config.Admission.MaxReplyBytes = UtilityProtocolReplyBytes;
	Config.Admission.MaxSnapshotBytes = UtilityProtocolMaxProfileBytes;
	Config.Admission.TraceRecordsPerStream = 8;
	Config.Admission.MaxReplayRecords = bReplay ? 8 : 0;
	return Config;
}
Utility::FUtilityRuntimeProfileLease Profile(std::uint32_t Id = 10)
{
	Utility::Tests::FUtilityProfileFixture Fixture; Fixture.Settings.Id = Id;
	Utility::FUtilityRuntimeProfileLease Result;
	if (Utility::FUtilityRuntimeProfile::Cook(Fixture.Definition(), Result)) { return {}; }
	return Result;
}
struct FSource
{
	FRequestChannel Channel; FRequestProducer Producer; FReplyConsumer Replies; FRequestReader Reader; FReplyWriter Writer;
	FSnapshotStore Snapshots;
	std::uint64_t SnapshotOrdinal = 0;
	bool Prepare(const FRuntimeConfig& Config, std::uint64_t Id = 41, std::uint64_t Connection = 3, std::size_t ReplyBytes = UtilityProtocolReplyBytes)
	{
		FRequestLimits Limits; Limits.MaxOutstanding = 4; Limits.RequestQueueSlots = 4; Limits.CancelQueueSlots = 4;
		Limits.MaxRequestBytes = 4096; Limits.MaxReplyBytes = ReplyBytes; Limits.MaxSnapshotBytes = Config.Admission.MaxSnapshotBytes;
		Limits.TraceRecords = Config.Admission.TraceRecordsPerStream; Limits.InputSnapshotClones = 0;
		return Channel.Prepare(Limits, {9, Connection, 0}, {9, Id, 2}, {9, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Snapshots.Prepare({4, Config.Admission.MaxSnapshotBytes, 16, 2 * 1024 * 1024}) == ETransportStatus::Success;
	}
	bool Attach(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
	{
		return Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(std::uint64_t Sequence, const FUtilityCommandView& Command)
	{
		std::array<std::byte, 4096> Payload;
		std::array<std::byte, UtilityProtocolMaxProfileBytes> Snapshot;
		FUtilityCommandSizes Sizes;
		if (EncodeUtilityCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Lease;
		if (Sizes.SnapshotBytes != 0)
		{
			const auto Schema = Command.Kind == EUtilityCommand::ReplaceTargets ? EUtilityWireSchema::Targets : EUtilityWireSchema::Profile;
			if (Snapshots.TryPublish(static_cast<std::uint32_t>(Schema), ++SnapshotOrdinal, std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success
				|| Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success) { return false; }
		}
		FRequestTicket Ticket;
		return Producer.TryRequest({Sequence, 0, UtilityStageId, static_cast<std::uint32_t>(EUtilityWireSchema::Command),
			std::span{Payload}.first(Sizes.PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) == ETransportStatus::Success;
	}
	bool Reply(FUtilityCommandReply& Out)
	{
		FRequestReply Reply;
		return Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed
			&& DecodeUtilityReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
};
FUtilityCommandView Registration(const Utility::FUtilityRuntimeProfileLease& Profile)
{
	FUtilityCommandView Command; Command.Kind = EUtilityCommand::Register; Command.LogicalId = 10;
	Command.Revision = {Profile->GetCooked().GetSettings().Id, Profile->GetCooked().GetRevision()};
	Command.ProfileBytes = Profile->GetCooked().GetBytes();
	return Command;
}
bool Step(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
{
	FRuntimeAdvanceResult Out;
	return Runtime.StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready && Out.AdmissionFailures == 0;
}
struct FStored
{
	FAdmissionTraceRecord Record;
	RuntimeSupport::FBuffer<std::byte> Request, Input, Reply, ReplySnapshot;
	bool Prepare()
	{
		return Request.TryResize(4096) && Input.TryResize(UtilityProtocolMaxProfileBytes) && Reply.TryResize(4096) && ReplySnapshot.TryResize(1);
	}
	FAdmissionTraceBuffers Buffers() { return {{Request.data(), Request.size()}, {Input.data(), Input.size()}, {Reply.data(), Reply.size()}, {ReplySnapshot.data(), ReplySnapshot.size()}}; }
	FAdmissionReplayRecord View() const
	{
		return {Record, {Request.data(), Record.RequestBytes}, {Input.data(), Record.InputSnapshotBytes},
			{Reply.data(), Record.ReplyBytes}, {ReplySnapshot.data(), Record.ReplySnapshotBytes}};
	}
};
bool ReplayVisibility()
{
	const auto Settings = Config(true);
	const auto A = Profile(); const auto B = Profile(11);
	REQUIRE(A && B);
	FRuntimeInstance Live; FRuntimeOwner Owner;
	REQUIRE(Live.Prepare(Settings) == ERuntimeStatus::Ready && Live.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Bootstrap;
	REQUIRE(Live.RegisterAgent(Owner, {{77, 1, 1}, 1}, Bootstrap) == ERuntimeStatus::Ready && Live.RemoveAgent(Owner, Bootstrap.Handle) == ERuntimeStatus::Ready);
	REQUIRE(Live.RegisterAgent(Owner, {{77, 1, 1}, 1}, Bootstrap) == ERuntimeStatus::Ready && Live.RemoveAgent(Owner, Bootstrap.Handle) == ERuntimeStatus::Ready);
	REQUIRE(Live.BeginUtilityRecording(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Live.RegisterAgent(Owner, {{77, 1, 1}, 1}, Bootstrap) == ERuntimeStatus::InvalidTransition
		&& Live.SetUtilityBudget(Owner, 0).Status == ERuntimeStatus::InvalidTransition);
	FUtilityRevisionPublisher Publisher;
	REQUIRE(Live.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	FSource Source;
	REQUIRE(Source.Prepare(Settings) && Source.Attach(Live, Owner));
	FUtilityCommandReply Reply;
	const auto Register = Registration(A);
	REQUIRE(Source.Send(1, Register) && Step(Live, Owner) && Source.Reply(Reply) && Reply.Status == ERuntimeStatus::UtilityFailure);
	FUtilityRevisionKey Key;
	REQUIRE(Publisher.TryPublish(A, Key) == EUtilityPublicationStatus::Ready);
	REQUIRE(Source.Send(2, Register) && Step(Live, Owner) && Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready && Reply.Decision.Key.Incarnation == 3);
	FUtilityCommandView Facts; Facts.Kind = EUtilityCommand::SetFacts; Facts.LogicalId = 10; Facts.Incarnation = 3; Facts.Facts = Body;
	FUtilityCommandView Read = Facts; Read.Kind = EUtilityCommand::ReadObservation;
	REQUIRE(Source.Send(3, Facts) && Source.Send(4, Read) && Step(Live, Owner));
	REQUIRE(Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready && Source.Reply(Reply)
		&& Reply.Kind == EUtilityCommand::ReadObservation && Reply.Decision.Observation.Choice.Identity.Option == 75
		&& Reply.Decision.Observation.LastEvaluation == 3);
	REQUIRE(Publisher.TryPublish(B, Key) == EUtilityPublicationStatus::Ready);
	REQUIRE(Live.Stop() == ERuntimeStatus::Ready);
	FUtilityReplaySetup Setup;
	REQUIRE(Live.ReadUtilityReplaySetup(Owner, Setup) == ERuntimeStatus::Ready && Setup.ManifestCount == 2 && Setup.NextAgentOrdinal == 3);
	std::array<FUtilityCatalogVisibility, 4> Visibility;
	std::size_t VisibilityCount = 0;
	REQUIRE(Live.CopyUtilityCatalogVisibility(Owner, Visibility, VisibilityCount) == ERuntimeStatus::Ready
		&& VisibilityCount == 1 && Visibility[0] == (FUtilityCatalogVisibility{2, 1}));
	std::array<RuntimeSupport::FBuffer<std::byte>, 2> ManifestBytes;
	std::array<FUtilityReplayRevisionView, 2> Manifest;
	for (std::size_t Index = 0; Index < Manifest.size(); ++Index)
	{
		REQUIRE(ManifestBytes[Index].TryResize(UtilityProtocolMaxProfileBytes));
		std::size_t Written = 0;
		REQUIRE(Live.CopyUtilityCatalogRevision(Owner, static_cast<std::uint32_t>(Index), {ManifestBytes[Index].data(), ManifestBytes[Index].size()},
			Manifest[Index].Key, Written) == ERuntimeStatus::Ready);
		Manifest[Index].CanonicalBytes = {ManifestBytes[Index].data(), Written};
	}
	std::array<FStored, 4> Stored;
	std::array<FAdmissionReplayRecord, 4> Records;
	for (std::size_t Index = 0; Index < Stored.size(); ++Index)
	{
		REQUIRE(Stored[Index].Prepare());
		REQUIRE(Live.TryExtractAdmissionTrace(Owner, 41, Stored[Index].Buffers(), Stored[Index].Record) == ERuntimeStatus::Ready);
		Records[Index] = Stored[Index].View();
	}
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t ControlCount = 0;
	while (Live.TryExtractAdmissionControl(Owner, Controls[ControlCount]) == ERuntimeStatus::Ready) { ++ControlCount; }
	REQUIRE(ControlCount == 1);
	FRuntimeInstance Replay; FRuntimeOwner ReplayOwner;
	REQUIRE(Replay.Prepare(Settings) == ERuntimeStatus::Ready && Replay.Start(ReplayOwner) == ERuntimeStatus::Ready);
	REQUIRE(Replay.PrepareAdmissionReplay(ReplayOwner, Records, std::span{Controls}.first(ControlCount)) == ERuntimeStatus::InvalidReplay);
	FRuntimeObservation BeforeInvalid, AfterInvalid;
	REQUIRE(Replay.TryObserve(BeforeInvalid) == ERuntimeStatus::Ready);
	auto InvalidVisibility = Visibility;
	InvalidVisibility[0].PublishedPrefix = 3;
	const auto BeforeValidation = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Replay.PrepareUtilityReplay(ReplayOwner, Setup, Manifest, std::span{InvalidVisibility}.first(VisibilityCount), Records,
		std::span{Controls}.first(ControlCount)) == ERuntimeStatus::InvalidReplay);
	auto InvalidSetup = Setup; InvalidSetup.NextAgentOrdinal = 0;
	REQUIRE(Replay.PrepareUtilityReplay(ReplayOwner, InvalidSetup, Manifest, std::span{Visibility}.first(VisibilityCount), Records,
		std::span{Controls}.first(ControlCount)) == ERuntimeStatus::InvalidReplay);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeValidation);
	auto DuplicateManifest = Manifest; DuplicateManifest[1] = Manifest[0];
	REQUIRE(Replay.PrepareUtilityReplay(ReplayOwner, Setup, DuplicateManifest, std::span{Visibility}.first(VisibilityCount), Records,
		std::span{Controls}.first(ControlCount)) == ERuntimeStatus::InvalidReplay);
	REQUIRE(Replay.TryObserve(AfterInvalid) == ERuntimeStatus::Ready && BeforeInvalid == AfterInvalid);
	const auto AllocationStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Replay.PrepareUtilityReplay(ReplayOwner, Setup, Manifest, std::span{Visibility}.first(VisibilityCount), Records,
		std::span{Controls}.first(ControlCount)) == ERuntimeStatus::Ready);
	const auto Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - AllocationStart;
	for (std::size_t Index = 0; Index < Allocations; ++Index)
	{
		FRuntimeInstance Failing; FRuntimeOwner FailingOwner;
		REQUIRE(Failing.Prepare(Settings) == ERuntimeStatus::Ready && Failing.Start(FailingOwner) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After;
		REQUIRE(Failing.TryObserve(Before) == ERuntimeStatus::Ready);
		{
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Failing.PrepareUtilityReplay(FailingOwner, Setup, Manifest, std::span{Visibility}.first(VisibilityCount), Records,
				std::span{Controls}.first(ControlCount)) == ERuntimeStatus::AllocationFailure);
		}
		REQUIRE(Failing.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	for (std::uint64_t Tick = 1; Tick <= 3; ++Tick) { REQUIRE(Step(Replay, ReplayOwner)); }
	FRuntimeObservation Observation;
	REQUIRE(Replay.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped
		&& Observation.Admission.ReplayMismatches == 0);
	const auto Native = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	REQUIRE(Native && Native->Prepare(Settings) == ERuntimeStatus::Ready);
	FRuntimeOwner NativeOwner;
	REQUIRE(Native->Start(NativeOwner) == ERuntimeStatus::Ready
		&& Native->PrepareUtilityReplay(NativeOwner, Setup, Manifest, std::span{Visibility}.first(VisibilityCount), Records,
			std::span{Controls}.first(ControlCount)) == ERuntimeStatus::Ready
		&& Native->Pause(NativeOwner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Native, NativeOwner) == ERuntimeWorkerStatus::Ready && Worker.RequestResume() == ERuntimeWorkerStatus::Ready);
	REQUIRE(Worker.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation NativeObservation;
	REQUIRE(Worker.TryObserve(NativeObservation) == ERuntimeWorkerStatus::Ready && NativeObservation.bJoined
		&& NativeObservation.Runtime.Clock.Tick == 3 && NativeObservation.Runtime.Admission.ReplayMismatches == 0
		&& NativeObservation.Runtime.Utility == Observation.Utility);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}
bool SmallReplyAndClose()
{
	auto Settings = Config();
	Settings.Admission.TraceRecordsPerStream = 0;
	const auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Small, Healthy;
	REQUIRE(Small.Prepare(Settings, 40, 3, 8) && Healthy.Prepare(Settings, 41, 3) && Small.Attach(Runtime, Owner) && Healthy.Attach(Runtime, Owner));
	REQUIRE(Small.Send(1, Registration(Lease)) && Healthy.Send(1, Registration(Lease)) && Step(Runtime, Owner));
	FRequestReply Failed;
	REQUIRE(Small.Replies.TryReceive(Failed) == ETransportStatus::Success && Failed.Completion.Outcome == ERequestOutcome::HandlerFailed && Failed.PayloadBytes == 0);
	FUtilityCommandReply Reply;
	REQUIRE(Healthy.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready && Reply.Decision.Key.Incarnation == 1);
	const auto OldKey = Reply.Decision.Key;
	FAgentHandle Handle;
	REQUIRE(Runtime.ResolveAgent(Owner, OldKey, Handle) == ERuntimeStatus::Ready);
	Healthy.Producer.RequestClose();
	REQUIRE(Step(Runtime, Owner));
	FAgentLogicalKey Out;
	REQUIRE(Runtime.ReadAgent(Owner, Handle, Out) == ERuntimeStatus::StaleAgent);
	FSource Reconnected;
	REQUIRE(Reconnected.Prepare(Settings, 41, 4) && Reconnected.Attach(Runtime, Owner));
	REQUIRE(Reconnected.Send(1, Registration(Lease)) && Step(Runtime, Owner) && Reconnected.Reply(Reply)
		&& Reply.Decision.Key.Incarnation == 2 && Reply.Decision.Key.Source.Connection == 4);
	REQUIRE(Runtime.ResolveAgent(Owner, OldKey, Handle) == ERuntimeStatus::StaleAgent);
	FUtilityCommandReply OldReply;
	OldReply.Decision.Key = OldKey;
	REQUIRE(!IsUtilityReplyFor(OldReply, Reply.Decision.Key));
	return true;
}
bool LargeInputs()
{
	const auto Settings = Config();
	Utility::Tests::FUtilityProfileFixture Fixture;
	std::array<Utility::FUtilityProfileOption, 64> Options;
	for (std::size_t Index = 0; Index < Options.size(); ++Index)
	{
		Options[Index] = Fixture.Options[0]; Options[Index].Id = static_cast<std::uint32_t>(1000 + Index);
		Options[Index].HfsmStateId = static_cast<std::uint32_t>(10000 + Index); Options[Index].ConsiderationCount = 5;
		for (auto& Consideration : Options[Index].Considerations)
		{
			Consideration = Fixture.Options[0].Considerations[0];
		}
	}
	Options.back() = Fixture.Options[1]; Options.back().Id = 1063;
	Fixture.Settings.FallbackOptionId = 1063;
	Utility::FUtilityRuntimeProfileLease Large;
	REQUIRE(!Utility::FUtilityRuntimeProfile::Cook({Fixture.Settings, Fixture.Facts, Fixture.Buckets, Options}, Large));
	REQUIRE(Large->GetCooked().GetBytes().size() > 64 * 1024);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Large, Key) == EUtilityPublicationStatus::Ready);
	FSource Source;
	REQUIRE(Source.Prepare(Settings) && Source.Attach(Runtime, Owner) && Source.Send(1, Registration(Large)) && Step(Runtime, Owner));
	FUtilityCommandReply Reply;
	REQUIRE(Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready);
	FUtilityCommandView Facts; Facts.Kind = EUtilityCommand::SetFacts; Facts.LogicalId = 10; Facts.Incarnation = Reply.Decision.Key.Incarnation; Facts.Facts = Body;
	REQUIRE(Source.Send(2, Facts) && Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Decision.Observation.Choice.Identity.Option >= 1000);

	Fixture = Utility::Tests::FUtilityProfileFixture{};
	Fixture.Settings.Id = 12;
	std::array<Utility::FUtilityProfileFact, 21> Definitions;
	for (std::size_t Index = 0; Index < 20; ++Index)
	{
		Definitions[Index] = {.Id = static_cast<std::uint32_t>(100 + Index), .Source = Utility::EUtilityFactSource::SanitizedTarget,
			.bHasDefault = true, .DefaultValue = 0.25};
	}
	Definitions.back() = Fixture.Facts[1];
	Fixture.Options[0].Target = Utility::EUtilityTargetBinding::SanitizedTarget;
	Fixture.Options[0].Gate = Utility::EUtilityGateMode::Always; Fixture.Options[0].ClauseCount = 0;
	Fixture.Options[0].Considerations[0].FactId = 100;
	Utility::FUtilityRuntimeProfileLease Targeted;
	REQUIRE(!Utility::FUtilityRuntimeProfile::Cook({Fixture.Settings, Definitions, Fixture.Buckets, Fixture.Options}, Targeted));
	REQUIRE(Publisher.TryPublish(Targeted, Key) == EUtilityPublicationStatus::Ready);
	auto RegisterTarget = Registration(Targeted); RegisterTarget.LogicalId = 20;
	REQUIRE(Source.Send(3, RegisterTarget) && Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready);
	const auto Incarnation = Reply.Decision.Key.Incarnation;
	Facts.LogicalId = 20; Facts.Incarnation = Incarnation; Facts.Facts = std::span{Body}.subspan(1);
	std::array<Utility::FUtilityFactSample, 20> TargetFacts;
	for (std::size_t Index = 0; Index < TargetFacts.size(); ++Index)
	{
		TargetFacts[Index] = {static_cast<std::uint32_t>(100 + Index), Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::SanitizedTarget, 0.25};
	}
	std::array<Utility::FUtilityTargetSample, 16> Targets;
	for (std::size_t Index = 0; Index < Targets.size(); ++Index)
	{
		Targets[Index] = {{static_cast<std::uint32_t>(Index + 1), 1}, 100, 0.5F, TargetFacts};
	}
	FUtilityCommandView Replace; Replace.Kind = EUtilityCommand::ReplaceTargets; Replace.LogicalId = 20; Replace.Incarnation = Incarnation;
	Replace.TargetSequence = 1; Replace.Targets = Targets;
	FUtilityCommandView Read = Replace; Read.Kind = EUtilityCommand::ReadObservation;
	REQUIRE(Source.Send(4, Facts) && Source.Send(5, Replace) && Source.Send(6, Read) && Step(Runtime, Owner));
	REQUIRE(Source.Reply(Reply) && Source.Reply(Reply) && Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready
		&& Reply.Kind == EUtilityCommand::ReadObservation && Reply.Decision.Observation.Choice.Identity.Target.Subject == 1
		&& Reply.Decision.Observation.Choice.Identity.Option == 75);
	return true;
}
bool HotOwner()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0;
	const auto Lease = Profile(); REQUIRE(Lease && AITransport::Tests::AllocationProbe::Calibrate());
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source;
	REQUIRE(Source.Prepare(Settings) && Source.Attach(Runtime, Owner) && Source.Send(1, Registration(Lease)));
	bool bGood = false; bool bCalibrated = false;
	std::size_t Heap = 999; std::size_t FallibleAttempts = 999;
	std::thread OwnerThread([&]() noexcept
	{
		const auto CalibrationStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		RuntimeSupport::FBuffer<std::byte> Calibration;
		bCalibrated = Calibration.TryResize(1)
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == CalibrationStart + 1
			&& AITransport::Tests::AllocationProbe::Calibrate();
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		{
			RuntimeSupport::FAllocationFailureScope Failure(0);
			AITransport::Tests::AllocationProbe::Begin();
			bGood = Step(Runtime, Owner);
			Heap = AITransport::Tests::AllocationProbe::End();
		}
		FallibleAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	OwnerThread.join();
	REQUIRE(bGood && bCalibrated && Heap == 0 && FallibleAttempts == 0);
	FUtilityCommandReply Reply;
	REQUIRE(Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready);
	FUtilityCommandView Facts; Facts.Kind = EUtilityCommand::SetFacts; Facts.LogicalId = 10;
	Facts.Incarnation = Reply.Decision.Key.Incarnation; Facts.Facts = Body;
	REQUIRE(Source.Send(2, Facts));
	std::thread FactsThread([&]() noexcept
	{
		const auto CalibrationStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		RuntimeSupport::FBuffer<std::byte> Calibration;
		bCalibrated = Calibration.TryResize(1)
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == CalibrationStart + 1
			&& AITransport::Tests::AllocationProbe::Calibrate();
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		{
			RuntimeSupport::FAllocationFailureScope Failure(0);
			AITransport::Tests::AllocationProbe::Begin();
			bGood = Step(Runtime, Owner);
			Heap = AITransport::Tests::AllocationProbe::End();
		}
		FallibleAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	FactsThread.join();
	REQUIRE(bGood && bCalibrated && Heap == 0 && FallibleAttempts == 0
		&& Source.Reply(Reply) && Reply.Decision.Observation.Choice.Identity.Option == 75);
	return true;
}
bool CausalCutoff()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0;
	const auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	FSource Source;
	REQUIRE(Source.Prepare(Settings) && Source.Attach(Runtime, Owner));
	FRuntimeAgentTestAccess::Arm(Runtime);
	bool bStepped = false;
	std::thread OwnerThread([&]() noexcept { bStepped = Step(Runtime, Owner); });
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (!FRuntimeAgentTestAccess::Reached(Runtime) && std::chrono::steady_clock::now() < Deadline) { std::this_thread::yield(); }
	const bool bReached = FRuntimeAgentTestAccess::Reached(Runtime);
	const bool bPublished = Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready;
	const bool bSent = Source.Send(1, Registration(Lease));
	FRuntimeAgentTestAccess::Release(Runtime);
	OwnerThread.join();
	REQUIRE(bReached && bPublished && bSent && bStepped);
	FUtilityCommandReply Reply;
	REQUIRE(Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready && Reply.Tick == 1
		&& Reply.Decision.Observation.LastEvaluation == 1 && Reply.Decision.Observation.Choice.Identity.Option == 99);
	return true;
}
class FRecordingBarrierStage final : public IRuntimeStage
{
public:
	explicit FRecordingBarrierStage(bool bInBlock) noexcept : bBlock(bInBlock) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	std::atomic_bool Reached{false};
	std::atomic_bool Released{false};
private:
	void ResetForInstance() noexcept override { Reached.store(false); Released.store(false); }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (bBlock && Context.Tick() == 2)
		{
			Reached.store(true, std::memory_order_release);
			while (!Released.load(std::memory_order_acquire)) { std::this_thread::yield(); }
		}
		const auto Tick = Context.Tick();
		std::array<std::byte, 8> Bytes;
		for (std::size_t Index = 0; Index < Bytes.size(); ++Index) { Bytes[Index] = static_cast<std::byte>((Tick >> (Index * 8)) & 255); }
		return Context.Publish(Bytes);
	}
	bool bBlock;
};
bool NativeRecording()
{
	auto Settings = Config(true); Settings.StageBudget = 1;
	const auto Lease = Profile(); REQUIRE(Lease);
	const auto Live = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	const auto Barrier = RuntimeSupport::TryMakeShared<FRecordingBarrierStage>(true);
	const FStageRegistration Stage{{20}, Barrier};
	const FStageEdge Edge{UtilityStageId, 20};
	FRuntimeOwner Owner;
	REQUIRE(Live && Barrier && Live->Prepare(Settings, std::span{&Stage, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready
		&& Live->Start(Owner) == ERuntimeStatus::Ready && Live->BeginUtilityRecording(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Live->AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source;
	REQUIRE(Source.Prepare(Settings) && Source.Attach(*Live, Owner) && Source.Send(1, Registration(Lease))
		&& Live->Pause(Owner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Live, Owner) == ERuntimeWorkerStatus::Ready);
	FUtilityReplaySetup Setup; Setup.NextAgentOrdinal = 999;
	REQUIRE(Worker.ReadUtilityReplaySetup(Setup) == ERuntimeStatus::InvalidTransition && Setup.NextAgentOrdinal == 999);
	const auto Resumed = Worker.RequestResume();
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (!Barrier->Reached.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < Deadline) { std::this_thread::yield(); }
	const bool bReached = Barrier->Reached.load(std::memory_order_acquire);
	const auto Stopped = Worker.RequestStop();
	Barrier->Released.store(true, std::memory_order_release);
	const auto Joined = Worker.Join();
	REQUIRE(Resumed == ERuntimeWorkerStatus::Ready && bReached && Stopped == ERuntimeWorkerStatus::Ready && Joined == ERuntimeWorkerStatus::Ready);
	REQUIRE(Worker.ReadUtilityReplaySetup(Setup) == ERuntimeStatus::Ready && Setup.ManifestCount == 1);
	std::array<FUtilityCatalogVisibility, 4> Visibility; std::size_t VisibilityCount = 0;
	REQUIRE(Worker.CopyUtilityCatalogVisibility(Visibility, VisibilityCount) == ERuntimeStatus::Ready && VisibilityCount == 1);
	RuntimeSupport::FBuffer<std::byte> ManifestBytes;
	REQUIRE(ManifestBytes.TryResize(UtilityProtocolMaxProfileBytes));
	FUtilityReplayRevisionView Manifest;
	std::size_t Written = 0;
	REQUIRE(Worker.CopyUtilityCatalogRevision(0, {ManifestBytes.data(), ManifestBytes.size()}, Manifest.Key, Written) == ERuntimeStatus::Ready);
	Manifest.CanonicalBytes = {ManifestBytes.data(), Written};
	FStored Stored; REQUIRE(Stored.Prepare());
	REQUIRE(Worker.TryExtractAdmissionTrace(41, Stored.Buffers(), Stored.Record) == ERuntimeStatus::Ready);
	const auto Record = Stored.View();
	FAdmissionControlRecord StopControl;
	REQUIRE(Worker.TryExtractAdmissionControl(StopControl) == ERuntimeStatus::Ready && StopControl.Kind == EAdmissionControlKind::Stop && StopControl.Tick >= 2);
	FRuntimeWorkerObservation LiveObservation;
	REQUIRE(Worker.TryObserve(LiveObservation) == ERuntimeWorkerStatus::Ready);
	FUtilityCommandReply Reply;
	REQUIRE(Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready && Reply.Decision.Observation.LastEvaluation == 1);
	FRuntimeInstance Replay; FRuntimeOwner ReplayOwner;
	const auto ReplayStage = RuntimeSupport::TryMakeShared<FRecordingBarrierStage>(false);
	const FStageRegistration Registration{{20}, ReplayStage};
	REQUIRE(Replay.Prepare(Settings, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready
		&& Replay.Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay.PrepareUtilityReplay(ReplayOwner, Setup, std::span{&Manifest, 1}, std::span{Visibility}.first(VisibilityCount),
			std::span{&Record, 1}, std::span{&StopControl, 1}) == ERuntimeStatus::Ready);
	for (std::uint64_t Tick = 0; Tick < StopControl.Tick; ++Tick) { REQUIRE(Step(Replay, ReplayOwner)); }
	FRuntimeObservation ReplayObservation;
	REQUIRE(Replay.TryObserve(ReplayObservation) == ERuntimeStatus::Ready && ReplayObservation.Lifecycle == ERuntimeLifecycle::Stopped
		&& ReplayObservation.Admission.ReplayMismatches == 0 && ReplayObservation.Utility == LiveObservation.Runtime.Utility);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}
bool PopCapture(FSource& Source, FUtilityCommandReply& Out, std::span<std::byte> Chunk)
{
	FRequestReply Wire;
	FUtilityCommandReply Candidate;
	if (Source.Replies.TryReceive(Wire) != ETransportStatus::Success || Wire.Completion.Outcome != ERequestOutcome::Completed
		|| DecodeUtilityReply(Wire.GetPayload(), Candidate) != ERuntimeStatus::Ready || Candidate.Capture.Chunk.size() > Chunk.size()) { return false; }
	const auto Count = Candidate.Capture.Chunk.size();
	std::copy(Candidate.Capture.Chunk.begin(), Candidate.Capture.Chunk.end(), Chunk.begin());
	Candidate.Capture.Chunk = Chunk.first(Count);
	Out = Candidate;
	return true;
}
FUtilityCommandView CaptureCommand(EUtilityCommand Kind, std::uint64_t Generation = 0, std::uint32_t Offset = 0, std::uint16_t Length = 128)
{
	FUtilityCommandView Command;
	Command.Kind = Kind; Command.LogicalId = 10; Command.Incarnation = 1; Command.CaptureGeneration = Generation;
	Command.CaptureOffset = Offset; Command.CaptureLength = Length;
	return Command;
}
bool CaptureCadence()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	RuntimeSupport::FBuffer<std::byte> Assembled;
	REQUIRE(Assembled.TryResize(MaxUtilityCaptureBytes));
	std::size_t Total = 0;
	auto Lease = Profile(); REQUIRE(Lease);
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
		REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
		FSource Source;
		REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
		auto Facts = CaptureCommand(EUtilityCommand::SetFacts); Facts.Facts = Body;
		REQUIRE(Source.Send(1, Registration(Lease)) && Source.Send(2, Facts) && Step(Runtime, Owner));
		FUtilityCommandReply Reply;
		REQUIRE(Source.Reply(Reply) && Source.Reply(Reply) && Reply.Decision.Observation.LastEvaluation == 1);
		REQUIRE(Source.Send(3, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Runtime, Owner) && Source.Reply(Reply)
			&& Reply.Status == ERuntimeStatus::Ready && Reply.Capture.Generation == 1 && Reply.Capture.State == EUtilityCaptureState::Pending);
		FAgentHandle Handle;
		REQUIRE(Runtime.ResolveAgent(Owner, Reply.Decision.Key, Handle) == ERuntimeStatus::Ready);
		FUtilityServiceAgentObservation Observation;
		REQUIRE(Runtime.ReadUtilityObservation(Owner, Handle, Observation) == ERuntimeStatus::Ready && Observation.Agent.EvaluationCount == 1);
		std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
		REQUIRE(Source.Send(4, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1)) && Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk)
			&& Reply.Capture.State == EUtilityCaptureState::Pending && Reply.Capture.Chunk.empty());
		REQUIRE(Source.Send(5, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1)) && Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk)
			&& Reply.Capture.State == EUtilityCaptureState::Ready && Reply.Decision.Observation.LastEvaluation == 4);
		Total = Reply.Capture.TotalBytes;
		REQUIRE(Total > 128 && Total <= MaxUtilityCaptureBytes);
		std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Assembled.data());
		std::size_t Offset = Reply.Capture.Chunk.size(); std::uint64_t Sequence = 6;
		auto Changed = Body; Changed[0].Value = 0.75; Facts.Facts = Changed;
		REQUIRE(Source.Send(Sequence++, Facts) && Step(Runtime, Owner) && Source.Reply(Reply));
		while (Offset < Total)
		{
			REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, static_cast<std::uint32_t>(Offset)))
				&& Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk) && Reply.Status == ERuntimeStatus::Ready
				&& Reply.Capture.Offset == Offset && Reply.Capture.TotalBytes == Total
				&& Reply.Decision.Observation.LastEvaluation == 4 && Reply.Decision.Observation.Choice.Identity.Option == 75);
			std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Assembled.data() + Offset);
			Offset += Reply.Capture.Chunk.size();
		}
		REQUIRE(Runtime.ReadUtilityObservation(Owner, Handle, Observation) == ERuntimeStatus::Ready
			&& Observation.Agent.LastEvaluation > 4 && Observation.Agent.Choice.Identity.Option == 99);
		REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, 0)) && Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk)
			&& std::equal(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Assembled.data()));
	}
	Lease.reset();
	FUtilityCaptureArtifact Artifact;
	REQUIRE(!FUtilityCaptureCodec::LoadScalar({Assembled.data(), Total}, Artifact)
		&& Artifact.DecisionInputs.Tick == 4 && Artifact.PostDecision.Observation.Choice.Identity.Option == 75
		&& Artifact.DecisionInputs.Profile && Artifact.Token.Generation == 1);
	auto Corrupt = Assembled[0]; Assembled[0] = std::byte{0};
	REQUIRE(FUtilityCaptureCodec::LoadScalar({Assembled.data(), Total}, Artifact).Status == Utility::EUtilityProfileStatus::InvalidHeader
		&& Artifact.DecisionInputs.Tick == 4);
	Assembled[0] = Corrupt;
	RuntimeSupport::FBuffer<std::byte> Destination;
	REQUIRE(Destination.TryResize(Total));
	std::fill(Destination.begin(), Destination.end(), std::byte{91});
	std::size_t Written = 999;
	REQUIRE(FUtilityCaptureCodec::Write(Artifact, {Destination.data(), Destination.size() - 1}, Written).Status == Utility::EUtilityProfileStatus::CountLimit
		&& Written == 999 && std::all_of(Destination.begin(), Destination.end(), [](std::byte Value) { return Value == std::byte{91}; }));
	REQUIRE(!FUtilityCaptureCodec::Write(Artifact, {Destination.data(), Destination.size()}, Written) && Written == Total
		&& std::equal(Destination.begin(), Destination.end(), Assembled.data()));
	return true;
}
bool CaptureSameTick()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	Utility::Tests::FUtilityProfileFixture Fixture; Fixture.Options[0].CooldownTicks = 9;
	Utility::FUtilityRuntimeProfileLease Lease;
	REQUIRE(!Utility::FUtilityRuntimeProfile::Cook(Fixture.Definition(), Lease));
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
	auto Facts = CaptureCommand(EUtilityCommand::SetFacts); Facts.Facts = Body;
	REQUIRE(Source.Send(1, Registration(Lease)) && Source.Send(2, Facts) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply) && Source.Reply(Reply));
	REQUIRE(Source.Send(3, CaptureCommand(EUtilityCommand::ArmCapture)) && Source.Send(4, CaptureCommand(EUtilityCommand::Complete))
		&& Source.Send(5, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, 0, 3840)) && Step(Runtime, Owner));
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	REQUIRE(Source.Reply(Reply) && Source.Reply(Reply) && PopCapture(Source, Reply, Chunk)
		&& Reply.Capture.State == EUtilityCaptureState::Ready && Reply.Decision.Observation.LastEvaluation == 2);
	RuntimeSupport::FBuffer<std::byte> Bytes; REQUIRE(Bytes.TryResize(Reply.Capture.TotalBytes));
	std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Bytes.data());
	std::size_t Offset = Reply.Capture.Chunk.size(); std::uint64_t Sequence = 6;
	while (Offset < Bytes.size())
	{
		REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, static_cast<std::uint32_t>(Offset), 3840))
			&& Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk));
		std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Bytes.data() + Offset); Offset += Reply.Capture.Chunk.size();
	}
	FUtilityCaptureArtifact Artifact;
	REQUIRE(!FUtilityCaptureCodec::LoadScalar({Bytes.data(), Bytes.size()}, Artifact) && Artifact.DecisionInputs.Current.Option == 0
		&& Artifact.DecisionInputs.CooldownCount == 1 && Artifact.DecisionInputs.Cooldowns[0].Until == 11
		&& Artifact.PostDecision.Observation.Choice.Identity.Option == 99);
	auto Clear = CaptureCommand(EUtilityCommand::SelectRevision);
	REQUIRE(Source.Send(Sequence++, Clear) && Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Status == ERuntimeStatus::Ready);
	return true;
}
bool CaptureTokens()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	Settings.Utility.Capture.MaxCaptures = 1; Settings.Utility.Capture.MaxCapturesPerSource = 1;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
	REQUIRE(Source.Send(1, Registration(Lease)) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply));
	REQUIRE(!Runtime.SetUtilityBudget(Owner, 0) && Source.Send(2, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Runtime, Owner)
		&& Source.Reply(Reply) && Reply.Capture.Generation == 1);
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	REQUIRE(Source.Send(3, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1)) && Source.Send(4, CaptureCommand(EUtilityCommand::Wake))
		&& Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk) && Reply.Capture.State == EUtilityCaptureState::Pending && Source.Reply(Reply));
	REQUIRE(Source.Send(5, CaptureCommand(EUtilityCommand::ArmCapture)) && Source.Send(6, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1))
		&& Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Capture.Generation == 2 && PopCapture(Source, Reply, Chunk)
		&& Reply.Status == ERuntimeStatus::StaleCapture);
	REQUIRE(!Runtime.SetUtilityBudget(Owner, 64) && Source.Send(7, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 2)) && Step(Runtime, Owner)
		&& PopCapture(Source, Reply, Chunk) && Reply.Capture.State == EUtilityCaptureState::Ready);
	REQUIRE(Source.Send(8, CaptureCommand(EUtilityCommand::ReleaseCapture, 2)) && Source.Send(9, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 2))
		&& Step(Runtime, Owner) && Source.Reply(Reply) && PopCapture(Source, Reply, Chunk) && Reply.Status == ERuntimeStatus::StaleCapture);
	REQUIRE(Source.Send(10, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Capture.Generation == 3);
	REQUIRE(Source.Send(11, CaptureCommand(EUtilityCommand::Remove)) && Step(Runtime, Owner) && Source.Reply(Reply));
	REQUIRE(Source.Send(12, Registration(Lease)) && Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Decision.Key.Incarnation == 2);
	auto Arm = CaptureCommand(EUtilityCommand::ArmCapture); Arm.Incarnation = 2;
	REQUIRE(Source.Send(13, Arm) && Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Capture.Generation == 4);
	return true;
}
bool CaptureQuota()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource A, B; REQUIRE(A.Prepare(Settings, 41, 3, 4096) && B.Prepare(Settings, 42, 3, 4096) && A.Attach(Runtime, Owner) && B.Attach(Runtime, Owner));
	auto Register = Registration(Lease);
	REQUIRE(A.Send(1, Register)); Register.LogicalId = 20; REQUIRE(A.Send(2, Register)); Register.LogicalId = 30; REQUIRE(A.Send(3, Register));
	Register.LogicalId = 40; REQUIRE(B.Send(1, Register) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(A.Reply(Reply) && A.Reply(Reply) && A.Reply(Reply) && B.Reply(Reply));
	auto Arm = CaptureCommand(EUtilityCommand::ArmCapture);
	REQUIRE(A.Send(4, Arm)); Arm.LogicalId = 20; Arm.Incarnation = 2; REQUIRE(A.Send(5, Arm));
	Arm.LogicalId = 30; Arm.Incarnation = 3; REQUIRE(A.Send(6, Arm)); Arm.LogicalId = 40; Arm.Incarnation = 4;
	REQUIRE(B.Send(2, Arm) && Step(Runtime, Owner));
	REQUIRE(A.Reply(Reply) && Reply.Capture.Generation == 1 && A.Reply(Reply) && Reply.Capture.Generation == 2
		&& A.Reply(Reply) && Reply.Status == ERuntimeStatus::CapacityExceeded && B.Reply(Reply) && Reply.Capture.Generation == 3);
	REQUIRE(FRuntimeAgentTestAccess::CaptureOrdinal(Runtime) == 4);
	Arm = CaptureCommand(EUtilityCommand::ReleaseCapture, 2); Arm.LogicalId = 20; Arm.Incarnation = 2;
	REQUIRE(A.Send(7, Arm) && Step(Runtime, Owner) && A.Reply(Reply));
	Arm = CaptureCommand(EUtilityCommand::ArmCapture); Arm.LogicalId = 30; Arm.Incarnation = 3;
	REQUIRE(A.Send(8, Arm) && Step(Runtime, Owner) && A.Reply(Reply) && Reply.Capture.Generation == 4);
	REQUIRE(FRuntimeAgentTestAccess::CaptureOrdinal(Runtime) == 5);
	FRuntimeAgentTestAccess::ExhaustCapture(Runtime);
	REQUIRE(A.Send(9, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Runtime, Owner) && A.Reply(Reply)
		&& Reply.Status == ERuntimeStatus::GenerationExhausted);
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	REQUIRE(A.Send(10, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1)) && Step(Runtime, Owner) && PopCapture(A, Reply, Chunk)
		&& Reply.Status == ERuntimeStatus::Ready && Reply.Capture.State == EUtilityCaptureState::Ready && Reply.Capture.Generation == 1);
	return true;
}
bool CaptureReplyCapacity()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Small, Large;
	REQUIRE(Small.Prepare(Settings, 41, 3, 223) && Large.Prepare(Settings, 42, 3, 4096) && Small.Attach(Runtime, Owner) && Large.Attach(Runtime, Owner)
		&& Small.Send(1, Registration(Lease)) && Large.Send(1, Registration(Lease)) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Small.Reply(Reply) && Large.Reply(Reply));
	auto Arm = CaptureCommand(EUtilityCommand::ArmCapture);
	REQUIRE(Small.Send(2, Arm)); Arm.Incarnation = 2;
	REQUIRE(Large.Send(2, Arm) && Step(Runtime, Owner));
	FRequestReply Wire;
	REQUIRE(Small.Replies.TryReceive(Wire) == ETransportStatus::Success && Wire.Completion.Outcome == ERequestOutcome::HandlerFailed
		&& Wire.PayloadBytes == 0 && Large.Reply(Reply) && Reply.Capture.Generation == 1 && FRuntimeAgentTestAccess::CaptureOrdinal(Runtime) == 2);
	return true;
}
bool CaptureReplay()
{
	auto Settings = Config(true); Settings.Admission.TraceRecordsPerStream = 16; Settings.Admission.MaxReplayRecords = 16;
	Settings.Admission.MaxSnapshotBytes = 8192; Settings.Admission.MaxReplyBytes = 4096;
	auto Lease = Profile(); REQUIRE(Lease && Lease->GetCooked().GetBytes().size() < Settings.Admission.MaxSnapshotBytes);
	FRuntimeInstance Live; FRuntimeOwner Owner;
	REQUIRE(Live.Prepare(Settings) == ERuntimeStatus::Ready && Live.Start(Owner) == ERuntimeStatus::Ready && Live.BeginUtilityRecording(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Live.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Live, Owner));
	auto Facts = CaptureCommand(EUtilityCommand::SetFacts); Facts.Facts = Body;
	REQUIRE(Source.Send(1, Registration(Lease)) && Source.Send(2, Facts) && Step(Live, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply) && Source.Reply(Reply));
	REQUIRE(Source.Send(3, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Live, Owner) && Source.Reply(Reply));
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	std::uint64_t Sequence = 4; std::uint32_t Offset = 0; std::uint32_t Total = 1;
	do
	{
		REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, Offset, 3840)) && Step(Live, Owner) && PopCapture(Source, Reply, Chunk));
		if (Reply.Capture.State == EUtilityCaptureState::Ready)
		{
			Total = Reply.Capture.TotalBytes; Offset += static_cast<std::uint32_t>(Reply.Capture.Chunk.size());
		}
	}
	while (Offset < Total);
	REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::SelectRevision)) && Step(Live, Owner) && Source.Reply(Reply)
		&& Reply.Status == ERuntimeStatus::Ready);
	REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::ReleaseCapture, 1)) && Step(Live, Owner) && Source.Reply(Reply));
	REQUIRE(Live.Stop() == ERuntimeStatus::Ready && Sequence <= 17);
	FUtilityReplaySetup Setup; REQUIRE(Live.ReadUtilityReplaySetup(Owner, Setup) == ERuntimeStatus::Ready && Setup.NextCaptureOrdinal == 1);
	std::array<FUtilityCatalogVisibility, 4> Visibility; std::size_t VisibilityCount = 0;
	REQUIRE(Live.CopyUtilityCatalogVisibility(Owner, Visibility, VisibilityCount) == ERuntimeStatus::Ready);
	RuntimeSupport::FBuffer<std::byte> ManifestBytes; REQUIRE(ManifestBytes.TryResize(8192));
	FUtilityReplayRevisionView Manifest; std::size_t Written = 0;
	REQUIRE(Live.CopyUtilityCatalogRevision(Owner, 0, {ManifestBytes.data(), ManifestBytes.size()}, Manifest.Key, Written) == ERuntimeStatus::Ready);
	Manifest.CanonicalBytes = {ManifestBytes.data(), Written};
	std::array<FStored, 16> Stored; std::array<FAdmissionReplayRecord, 16> Records;
	std::size_t Count = 0;
	for (; Count + 1 < Sequence; ++Count)
	{
		REQUIRE(Stored[Count].Prepare() && Live.TryExtractAdmissionTrace(Owner, 41, Stored[Count].Buffers(), Stored[Count].Record) == ERuntimeStatus::Ready);
		Records[Count] = Stored[Count].View();
	}
	FAdmissionControlRecord Stop; REQUIRE(Live.TryExtractAdmissionControl(Owner, Stop) == ERuntimeStatus::Ready);
	const auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner ReplayOwner;
	REQUIRE(Replay && Replay->Prepare(Settings) == ERuntimeStatus::Ready && Replay->Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay->PrepareUtilityReplay(ReplayOwner, Setup, std::span{&Manifest, 1}, std::span{Visibility}.first(VisibilityCount),
			std::span{Records}.first(Count), std::span{&Stop, 1}) == ERuntimeStatus::Ready && Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready && Worker.RequestResume() == ERuntimeWorkerStatus::Ready
		&& Worker.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation Observation;
	REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.Tick == Stop.Tick
		&& Observation.Runtime.Admission.ReplayMismatches == 0 && Worker.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}
bool CaptureNoHeadOfLine()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	Settings.Admission.StageAdmissionsPerStream = 1;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
	auto Register = Registration(Lease); Register.bFar = true;
	REQUIRE(Source.Send(1, Register) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply));
	Register.LogicalId = 20; Register.bFar = false;
	REQUIRE(Source.Send(2, Register) && Step(Runtime, Owner) && Source.Reply(Reply));
	const auto OtherKey = Reply.Decision.Key;
	REQUIRE(Source.Send(3, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Runtime, Owner) && Source.Reply(Reply));
	auto Wake = CaptureCommand(EUtilityCommand::Wake); Wake.LogicalId = 20; Wake.Incarnation = 2;
	REQUIRE(Source.Send(4, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1)) && Source.Send(5, Wake)
		&& Source.Send(6, CaptureCommand(EUtilityCommand::Remove)) && Step(Runtime, Owner));
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	REQUIRE(PopCapture(Source, Reply, Chunk) && Reply.Capture.State == EUtilityCaptureState::Pending);
	REQUIRE(Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Kind == EUtilityCommand::Wake);
	FAgentHandle Handle;
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Runtime.ResolveAgent(Owner, OtherKey, Handle) == ERuntimeStatus::Ready
		&& Runtime.ReadUtilityObservation(Owner, Handle, Observation) == ERuntimeStatus::Ready && Observation.Agent.LastEvaluation == 5);
	REQUIRE(Step(Runtime, Owner) && Source.Reply(Reply) && Reply.Kind == EUtilityCommand::Remove && Reply.Status == ERuntimeStatus::Ready);
	return true;
}
bool CaptureHot()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
	auto Facts = CaptureCommand(EUtilityCommand::SetFacts); Facts.Facts = Body;
	REQUIRE(Source.Send(1, Registration(Lease)) && Source.Send(2, Facts) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply) && Source.Reply(Reply));
	REQUIRE(Source.Send(3, CaptureCommand(EUtilityCommand::ArmCapture)) && Source.Send(4, CaptureCommand(EUtilityCommand::Wake))
		&& Source.Send(5, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, 0, 3840)));
	bool bGood = false; bool bCalibrated = false; std::size_t Heap = 999; std::size_t Attempts = 999;
	std::thread OwnerThread([&]() noexcept
	{
		const auto CalibrationStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		RuntimeSupport::FBuffer<std::byte> Calibration;
		bCalibrated = Calibration.TryResize(1) && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == CalibrationStart + 1
			&& AITransport::Tests::AllocationProbe::Calibrate();
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		{
			RuntimeSupport::FAllocationFailureScope Failure(0);
			AITransport::Tests::AllocationProbe::Begin();
			bGood = Step(Runtime, Owner);
			Heap = AITransport::Tests::AllocationProbe::End();
		}
		Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	OwnerThread.join();
	REQUIRE(bGood && bCalibrated && Heap == 0 && Attempts == 0);
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	REQUIRE(Source.Reply(Reply) && Source.Reply(Reply) && PopCapture(Source, Reply, Chunk)
		&& Reply.Capture.State == EUtilityCaptureState::Ready && !Reply.Capture.Chunk.empty());
	return true;
}
bool CapturePressure()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 300) && Source.Attach(Runtime, Owner));
	REQUIRE(Source.Send(1, Registration(Lease)) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply));
	REQUIRE(Source.Send(2, CaptureCommand(EUtilityCommand::ArmCapture)) && Source.Send(3, CaptureCommand(EUtilityCommand::Wake))
		&& Step(Runtime, Owner) && Source.Reply(Reply) && Source.Reply(Reply));
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	REQUIRE(Source.Send(4, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, 0, 128)) && Step(Runtime, Owner)
		&& PopCapture(Source, Reply, Chunk) && Reply.Status == ERuntimeStatus::CapacityExceeded);
	for (std::uint64_t Sequence = 5; Sequence <= 8; ++Sequence)
	{
		REQUIRE(Source.Send(Sequence, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, 0, 50)));
	}
	REQUIRE(Step(Runtime, Owner));
	REQUIRE(!Source.Send(9, CaptureCommand(EUtilityCommand::ArmCapture)) && FRuntimeAgentTestAccess::CaptureOrdinal(Runtime) == 2);
	REQUIRE(Step(Runtime, Owner));
	std::array<std::byte, 50> Original;
	for (std::size_t Index = 0; Index < 4; ++Index)
	{
		REQUIRE(PopCapture(Source, Reply, Chunk) && Reply.Status == ERuntimeStatus::Ready
			&& Reply.Capture.Chunk.size() == 50 && Reply.Decision.Observation.LastEvaluation == 2);
		if (Index == 0) { std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Original.begin()); }
		else { REQUIRE(std::equal(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Original.begin())); }
	}
	REQUIRE(Source.Send(9, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, 0, 50)) && Step(Runtime, Owner)
		&& PopCapture(Source, Reply, Chunk) && Reply.Decision.Observation.LastEvaluation == 2
		&& std::equal(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Original.begin()));
	return true;
}
bool CaptureLarge()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	Utility::Tests::FUtilityProfileFixture Fixture;
	std::array<Utility::FUtilityProfileOption, 64> Options;
	for (std::size_t Index = 0; Index < Options.size(); ++Index)
	{
		Options[Index] = Fixture.Options[0]; Options[Index].Id = static_cast<std::uint32_t>(1000 + Index);
		Options[Index].HfsmStateId = static_cast<std::uint32_t>(10000 + Index); Options[Index].ConsiderationCount = 5;
		for (auto& Consideration : Options[Index].Considerations) { Consideration = Fixture.Options[0].Considerations[0]; }
	}
	Options.back() = Fixture.Options[1]; Options.back().Id = 1063; Fixture.Settings.FallbackOptionId = 1063;
	Utility::FUtilityRuntimeProfileLease Lease;
	REQUIRE(!Utility::FUtilityRuntimeProfile::Cook({Fixture.Settings, Fixture.Facts, Fixture.Buckets, Options}, Lease)
		&& Lease->GetCooked().GetBytes().size() > 64 * 1024);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Lease, Key) == EUtilityPublicationStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
	REQUIRE(Source.Send(1, Registration(Lease)) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply));
	REQUIRE(Source.Send(2, CaptureCommand(EUtilityCommand::ArmCapture)) && Source.Send(3, CaptureCommand(EUtilityCommand::Wake))
		&& Step(Runtime, Owner) && Source.Reply(Reply) && Source.Reply(Reply));
	RuntimeSupport::FBuffer<std::byte> Assembled; REQUIRE(Assembled.TryResize(MaxUtilityCaptureBytes));
	std::array<std::byte, MaxUtilityCaptureChunkBytes> Chunk;
	std::size_t Offset = 0; std::size_t Total = 1; std::uint64_t Sequence = 4;
	while (Offset < Total)
	{
		REQUIRE(Source.Send(Sequence++, CaptureCommand(EUtilityCommand::ReadCaptureChunk, 1, static_cast<std::uint32_t>(Offset), 3840))
			&& Step(Runtime, Owner) && PopCapture(Source, Reply, Chunk) && Reply.Status == ERuntimeStatus::Ready
			&& Reply.Capture.State == EUtilityCaptureState::Ready && Reply.Decision.Observation.LastEvaluation == 2);
		Total = Reply.Capture.TotalBytes;
		REQUIRE(Total <= MaxUtilityCaptureBytes && Offset + Reply.Capture.Chunk.size() <= Total);
		std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Assembled.data() + Offset); Offset += Reply.Capture.Chunk.size();
	}
	FUtilityCaptureArtifact Artifact;
	REQUIRE(Total > 64 * 1024 && Sequence > 20 && !FUtilityCaptureCodec::LoadScalar({Assembled.data(), Total}, Artifact)
		&& Artifact.DecisionInputs.Profile->GetCooked().GetRevision() == Lease->GetCooked().GetRevision());
	return true;
}
bool CaptureClose()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplyBytes = 4096;
	Settings.Utility.Capture.MaxCaptures = 1; Settings.Utility.Capture.MaxCapturesPerSource = 1;
	auto Lease = Profile(); REQUIRE(Lease);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Manual;
	REQUIRE(!Runtime.RegisterUtilityAgent(Owner, {{41, 2, 3}, 10}, {Lease}, Manual));
	FSource Source; REQUIRE(Source.Prepare(Settings, 41, 3, 4096) && Source.Attach(Runtime, Owner));
	REQUIRE(Source.Send(1, CaptureCommand(EUtilityCommand::ArmCapture)) && Step(Runtime, Owner));
	FUtilityCommandReply Reply; REQUIRE(Source.Reply(Reply) && Reply.Capture.Generation == 1);
	Source.Producer.RequestClose();
	REQUIRE(Step(Runtime, Owner));
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Runtime.ReadUtilityObservation(Owner, Manual.Handle, Observation) == ERuntimeStatus::Ready);
	FSource Reconnect; REQUIRE(Reconnect.Prepare(Settings, 41, 4, 4096) && Reconnect.Attach(Runtime, Owner)
		&& Reconnect.Send(1, Registration(Lease)) && Step(Runtime, Owner) && Reconnect.Reply(Reply));
	auto Arm = CaptureCommand(EUtilityCommand::ArmCapture); Arm.Incarnation = Reply.Decision.Key.Incarnation;
	REQUIRE(Reconnect.Send(2, Arm) && Step(Runtime, Owner) && Reconnect.Reply(Reply)
		&& Reply.Status == ERuntimeStatus::Ready && Reply.Capture.Generation == 2);
	return true;
}
bool DirectAccounting()
{
	auto Settings = Config(); Settings.Utility.Catalog.MaxRevisions = 1;
	auto A = Profile(); auto Duplicate = Profile(); auto B = Profile(11);
	REQUIRE(A && Duplicate && B && A.get() != Duplicate.get());
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	const std::uint32_t Bad = 7;
	FAgentRegistrationResult Agent;
	REQUIRE(Runtime.RegisterUtilityAgent(Owner, {{41, 2, 3}, 10}, {A, std::span{&Bad, 1}}, Agent).Status == ERuntimeStatus::UtilityFailure);
	REQUIRE(!Runtime.RegisterUtilityAgent(Owner, {{41, 2, 3}, 10}, {B}, Agent) && Agent.Key.Incarnation == 1);
	REQUIRE(Runtime.SetUtilityPreferredProfile(Owner, Agent.Handle, A).Status == ERuntimeStatus::CapacityExceeded);
	FUtilityRevisionPublisher Publisher; FUtilityRevisionKey Key;
	REQUIRE(Runtime.AcquireUtilityPublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(B, Key) == EUtilityPublicationStatus::Ready);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready && Runtime.Prepare(Settings) == ERuntimeStatus::Busy && Runtime.Reset() == ERuntimeStatus::Busy);
	Publisher = {};
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(!Runtime.RegisterUtilityAgent(Owner, {{41, 2, 3}, 10}, {A}, Agent));
	REQUIRE(!Runtime.SetUtilityPreferredProfile(Owner, Agent.Handle, Duplicate));
	REQUIRE(FRuntimeAgentTestAccess::Preferred(Runtime, Agent.Handle) == A.get());
	return true;
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argv[1];
	return (Case == "visibility" ? ReplayVisibility() : Case == "close" ? SmallReplyAndClose() : Case == "captureclose" ? CaptureClose() : Case == "capturelarge" ? CaptureLarge() : Case == "capturepressure" ? CapturePressure() : Case == "capturenohold" ? CaptureNoHeadOfLine() : Case == "capturehot" ? CaptureHot() : Case == "capturequota" ? CaptureQuota() : Case == "capturecapacity" ? CaptureReplyCapacity() : Case == "capturereplay" ? CaptureReplay()
		: Case == "capture" ? CaptureCadence() : Case == "capturetick" ? CaptureSameTick() : Case == "capturetokens" ? CaptureTokens()
		: Case == "recordworker" ? NativeRecording() : Case == "cutoff" ? CausalCutoff() : Case == "large" ? LargeInputs() : Case == "hot" ? HotOwner() : Case == "accounting" ? DirectAccounting() : false) ? 0 : 1;
}
