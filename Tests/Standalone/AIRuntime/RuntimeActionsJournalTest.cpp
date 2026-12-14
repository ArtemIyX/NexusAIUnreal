#include "RuntimeActionsTestSupport.h"
#include "RuntimeActionsData.h"
#include <algorithm>
#include <limits>
#include <thread>
#include <type_traits>

using namespace Nexus::AIRuntime;
using namespace Nexus::AIRuntime::Tests;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
namespace
{
constexpr FAgentSourceKey Owner{10, 1, 1}, Peer{20, 1, 1}, Other{30, 1, 1};
struct FJournalFixture
{
	FRuntimeActionsData Data;
	bool Prepare()
	{
		auto& D = Data;
		D.Config.MaxSources = 2;
		D.Config.MaxMachines = 2;
		D.Config.MaxBindingsPerMachine = 1;
		D.Config.MaxInvocations = 4;
		D.Config.BeginJournalPerPeer = 1;
		if (!D.Sources.TryResize(2) || !D.Machines.TryResize(2) || !D.Invocations.TryResize(4) || !D.Begins.TryResize(2) ||
			!D.BindingInvocations.TryResize(2))
		{
			return false;
		}
		std::fill(D.BindingInvocations.begin(), D.BindingInvocations.end(), NoActionIndex);
		for (std::size_t Index = 0; Index < D.Machines.size(); ++Index)
		{
			auto& M = D.Machines[Index];
			M.bUsed = true;
			M.Observation.Key = {{{Owner}, Index + 1, 1}, Index + 1, 1};
			M.Peer = Index ? Other : Peer;
		}
		return D.Source(Peer, true) == 0 && D.Source(Other, true) == 1;
	}
	bool Begin(std::uint32_t Machine, std::uint32_t Invocation)
	{
		auto& D = Data;
		auto& M = D.Machines[Machine];
		const auto S = D.Source(M.Peer, false);
		if (S == NoActionIndex || D.Invocations[Invocation].bUsed || D.Seeds.NextInvocation == UINT64_MAX ||
			D.ReservedCancels > UINT64_MAX - D.Seeds.NextEvent || UINT64_MAX - D.Seeds.NextEvent - D.ReservedCancels < 2)
		{
			return false;
		}
		auto& Row = D.Begins[S];
		if (Row.bUsed)
		{
			return false;
		}
		auto& V = D.Invocations[Invocation];
		V = {};
		V.bUsed = V.bActive = true;
		V.Peer = M.Peer;
		V.Key = {M.Observation.Key, {1, 1}, 0, D.Seeds.NextInvocation++};
		V.BeginSequence = D.Seeds.NextEvent++;
		Row = {};
		Row.bUsed = true;
		Row.Value.Sequence = V.BeginSequence;
		Row.Value.Tick = D.Tick;
		Row.Value.Destination = V.Peer;
		Row.Value.Invocation = V.Key;
		Row.Value.Action = 2401;
		Row.Value.ParameterCount = 2;
		Row.Value.Parameters[0] = std::byte{11};
		Row.Value.Parameters[1] = std::byte{22};
		D.Bindings(Machine)[0] = Invocation;
		D.Sources[S].Highest = V.BeginSequence;
		++D.ReservedCancels;
		return true;
	}
};
bool Journal()
{
	FJournalFixture F;
	BB_REQUIRE(F.Prepare());
	auto& D = F.Data;
	BB_REQUIRE(F.Begin(0, 0) && F.Begin(1, 1));
	D.Tick = 8;
	D.EndInvocation(0, ERuntimeActionCancelReason::Stopped);
	BB_REQUIRE(D.ReservedCancels == 1 && D.Invocations[0].bCancelPending && D.Counters.Cancels == 1);
	FRuntimeActionReply R;
	BB_REQUIRE(D.ReadIntentions(Peer, 0, 8, R) == EActionDisposition::Ready && R.Intentions.size() == 2 && R.Intentions[0].Sequence == 1 &&
			   R.Intentions[1].Sequence == 3 && R.HighestEmitted == 3 && R.EndCursor == 3);
	const std::array<FRuntimeActionIntention, 2> Copied{R.Intentions[0], R.Intentions[1]};
	BB_REQUIRE(Copied[0].Kind == ERuntimeActionIntentionKind::Begin && Copied[0].Parameters[0] == std::byte{11} &&
			   Copied[1].Kind == ERuntimeActionIntentionKind::Cancel && Copied[1].Tick == 8 &&
			   Copied[1].Reason == ERuntimeActionCancelReason::Stopped);
	BB_REQUIRE(D.ReadIntentions(Peer, 0, 1, R) == EActionDisposition::Ready && R.Intentions.size() == 1 && R.Intentions[0] == Copied[0]);
	BB_REQUIRE(D.ReadIntentions(Peer, R.EndCursor, 1, R) == EActionDisposition::Ready && R.Intentions.size() == 1 &&
			   R.Intentions[0] == Copied[1]);
	BB_REQUIRE(D.ReadIntentions(Peer, 0, 8, R) == EActionDisposition::Ready && R.Intentions[0] == Copied[0] &&
			   R.Intentions[1] == Copied[1] && D.Invocations[0].bUsed && D.Begins[0].bUsed);
	BB_REQUIRE(D.ReadIntentions(Other, 0, 8, R) == EActionDisposition::Ready && R.Intentions.size() == 1 && R.Intentions[0].Sequence == 2 &&
			   R.Intentions[0].Destination == Other);
	BB_REQUIRE(D.ReleaseIntentions(Peer, 4) == EActionDisposition::InvalidCursor && D.Sources[0].Released == 0);
	BB_REQUIRE(D.ReleaseIntentions(Peer, 1) == EActionDisposition::Ready && !D.Begins[0].bUsed && D.Invocations[0].bUsed &&
			   D.Invocations[0].bCancelPending);
	BB_REQUIRE(D.ReadIntentions(Peer, 0, 8, R) == EActionDisposition::HistoryReleased && R.Intentions.empty() && R.ReleasedThrough == 1 &&
			   R.HighestEmitted == 3);
	BB_REQUIRE(D.ReleaseIntentions(Peer, 3) == EActionDisposition::Ready && !D.Invocations[0].bUsed &&
			   D.ReleaseIntentions(Peer, 1) == EActionDisposition::Ready && D.Sources[0].Released == 3);
	BB_REQUIRE(D.ReadIntentions(Peer, 3, 8, R) == EActionDisposition::Ready && R.Intentions.empty() && R.EndCursor == 3);
	BB_REQUIRE(D.ReadIntentions(Peer, 4, 8, R) == EActionDisposition::InvalidCursor && R.Intentions.empty() && R.ReleasedThrough == 3 &&
			   R.HighestEmitted == 3);
	BB_REQUIRE(D.ReadIntentions({99, 1, 1}, 0, 8, R) == EActionDisposition::Ready && R.Intentions.empty() && !R.ReleasedThrough &&
			   !R.HighestEmitted && !R.EndCursor);
	return true;
}
bool Pressure()
{
	FJournalFixture F;
	BB_REQUIRE(F.Prepare());
	auto& D = F.Data;
	D.Seeds.NextEvent = UINT64_MAX - 2;
	BB_REQUIRE(F.Begin(0, 0));
	const auto Seeds = D.Seeds;
	BB_REQUIRE(!F.Begin(0, 1) && D.Seeds == Seeds && D.ReservedCancels == 1);
	D.Tick = 99;
	D.EndInvocation(0, ERuntimeActionCancelReason::Shutdown);
	BB_REQUIRE(D.Seeds.NextEvent == UINT64_MAX && !D.ReservedCancels && D.Invocations[0].bCancelPending &&
			   D.Invocations[0].Cancel.Sequence == UINT64_MAX - 1);
	D.EndInvocation(0, ERuntimeActionCancelReason::Shutdown);
	BB_REQUIRE(D.Counters.Cancels == 1 && D.Seeds.NextEvent == UINT64_MAX);
	FRuntimeActionReply R;
	BB_REQUIRE(D.ReadIntentions(Peer, 0, 8, R) == EActionDisposition::Ready && R.Intentions.size() == 2);
	BB_REQUIRE(D.ReleaseIntentions(Peer, UINT64_MAX - 1) == EActionDisposition::Ready && !D.Invocations[0].bUsed);
	BB_REQUIRE(!F.Begin(0, 0) && D.Seeds.NextEvent == UINT64_MAX);

	FActionsTestFixture Live;
	BB_REQUIRE(Live.Prepare());
	FRuntimeMachineKey First, Second;
	BB_REQUIRE(Live.Bind(0, 1, First, Live.Ports[1].Source) && Live.Bind(0, 2, Second, Live.Ports[1].Source));
	FRuntimeActionCommand C;
	FRuntimeActionReply Reply;
	C.Kind = ERuntimeActionCommand::StartMachine;
	C.Machine = First;
	BB_REQUIRE(Live.Call(0, C, Reply) && Reply.Disposition == EActionDisposition::Ready);
	C.Machine = Second;
	BB_REQUIRE(Live.Call(0, C, Reply) && Reply.Disposition == EActionDisposition::BudgetDeferred);
	C.Kind = ERuntimeActionCommand::StopMachine;
	C.Machine = First;
	BB_REQUIRE(Live.Call(0, C, Reply) && Reply.Disposition == EActionDisposition::Ready);
	C = {};
	C.Kind = ERuntimeActionCommand::ReadIntentionsAfter;
	C.Limit = 8;
	BB_REQUIRE(Live.Call(1, C, Reply) && Reply.Disposition == EActionDisposition::Ready && Reply.Intentions.size() == 2 &&
			   Reply.Intentions[0].Kind == ERuntimeActionIntentionKind::Begin &&
			   Reply.Intentions[1].Kind == ERuntimeActionIntentionKind::Cancel);
	const auto Through = Reply.EndCursor;
	C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough;
	C.Cursor = Through;
	BB_REQUIRE(Live.Call(1, C, Reply) && Reply.Disposition == EActionDisposition::Ready);
	C = {};
	C.Kind = ERuntimeActionCommand::StartMachine;
	C.Machine = Second;
	BB_REQUIRE(Live.Call(0, C, Reply) && Reply.Disposition == EActionDisposition::Ready);
	return true;
}
bool Lifetime()
{
	FJournalFixture F;
	BB_REQUIRE(F.Prepare());
	auto& D = F.Data;
	BB_REQUIRE(F.Begin(0, 0));
	D.Invocations[0].bResultReady = D.Invocations[0].bSucceeded = true;
	BB_REQUIRE(D.ReleaseIntentions(Peer, 1) == EActionDisposition::Ready);
	D.CollectInvocation(0);
	BB_REQUIRE(D.Invocations[0].bUsed && D.Invocations[0].bActive && D.Invocations[0].bResultReady);
	D.EndInvocation(0, ERuntimeActionCancelReason::Transition);
	BB_REQUIRE(!D.Invocations[0].bUsed && D.Bindings(0)[0] == NoActionIndex && !D.Counters.Cancels && !D.ReservedCancels);
	BB_REQUIRE(F.Begin(0, 0));
	D.EndInvocation(0, ERuntimeActionCancelReason::Stopped);
	const auto Old = D.Invocations[0].Key;
	++D.Machines[0].Observation.Key.Id;
	++D.Machines[0].Observation.Key.Incarnation;
	D.BindingInvocations[0] = 2;
	BB_REQUIRE(D.ReleaseIntentions(Peer, D.Sources[0].Highest) == EActionDisposition::Ready && !D.Invocations[0].bUsed &&
			   D.BindingInvocations[0] == 2 && D.Find(Old.Machine) == NoActionIndex);
	D.BindingInvocations[0] = NoActionIndex;
	BB_REQUIRE(F.Begin(0, 0));
	D.Sources[0].bClosed = true;
	D.bStopping = true;
	D.EndInvocation(0, ERuntimeActionCancelReason::Shutdown);
	D.DropClosedSource(0);
	BB_REQUIRE(D.Begins[0].bUsed && D.Invocations[0].bCancelPending && !D.Counters.DisconnectDiscards);
	D.bStopping = false;
	D.DropClosedSource(0);
	BB_REQUIRE(!D.Begins[0].bUsed && !D.Invocations[0].bUsed && D.Counters.DisconnectDiscards == 2 &&
			   D.Sources[0].Released == D.Sources[0].Highest);
	D.Machines[0].bUsed = false;
	BB_REQUIRE(D.Source({40, 1, 2}, true) == 0 && D.Sources[0].Key == FAgentSourceKey{40, 1, 2});

	FActionsTestFixture Live;
	BB_REQUIRE(Live.Prepare());
	FRuntimeMachineKey Machine;
	BB_REQUIRE(Live.Bind(0, 1, Machine, Live.Ports[1].Source));
	FRuntimeActionCommand C;
	C.Kind = ERuntimeActionCommand::StartMachine;
	C.Machine = Machine;
	FRuntimeActionReply Reply;
	BB_REQUIRE(Live.Call(0, C, Reply) && Reply.Disposition == EActionDisposition::Ready);
	BB_REQUIRE(Live.Runtime.Stop() == ERuntimeStatus::Ready);
	std::array<FRuntimeActionIntention, 4> Rows;
	FRuntimeActionIntention Untouched;
	Untouched.Sequence = 77;
	Rows.fill(Untouched);
	const auto Previous = Rows;
	std::size_t Count = 88;
	BB_REQUIRE(Live.Runtime.CopyActionIntentionJournal(Live.Owner, std::span{Rows}.first(1), Count) == ERuntimeStatus::CapacityExceeded &&
			   Rows == Previous && Count == 88);
	auto Alias = [&]<class T>(T& OverlappingCount)
	{
		if constexpr (std::is_same_v<T, std::size_t>)
		{
			return Live.Runtime.CopyActionIntentionJournal(Live.Owner, Rows, OverlappingCount) == ERuntimeStatus::InvalidConfiguration &&
				   Rows == Previous;
		}
		return true;
	};
	BB_REQUIRE(Alias(Rows[0].Sequence));
	BB_REQUIRE(Live.Runtime.CopyActionIntentionJournal(Live.Owner, Rows, Count) == ERuntimeStatus::Ready && Count == 2 &&
			   Rows[0].Kind == ERuntimeActionIntentionKind::Begin && Rows[1].Kind == ERuntimeActionIntentionKind::Cancel &&
			   Rows[0].Sequence < Rows[1].Sequence && Rows[1].Reason == ERuntimeActionCancelReason::Shutdown);
	const auto Preserved = Rows;
	BB_REQUIRE(Live.Runtime.CopyActionIntentionJournal(Live.Owner, Rows, Count) == ERuntimeStatus::Ready && Count == 2 &&
			   Rows == Preserved);
	return true;
}
bool Hot()
{
	FJournalFixture F;
	BB_REQUIRE(F.Prepare());
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Worker(
		[&]
		{
			Good = Probe::Calibrate();
			const auto Calibration = Support::FFallibleAllocation::AllocationAttempts();
			{
				Support::FAllocationFailureScope Fail(0);
				auto* Value = Support::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !Value && Support::FFallibleAllocation::AllocationAttempts() == Calibration + 1;
				Support::FFallibleAllocation::Free(Value, alignof(std::max_align_t));
			}
			const auto Before = Support::FFallibleAllocation::AllocationAttempts();
			{
				Support::FAllocationFailureScope Fail(0);
				Probe::Begin();
				for (std::size_t Index = 0; Index < 1000; ++Index)
				{
					Good &= F.Begin(0, 0);
					FRuntimeActionReply R;
					Good &= F.Data.ReadIntentions(Peer, F.Data.Sources[0].Released, 8, R) == EActionDisposition::Ready &&
							R.Intentions.size() == 1;
					F.Data.EndInvocation(0, ERuntimeActionCancelReason::Stopped);
					Good &= F.Data.ReadIntentions(Peer, F.Data.Sources[0].Released, 8, R) == EActionDisposition::Ready &&
							R.Intentions.size() == 2 && F.Data.ReleaseIntentions(Peer, R.EndCursor) == EActionDisposition::Ready &&
							!F.Data.Invocations[0].bUsed;
				}
				NewCalls = Probe::End();
			}
			Attempts = Support::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Worker.join();
	BB_REQUIRE(Good && !Attempts && !NewCalls);
	return true;
}
} // namespace
int main(int Argc, char** Argv)
{
	if (Argc != 2)
	{
		return 2;
	}
	const std::string_view Case = Argv[1];
	if (Case == "journal")
	{
		return Journal() ? 0 : 1;
	}
	if (Case == "pressure")
	{
		return Pressure() ? 0 : 1;
	}
	if (Case == "lifetime")
	{
		return Lifetime() ? 0 : 1;
	}
	if (Case == "hot")
	{
		return Hot() ? 0 : 1;
	}
	return 2;
}
