#include "RuntimeHfsmProgramCodec.h"
#include <bit>
#include <limits>

namespace Nexus::AIRuntime::RuntimeActionsTrusted
{
namespace
{
const FRuntimeOwnedHfsmTask& Task(const FRuntimeHfsmCallbackContext& Context, std::uint32_t Binding) noexcept
{
	return Context.Tasks[Context.Bindings[Binding]];
}
void Append(FRuntimeHfsmCallbackContext& Context, ERuntimeDeferredAction Kind, std::uint32_t Binding, std::uint32_t Invocation) noexcept
{
	NEXUS_CHECKF(Context.OperationCount < Context.Operations.size(), "Reserved HFSM operation capacity exhausted");
	Context.Operations[Context.OperationCount++] = {Kind, Binding, Invocation};
}
}
void Enter(void* Host, const HFSM::FHfsmTaskArgs& Args) noexcept
{
	auto& Context = *static_cast<FRuntimeHfsmCallbackContext*>(Host);
	if (Task(Context, Args.Binding).Kind == ERuntimeHfsmTask::ExternalAction)
	{
		Append(Context, ERuntimeDeferredAction::Begin, Args.Binding, UINT32_MAX);
		Context.BindingState[Args.Binding] = {};
		Context.BindingState[Args.Binding].bActive = true;
	}
}
HFSM::FHfsmTaskResult Tick(void* Host, const HFSM::FHfsmTaskArgs& Args) noexcept
{
	auto& Context = *static_cast<FRuntimeHfsmCallbackContext*>(Host);
	const auto& Definition = Task(Context, Args.Binding);
	switch (Definition.Kind)
	{
	case ERuntimeHfsmTask::ImmediateSuccess: return {HFSM::EHfsmTaskStatus::Succeeded, 0};
	case ERuntimeHfsmTask::ImmediateFailure: return {HFSM::EHfsmTaskStatus::Failed, 0};
	case ERuntimeHfsmTask::WaitEvent:
		return (Args.Events & Definition.Events) ? HFSM::FHfsmTaskResult{HFSM::EHfsmTaskStatus::Succeeded, 0} : HFSM::FHfsmTaskResult{HFSM::EHfsmTaskStatus::Waiting, Definition.Events};
	case ERuntimeHfsmTask::ExternalAction:
	{
		auto& Binding = Context.BindingState[Args.Binding];
		if (Binding.bResultReady)
		{
			Binding.bConsumed = true;
			return {Binding.bSucceeded ? HFSM::EHfsmTaskStatus::Succeeded : HFSM::EHfsmTaskStatus::Failed, 0};
		}
		return {HFSM::EHfsmTaskStatus::Waiting, ActionCompletionEvent};
	}
	}
	return {HFSM::EHfsmTaskStatus::Failed, 0};
}
void Exit(void* Host, const HFSM::FHfsmTaskArgs& Args, HFSM::EHfsmExitReason) noexcept
{
	auto& Context = *static_cast<FRuntimeHfsmCallbackContext*>(Host);
	if (Task(Context, Args.Binding).Kind != ERuntimeHfsmTask::ExternalAction) { return; }
	auto& Binding = Context.BindingState[Args.Binding];
	if (Binding.bActive && Binding.Invocation != UINT32_MAX) { Append(Context, ERuntimeDeferredAction::End, Args.Binding, Binding.Invocation); }
	Binding.bActive = false;
}
bool Guard(const void* Host, const HFSM::FHfsmGuardArgs& Args) noexcept
{
	const auto& Context = *static_cast<const FRuntimeHfsmCallbackContext*>(Host);
	NEXUS_CHECKF(Args.Guard < Context.Guards.size() && Args.Guard < 32, "HFSM guard identity exceeds prepared context");
	Context.GuardsUsed |= std::uint32_t{1} << Args.Guard;
	return Context.Guards[Args.Guard].Value;
}
}

