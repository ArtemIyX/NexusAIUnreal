#include "AIRuntime/RuntimeInstance.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
class FAdmissionSmokeStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		for (const FRuntimeRequestView& Request : Context.Requests())
		{
			AITransport::FSnapshotLease Response;
			if (Context.CloneInputSnapshot(Request.Key, Response) != AITransport::ETransportStatus::Success)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			const std::byte Value = Request.Payload[0] ^ Request.SnapshotBytes[0];
			if (Context.CompleteRequest(Request.Key, 19, std::span{&Value, 1}, std::move(Response)) != ERuntimeStatus::Ready)
			{
				return ERuntimeStatus::AdmissionFailure;
			}
			return Context.Publish(std::span{&Value, 1});
		}
		return ERuntimeStatus::Ready;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeAdmissionModuleTest, "NexusAI.Runtime.AdmissionReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeAdmissionModuleTest::RunTest(const FString&)
{
	using namespace AITransport;
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.MaxStages = 1;
	Config.MaxStageDependencies = 0;
	Config.MaxStageOutputBytes = 1;
	Config.StageBudget = 1;
	Config.Admission.MaxStreams = 1;
	Config.Admission.MaxPendingPerStream = 2;
	Config.Admission.IntakePerStream = 2;
	Config.Admission.StageAdmissionsPerStream = 2;
	Config.Admission.TraceRecordsPerStream = 2;
	Config.Admission.MaxReplayRecords = 2;
	Config.Admission.MaxRequestBytes = 8;
	Config.Admission.MaxReplyBytes = 8;
	Config.Admission.MaxSnapshotBytes = 8;
	FRequestChannel Channel;
	FRequestLimits Limits;
	Limits.MaxOutstanding = 2;
	Limits.RequestQueueSlots = 2;
	Limits.CancelQueueSlots = 2;
	Limits.TraceRecords = 2;
	Limits.MaxRequestBytes = 8;
	Limits.MaxReplyBytes = 8;
	Limits.MaxSnapshotBytes = 8;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	FRuntimeInstance Live;
	FRuntimeOwner LiveOwner;
	const FStageRegistration LiveStage{{77, 3, 1, 1, 0, EStageWorkClass::Normal},
		RuntimeSupport::TryMakeShared<FAdmissionSmokeStage>()};
	if (!TestTrue(TEXT("Pure portable stage and request server attach without a world"),
		Channel.Prepare(Limits, {8, 1, 0}, {8, 44, 3}, {8, 99, 1}) == ETransportStatus::Success
		&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
		&& Live.Prepare(Config, std::span{&LiveStage, 1}) == ERuntimeStatus::Ready
		&& Live.Start(LiveOwner) == ERuntimeStatus::Ready
		&& Live.AttachRequestServer(LiveOwner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FSnapshotStore Store;
	FSnapshotLease Snapshot;
	const std::byte SnapshotByte{5};
	const std::byte RequestByte{9};
	FRequestTicket Ticket;
	FRuntimeAdvanceResult Advanced;
	if (!TestTrue(TEXT("Accepted snapshot-backed request executes and publishes one terminal"),
		Store.Prepare({3, 8, 4, 4096}) == ETransportStatus::Success
		&& Store.TryPublish(7, 42, std::span{&SnapshotByte, 1}) == ETransportStatus::Success
		&& Store.TryAcquireLatest(Snapshot) == ETransportStatus::Success
		&& Producer.TryRequest({1, 0, 77, 5, std::span{&RequestByte, 1}}, &Snapshot, Ticket) == ETransportStatus::Success
		&& Live.StepTicks(LiveOwner, 1, Advanced) == ERuntimeStatus::Ready
		&& Advanced.AdmissionFailures == 0 && Advanced.StageFailures == 0))
	{
		return false;
	}
	FRequestReply Reply;
	if (!TestTrue(TEXT("Response transfers its exact owned snapshot revision"),
		Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Ticket == Ticket
		&& Reply.Completion.Outcome == ERequestOutcome::Completed
		&& Reply.Payload[0] == std::byte{12} && Reply.Snapshot.GetKey().Revision == 42))
	{
		return false;
	}
	std::array<std::byte, 8> RequestBytes{};
	std::array<std::byte, 8> InputBytes{};
	std::array<std::byte, 8> ReplyBytes{};
	std::array<std::byte, 8> OutputBytes{};
	FAdmissionTraceRecord Record;
	if (!TestTrue(TEXT("Canonical admission trace copies snapshot history without pinning its source"),
		Live.TryExtractAdmissionTrace(LiveOwner, 44, {RequestBytes, InputBytes, ReplyBytes, OutputBytes}, Record) == ERuntimeStatus::Ready
		&& Record.CompletionTick == 1 && Record.InputSnapshotRevision == 42 && Record.CloneBudget == 2))
	{
		return false;
	}
	FRuntimeInstance Replay;
	FRuntimeOwner ReplayOwner;
	Config.RateNumerator = 35;
	const FStageRegistration ReplayStage{{77, 3, 1, 1, 0, EStageWorkClass::Normal},
		RuntimeSupport::TryMakeShared<FAdmissionSmokeStage>()};
	const FAdmissionReplayRecord ReplayRecord{Record, std::span{RequestBytes}.first(Record.RequestBytes),
		std::span{InputBytes}.first(Record.InputSnapshotBytes), std::span{ReplyBytes}.first(Record.ReplyBytes),
		std::span{OutputBytes}.first(Record.ReplySnapshotBytes)};
	if (!TestTrue(TEXT("Public replay preparation reproduces intake and terminal data at another configured frequency"),
		Replay.Prepare(Config, std::span{&ReplayStage, 1}) == ERuntimeStatus::Ready
		&& Replay.Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay.PrepareAdmissionReplay(ReplayOwner, std::span{&ReplayRecord, 1}) == ERuntimeStatus::Ready
		&& Replay.StepTicks(ReplayOwner, 1, Advanced) == ERuntimeStatus::Ready
		&& Advanced.AdmissionFailures == 0 && Advanced.StageFailures == 0))
	{
		return false;
	}
	FRuntimeObservation Observation;
	std::byte Publication{};
	FStagePublication Metadata;
	const bool bMatched = TestTrue(TEXT("Replay matches stage publication and canonical terminal values"),
		Replay.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Admission.ReplayMismatches == 0
		&& Replay.CopyStagePublication(ReplayOwner, 77, std::span{&Publication, 1}, Metadata) == ERuntimeStatus::Ready
		&& Publication == std::byte{12} && Metadata.Tick == 1 && Metadata.Revision == 1);
	return TestTrue(TEXT("Both manual instances stop without an external host"),
		Live.Stop() == ERuntimeStatus::Ready && Replay.Stop() == ERuntimeStatus::Ready) && bMatched;
}
}
#endif
