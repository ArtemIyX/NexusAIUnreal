#include "RuntimeTestSupport.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstdio>
#include <limits>
#include <string_view>
#include <utility>

namespace Nexus::AIRuntime::Tests
{
[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] bool TraceComparator() noexcept
{
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const std::array<FTraceRecord, 2> Expected{{
		{7, 11, 1, ETestStatus::Pending, {1, 2, 3}},
		{9, 12, 2, ETestStatus::Ready, {4, 5, 6}}
	}};
	TTrace<2> Trace;
	if (!Check(Trace.Append(Expected[0]) && Trace.Append(Expected[1]), "trace appends bounded copied values")
		|| !Check(EqualTrace(Expected, Trace.Get()), "identical canonical records compare equal")
		|| !Check(!Trace.Append(Expected[0]) && EqualTrace(Expected, Trace.Get()), "full trace preserves prior records"))
	{
		return false;
	}
	std::array<FTraceRecord, 2> Mutated = Expected;
	++Mutated[0].Tick;
	if (!Check(!EqualTrace(Expected, Mutated), "changed tick is detected"))
	{
		return false;
	}
	Mutated = Expected;
	Mutated[0].Status = ETestStatus::Cancelled;
	if (!Check(!EqualTrace(Expected, Mutated), "changed status is detected"))
	{
		return false;
	}
	for (std::size_t Byte = 0; Byte < FOutput16{}.size(); ++Byte)
	{
		Mutated = Expected;
		Mutated[1].Output16[Byte] ^= 1;
		if (!Check(!EqualTrace(Expected, Mutated), "each changed output byte is detected"))
		{
			return false;
		}
	}
	Mutated = Expected;
	++Mutated[0].Endpoint;
	if (!Check(!EqualTrace(Expected, Mutated), "changed endpoint is detected"))
	{
		return false;
	}
	Mutated = Expected;
	++Mutated[0].Sequence;
	if (!Check(!EqualTrace(Expected, Mutated), "changed sequence is detected"))
	{
		return false;
	}
	Mutated = Expected;
	std::swap(Mutated[0], Mutated[1]);
	if (!Check(!EqualTrace(Expected, Mutated), "changed order is detected")
		|| !Check(!EqualTrace(Expected, std::span{Expected}.first(1)), "changed count is detected"))
	{
		return false;
	}
	Trace.Reset();
	return Check(Trace.Get().empty() && Trace.Append(Expected[1]) && Trace.Get().size() == 1
		&& EqualTrace(std::span{Expected}.subspan(1), Trace.Get()), "trace reset allows independent replay")
		&& Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "trace operations use no RuntimeSupport allocations");
}

[[nodiscard]] bool FakeTime() noexcept
{
	FFakeTime Clock;
	if (!Check(Clock.NowNanoseconds() == 0 && Clock.Advance(0) && Clock.Advance(7)
		&& Clock.NowNanoseconds() == 7, "fake time advances only by supplied nanoseconds"))
	{
		return false;
	}
	constexpr std::uint64_t Max = std::numeric_limits<std::uint64_t>::max();
	return Check(Clock.Advance(Max - 7) && Clock.NowNanoseconds() == Max, "exact maximum time is representable")
		&& Check(!Clock.Advance(1) && Clock.NowNanoseconds() == Max, "time overflow preserves prior clock")
		&& Check(Clock.Advance(0) && Clock.NowNanoseconds() == Max, "zero delta remains valid at maximum");
}

