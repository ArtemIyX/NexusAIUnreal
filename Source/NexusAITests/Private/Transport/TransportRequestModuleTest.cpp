#include "AITransport/RequestPorts.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AITransport::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransportRequestModuleTest, "NexusAI.Transport.Request",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTransportRequestModuleTest::RunTest(const FString&)
{
	FRequestChannel Channel;
	FRequestLimits Limits;
	Limits.MaxOutstanding = 1;
	Limits.RequestQueueSlots = 1;
	Limits.CancelQueueSlots = 1;
	Limits.TraceRecords = 1;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	const FEndpointHandle Requester{7, 11, 1};
	const FEndpointHandle Responder{7, 22, 1};
	if (!TestTrue(TEXT("Portable request roles prepare through public module API"),
		Channel.Prepare(Limits, {7, 1, 0}, Requester, Responder) == ETransportStatus::Success
		&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success))
	{
		return false;
	}
	FSnapshotStore Store;
	FSnapshotLease Input;
	const std::array<std::byte, 2> Bytes{std::byte{3}, std::byte{9}};
	FRequestTicket Ticket;
	if (!TestTrue(TEXT("Snapshot clone budget is reserved before request acceptance"),
		Store.Prepare({3, 8, 4, 4096}) == ETransportStatus::Success
		&& Store.TryPublish(5, 42, Bytes) == ETransportStatus::Success
		&& Store.TryAcquireLatest(Input) == ETransportStatus::Success
		&& Producer.TryRequest({1, 0, 77, 9, Bytes}, &Input, Ticket) == ETransportStatus::Success))
	{
		return false;
	}
	Store.Close();
	Input.Reset();
	FRequestCutoff Cutoff;
	FOwnedRequest Request;
	FSnapshotLease Response;
	if (!TestTrue(TEXT("Captured request retains immutable input and pre-reserved backend lease"),
		Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success
		&& Reader.TryTakeThrough(Cutoff, Request) == ETransportStatus::Success
		&& Request.CloneSnapshot(Response) == ETransportStatus::Success && Response.GetKey().Revision == 42))
	{
		return false;
	}
	if (!TestTrue(TEXT("One reserved terminal owns the response snapshot"),
		Writer.Complete(std::move(Request), {1, 1, 1, ERequestOutcome::Completed, 19}, Bytes, std::move(Response)) == ETransportStatus::Success))
	{
		return false;
	}
	FRequestReply Reply;
	const bool bReplied = TestTrue(TEXT("Dedicated reply lane returns exact ticket and response bytes"),
		Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Ticket == Ticket
		&& Reply.Completion.Outcome == ERequestOutcome::Completed && Reply.PayloadBytes == 2
		&& Reply.Snapshot.IsValid() && Reply.Snapshot.GetBytes()[1] == std::byte{9});
	return TestTrue(TEXT("Portable owner drains and closes without client acknowledgment"),
		Writer.DrainAndClose(ERequestOutcome::Stopped, 2) == ETransportStatus::Success) && bReplied;
}
}
#endif