namespace Nexus::AIRuntime::RuntimeHfsmCanonical
{
namespace
{
constexpr std::uint32_t Magic = 0x50464841;
void Put(std::span<std::byte> Bytes, std::size_t& Position, std::uint64_t Value, std::size_t Count) noexcept
{
	for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Position++] = std::byte(Value >> (Index * 8)); }
}
std::uint64_t Get(std::span<const std::byte> Bytes, std::size_t& Position, std::size_t Count) noexcept
{
	std::uint64_t Value = 0;
	for (std::size_t Index = 0; Index < Count; ++Index) { Value |= std::uint64_t(std::to_integer<unsigned char>(Bytes[Position++])) << (Index * 8); }
	return Value;
}
}
bool Overlap(const void* A, std::size_t ABytes, const void* B, std::size_t BBytes) noexcept
{
	if (!ABytes || !BBytes) { return false; }
	const auto First = reinterpret_cast<std::uintptr_t>(A), Second = reinterpret_cast<std::uintptr_t>(B);
	const auto Maximum = (std::numeric_limits<std::uintptr_t>::max)();
	if (!A || !B || ABytes > Maximum - First || BBytes > Maximum - Second) { return true; }
	return First < Second + BBytes && Second < First + ABytes;
}
void Encode(const FRuntimeHfsmProgramInput& Input, std::span<std::byte> Bytes) noexcept
{
	std::size_t Position = 0;
	const auto Conditions = Input.Conditions ? Input.Conditions->GetCanonicalBytes() : std::span<const std::byte>{};
	Put(Bytes, Position, Magic, 4); Put(Bytes, Position, 1, 2); Put(Bytes, Position, 0, 2); Put(Bytes, Position, Bytes.size(), 4);
	Put(Bytes, Position, Input.Key.Id, 8); Put(Bytes, Position, Input.Key.Revision, 8);
	Put(Bytes, Position, Input.States.size(), 4); Put(Bytes, Position, Input.Bindings.size(), 4); Put(Bytes, Position, Input.Tasks.size(), 4);
	Put(Bytes, Position, Input.Transitions.size(), 4); Put(Bytes, Position, Input.Guards.size(), 4); Put(Bytes, Position, Conditions.size(), 4);
	Put(Bytes, Position, 0, 8); Put(Bytes, Position, 0, 4);
	for (const auto& Value : Input.States)
	{
		Put(Bytes, Position, Value.Parent, 4); Put(Bytes, Position, Value.InitialChild, 4); Put(Bytes, Position, Value.FirstBinding, 4);
		Put(Bytes, Position, Value.BindingCount, 4); Put(Bytes, Position, static_cast<unsigned>(Value.Completion), 1); Put(Bytes, Position, 0, 3);
	}
	for (const auto& Value : Input.Bindings) { Put(Bytes, Position, Value.Task, 4); }
	for (const auto& Value : Input.Tasks)
	{
		Put(Bytes, Position, static_cast<unsigned>(Value.Kind), 1); Put(Bytes, Position, Value.Parameters.size(), 1); Put(Bytes, Position, 0, 2);
		Put(Bytes, Position, Value.Action, 8); Put(Bytes, Position, Value.Events, 8);
		for (const auto Byte : Value.Parameters) { Put(Bytes, Position, std::to_integer<unsigned char>(Byte), 1); }
		for (std::size_t Index = Value.Parameters.size(); Index < ActionParameterBytes; ++Index) { Put(Bytes, Position, 0, 1); }
	}
	for (const auto& Value : Input.Transitions)
	{
		Put(Bytes, Position, Value.Source, 4); Put(Bytes, Position, Value.Target, 4); Put(Bytes, Position, static_cast<unsigned>(Value.Trigger), 1);
		Put(Bytes, Position, 0, 3); Put(Bytes, Position, Value.EventMask, 8); Put(Bytes, Position, Value.Guard, 4);
		Put(Bytes, Position, std::bit_cast<std::uint32_t>(Value.Priority), 4);
	}
	for (const auto& Value : Input.Guards) { Put(Bytes, Position, Value.Program, 8); }
	for (const auto Byte : Conditions) { Put(Bytes, Position, std::to_integer<unsigned char>(Byte), 1); }
	NEXUS_CHECKF(Position == Bytes.size(), "HFSM canonical size differs from its measured envelope");
}
FRuntimeHfsmProgramDiagnostic Parse(std::span<const std::byte> Bytes, const FRuntimeHfsmProgramLimits& Limits, FDecoded& Out) noexcept
{
	const auto Corrupt = [] { return FRuntimeHfsmProgramDiagnostic{ERuntimeHfsmProgramStatus::CorruptData, {}, {}}; };
	if (Bytes.size() < HeaderBytes || Bytes.size() > Limits.MaxCanonicalBytes) { return Corrupt(); }
	std::size_t Position = 0;
	if (Get(Bytes, Position, 4) != Magic) { return Corrupt(); }
	if (Get(Bytes, Position, 2) != 1) { return {ERuntimeHfsmProgramStatus::UnsupportedVersion, {}, {}}; }
	if (Get(Bytes, Position, 2) || Get(Bytes, Position, 4) != Bytes.size()) { return Corrupt(); }
	const FRuntimeHfsmProgramKey Key{Get(Bytes, Position, 8), Get(Bytes, Position, 8)};
	const auto States = Get(Bytes, Position, 4), Bindings = Get(Bytes, Position, 4), Tasks = Get(Bytes, Position, 4);
	const auto Transitions = Get(Bytes, Position, 4), Guards = Get(Bytes, Position, 4), Conditions = Get(Bytes, Position, 4);
	if (Get(Bytes, Position, 8) || Get(Bytes, Position, 4) || States > 64 || Bindings > 64 || Tasks > 64 || Transitions > 128 || Guards > 32 || Conditions > 128 * 1024)
	{
		return Corrupt();
	}
	const auto Expected = HeaderBytes + States * StateBytes + Bindings * BindingBytes + Tasks * TaskBytes + Transitions * TransitionBytes + Guards * GuardBytes + Conditions;
	if (Expected != Bytes.size()) { return Corrupt(); }
	for (std::size_t Index = 0; Index < States; ++Index)
	{
		auto& Value = Out.States[Index];
		Value.Parent = static_cast<std::uint32_t>(Get(Bytes, Position, 4)); Value.InitialChild = static_cast<std::uint32_t>(Get(Bytes, Position, 4));
		Value.FirstBinding = static_cast<std::uint32_t>(Get(Bytes, Position, 4)); Value.BindingCount = static_cast<std::uint32_t>(Get(Bytes, Position, 4));
		Value.Completion = static_cast<HFSM::EHfsmCompletionPolicy>(Get(Bytes, Position, 1));
		if (Get(Bytes, Position, 3) || Value.Completion > HFSM::EHfsmCompletionPolicy::Any) { return Corrupt(); }
	}
	for (std::size_t Index = 0; Index < Bindings; ++Index) { Out.Bindings[Index].Task = static_cast<std::uint32_t>(Get(Bytes, Position, 4)); }
	for (std::size_t Index = 0; Index < Tasks; ++Index)
	{
		auto& Value = Out.Tasks[Index];
		Value.Kind = static_cast<ERuntimeHfsmTask>(Get(Bytes, Position, 1)); const auto Count = Get(Bytes, Position, 1);
		if (Get(Bytes, Position, 2) || Value.Kind > ERuntimeHfsmTask::ExternalAction || Count > ActionParameterBytes) { return Corrupt(); }
		Value.Action = Get(Bytes, Position, 8); Value.Events = Get(Bytes, Position, 8);
		Value.Parameters = Bytes.subspan(Position, Count);
		for (std::size_t Tail = Count; Tail < ActionParameterBytes; ++Tail)
		{
			if (Bytes[Position + Tail] != std::byte{0}) { return Corrupt(); }
		}
		Position += ActionParameterBytes;
	}
	for (std::size_t Index = 0; Index < Transitions; ++Index)
	{
		auto& Value = Out.Transitions[Index];
		Value.Source = static_cast<std::uint32_t>(Get(Bytes, Position, 4)); Value.Target = static_cast<std::uint32_t>(Get(Bytes, Position, 4));
		Value.Trigger = static_cast<HFSM::EHfsmTrigger>(Get(Bytes, Position, 1));
		if (Get(Bytes, Position, 3) || Value.Trigger > HFSM::EHfsmTrigger::Failure) { return Corrupt(); }
		Value.EventMask = Get(Bytes, Position, 8); Value.Guard = static_cast<std::uint32_t>(Get(Bytes, Position, 4));
		Value.Priority = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(Get(Bytes, Position, 4)));
	}
	for (std::size_t Index = 0; Index < Guards; ++Index) { Out.Guards[Index].Program = Get(Bytes, Position, 8); }
	Out.Input.Key = Key; Out.Input.States = std::span{Out.States}.first(States); Out.Input.Bindings = std::span{Out.Bindings}.first(Bindings);
	Out.Input.Tasks = std::span{Out.Tasks}.first(Tasks); Out.Input.Transitions = std::span{Out.Transitions}.first(Transitions);
	Out.Input.Guards = std::span{Out.Guards}.first(Guards); Out.Conditions = Bytes.subspan(Position, Conditions);
	return {};
}
}