[[nodiscard]] bool BoundedProvider() noexcept
{
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	TBoundedProvider<2> Provider;
	FOutput16 Payload{1, 2, 3};
	const FOutput16 Original = Payload;
	FProviderTicket First;
	FProviderTicket Second;
	const FProviderTicket TicketSentinel{99, 123};
	FProviderTicket Untouched = TicketSentinel;
	const FProviderResult ResultSentinel{999, {7, 8, 9}};
	FProviderResult Output = ResultSentinel;
	if (!Check(Provider.Submit(0, 3, Payload, Untouched) == ETestStatus::Invalid && Untouched == TicketSentinel,
		"invalid revision preserves caller ticket")
		|| !Check(Provider.Submit(41, 3, Payload, First) == ETestStatus::Pending, "first delayed request accepted")
		|| !Check(Provider.Submit(42, 4, Payload, Second) == ETestStatus::Pending, "second independent revision accepted")
		|| !Check(Provider.Submit(43, 4, Payload, Untouched) == ETestStatus::Capacity && Untouched == TicketSentinel,
			"provider saturation preserves caller ticket")
		|| !Check(Provider.Poll(First, Output) == ETestStatus::Pending && Output == ResultSentinel,
			"pending poll preserves caller result"))
	{
		return false;
	}
	TBoundedProvider<2> OtherProvider;
	FProviderTicket Foreign;
	const FOutput16 ForeignPayload{9, 8, 7};
	if (!Check(OtherProvider.Submit(91, 3, ForeignPayload, Foreign) == ETestStatus::Pending
		&& Foreign.Slot == First.Slot && Foreign.Generation == First.Generation && Foreign.Provider != First.Provider,
		"independent providers bind identical slot generations to distinct identities")
		|| !Check(OtherProvider.Poll(First, Output) == ETestStatus::Stale && Output == ResultSentinel
			&& Provider.Poll(Foreign, Output) == ETestStatus::Stale && Output == ResultSentinel,
			"foreign provider polls preserve caller output in both directions")
		|| !Check(OtherProvider.RequestCancel(First) == ETestStatus::Stale
			&& Provider.RequestCancel(Foreign) == ETestStatus::Stale, "foreign tickets cannot cancel either provider's work")
		|| !Check(OtherProvider.Poll(Foreign, Output) == ETestStatus::Pending && Output == ResultSentinel,
			"foreign cancellation leaves original request pending"))
	{
		return false;
	}
	Payload.fill(255);
	if (!Check(Provider.Advance(2) == ETestStatus::Ready && Provider.Poll(First, Output) == ETestStatus::Pending
		&& Output == ResultSentinel, "delayed request does not complete before boundary")
		|| !Check(Provider.Advance(3) == ETestStatus::Ready && Provider.Poll(First, Output) == ETestStatus::Ready
			&& Output.Revision == 41 && Output.Output16 == Original, "completion retains original revision and owned bytes")
		|| !Check(Provider.Poll(First, Output) == ETestStatus::Stale && Output.Revision == 41,
			"completion is consumed exactly once"))
	{
		return false;
	}
	if (!Check(OtherProvider.Advance(3) == ETestStatus::Ready
		&& OtherProvider.Poll(Foreign, Output) == ETestStatus::Ready
		&& Output.Revision == 91 && Output.Output16 == ForeignPayload,
		"foreign request still completes with its own unchanged revision and bytes"))
	{
		return false;
	}
	FProviderTicket Reused;
	if (!Check(Provider.Submit(43, 8, Payload, Reused) == ETestStatus::Pending
		&& Reused.Slot == First.Slot && Reused.Generation != First.Generation, "reused slot receives a fresh generation")
		|| !Check(Provider.RequestCancel(First) == ETestStatus::Stale, "stale ticket cannot cancel replacement")
		|| !Check(Provider.RequestCancel(Reused) == ETestStatus::Pending
			&& Provider.RequestCancel(Reused) == ETestStatus::Pending, "repeated cancellation requests remain idempotent"))
	{
		return false;
	}
	Output = ResultSentinel;
	if (!Check(Provider.Poll(Reused, Output) == ETestStatus::Pending && Output == ResultSentinel,
		"cancellation waits for owner advance")
		|| !Check(Provider.Advance(4) == ETestStatus::Ready && Provider.Poll(Reused, Output) == ETestStatus::Cancelled
			&& Output == ResultSentinel, "cancellation drains without publishing result bytes")
		|| !Check(Provider.Poll(Reused, Output) == ETestStatus::Stale && Output == ResultSentinel,
			"cancelled completion is consumed exactly once")
		|| !Check(Provider.Poll(Second, Output) == ETestStatus::Ready && Output.Revision == 42
			&& Output.Output16 == Original, "cancelled request does not affect unrelated due work"))
	{
		return false;
	}
	Output = ResultSentinel;
	return Check(Provider.Advance(3) == ETestStatus::Invalid, "backward provider time is rejected")
		&& Check(Provider.Submit(44, 3, Payload, Untouched) == ETestStatus::Invalid && Untouched == TicketSentinel,
			"past deadline rejection proves backward advance preserved owner time")
		&& Check(Provider.Poll({}, Output) == ETestStatus::Invalid && Output == ResultSentinel,
			"zero generation preserves result")
		&& Check(Provider.Poll(TicketSentinel, Output) == ETestStatus::Invalid && Output == ResultSentinel,
			"out-of-range slot preserves result")
		&& Check(Provider.Poll(First, Output) == ETestStatus::Stale && Output == ResultSentinel,
			"stale poll preserves complete caller result")
		&& Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
			"provider operations use no RuntimeSupport allocations");
}

