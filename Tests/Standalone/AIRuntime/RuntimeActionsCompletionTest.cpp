#include "RuntimeActionsTestSupport.h"
namespace Nexus::AIRuntime::Tests
{
FRuntimeHfsmProgramLease CompletionProgram(bool Inflated)
{
	std::array<HFSM::FHfsmState, 5> States{};
	std::array<HFSM::FHfsmTaskBinding, 64> Bindings{};
	for (auto& B : Bindings) { B.Task = 0; }
	if (Inflated)
	{
		States[0] = {HFSM::FHfsmLimits::InvalidId, 1, 0, 0};
		for (std::uint32_t I = 1; I < 5; ++I) { States[I] = {0, HFSM::FHfsmLimits::InvalidId, (I - 1) * 16, 16}; }
	}
	else { States[0] = {HFSM::FHfsmLimits::InvalidId, HFSM::FHfsmLimits::InvalidId, 0, 16}; }
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::ExternalAction, 2401, 0, {}}}};
	FRuntimeHfsmProgramLease Program;
	if (FRuntimeHfsmProgram::Prepare({{24, Inflated ? 1u : 2u}, std::span{States}.first(Inflated ? 5 : 1), std::span{Bindings}.first(Inflated ? 64 : 16), {}, Tasks, {}, {}}, {}, Program).Status != ERuntimeHfsmProgramStatus::Ready) { return {}; }
	return Program;
}
bool PrepareReservationSources(FActionsTestFixture& F, std::uint32_t Sources)
{
	F.Config.Actions.bHfsmEnabled = false; F.Config.HfsmPrograms.bEnabled = false;
	F.Config.Actions.bReservationsEnabled = true; F.Config.Actions.MaxSources = Sources; F.Config.Admission.MaxStreams = 3;
	const std::array<Reservations::FReservationResourceDefinition, 2> Definitions{{{{1, 1}, 1}, {{1, 2}, 2}}};
	BB_REQUIRE(FRuntimeReservationResources::Prepare(Definitions, {}, F.Config.Actions.Resources) == ERuntimeReservationResourceStatus::Ready);
	BB_REQUIRE(F.Runtime.Prepare(F.Config) == ERuntimeStatus::Ready && F.Runtime.Start(F.Owner) == ERuntimeStatus::Ready);
	BB_REQUIRE(F.Ports[0].Prepare(F.Runtime, F.Owner, 10) && F.Ports[1].Prepare(F.Runtime, F.Owner, 20)); return true;
}
bool ReservationSourceCapacity()
{
	{
		FActionsTestFixture F; BB_REQUIRE(PrepareReservationSources(F, 1)); FAgentRegistrationResult A, B;
		BB_REQUIRE(F.Runtime.RegisterAgent(F.Owner, {F.Ports[0].Source, 1}, A) == ERuntimeStatus::Ready && F.Runtime.RegisterAgent(F.Owner, {F.Ports[1].Source, 1}, B) == ERuntimeStatus::Ready);
		FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::Claim; C.Subject = B.Key; C.Resource = {1, 999}; C.LeaseTicks = 700; FRuntimeActionReply R;
		BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::InvalidValue);
		C.Resource = {1, 2}; C.Subject = A.Key; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
		C.Subject = B.Key; BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Capacity);
		F.Ports[0].Producer.RequestClose(); BB_REQUIRE(F.Step());
		BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Ready);
	}
	{
		FActionsTestFixture F; BB_REQUIRE(PrepareReservationSources(F, 2)); FActionsTestPort Third;
		BB_REQUIRE(Third.Prepare(F.Runtime, F.Owner, 30)); FAgentRegistrationResult A, B, D;
		BB_REQUIRE(F.Runtime.RegisterAgent(F.Owner, {F.Ports[0].Source, 1}, A) == ERuntimeStatus::Ready && F.Runtime.RegisterAgent(F.Owner, {F.Ports[1].Source, 1}, B) == ERuntimeStatus::Ready && F.Runtime.RegisterAgent(F.Owner, {Third.Source, 1}, D) == ERuntimeStatus::Ready);
		FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::Claim; C.Subject = A.Key; C.Resource = {1, 1}; C.LeaseTicks = 700; FRuntimeActionReply R;
		BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
		C.Subject = B.Key; BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Capacity && R.ReservationStatus == Reservations::EReservationStatus::Full);
		C.Subject = D.Key; C.Resource = {1, 2}; BB_REQUIRE(Third.Send(C) && F.Step() && Third.Receive(R) && R.Disposition == EActionDisposition::Ready);
		C.Subject = B.Key; BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EActionDisposition::Capacity);
	}
	{
		FActionsTestFixture F; F.Config.Admission.MaxStreams = 3; BB_REQUIRE(F.Prepare()); FActionsTestPort Third;
		BB_REQUIRE(Third.Prepare(F.Runtime, F.Owner, 30)); FRuntimeMachineKey Old, Replacement;
		BB_REQUIRE(F.Bind(0, 1, Old, F.Ports[1].Source)); F.Ports[1].Producer.RequestClose(); BB_REQUIRE(F.Step());
		FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::RemoveMachine; C.Machine = Old; FRuntimeActionReply R;
		BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready && F.Bind(0, 2, Replacement, Third.Source));
	}
	return true;
}
bool CompletionSingleSlot()
{
	FActionsTestFixture F; F.Config.Actions.MaxMachines = F.Config.Actions.MaxMachinesPerSource = F.Config.Actions.MaxInvocations = F.Config.Actions.MaxInvocationsPerSource = 1;
	BB_REQUIRE(F.Prepare()); FRuntimeMachineKey M; BB_REQUIRE(F.Bind(0, 1, M)); FRuntimeActionCommand C; FRuntimeActionReply R;
	C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = M; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; BB_REQUIRE(F.Call(0, C, R) && R.Intentions.size() == 1); const auto Begin = R.Intentions[0];
	C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; C.Cursor = Begin.Sequence; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::ReadCounters; BB_REQUIRE(F.Call(0, C, R)); const auto Before = R.Counters.Steps;
	C = {}; C.Kind = ERuntimeActionCommand::CompleteAction; C.Invocation = Begin.Invocation; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C = {}; C.Kind = ERuntimeActionCommand::ReadCounters; BB_REQUIRE(F.Call(0, C, R) && R.Counters.Steps > Before);
	C = {}; C.Kind = ERuntimeActionCommand::StopMachine; C.Machine = M; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	C.Kind = ERuntimeActionCommand::StartMachine; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	return true;
}
bool CompletionFullPool()
{
	FActionsTestFixture F; auto& A = F.Config.Actions;
	A.MaxMachines = 16; A.MaxMachinesPerSource = 8; A.MaxBindingsPerMachine = 64;
	A.MaxInvocations = 256; A.MaxInvocationsPerSource = A.BeginJournalPerPeer = 128; A.MaxOutputBytes = 4096;
	F.Config.MaxAgents = 16; F.Program = CompletionProgram(true); BB_REQUIRE(F.Prepare());
	const auto Inflated = F.Program, Simple = CompletionProgram(false); FHfsmProgramPublisher Publisher; FRuntimeHfsmProgramKey Key;
	BB_REQUIRE(Simple && F.Runtime.AcquireHfsmProgramPublisher(F.Owner, Publisher) == ERuntimeStatus::Ready && Publisher.TryPublish(Simple, Key) == EHfsmProgramPublicationStatus::Ready);
	std::array<std::array<FRuntimeMachineKey, 8>, 2> Machines;
	for (std::size_t P = 0; P < 2; ++P)
	{
		for (std::uint64_t I = 0; I < 8; ++I)
		{
			F.Program = I < 5 ? Inflated : Simple; BB_REQUIRE(F.Bind(P, I + 1, Machines[P][I]));
			FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = Machines[P][I]; FRuntimeActionReply R;
			BB_REQUIRE(F.Call(P, C, R) && R.Disposition == EActionDisposition::Ready);
		}
	}
	std::array<std::array<FRuntimeActionInvocationKey, 128>, 2> Invocations;
	for (std::size_t P = 0; P < 2; ++P)
	{
		std::uint64_t Cursor = 0; std::size_t Count = 0;
		while (Count < 128)
		{
			FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::ReadIntentionsAfter; C.Cursor = Cursor; FRuntimeActionReply R;
			BB_REQUIRE(F.Call(P, C, R) && R.Disposition == EActionDisposition::Ready && R.Intentions.size() == 8);
			for (const auto& V : R.Intentions) { Invocations[P][Count++] = V.Invocation; }
			Cursor = R.EndCursor; C.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; C.Cursor = Cursor; BB_REQUIRE(F.Call(P, C, R) && R.Disposition == EActionDisposition::Ready);
		}
	}
	for (std::size_t P = 0; P < 2; ++P)
	{
		for (std::size_t Batch = 0; Batch < 5; ++Batch)
		{
			for (std::size_t I = 0; I < 16; ++I)
			{
				FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::CompleteAction; C.Invocation = Invocations[P][Batch * 16 + I]; BB_REQUIRE(C.Invocation.Machine.Subject.Id <= 5 && F.Ports[P].Send(C));
			}
			BB_REQUIRE(F.Step());
			for (std::size_t I = 0; I < 16; ++I) { FRuntimeActionReply R; BB_REQUIRE(F.Ports[P].Receive(R) && R.Disposition == EActionDisposition::Ready); }
		}
	}
	for (std::size_t I = 0; I < 5; ++I) { BB_REQUIRE(F.Step()); }
	for (std::size_t P = 0; P < 2; ++P)
	{
		for (std::size_t I = 0; I < 5; ++I)
		{
			FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::ReadMachine; C.Machine = Machines[P][I]; FRuntimeActionReply R;
			BB_REQUIRE(F.Call(P, C, R) && R.Disposition == EActionDisposition::Ready && R.Machine.Disposition == EActionDisposition::Ready && R.Machine.bRunning);
		}
	}
	FRuntimeActionCommand C; C.Kind = ERuntimeActionCommand::ReplaceMachine; C.Machine = Machines[0][0]; C.Program = Simple->GetKey(); FRuntimeActionReply R;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready); const auto Replacement = R.Machine.Key;
	C = {}; C.Kind = ERuntimeActionCommand::StartMachine; C.Machine = Replacement; BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EActionDisposition::Ready);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests; if (Argc != 2) { return 2; } const std::string_view Case = Argv[1];
	return (Case == "single" ? CompletionSingleSlot() : Case == "fullpool" ? CompletionFullPool() : Case == "sources" ? ReservationSourceCapacity() : false) ? 0 : 1;
}
