#include "RuntimeActionsTestSupport.h"
namespace Nexus::AIRuntime::Tests
{
bool ActionsPreparation()
{
	FActionsTestFixture F; RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> Catalog;
	BB_REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(F.Config.HfsmPrograms, false, false, Catalog) == EHfsmProgramPublicationStatus::Ready);
	std::size_t Bytes = 0; const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(FRuntimeActionsState::Measure(F.Config.Actions, Bytes) == ERuntimeStatus::Ready && Bytes && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FRuntimeActionsState State; const auto Start = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(State.Prepare(F.Config.Actions, 1, 1, Catalog, {}, {9, 8, 7, 6}) == ERuntimeStatus::Ready);
	const auto Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start;
	for (std::uint64_t I = 0; I < Sites; ++I)
	{
		RuntimeSupport::FAllocationFailureScope Fail(I);
		BB_REQUIRE(State.Prepare(F.Config.Actions, 1, 1, Catalog, {}) == ERuntimeStatus::AllocationFailure && State.GetSeeds().NextMachine == 9 && State.IsPristine());
	}
	auto Exact = F.Config.Actions; Exact.MaxReservedBytes = Bytes;
	BB_REQUIRE(State.Prepare(Exact, 1, 1, Catalog, {}, {UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX}) == ERuntimeStatus::Ready);
	Exact.MaxReservedBytes = Bytes - 1; std::size_t Sentinel = 123;
	BB_REQUIRE(FRuntimeActionsState::Measure(Exact, Sentinel) == ERuntimeStatus::CapacityExceeded && Sentinel == 123 && State.GetSeeds().NextEvent == UINT64_MAX);
	std::printf("Actions service payload=%zu fault sites=%llu\n", Bytes, static_cast<unsigned long long>(Sites)); return true;
}
bool ActionsLifecycle()
{
	FActionsTestFixture F; BB_REQUIRE(F.Prepare()); FRuntimeMachineKey Machine;
	BB_REQUIRE(F.Bind(0, 1, Machine, F.Ports[1].Source));
	FRuntimeActionCommand C; FRuntimeActionReply R; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = Machine;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready && R.Machine.bRunning);
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter;
	BB_REQUIRE(F.Call(1, C, R) && R.Intentions.size() == 1); const auto Begin = R.Intentions[0];
	BB_REQUIRE(Begin.Kind == ERuntimeActionIntentionKind::Begin && Begin.Destination == F.Ports[1].Source && Begin.Action == 2401);
	BB_REQUIRE(F.Call(1, C, R) && R.Intentions.size() == 1 && R.Intentions[0] == Begin);
	C = {}; C.Kind = ERuntimeActionCommand::CompleteAction; C.Invocation = Begin.Invocation;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Forbidden);
	BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Ready);
	BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::StaleInvocation);
	C = {}; C.Kind = ERuntimeActionCommand::StopMachine; C.Machine = Machine;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter;
	BB_REQUIRE(F.Call(1, C, R) && R.Intentions.size() == 1 && R.Intentions[0] == Begin);
	C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; C.Cursor = Begin.Sequence; BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Ready);
	C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; C.Cursor = 0; BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::HistoryReleased);
	C.Cursor = Begin.Sequence; BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Ready && R.Intentions.empty());
	return true;
}
bool ActionsPressure()
{
	FActionsTestFixture F; BB_REQUIRE(F.Prepare()); FRuntimeMachineKey A, B;
	BB_REQUIRE(F.Bind(0, 1, A) && F.Bind(0, 2, B)); FRuntimeActionReply R; FRuntimeActionCommand C;
	C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = A; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C.Machine = B; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::BudgetDeferred && !R.Machine.bRunning);
	C.Kind = ERuntimeActionCommand::StopMachine; C.Machine = A; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; BB_REQUIRE(F.Call(0, C, R) && R.Intentions.size() == 2);
	const auto Begin = R.Intentions[0], Cancel = R.Intentions[1]; BB_REQUIRE(Cancel.Kind == ERuntimeActionIntentionKind::Cancel && Cancel.Invocation == Begin.Invocation && Cancel.Reason == ERuntimeActionCancelReason::Stopped);
	C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; C.Cursor = Cancel.Sequence; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = B; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::ReplaceMachine; C.Machine = B; C.Program = {24, 999}; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::UnknownProgram);
	C.Kind = ERuntimeActionCommand::ReadMachine; BB_REQUIRE(F.Call(0, C, R) && R.Machine.bRunning && R.Machine.Key == B);
	BB_REQUIRE(F.Runtime.Stop() == ERuntimeStatus::Ready);
	std::array<FRuntimeActionIntention, 4> History; std::size_t Count = 0;
	BB_REQUIRE(F.Runtime.CopyActionIntentionJournal(F.Owner, History, Count) == ERuntimeStatus::Ready && Count == 2 && History[1].Reason == ERuntimeActionCancelReason::Shutdown);
	return true;
}
bool ActionsIdentity()
{
	FActionsTestFixture F; BB_REQUIRE(F.Prepare()); auto& Service = *FRuntimeAgentTestAccess::Get(F.Runtime).Actions;
	BB_REQUIRE(Service.SetSeeds({UINT64_MAX - 1, 1, UINT64_MAX - 1, UINT64_MAX - 2}) == ERuntimeStatus::Ready);
	FRuntimeMachineKey A; BB_REQUIRE(F.Bind(0, 1, A)); FRuntimeActionCommand C; FRuntimeActionReply R;
	C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = A; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	BB_REQUIRE(Service.GetSeeds().NextInvocation == UINT64_MAX && Service.GetSeeds().NextEvent == UINT64_MAX - 1);
	C.Kind = ERuntimeActionCommand::StopMachine; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready && Service.GetSeeds().NextEvent == UINT64_MAX);
	C = {}; C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; C.Cursor = UINT64_MAX - 1; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = A; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::IdentityExhausted);
	return true;
}
bool ActionsHot()
{
	bool Good = false; std::size_t NewCalls = 99; std::uint64_t Attempts = 99;
	std::thread Thread([&]
	{
		FActionsTestFixture F; if (!F.Prepare()) { return; } FRuntimeMachineKey A; if (!F.Bind(0, 1, A)) { return; }
		Good = AITransport::Tests::AllocationProbe::Calibrate(); const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		{
			RuntimeSupport::FAllocationFailureScope Fail(0); AITransport::Tests::AllocationProbe::Begin();
			std::uint64_t Cursor = 0;
			for (std::uint64_t I = 0; I < 1000 && Good; ++I)
			{
				FRuntimeActionCommand C; FRuntimeActionReply R; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = A;
				Good &= F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready;
				C.Kind = ERuntimeActionCommand::StopMachine; Good &= F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready;
				C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; C.Cursor = Cursor; Good &= F.Call(0, C, R) && R.Intentions.size() == 2;
				Cursor = R.EndCursor; C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; C.Cursor = Cursor; Good &= F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready;
			}
			Good &= F.Runtime.Stop() == ERuntimeStatus::Ready; NewCalls = AITransport::Tests::AllocationProbe::End();
		}
		Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}); Thread.join(); std::printf("Actions hot good=%d fallible=%llu new=%zu\n", Good, static_cast<unsigned long long>(Attempts), NewCalls); BB_REQUIRE(Good && !Attempts && !NewCalls); return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests; if (Argc != 2) { return 2; } const std::string_view C = Argv[1];
	return (C == "preparation" ? ActionsPreparation() : C == "lifecycle" ? ActionsLifecycle() : C == "pressure" ? ActionsPressure() : C == "identity" ? ActionsIdentity() : C == "hot" ? ActionsHot() : false) ? 0 : 1;
}
