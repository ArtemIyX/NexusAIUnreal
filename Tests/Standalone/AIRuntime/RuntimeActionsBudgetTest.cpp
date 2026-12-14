#include "RuntimeActionsTestSupport.h"
#include <cstdlib>

namespace Nexus::AIRuntime::Tests
{
namespace
{
ConditionVM::FConditionBundleLease BudgetConditions()
{
	using namespace ConditionVM;
	const std::array<std::uint8_t, 3> Literal{0x01, 1, 0x7f};
	const std::array<std::uint8_t, 18> Error{0x03, 0, 0, 0x80, 0x3f, 0x03, 0, 0, 0, 0, 0x2b, 0x03, 0, 0, 0, 0, 0x22, 0x7f};
	const std::array<std::uint8_t, 6> Events{0x33, 0, 0, 0, 0x80, 0x7f};
	const std::array<FConditionBundleProgramInput, 3> Programs{{
		{1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Literal}), {}, {}}},
		{2, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Error}), {}, {}}},
		{3, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Events}), {}, {}}}}};
	FConditionBundleLease Result;
	if (FConditionBundle::Prepare({{241, 1}, {}, {}, Programs}, {}, Result).Status != EConditionBundleStatus::Ready)
	{
		return {};
	}
	return Result;
}
FRuntimeHfsmProgramLease BudgetProgram(const ConditionVM::FConditionBundleLease& Conditions,
	std::uint64_t Id, std::size_t References, std::uint64_t GuardProgram = 1, std::size_t UnreferencedGuards = 0)
{
	const std::array<HFSM::FHfsmState, 1> States{{{HFSM::FHfsmLimits::InvalidId, HFSM::FHfsmLimits::InvalidId, 0, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::ImmediateSuccess}}};
	std::array<HFSM::FHfsmTransition, 3> Transitions;
	for (std::size_t Index = 0; Index < References; ++Index)
	{
		Transitions[Index] = {0, 0, HFSM::EHfsmTrigger::PerStep, 0, 0, static_cast<std::int32_t>(Index)};
	}
	std::array<FRuntimeHfsmGuardInput, 32> Guards;
	Guards.fill({GuardProgram});
	const auto GuardCount = References ? 1 : UnreferencedGuards;
	FRuntimeHfsmProgramLease Result;
	const FRuntimeHfsmProgramInput Input{{Id, 1}, States, Bindings, std::span{Transitions}.first(References), Tasks,
		std::span{Guards}.first(GuardCount), GuardCount ? Conditions : ConditionVM::FConditionBundleLease{}};
	if (FRuntimeHfsmProgram::Prepare(Input, {}, Result).Status != ERuntimeHfsmProgramStatus::Ready)
	{
		return {};
	}
	return Result;
}
FRuntimeHfsmProgramLease BranchProgram(const ConditionVM::FConditionBundleLease& Conditions, bool bEvents)
{
	const std::array<HFSM::FHfsmState, 3> States{{
		{HFSM::FHfsmLimits::InvalidId, 1},
		{0, HFSM::FHfsmLimits::InvalidId, 0, 1},
		{0, HFSM::FHfsmLimits::InvalidId, 1, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 2> Bindings{{{0}, {0}}};
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::WaitEvent, 0, std::uint64_t{1} << 62, {}}}};
	const std::array<FRuntimeHfsmGuardInput, 2> Guards{{{bEvents ? 3u : 1u}, {bEvents ? 3u : 2u}}};
	const std::array<HFSM::FHfsmTransition, 2> Transitions{{
		{1, 2, HFSM::EHfsmTrigger::PerStep, 0, 0},
		{2, 1, HFSM::EHfsmTrigger::PerStep, 0, 1}}};
	FRuntimeHfsmProgramLease Result;
	if (FRuntimeHfsmProgram::Prepare({{bEvents ? 250u : 251u, 1}, States, Bindings, Transitions, Tasks, Guards, Conditions}, {}, Result).Status != ERuntimeHfsmProgramStatus::Ready)
	{
		return {};
	}
	return Result;
}
bool PublishConditions(FActionsTestFixture& Fixture, const ConditionVM::FConditionBundleLease& Bundle)
{
	FConditionBundlePublisher Publisher;
	ConditionVM::FConditionBundleKey Key;
	return Fixture.Runtime.AcquireConditionBundlePublisher(Fixture.Owner, Publisher) == ERuntimeStatus::Ready &&
		Publisher.TryPublish(Bundle, Key) == EConditionBundlePublicationStatus::Ready && Key == Bundle->GetKey();
}
bool PublishProgram(FActionsTestFixture& Fixture, const FRuntimeHfsmProgramLease& Program)
{
	FHfsmProgramPublisher Publisher;
	FRuntimeHfsmProgramKey Key;
	return Fixture.Runtime.AcquireHfsmProgramPublisher(Fixture.Owner, Publisher) == ERuntimeStatus::Ready &&
		Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready && Key == Program->GetKey();
}
bool Bind(FActionsTestFixture& Fixture, std::size_t Port, std::uint64_t Id, FRuntimeHfsmProgramKey Program, FRuntimeMachineKey& Out)
{
	FRuntimeActionCommand Command;
	FRuntimeActionReply Reply;
	Command.Kind = ERuntimeActionCommand::RegisterSubject;
	Command.Subject.Id = Id;
	BB_REQUIRE(Fixture.Call(Port, Command, Reply) && Reply.Disposition == EActionDisposition::Ready);
	Command = {};
	Command.Kind = ERuntimeActionCommand::BindMachine;
	Command.Subject = Reply.Subject;
	Command.Program = Program;
	BB_REQUIRE(Fixture.Call(Port, Command, Reply) && Reply.Disposition == EActionDisposition::Ready);
	Out = Reply.Machine.Key;
	return true;
}
bool Start(FActionsTestFixture& Fixture, std::size_t Port, FRuntimeMachineKey Machine)
{
	FRuntimeActionCommand Command;
	FRuntimeActionReply Reply;
	Command.Kind = ERuntimeActionCommand::StartMachine;
	Command.Machine = Machine;
	return Fixture.Call(Port, Command, Reply) && Reply.Disposition == EActionDisposition::Ready && Reply.Machine.bRunning;
}
struct FFrame
{
	std::array<std::byte, 4096> Bytes;
	std::array<FRuntimeMachineObservation, 4> Machines;
	std::array<FRuntimeReservationObservation, 1> Reservations;
	FRuntimeActionsFrame Value;
	bool Read(FActionsTestFixture& Fixture)
	{
		FStagePublication Publication;
		return Fixture.Runtime.CopyStagePublication(Fixture.Owner, ActionsStageId, Bytes, Publication) == ERuntimeStatus::Ready &&
			DecodeActionsFrame(std::span{Bytes}.first(Publication.ByteCount), {Machines, Reservations}, Value) == ERuntimeStatus::Ready &&
			Value.Tick == Publication.Tick;
	}
	const FRuntimeMachineObservation* Find(FRuntimeMachineKey Key) const
	{
		for (const auto& Machine : Value.Machines)
		{
			if (Machine.Key == Key)
			{
				return &Machine;
			}
		}
		std::fprintf(stderr, "Missing expected machine %llu in published frame\n", static_cast<unsigned long long>(Key.Id));
		std::exit(1);
	}
};
bool Fairness()
{
	const auto Conditions = BudgetConditions();
	BB_REQUIRE(Conditions);
	FActionsTestFixture Fixture;
	Fixture.Program = BudgetProgram(Conditions, 242, 1);
	Fixture.Config.ConditionBundles.bEnabled = true;
	Fixture.Config.Actions.MachineStepsPerSource = Fixture.Config.Actions.MachineStepsPerTick = 1;
	BB_REQUIRE(Fixture.Program && Fixture.Prepare() && PublishConditions(Fixture, Conditions));
	std::array<FRuntimeMachineKey, 4> Keys;
	for (std::size_t Index = 0; Index < Keys.size(); ++Index)
	{
		BB_REQUIRE(Bind(Fixture, Index / 2, Index % 2 + 1, Fixture.Program->GetKey(), Keys[Index]));
		BB_REQUIRE(Start(Fixture, Index / 2, Keys[Index]));
	}
	FFrame Frame;
	BB_REQUIRE(Frame.Read(Fixture) && Frame.Value.Counters.Starts == 4);
	std::array<std::uint32_t, 4> Grants{};
	const auto InitialSteps = Frame.Value.Counters.Steps;
	BB_REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AITransport::Tests::AllocationProbe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		for (std::uint64_t Tick = 0; Tick < 12; ++Tick)
		{
			BB_REQUIRE(Fixture.Step() && Frame.Read(Fixture) && Frame.Value.Counters.Steps == InitialSteps + Tick + 1);
			std::uint32_t Granted = 0;
			for (std::size_t Index = 0; Index < Keys.size(); ++Index)
			{
				const auto* Machine = Frame.Find(Keys[Index]);
				BB_REQUIRE(Machine && Machine->bRunning);
				if (Machine->LastTick == Frame.Value.Tick)
				{
					++Grants[Index];
					++Granted;
				}
			}
			BB_REQUIRE(Granted == 1);
			if ((Tick + 1) % Keys.size() == 0)
			{
				for (const auto Count : Grants)
				{
					BB_REQUIRE(Count == (Tick + 1) / Keys.size());
				}
			}
		}
	}
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	BB_REQUIRE(Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	return true;
}
bool BudgetScenario(bool bSplitSources)
{
	const auto Conditions = BudgetConditions();
	BB_REQUIRE(Conditions);
	const auto Cheap = BudgetProgram(Conditions, 243, 1), Expensive = BudgetProgram(Conditions, 244, 2), TooLarge = BudgetProgram(Conditions, 245, 3);
	BB_REQUIRE(Cheap && Expensive && TooLarge);
	const auto Unit = Cheap->GetStats().GuardInstructions;
	BB_REQUIRE(Unit > 0 && Expensive->GetStats().GuardInstructions == 2 * Unit && TooLarge->GetStats().GuardInstructions == 3 * Unit);
	FActionsTestFixture Fixture;
	Fixture.Program = Cheap;
	Fixture.Config.ConditionBundles.bEnabled = true;
	Fixture.Config.Actions.MaxMachinesPerSource = 4;
	Fixture.Config.Actions.MachineStepsPerSource = Fixture.Config.Actions.MachineStepsPerTick = 4;
	Fixture.Config.Actions.GuardInstructionsPerTick = static_cast<std::uint32_t>(2 * Unit);
	BB_REQUIRE(Fixture.Prepare() && PublishConditions(Fixture, Conditions) && PublishProgram(Fixture, Expensive) && PublishProgram(Fixture, TooLarge));
	std::array<FRuntimeMachineKey, 4> Keys;
	const std::size_t OtherPort = bSplitSources ? 1 : 0;
	const std::array<std::size_t, 3> Ports{0, OtherPort, OtherPort};
	BB_REQUIRE(Bind(Fixture, 0, 1, Cheap->GetKey(), Keys[0]) && Bind(Fixture, OtherPort, 2, Expensive->GetKey(), Keys[1]) &&
		Bind(Fixture, OtherPort, 3, Cheap->GetKey(), Keys[2]) && Bind(Fixture, 0, 4, TooLarge->GetKey(), Keys[3]));
	FRuntimeActionCommand Command;
	Command.Kind = ERuntimeActionCommand::StartMachine;
	for (std::size_t Index = 0; Index < 3; ++Index)
	{
		Command.Machine = Keys[Index];
		BB_REQUIRE(Fixture.Ports[Ports[Index]].Send(Command));
	}
	BB_REQUIRE(Fixture.Step());
	std::array<FRuntimeActionReply, 3> Replies;
	for (std::size_t Index = 0; Index < Replies.size(); ++Index)
	{
		BB_REQUIRE(Fixture.Ports[Ports[Index]].Receive(Replies[Index]));
	}
	BB_REQUIRE(Replies[0].Disposition == EActionDisposition::Ready && Replies[0].Machine.bRunning);
	BB_REQUIRE(Replies[1].Disposition == EActionDisposition::BudgetDeferred && !Replies[1].Machine.bRunning &&
		Replies[1].Machine.ActiveLeaf == HFSM::FHfsmLimits::InvalidId && Replies[1].Machine.LastTick == 0);
	BB_REQUIRE(Replies[2].Disposition == EActionDisposition::Ready && Replies[2].Machine.bRunning);
	Command.Machine = Keys[3];
	FRuntimeActionReply Reply;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::BudgetTooSmall && !Reply.Machine.bRunning);
	BB_REQUIRE(Start(Fixture, OtherPort, Keys[1]));
	Command.Kind = ERuntimeActionCommand::StopMachine;
	Command.Machine = Keys[0];
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::Ready);
	FFrame Before, After;
	BB_REQUIRE(Before.Read(Fixture) && Before.Find(Keys[1]) && Before.Find(Keys[1])->bRunning);
	const auto Previous = *Before.Find(Keys[1]);
	BB_REQUIRE(Start(Fixture, 0, Keys[0]) && After.Read(Fixture));
	const auto* Deferred = After.Find(Keys[1]);
	BB_REQUIRE(Deferred && Deferred->Disposition == EActionDisposition::BudgetDeferred && Deferred->bRunning &&
		Deferred->LastTick == Previous.LastTick && Deferred->ActiveLeaf == Previous.ActiveLeaf && Deferred->Status == Previous.Status);
	bool Progressed = false;
	for (std::uint32_t Attempt = 0; Attempt < 4; ++Attempt)
	{
		BB_REQUIRE(Fixture.Step() && After.Read(Fixture));
		Progressed |= After.Find(Keys[1])->LastTick > Previous.LastTick;
	}
	BB_REQUIRE(After.Find(Keys[3]) && !After.Find(Keys[3])->bRunning);
	if (!Progressed)
	{
		std::fprintf(stderr, "Guard budget starvation: split=%u cost=%llu total=%u previous=%llu final=%llu tick=%llu cheapTicks=%llu/%llu disposition=%u\n",
			static_cast<unsigned>(bSplitSources), static_cast<unsigned long long>(Expensive->GetStats().GuardInstructions), Fixture.Config.Actions.GuardInstructionsPerTick,
			static_cast<unsigned long long>(Previous.LastTick), static_cast<unsigned long long>(After.Find(Keys[1])->LastTick),
			static_cast<unsigned long long>(After.Value.Tick), static_cast<unsigned long long>(After.Find(Keys[0])->LastTick),
			static_cast<unsigned long long>(After.Find(Keys[2])->LastTick), static_cast<unsigned>(After.Find(Keys[1])->Disposition));
	}
	BB_REQUIRE(Progressed);
	return true;
}
bool Budgets()
{
	return BudgetScenario(false) && BudgetScenario(true);
}
bool UnusedGuards()
{
	const auto Conditions = BudgetConditions();
	BB_REQUIRE(Conditions);
	bool Value = true;
	const auto Diagnostic = Conditions->FindProgram(2)->Evaluate({}, Value);
	BB_REQUIRE(Diagnostic.Error != ConditionVM::EConditionEvalError::None);
	FActionsTestFixture Fixture;
	Fixture.Program = BudgetProgram(Conditions, 246, 0, 2, 32);
	const auto Due = BudgetProgram(Conditions, 247, 1);
	BB_REQUIRE(Fixture.Program && Due && Fixture.Program->GetStats().Guards == 32 && Fixture.Program->GetStats().GuardInstructions == 0);
	Fixture.Config.ConditionBundles.bEnabled = true;
	Fixture.Config.Actions.GuardInstructionsPerTick = static_cast<std::uint32_t>(Due->GetStats().GuardInstructions);
	BB_REQUIRE(Fixture.Prepare() && PublishConditions(Fixture, Conditions) && PublishProgram(Fixture, Due));
	FRuntimeMachineKey Unused, Healthy;
	BB_REQUIRE(Bind(Fixture, 0, 1, Fixture.Program->GetKey(), Unused) && Bind(Fixture, 1, 1, Due->GetKey(), Healthy));
	FRuntimeActionCommand Command;
	Command.Kind = ERuntimeActionCommand::StartMachine;
	Command.Machine = Unused;
	BB_REQUIRE(Fixture.Ports[0].Send(Command));
	Command.Machine = Healthy;
	BB_REQUIRE(Fixture.Ports[1].Send(Command) && Fixture.Step());
	FRuntimeActionReply Reply;
	BB_REQUIRE(Fixture.Ports[0].Receive(Reply) && Reply.Disposition == EActionDisposition::Ready && Reply.Machine.bRunning);
	BB_REQUIRE(Fixture.Ports[1].Receive(Reply) && Reply.Disposition == EActionDisposition::Ready && Reply.Machine.bRunning);
	FFrame Frame;
	for (std::uint32_t Tick = 0; Tick < 4; ++Tick)
	{
		BB_REQUIRE(Fixture.Step() && Frame.Read(Fixture));
		BB_REQUIRE(Frame.Find(Healthy) && Frame.Find(Healthy)->LastTick == Frame.Value.Tick && Frame.Find(Healthy)->bRunning &&
			Frame.Value.Counters.GuardErrors == 0 && Frame.Find(Unused)->Disposition == EActionDisposition::Ready);
	}
	// A referenced error becomes visible only when the kernel actually consults that guard.
	FActionsTestFixture Branch;
	Branch.Program = BranchProgram(Conditions, false);
	Branch.Config.ConditionBundles.bEnabled = true;
	Branch.Config.Actions.MaxBindingsPerMachine = 2;
	Branch.Config.Actions.BeginJournalPerPeer = 2;
	BB_REQUIRE(Branch.Program && Branch.Prepare() && PublishConditions(Branch, Conditions));
	FRuntimeMachineKey Machine;
	BB_REQUIRE(Bind(Branch, 0, 1, Branch.Program->GetKey(), Machine) && Start(Branch, 0, Machine));
	BB_REQUIRE(Branch.Step() && Frame.Read(Branch) && Frame.Find(Machine)->ActiveLeaf == 2 &&
		Frame.Find(Machine)->Disposition == EActionDisposition::Ready && Frame.Value.Counters.GuardErrors == 0);
	BB_REQUIRE(Branch.Step() && Frame.Read(Branch) && Frame.Find(Machine)->ActiveLeaf == 2 &&
		Frame.Find(Machine)->Disposition == EActionDisposition::EvaluationFailed && Frame.Value.Counters.GuardErrors == 1 &&
		Frame.Find(Machine)->GuardDiagnostic.Error != ConditionVM::EConditionEvalError::None);
	return true;
}
bool QueuedWaitEvent()
{
	const std::array<HFSM::FHfsmState, 1> States{{{HFSM::FHfsmLimits::InvalidId, HFSM::FHfsmLimits::InvalidId, 0, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	constexpr auto Wake = std::uint64_t{1} << 62;
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::WaitEvent, 0, Wake, {}}}};
	FActionsTestFixture Fixture;
	BB_REQUIRE(FRuntimeHfsmProgram::Prepare({{252, 1}, States, Bindings, {}, Tasks, {}, {}}, {}, Fixture.Program).Status == ERuntimeHfsmProgramStatus::Ready);
	BB_REQUIRE(Fixture.Prepare());
	FRuntimeMachineKey Machine;
	BB_REQUIRE(Bind(Fixture, 0, 1, Fixture.Program->GetKey(), Machine));
	FRuntimeActionCommand Signal;
	FRuntimeActionReply Reply;
	Signal.Kind = ERuntimeActionCommand::SignalEvents;
	Signal.Machine = Machine;
	Signal.Events = Wake;
	BB_REQUIRE(Fixture.Call(0, Signal, Reply) && Reply.Disposition == EActionDisposition::Ready && !Reply.Machine.bRunning);
	BB_REQUIRE(Start(Fixture, 0, Machine));
	FFrame Frame;
	BB_REQUIRE(Fixture.Step() && Frame.Read(Fixture) && Frame.Find(Machine)->Status == HFSM::EHfsmStatus::Running);
	BB_REQUIRE(Fixture.Step() && Frame.Read(Fixture) && Frame.Find(Machine)->Status == HFSM::EHfsmStatus::Waiting);
	BB_REQUIRE(Fixture.Call(0, Signal, Reply) && Reply.Disposition == EActionDisposition::Ready);
	FRuntimeActionCommand Stop;
	Stop.Kind = ERuntimeActionCommand::StopMachine;
	Stop.Machine = Machine;
	BB_REQUIRE(Fixture.Call(0, Stop, Reply) && Reply.Disposition == EActionDisposition::Ready);
	BB_REQUIRE(Start(Fixture, 0, Machine) && Fixture.Step() && Frame.Read(Fixture) &&
		Frame.Find(Machine)->Status == HFSM::EHfsmStatus::Waiting);
	BB_REQUIRE(Fixture.Call(0, Stop, Reply) && Reply.Disposition == EActionDisposition::Ready);
	BB_REQUIRE(Fixture.Call(0, Signal, Reply) && Reply.Disposition == EActionDisposition::Ready && !Reply.Machine.bRunning);
	BB_REQUIRE(Start(Fixture, 0, Machine) && Fixture.Step() && Frame.Read(Fixture) &&
		Frame.Find(Machine)->Status == HFSM::EHfsmStatus::Running);
	return true;
}
bool Events()
{
	BB_REQUIRE(QueuedWaitEvent());
	const auto Conditions = BudgetConditions();
	BB_REQUIRE(Conditions);
	FActionsTestFixture Fixture;
	Fixture.Program = BranchProgram(Conditions, true);
	Fixture.Config.ConditionBundles.bEnabled = true;
	Fixture.Config.Actions.MaxBindingsPerMachine = 2;
	Fixture.Config.Actions.BeginJournalPerPeer = 2;
	BB_REQUIRE(Fixture.Program && Fixture.Prepare() && PublishConditions(Fixture, Conditions));
	FRuntimeMachineKey Machine;
	BB_REQUIRE(Bind(Fixture, 0, 1, Fixture.Program->GetKey(), Machine));
	FRuntimeActionCommand Command;
	FRuntimeActionReply Reply;
	Command.Kind = ERuntimeActionCommand::SignalEvents;
	Command.Machine = Machine;
	Command.Events = std::uint64_t{1} << 62;
	Command.ConditionEvents = 0x80000000u;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::Ready && !Reply.Machine.bRunning);
	BB_REQUIRE(Start(Fixture, 0, Machine));
	FFrame PreStart;
	BB_REQUIRE(PreStart.Read(Fixture) && PreStart.Find(Machine)->ActiveLeaf == 1);
	BB_REQUIRE(Fixture.Step() && PreStart.Read(Fixture) && PreStart.Find(Machine)->ActiveLeaf == 2);
	BB_REQUIRE(Fixture.Step() && PreStart.Read(Fixture) && PreStart.Find(Machine)->ActiveLeaf == 2);
	FRuntimeActionCommand Stop;
	Stop.Kind = ERuntimeActionCommand::StopMachine;
	Stop.Machine = Machine;
	BB_REQUIRE(Fixture.Call(0, Stop, Reply) && Reply.Disposition == EActionDisposition::Ready && Start(Fixture, 0, Machine));
	Command.ConditionEvents = 0;
	Command.Events = (std::uint64_t{1} << 31) | (std::uint64_t{1} << 62);
	FFrame Frame;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::Ready &&
		Frame.Read(Fixture) && Frame.Find(Machine)->ActiveLeaf == 1);
	Command.Events = 0;
	Command.ConditionEvents = 0x80000000u;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::Ready &&
		Frame.Read(Fixture) && Frame.Find(Machine)->ActiveLeaf == 2);
	BB_REQUIRE(Fixture.Step() && Frame.Read(Fixture) && Frame.Find(Machine)->ActiveLeaf == 2);
	Command.Events = std::uint64_t{1} << 62;
	Command.ConditionEvents = 1;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::Ready &&
		Frame.Read(Fixture) && Frame.Find(Machine)->ActiveLeaf == 2);
	Command.Events = 0;
	Command.ConditionEvents = 0x80000000u;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::Ready &&
		Frame.Read(Fixture) && Frame.Find(Machine)->ActiveLeaf == 1);
	Command.Events = ActionCompletionEvent;
	Command.ConditionEvents = 0;
	BB_REQUIRE(Fixture.Call(0, Command, Reply) && Reply.Disposition == EActionDisposition::InvalidValue &&
		Frame.Read(Fixture) && Frame.Find(Machine)->ActiveLeaf == 1 && Frame.Value.Counters.GuardErrors == 0);
	return true;
}
}
}
int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AIRuntime::Tests;
	if (ArgumentCount != 2)
	{
		return 2;
	}
	const std::string_view Case = Arguments[1];
	const bool Result = Case == "fairness" ? Fairness() : Case == "budgets" ? Budgets() :
		Case == "unusedguards" ? UnusedGuards() : Case == "events" ? Events() : false;
	if (Result)
	{
		std::printf("PASS %s\n", Arguments[1]);
	}
	return Result ? 0 : 1;
}