struct FPreparedFixture
{
	RuntimeSupport::FBuffer<std::uint64_t> Revisions;
	RuntimeSupport::FBuffer<FOutput16> Payloads;

	[[nodiscard]] bool Prepare(std::size_t Count, std::uint64_t Revision) noexcept
	{
		FPreparedFixture Candidate;
		if (!Candidate.Revisions.TryResize(Count) || !Candidate.Payloads.TryResize(Count))
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			Candidate.Revisions[Index] = Revision;
			Candidate.Payloads[Index][0] = static_cast<std::uint8_t>(Index);
		}
		Revisions.swap(Candidate.Revisions);
		Payloads.swap(Candidate.Payloads);
		return true;
	}
};

[[nodiscard]] bool AllocationRollback() noexcept
{
	FPreparedFixture Active;
	if (!Check(Active.Prepare(2, 11), "initial fixture prepares"))
	{
		return false;
	}
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FPreparedFixture Measurement;
	if (!Check(Measurement.Prepare(4, 22), "replacement allocation measurement succeeds"))
	{
		return false;
	}
	const std::size_t AllocationCount = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	if (!Check(AllocationCount == 2, "fixture measures both shared allocator calls"))
	{
		return false;
	}
	const std::uint64_t* InitialRevisions = Active.Revisions.data();
	const FOutput16* InitialPayloads = Active.Payloads.data();
	for (std::size_t FailureIndex = 0; FailureIndex < AllocationCount; ++FailureIndex)
	{
		bool bPrepared;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(FailureIndex);
			bPrepared = Active.Prepare(4, 22);
		}
		if (!Check(!bPrepared && Active.Revisions.data() == InitialRevisions && Active.Payloads.data() == InitialPayloads
			&& Active.Revisions.size() == 2 && Active.Payloads.size() == 2
			&& Active.Revisions[0] == 11 && Active.Revisions[1] == 11 && Active.Payloads[1][0] == 1,
			"failure at each measured allocation preserves active state and storage"))
		{
			return false;
		}
	}
	return Check(Active.Prepare(4, 22) && Active.Revisions.size() == 4 && Active.Payloads.size() == 4
		&& Active.Revisions[3] == 22 && Active.Payloads[3][0] == 3, "preparation recovers after injected failures");
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "trace" || Selected == "all")
	{
		bPassed &= TraceComparator();
	}
	if (Selected == "time" || Selected == "all")
	{
		bPassed &= FakeTime();
	}
	if (Selected == "provider" || Selected == "all")
	{
		bPassed &= BoundedProvider();
	}
	if (Selected == "allocation" || Selected == "all")
	{
		bPassed &= AllocationRollback();
	}
	if (Selected != "all" && Selected != "trace" && Selected != "time" && Selected != "provider" && Selected != "allocation")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
