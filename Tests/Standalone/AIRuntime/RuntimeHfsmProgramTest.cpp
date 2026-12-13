#include "AIRuntime/RuntimeHfsmProgram.h"
#include "RuntimeHfsmProgramCodec.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <type_traits>

using namespace Nexus::AIRuntime;
namespace HFSM = Nexus::HFSM;
namespace VM = Nexus::ConditionVM;
namespace BB = Nexus::Blackboard;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;

namespace
{
void Require(bool Value, const char* Message, int Line)
{
	if (!Value)
	{
		std::fprintf(stderr, "FAILED line %d: %s\n", Line, Message);
		std::exit(1);
	}
}
#define REQUIRE(...) Require((__VA_ARGS__), #__VA_ARGS__, __LINE__)

template <typename T> concept CHasKernel = requires(T Value) { Value.GetKernel(); };
static_assert(std::is_final_v<FRuntimeHfsmProgram>);
static_assert(!std::is_default_constructible_v<FRuntimeHfsmProgram>);
static_assert(!std::is_copy_constructible_v<FRuntimeHfsmProgram>);
static_assert(!CHasKernel<FRuntimeHfsmProgram>);
static_assert(std::is_same_v<decltype(FRuntimeHfsmTaskInput::Parameters), std::span<const std::byte>>);
static_assert(std::is_same_v<decltype(FRuntimeHfsmGuardInput::Program), std::uint64_t>);
static_assert(noexcept(FRuntimeHfsmProgram::Prepare({}, {}, std::declval<FRuntimeHfsmProgramLease&>())));
static_assert(noexcept(FRuntimeHfsmProgram::Decode({}, {}, std::declval<FRuntimeHfsmProgramLease&>())));
static_assert(noexcept(FRuntimeHfsmProgram::Measure({}, {}, std::declval<FRuntimeHfsmProgramCapacity&>())));
static_assert(noexcept(FRuntimeHfsmProgram::MeasureCanonical({}, {}, std::declval<FRuntimeHfsmProgramCapacity&>())));

constexpr auto Ready = ERuntimeHfsmProgramStatus::Ready;
constexpr auto InvalidInput = ERuntimeHfsmProgramStatus::InvalidInput;
constexpr auto CapacityExceeded = ERuntimeHfsmProgramStatus::CapacityExceeded;
constexpr auto AllocationFailure = ERuntimeHfsmProgramStatus::AllocationFailure;
constexpr auto InvalidConfiguration = ERuntimeHfsmProgramStatus::InvalidConfiguration;
constexpr std::size_t MaximumCanonicalBytes = 256 * 1024;

struct FFixture
{
	std::array<HFSM::FHfsmState, 3> States;
	std::array<HFSM::FHfsmTaskBinding, 3> Bindings{{{0}, {1}, {2}}};
	std::array<FRuntimeHfsmTaskInput, 3> Tasks;
	std::array<HFSM::FHfsmTransition, 3> Transitions;
	std::array<FRuntimeHfsmGuardInput, 2> Guards{{{7}, {7}}};
	std::array<std::byte, 3> Parameters{std::byte{0x19}, std::byte{0xa5}, std::byte{0x73}};
	FRuntimeHfsmProgramInput Input;

	void Initialize(bool bBoards = false)
	{
		std::array<BB::FBlackboardKeyDefinition, 1> Agent{{{"Enabled", BB::EBlackboardValueType::Bool, true, 1}}};
		std::array<BB::FBlackboardKeyDefinition, 1> Squad{{{"Active", BB::EBlackboardValueType::Bool, true, 2}}};
		std::array<std::uint8_t, 3> Literal{0x01, 1, 0x7f};
		std::array<std::uint8_t, 4> Board{0x10, 0, 0, 0x7f};
		BB::FBlackboardLayout Layout;
		REQUIRE(Layout.Prepare({BB::EBlackboardKind::Agent, Agent}).Error == BB::EBlackboardLayoutError::None);
		VM::FConditionBundleProgramInput Program{7, {VM::FConditionAbi::Version, VM::EConditionResultKind::Bool,
			bBoards ? std::span<const std::byte>{std::as_bytes(std::span{Board})} : std::span<const std::byte>{std::as_bytes(std::span{Literal})},
			bBoards ? std::optional{Layout.GetHash()} : std::nullopt, {}}};
		VM::FConditionBundleLease Conditions;
		REQUIRE(VM::FConditionBundle::Prepare({{91, 3}, Agent, Squad, std::span{&Program, 1}}, {}, Conditions).Status == VM::EConditionBundleStatus::Ready);
		States[0] = {HFSM::FHfsmLimits::InvalidId, 1, 0, 1};
		States[1] = {0, HFSM::FHfsmLimits::InvalidId, 1, 1};
		States[2] = {0, HFSM::FHfsmLimits::InvalidId, 2, 1};
		Tasks[0] = {ERuntimeHfsmTask::ImmediateSuccess, 0, 0, {}};
		Tasks[1] = {ERuntimeHfsmTask::ExternalAction, 0x123456789abcdef0ULL, 0, Parameters};
		Tasks[2] = {ERuntimeHfsmTask::WaitEvent, 0, std::uint64_t{1} << 62, {}};
		Transitions[0] = {1, 2, HFSM::EHfsmTrigger::PerStep, 0, 0, -3};
		Transitions[1] = {1, 2, HFSM::EHfsmTrigger::PerStep, 0, 1, 9};
		Transitions[2] = {2, 1, HFSM::EHfsmTrigger::PerStep, 0, 0, 0};
		Input = {{11, 5}, States, Bindings, Transitions, Tasks, Guards, std::move(Conditions)};
	}
};
FRuntimeHfsmProgramLease Prepare(const FRuntimeHfsmProgramInput& Input)
{
	FRuntimeHfsmProgramLease Result;
	REQUIRE(FRuntimeHfsmProgram::Prepare(Input, {}, Result).Status == Ready && Result);
	return Result;
}
bool Equal(std::span<const std::byte> First, std::span<const std::byte> Second)
{
	return std::ranges::equal(First, Second);
}
template <typename T> auto Snapshot(const T& Value)
{
	std::array<std::byte, sizeof(T)> Result;
	std::memcpy(Result.data(), &Value, sizeof(T));
	return Result;
}
FRuntimeHfsmProgramCapacity Sentinel()
{
	return {0x1122, 0x3344, 0x5566, 0x7788, 0x99aa};
}
bool Equal(const FRuntimeHfsmProgramCapacity& First, const FRuntimeHfsmProgramCapacity& Second)
{
	return First.ReservedBytes == Second.ReservedBytes && First.CanonicalBytes == Second.CanonicalBytes &&
		First.ColdScratchBytes == Second.ColdScratchBytes && First.ColdPeakBytes == Second.ColdPeakBytes &&
		First.AllocationCount == Second.AllocationCount;
}
void RejectedInput(const FRuntimeHfsmProgramInput& Input, const FRuntimeHfsmProgramLimits& Limits,
	FRuntimeHfsmProgramLease& Output, ERuntimeHfsmProgramStatus Expected)
{
	const auto* Previous = Output.get();
	const auto PreviousOutput = Snapshot(Output);
	const auto Capacity = Sentinel();
	auto Measured = Capacity;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeHfsmProgram::Measure(Input, Limits, Measured).Status == Expected && Equal(Measured, Capacity));
	REQUIRE(FRuntimeHfsmProgram::Prepare(Input, Limits, Output).Status == Expected && Output.get() == Previous);
	REQUIRE(Equal(std::as_bytes(std::span{&Output, 1}), PreviousOutput));
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == Attempts);
}
void RejectedBytes(std::span<const std::byte> Bytes, FRuntimeHfsmProgramLease& Output)
{
	const auto* Previous = Output.get();
	const auto PreviousOutput = Snapshot(Output);
	auto Capacity = Sentinel();
	const auto PreviousCapacity = Capacity;
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(Bytes, {}, Capacity).Status != Ready && Equal(Capacity, PreviousCapacity));
	REQUIRE(FRuntimeHfsmProgram::Decode(Bytes, {}, Output).Status != Ready && Output.get() == Previous);
	REQUIRE(Equal(std::as_bytes(std::span{&Output, 1}), PreviousOutput));
}
std::size_t Difference(std::span<const std::byte> First, std::span<const std::byte> Second)
{
	REQUIRE(First.size() == Second.size());
	for (std::size_t Index = 0; Index < First.size(); ++Index)
	{
		if (First[Index] != Second[Index])
		{
			return Index;
		}
	}
	REQUIRE(false);
	return 0;
}
void Preparation()
{
	FFixture Fixture;
	Fixture.Initialize();
	FRuntimeHfsmProgramCapacity Capacity;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeHfsmProgram::Measure(Fixture.Input, {}, Capacity).Status == Ready);
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	auto Program = Prepare(Fixture.Input);
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() - Attempts == Capacity.AllocationCount);
	REQUIRE(Program->GetKey() == Fixture.Input.Key && Program->GetRetainedBytes() == Capacity.ReservedBytes);
	REQUIRE(Program->GetCanonicalBytes().size() == Capacity.CanonicalBytes);
	REQUIRE(Capacity.ColdPeakBytes == Capacity.ReservedBytes + Capacity.ColdScratchBytes);
	const auto Stats = Program->GetStats();
	REQUIRE(Stats.States == 3 && Stats.Bindings == 3 && Stats.Tasks == 3 && Stats.Guards == 2 && Stats.Transitions == 3 && Stats.ExternalBindings == 1);
	REQUIRE(!Stats.bUsesBoards && Stats.GuardInstructions == 8 * 3 * Fixture.Input.Conditions->FindProgram(7)->GetInstructionCount());
	FRuntimeHfsmProgramCapacity DecodedCapacity;
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(Program->GetCanonicalBytes(), {}, DecodedCapacity).Status == Ready);
	VM::FConditionBundleCapacity ConditionCapacity;
	REQUIRE(VM::FConditionBundle::MeasureCanonical(Fixture.Input.Conditions->GetCanonicalBytes(), {}, ConditionCapacity).Status == VM::EConditionBundleStatus::Ready);
	REQUIRE(DecodedCapacity.ReservedBytes == Capacity.ReservedBytes && DecodedCapacity.CanonicalBytes == Capacity.CanonicalBytes);
	REQUIRE(DecodedCapacity.ColdScratchBytes == Capacity.ColdScratchBytes + ConditionCapacity.ReservedBytes);
	REQUIRE(DecodedCapacity.ColdPeakBytes == (std::max)(ConditionCapacity.ColdPeakBytes, ConditionCapacity.ReservedBytes + Capacity.ColdPeakBytes));
	REQUIRE(DecodedCapacity.AllocationCount == Capacity.AllocationCount + ConditionCapacity.AllocationCount);
	FRuntimeHfsmProgramLease Twin;
	const auto DecodeAttempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeHfsmProgram::Decode(Program->GetCanonicalBytes(), {}, Twin).Status == Ready);
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() - DecodeAttempts == DecodedCapacity.AllocationCount);
	REQUIRE(Equal(Twin->GetCanonicalBytes(), Program->GetCanonicalBytes()) && Twin.get() != Program.get());
	FFixture BoardFixture;
	BoardFixture.Initialize(true);
	auto BoardProgram = Prepare(BoardFixture.Input);
	REQUIRE(BoardProgram->GetStats().bUsesBoards);
	REQUIRE(BoardProgram->GetStats().GuardInstructions == 8 * 3 * BoardFixture.Input.Conditions->FindProgram(7)->GetInstructionCount());
	std::printf("factory retained=%zu canonical=%zu scratch=%zu peak=%zu sites=%zu decodePeak=%zu decodeSites=%zu\n",
		Capacity.ReservedBytes, Capacity.CanonicalBytes, Capacity.ColdScratchBytes, Capacity.ColdPeakBytes,
		Capacity.AllocationCount, DecodedCapacity.ColdPeakBytes, DecodedCapacity.AllocationCount);
}

void Canonical()
{
	FFixture Fixture;
	Fixture.Initialize();
	auto Program = Prepare(Fixture.Input);
	auto Output = Program;
	const auto Bytes = Program->GetCanonicalBytes();
	for (std::size_t Size = 0; Size < Bytes.size(); ++Size)
	{
		RejectedBytes(Bytes.first(Size), Output);
	}
	Support::FBuffer<std::byte> Mutated;
	REQUIRE(Mutated.TryResize(MaximumCanonicalBytes + 1));
	std::copy(Bytes.begin(), Bytes.end(), Mutated.begin());
	Mutated[Bytes.size()] = std::byte{0};
	RejectedBytes(std::span{Mutated}.first(Bytes.size() + 1), Output);
	const auto RejectByte = [&](std::size_t Index, std::byte Value)
	{
		std::copy(Bytes.begin(), Bytes.end(), Mutated.begin());
		Mutated[Index] = Value;
		RejectedBytes(std::span{Mutated}.first(Bytes.size()), Output);
	};
	constexpr std::size_t VersionOffset = sizeof(std::uint32_t);
	RejectByte(VersionOffset, std::byte{2});
	RejectByte(RuntimeHfsmCanonical::HeaderBytes - 1, std::byte{1});
	constexpr std::size_t HeaderCountFields = 6;
	constexpr std::size_t HeaderReservedBytes = sizeof(std::uint64_t) + sizeof(std::uint32_t);
	constexpr std::size_t CountOffset = RuntimeHfsmCanonical::HeaderBytes - HeaderReservedBytes - HeaderCountFields * sizeof(std::uint32_t);
	for (std::size_t Field = 0; Field < HeaderCountFields; ++Field)
	{
		std::copy(Bytes.begin(), Bytes.end(), Mutated.begin());
		std::fill_n(Mutated.begin() + CountOffset + Field * sizeof(std::uint32_t), sizeof(std::uint32_t), std::byte{0xff});
		RejectedBytes(std::span{Mutated}.first(Bytes.size()), Output);
	}
	Fixture.Tasks[0].Kind = ERuntimeHfsmTask::ImmediateFailure;
	auto TaskTwin = Prepare(Fixture.Input);
	RejectByte(Difference(Bytes, TaskTwin->GetCanonicalBytes()), std::byte{0xff});
	Fixture.Tasks[0].Kind = ERuntimeHfsmTask::ImmediateSuccess;
	Fixture.States[2].Completion = HFSM::EHfsmCompletionPolicy::Any;
	auto StateTwin = Prepare(Fixture.Input);
	RejectByte(Difference(Bytes, StateTwin->GetCanonicalBytes()), std::byte{0xff});
	Fixture.States[2].Completion = HFSM::EHfsmCompletionPolicy::All;
	Fixture.Transitions[2].Trigger = HFSM::EHfsmTrigger::Success;
	auto TransitionTwin = Prepare(Fixture.Input);
	RejectByte(Difference(Bytes, TransitionTwin->GetCanonicalBytes()), std::byte{0xff});
	const std::size_t TaskOffset = RuntimeHfsmCanonical::HeaderBytes + Fixture.States.size() * RuntimeHfsmCanonical::StateBytes +
		Fixture.Bindings.size() * RuntimeHfsmCanonical::BindingBytes;
	for (std::size_t Index = 0; Index < ActionParameterBytes; ++Index)
	{
		RejectByte(TaskOffset + RuntimeHfsmCanonical::TaskBytes - ActionParameterBytes + Index, std::byte{1});
	}
	RejectByte(TaskOffset + 1, std::byte{ActionParameterBytes + 1});
	RejectByte(TaskOffset + 2, std::byte{1});
	const std::size_t TransitionOffset = TaskOffset + Fixture.Tasks.size() * RuntimeHfsmCanonical::TaskBytes;
	RejectByte(TransitionOffset + 2 * RuntimeHfsmCanonical::TransitionBytes + sizeof(std::uint32_t) * 2 + 1, std::byte{1});
	std::copy(Bytes.begin(), Bytes.end(), Mutated.begin());
	Mutated[Bytes.size() - 1] = std::byte{0};
	const auto* Previous = Output.get();
	REQUIRE(FRuntimeHfsmProgram::Decode(std::span{Mutated}.first(Bytes.size()), {}, Output).Status == ERuntimeHfsmProgramStatus::ConditionFailure);
	REQUIRE(Output.get() == Previous);

	// MeasureCanonical is an envelope measurement; Decode also verifies condition semantics.
	auto Capacity = Sentinel();
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(std::span{Mutated}.first(Bytes.size()), {}, Capacity).Status == Ready);
}

void Limits()
{
	FFixture Fixture;
	Fixture.Initialize();
	auto Output = Prepare(Fixture.Input);
	FRuntimeHfsmProgramCapacity Capacity;
	REQUIRE(FRuntimeHfsmProgram::Measure(Fixture.Input, {}, Capacity).Status == Ready);
	for (int Kind = 0; Kind < 3; ++Kind)
	{
		FRuntimeHfsmProgramLimits Exact;
		if (Kind == 0) { Exact.MaxCanonicalBytes = Capacity.CanonicalBytes; }
		if (Kind == 1) { Exact.MaxPreparedBytes = Capacity.ReservedBytes; }
		if (Kind == 2) { Exact.MaxColdPeakBytes = Capacity.ColdPeakBytes; }
		FRuntimeHfsmProgramLease Control;
		REQUIRE(FRuntimeHfsmProgram::Prepare(Fixture.Input, Exact, Control).Status == Ready);
		if (Kind == 0) { --Exact.MaxCanonicalBytes; }
		if (Kind == 1) { --Exact.MaxPreparedBytes; }
		if (Kind == 2) { --Exact.MaxColdPeakBytes; }
		RejectedInput(Fixture.Input, Exact, Output, CapacityExceeded);
	}
	FRuntimeHfsmProgramCapacity DecodeCapacity;
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(Output->GetCanonicalBytes(), {}, DecodeCapacity).Status == Ready);
	FRuntimeHfsmProgramLimits DecodeLimits;
	DecodeLimits.MaxColdPeakBytes = DecodeCapacity.ColdPeakBytes;
	FRuntimeHfsmProgramLease DecodeControl;
	REQUIRE(FRuntimeHfsmProgram::Decode(Output->GetCanonicalBytes(), DecodeLimits, DecodeControl).Status == Ready);
	--DecodeLimits.MaxColdPeakBytes;
	const auto* Previous = Output.get();
	auto Measured = Sentinel();
	const auto OldMeasured = Measured;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(Output->GetCanonicalBytes(), DecodeLimits, Measured).Status == CapacityExceeded && Equal(Measured, OldMeasured));
	REQUIRE(FRuntimeHfsmProgram::Decode(Output->GetCanonicalBytes(), DecodeLimits, Output).Status == CapacityExceeded && Output.get() == Previous);
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	for (int Kind = 0; Kind < 5; ++Kind)
	{
		FRuntimeHfsmProgramLimits Small;
		if (Kind == 0) { Small.MaxStates = 2; }
		if (Kind == 1) { Small.MaxBindings = 2; }
		if (Kind == 2) { Small.MaxTasks = 2; }
		if (Kind == 3) { Small.MaxTransitions = 2; }
		if (Kind == 4) { Small.MaxGuards = 1; }
		RejectedInput(Fixture.Input, Small, Output, CapacityExceeded);
	}
	for (int Kind = 0; Kind < 9; ++Kind)
	{
		FRuntimeHfsmProgramLimits Invalid;
		if (Kind == 0) { Invalid.MaxStates = 65; }
		if (Kind == 1) { Invalid.MaxBindings = 65; }
		if (Kind == 2) { Invalid.MaxTasks = 65; }
		if (Kind == 3) { Invalid.MaxTransitions = 129; }
		if (Kind == 4) { Invalid.MaxGuards = 33; }
		if (Kind == 5) { Invalid.MaxCanonicalBytes = 0; }
		if (Kind == 6) { Invalid.MaxPreparedBytes = 0; }
		if (Kind == 7) { Invalid.MaxColdPeakBytes = 0; }
		if (Kind == 8) { Invalid.MaxStates = 0; }
		RejectedInput(Fixture.Input, Invalid, Output, InvalidConfiguration);
	}
	Fixture.Tasks[1].Events = ActionCompletionEvent;
	RejectedInput(Fixture.Input, {}, Output, InvalidInput);
	Fixture.Tasks[1].Events = 0;
	Fixture.Transitions[2].EventMask = ActionCompletionEvent;
	RejectedInput(Fixture.Input, {}, Output, InvalidInput);
	Fixture.Transitions[2].EventMask = 0;
	Fixture.Tasks[2].Events = 0;
	RejectedInput(Fixture.Input, {}, Output, InvalidInput);
	Fixture.Tasks[2].Events = std::uint64_t{1} << 62;
	Fixture.Tasks[1].Action = 0;
	RejectedInput(Fixture.Input, {}, Output, InvalidInput);
	Fixture.Tasks[1].Action = 1;
	std::array<std::byte, ActionParameterBytes + 1> TooManyParameters{};
	Fixture.Tasks[1].Parameters = TooManyParameters;
	RejectedInput(Fixture.Input, {}, Output, InvalidInput);
	Fixture.Tasks[1].Parameters = Fixture.Parameters;
	Fixture.Guards[1].Program = 999;
	RejectedInput(Fixture.Input, {}, Output, ERuntimeHfsmProgramStatus::ConditionFailure);
	Fixture.Guards[1].Program = 7;
	Fixture.Tasks[1].Kind = static_cast<ERuntimeHfsmTask>(0xff);
	RejectedInput(Fixture.Input, {}, Output, InvalidInput);
	Fixture.Tasks[1].Kind = ERuntimeHfsmTask::ExternalAction;
	auto MissingConditions = Fixture.Input;
	MissingConditions.Conditions.reset();
	RejectedInput(MissingConditions, {}, Output, InvalidInput);
	std::array<std::uint8_t, 6> FloatCode{0x03, 0, 0, 0, 0, 0x7f};
	VM::FConditionBundleProgramInput FloatProgram{7, {VM::FConditionAbi::Version, VM::EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), {}, {}}};
	VM::FConditionBundleLease FloatConditions;
	REQUIRE(VM::FConditionBundle::Prepare({{91, 4}, {}, {}, std::span{&FloatProgram, 1}}, {}, FloatConditions).Status == VM::EConditionBundleStatus::Ready);
	auto WrongResultKind = Fixture.Input;
	WrongResultKind.Conditions = FloatConditions;
	RejectedInput(WrongResultKind, {}, Output, ERuntimeHfsmProgramStatus::ConditionFailure);

	std::array<HFSM::FHfsmState, 64> States;
	std::array<HFSM::FHfsmTaskBinding, 64> Bindings;
	std::array<FRuntimeHfsmTaskInput, 64> Tasks;
	std::array<HFSM::FHfsmTransition, 128> Transitions;
	std::array<FRuntimeHfsmGuardInput, 32> Guards;
	std::array<std::byte, ActionParameterBytes> Parameters;
	Parameters.fill(std::byte{0xa5});
	for (std::uint32_t Index = 0; Index < States.size(); ++Index)
	{
		States[Index] = {Index ? 0u : HFSM::FHfsmLimits::InvalidId, Index ? HFSM::FHfsmLimits::InvalidId : 1u, Index, 1};
		Bindings[Index] = {Index};
		Tasks[Index] = {ERuntimeHfsmTask::ExternalAction, Index + 1u, 0, Parameters};
	}
	for (std::uint32_t Index = 0; Index < Transitions.size(); ++Index)
	{
		Transitions[Index] = {Index % 64, (Index + 1) % 64, HFSM::EHfsmTrigger::PerStep, 0, Index % 32, static_cast<std::int32_t>(Index)};
	}
	Guards.fill({7});
	auto Maximum = Fixture.Input;
	Maximum.States = States; Maximum.Bindings = Bindings; Maximum.Tasks = Tasks;
	Maximum.Transitions = Transitions; Maximum.Guards = Guards;
	FRuntimeHfsmProgramCapacity MaxCapacity;
	REQUIRE(FRuntimeHfsmProgram::Measure(Maximum, {}, MaxCapacity).Status == Ready);
	auto MaxProgram = Prepare(Maximum);
	FRuntimeHfsmProgramLease MaxTwin;
	REQUIRE(FRuntimeHfsmProgram::Decode(MaxProgram->GetCanonicalBytes(), {}, MaxTwin).Status == Ready);
	REQUIRE(Equal(MaxProgram->GetCanonicalBytes(), MaxTwin->GetCanonicalBytes()));
	REQUIRE(MaxProgram->GetStats().ExternalBindings == 64 && MaxProgram->GetStats().GuardInstructions ==
		8 * 128 * Fixture.Input.Conditions->FindProgram(7)->GetInstructionCount());
	std::printf("maximum retained=%zu canonical=%zu peak=%zu sites=%zu\n",
		MaxCapacity.ReservedBytes, MaxCapacity.CanonicalBytes, MaxCapacity.ColdPeakBytes, MaxCapacity.AllocationCount);
}

void Faults()
{
	FFixture Fixture;
	Fixture.Initialize();
	auto Output = Prepare(Fixture.Input);
	auto Original = Output;
	FRuntimeHfsmProgramCapacity PreparedCapacity, DecodedCapacity;
	REQUIRE(FRuntimeHfsmProgram::Measure(Fixture.Input, {}, PreparedCapacity).Status == Ready);
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(Original->GetCanonicalBytes(), {}, DecodedCapacity).Status == Ready);
	for (int Decode = 0; Decode < 2; ++Decode)
	{
		const auto Sites = Decode ? DecodedCapacity.AllocationCount : PreparedCapacity.AllocationCount;
		for (std::size_t Index = 0; Index < Sites; ++Index)
		{
			FRuntimeHfsmProgramDiagnostic Diagnostic;
			const auto PreviousOutput = Snapshot(Output);
			{
				Support::FAllocationFailureScope Failure(Index);
				Diagnostic = Decode ? FRuntimeHfsmProgram::Decode(Original->GetCanonicalBytes(), {}, Output) :
					FRuntimeHfsmProgram::Prepare(Fixture.Input, {}, Output);
			}
			REQUIRE(Diagnostic.Status == AllocationFailure && Output.get() == Original.get());
			REQUIRE(Equal(std::as_bytes(std::span{&Output, 1}), PreviousOutput));
			REQUIRE(Equal(Output->GetCanonicalBytes(), Original->GetCanonicalBytes()));
		}
		{
			Support::FAllocationFailureScope Failure(Sites);
			const auto Diagnostic = Decode ? FRuntimeHfsmProgram::Decode(Original->GetCanonicalBytes(), {}, Output) :
				FRuntimeHfsmProgram::Prepare(Fixture.Input, {}, Output);
			REQUIRE(Diagnostic.Status == Ready && Output.get() != Original.get());
		}
		Output = Original;
	}
	// Hierarchy validation runs after candidate allocations; its failure still preserves the published lease.
	Fixture.States[1].Parent = 2;
	Fixture.States[2].Parent = 1;
	auto Capacity = Sentinel();
	REQUIRE(FRuntimeHfsmProgram::Measure(Fixture.Input, {}, Capacity).Status == Ready);
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	const auto Diagnostic = FRuntimeHfsmProgram::Prepare(Fixture.Input, {}, Output);
	REQUIRE(Diagnostic.Status == ERuntimeHfsmProgramStatus::HfsmFailure &&
		Diagnostic.Hfsm.Error == HFSM::EHfsmValidationError::HierarchyCycle && Output.get() == Original.get());
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() > Attempts);
}

void CanonicalAliases()
{
	// Live typed outputs sit only in unconstrained parameter bytes; no typed object is constructed over another.
	constexpr std::size_t ParameterOffset = RuntimeHfsmCanonical::HeaderBytes + 2 * RuntimeHfsmCanonical::StateBytes +
		RuntimeHfsmCanonical::BindingBytes + RuntimeHfsmCanonical::TaskBytes - ActionParameterBytes;
	struct FLeasePacket
	{
		std::array<std::byte, ParameterOffset> Prefix;
		FRuntimeHfsmProgramLease Output;
		std::array<std::byte, 64> Suffix;
	};
	struct FCapacityPacket
	{
		std::array<std::byte, ParameterOffset> Prefix;
		FRuntimeHfsmProgramCapacity Output;
		std::array<std::byte, 64> Suffix;
	};
	static_assert(offsetof(FLeasePacket, Output) == ParameterOffset && offsetof(FCapacityPacket, Output) == ParameterOffset);
	std::array<HFSM::FHfsmState, 2> States{{{HFSM::FHfsmLimits::InvalidId, 1}, {0, HFSM::FHfsmLimits::InvalidId, 0, 1}}};
	std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::ExternalAction, 1, 0, {}}}};
	std::array<HFSM::FHfsmTransition, 1> Transitions{{{0, 0}}};
	FRuntimeHfsmProgramInput Input{{77, 9}, States, Bindings, Transitions, Tasks, {}, {}};
	FLeasePacket LeasePacket{};
	LeasePacket.Output = Prepare(Input);
	Tasks[0].Parameters = std::as_bytes(std::span{&LeasePacket.Output, 1});
	auto LeaseControl = Prepare(Input);
	const auto LeaseBytes = LeaseControl->GetCanonicalBytes();
	std::copy_n(LeaseBytes.begin(), LeasePacket.Prefix.size(), LeasePacket.Prefix.begin());
	std::copy(LeaseBytes.begin() + LeasePacket.Prefix.size() + sizeof(LeasePacket.Output), LeaseBytes.end(), LeasePacket.Suffix.begin());
	const auto AliasLeaseBytes = std::as_bytes(std::span{&LeasePacket, 1}).first(LeaseBytes.size());
	REQUIRE(Equal(AliasLeaseBytes, LeaseBytes));
	FRuntimeHfsmProgramLease Disjoint;
	REQUIRE(FRuntimeHfsmProgram::Decode(AliasLeaseBytes, {}, Disjoint).Status == Ready);
	std::array<std::byte, sizeof(FLeasePacket)> LeaseSnapshot;
	std::copy(std::as_bytes(std::span{&LeasePacket, 1}).begin(), std::as_bytes(std::span{&LeasePacket, 1}).end(), LeaseSnapshot.begin());
	REQUIRE(FRuntimeHfsmProgram::Decode(AliasLeaseBytes, {}, LeasePacket.Output).Status == InvalidInput);
	REQUIRE(Equal(std::as_bytes(std::span{&LeasePacket, 1}), LeaseSnapshot));

	FCapacityPacket CapacityPacket{};
	CapacityPacket.Output = Sentinel();
	CapacityPacket.Output.AllocationCount = 0;
	Tasks[0].Parameters = std::as_bytes(std::span{&CapacityPacket.Output, 1}).first(ActionParameterBytes);
	auto CapacityControl = Prepare(Input);
	const auto CapacityBytes = CapacityControl->GetCanonicalBytes();
	std::copy_n(CapacityBytes.begin(), CapacityPacket.Prefix.size(), CapacityPacket.Prefix.begin());
	std::copy(CapacityBytes.begin() + CapacityPacket.Prefix.size() + sizeof(CapacityPacket.Output), CapacityBytes.end(), CapacityPacket.Suffix.begin());
	const auto AliasCapacityBytes = std::as_bytes(std::span{&CapacityPacket, 1}).first(CapacityBytes.size());
	REQUIRE(Equal(AliasCapacityBytes, CapacityBytes));
	FRuntimeHfsmProgramCapacity DisjointCapacity;
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(AliasCapacityBytes, {}, DisjointCapacity).Status == Ready);
	std::array<std::byte, sizeof(FCapacityPacket)> CapacitySnapshot;
	std::copy(std::as_bytes(std::span{&CapacityPacket, 1}).begin(), std::as_bytes(std::span{&CapacityPacket, 1}).end(), CapacitySnapshot.begin());
	REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(AliasCapacityBytes, {}, CapacityPacket.Output).Status == InvalidInput);
	REQUIRE(Equal(std::as_bytes(std::span{&CapacityPacket, 1}), CapacitySnapshot));
}
void Lifetime()
{
	FRuntimeHfsmProgramLease Program;
	Support::FBuffer<std::byte> Saved;
	REQUIRE(Saved.TryResize(MaximumCanonicalBytes));
	std::size_t Size = 0;
	{
		FFixture Fixture;
		Fixture.Initialize();
		REQUIRE(Fixture.Input.Conditions.IsUnique());
		Program = Prepare(Fixture.Input);
		REQUIRE(Fixture.Input.Conditions.IsUnique());
		const auto Bytes = Program->GetCanonicalBytes();
		Size = Bytes.size();
		std::copy(Bytes.begin(), Bytes.end(), Saved.begin());
		Fixture.Parameters.fill(std::byte{0xff});
		Fixture.States.fill({});
		Fixture.Tasks.fill({});
		Fixture.Guards.fill({});
		Fixture.Input.Conditions.reset();
		REQUIRE(Equal(Program->GetCanonicalBytes(), std::span{Saved}.first(Size)));
	}
	FRuntimeHfsmProgramLease Twin;
	REQUIRE(FRuntimeHfsmProgram::Decode(Program->GetCanonicalBytes(), {}, Twin).Status == Ready);
	REQUIRE(Equal(Twin->GetCanonicalBytes(), std::span{Saved}.first(Size)));
	Program.reset();
	bool Released = false;
	std::thread Reclaimer([Owned = std::move(Twin), &Released]() mutable
	{
		REQUIRE(Owned.IsUnique());
		REQUIRE(Owned->GetKey() == FRuntimeHfsmProgramKey{11, 5} && Owned->GetStats().ExternalBindings == 1);
		Owned.reset();
		Released = true;
	});
	Reclaimer.join();
	REQUIRE(Released && !Twin);

	CanonicalAliases();
	FFixture Fixture;
	Fixture.Initialize();
	auto Output = Prepare(Fixture.Input);
	auto MeasureOutput = Sentinel();
	auto AliasInput = Fixture.Input;
	AliasInput.Tasks = std::span{Fixture.Tasks};
	Fixture.Tasks[1].Parameters = std::as_bytes(std::span{&MeasureOutput, 1}).first(ActionParameterBytes);
	FRuntimeHfsmProgramCapacity Control;
	REQUIRE(FRuntimeHfsmProgram::Measure(AliasInput, {}, Control).Status == Ready);
	const auto Snapshot = MeasureOutput;
	REQUIRE(FRuntimeHfsmProgram::Measure(AliasInput, {}, MeasureOutput).Status == InvalidInput && Equal(MeasureOutput, Snapshot));
	Fixture.Tasks[1].Parameters = std::as_bytes(std::span{&Output, 1});
	FRuntimeHfsmProgramLease Disjoint;
	REQUIRE(FRuntimeHfsmProgram::Prepare(AliasInput, {}, Disjoint).Status == Ready);
	const auto* Previous = Output.get();
	REQUIRE(FRuntimeHfsmProgram::Prepare(AliasInput, {}, Output).Status == InvalidInput && Output.get() == Previous);
}

void WaitEventKernel()
{
	for (const HFSM::FHfsmEventMask ExpectedEvent : {HFSM::FHfsmEventMask{1}, HFSM::FHfsmEventMask{1} << 62})
	{
		std::array<FRuntimeOwnedHfsmTask, 2> OwnedTasks;
		OwnedTasks[0].Kind = ERuntimeHfsmTask::WaitEvent;
		OwnedTasks[0].Events = ExpectedEvent;
		OwnedTasks[1].Kind = ERuntimeHfsmTask::ImmediateSuccess;
		std::array<HFSM::FHfsmTaskId, 2> TaskIds{0, 1};
		std::array<FRuntimeCallbackBinding, 2> BindingState;
		FRuntimeHfsmCallbackContext Context{OwnedTasks, TaskIds, BindingState, {}, {}};
		std::array<HFSM::FHfsmState, 3> States{{
			{HFSM::FHfsmLimits::InvalidId, 1},
			{0, HFSM::FHfsmLimits::InvalidId, 0, 1},
			{0, HFSM::FHfsmLimits::InvalidId, 1, 1}}};
		std::array<HFSM::FHfsmTaskBinding, 2> Bindings{{{0}, {1}}};
		std::array<HFSM::FHfsmTask, 2> Tasks;
		Tasks.fill({RuntimeActionsTrusted::Enter, RuntimeActionsTrusted::Tick, RuntimeActionsTrusted::Exit});
		std::array<HFSM::FHfsmTransition, 1> Transitions{{{1, 2, HFSM::EHfsmTrigger::Success}}};
		HFSM::FHfsmProgram Program;
		HFSM::FHfsmInstance Instance;
		REQUIRE(Program.Prepare({States, Bindings, Tasks, {}, Transitions}).Error == HFSM::EHfsmValidationError::None);
		REQUIRE(Instance.Prepare(Bindings.size()) == HFSM::EHfsmStatus::Ready);
		const auto MissingEvent = ExpectedEvent == 1 ? HFSM::FHfsmEventMask{2} : HFSM::FHfsmEventMask{1};
		const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
		Probe::Begin();
		{
			Support::FAllocationFailureScope Failure(0);
			const auto Missing = RuntimeActionsTrusted::Tick(&Context, {1, 0, MissingEvent});
			REQUIRE(Missing.Status == HFSM::EHfsmTaskStatus::Waiting && Missing.WakeMask == ExpectedEvent);
			const auto Matching = RuntimeActionsTrusted::Tick(&Context, {1, 0, ExpectedEvent});
			REQUIRE(Matching.Status == HFSM::EHfsmTaskStatus::Succeeded && Matching.WakeMask == 0);
			const auto Combined = RuntimeActionsTrusted::Tick(&Context, {1, 0, ExpectedEvent | MissingEvent});
			REQUIRE(Combined.Status == HFSM::EHfsmTaskStatus::Succeeded && Combined.WakeMask == 0);
			REQUIRE(HFSM::FHfsmRuntime::Start(Program, Instance, &Context).ActiveLeaf == 1);
			REQUIRE(HFSM::FHfsmRuntime::Step(Instance, 0).Status == HFSM::EHfsmStatus::Waiting);
			REQUIRE(Instance.GetTaskStatuses()[0] == HFSM::EHfsmTaskStatus::Waiting && Instance.GetParkedEventMask() == ExpectedEvent);
			const auto MissedStep = HFSM::FHfsmRuntime::Step(Instance, MissingEvent);
			REQUIRE(MissedStep.Status == HFSM::EHfsmStatus::Waiting && MissedStep.ActiveLeaf == 1 &&
				MissedStep.Transition == HFSM::FHfsmLimits::InvalidId && Instance.GetTaskStatuses()[0] == HFSM::EHfsmTaskStatus::Waiting);
			const auto MatchingStep = HFSM::FHfsmRuntime::Step(Instance, ExpectedEvent);
			REQUIRE(MatchingStep.Status == HFSM::EHfsmStatus::Running && MatchingStep.ActiveLeaf == 1 &&
				Instance.GetTaskStatuses()[0] == HFSM::EHfsmTaskStatus::Succeeded);
			const auto Completion = HFSM::FHfsmRuntime::Step(Instance, 0);
			REQUIRE(Completion.Transition == 0 && Completion.CompletingState == 1 && Completion.ActiveLeaf == 2 &&
				Instance.GetTaskStatuses()[1] == HFSM::EHfsmTaskStatus::Succeeded && Context.OperationCount == 0);
			REQUIRE(HFSM::FHfsmRuntime::Stop(Instance).Status == HFSM::EHfsmStatus::Idle);
		}
		const auto Allocations = Probe::End();
		REQUIRE(Allocations == 0 && Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	}
}
void Callbacks()
{
	REQUIRE(Probe::Calibrate());
	WaitEventKernel();
	std::array<FRuntimeOwnedHfsmTask, 4> Tasks;
	Tasks[0].Kind = ERuntimeHfsmTask::ImmediateSuccess;
	Tasks[1].Kind = ERuntimeHfsmTask::ImmediateFailure;
	Tasks[2].Kind = ERuntimeHfsmTask::WaitEvent;
	Tasks[2].Events = std::uint64_t{1} << 62;
	Tasks[3].Kind = ERuntimeHfsmTask::ExternalAction;
	std::array<HFSM::FHfsmTaskId, 4> Bindings{0, 1, 2, 3};
	std::array<FRuntimeCallbackBinding, 4> State;
	std::array<FRuntimeCachedGuard, 2> Guards;
	Guards[1].Value = true;
	std::array<FRuntimeDeferredAction, 4> Operations;
	FRuntimeHfsmCallbackContext Context{Tasks, Bindings, State, Guards, Operations};
	FFixture Fixture;
	Fixture.Initialize();
	auto Program = Prepare(Fixture.Input);
	FRuntimeHfsmProgramCapacity Capacity;
	REQUIRE(FRuntimeHfsmProgram::Measure(Fixture.Input, {}, Capacity).Status == Ready);
	Probe::Begin();
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	{
		Support::FAllocationFailureScope Failure(0);
		REQUIRE(FRuntimeHfsmProgram::Measure(Fixture.Input, {}, Capacity).Status == Ready);
		REQUIRE(FRuntimeHfsmProgram::MeasureCanonical(Program->GetCanonicalBytes(), {}, Capacity).Status == Ready);
		REQUIRE(Program->GetKey() == Fixture.Input.Key && Program->GetStats().States == 3 && Program->GetRetainedBytes() > 0);
		REQUIRE(!Program->GetCanonicalBytes().empty());
		REQUIRE(RuntimeActionsTrusted::Tick(&Context, {0, 0, 0}).Status == HFSM::EHfsmTaskStatus::Succeeded);
		REQUIRE(RuntimeActionsTrusted::Tick(&Context, {0, 1, 0}).Status == HFSM::EHfsmTaskStatus::Failed);
		auto Waiting = RuntimeActionsTrusted::Tick(&Context, {0, 2, 0});
		REQUIRE(Waiting.Status == HFSM::EHfsmTaskStatus::Waiting && Waiting.WakeMask == Tasks[2].Events);
		const auto CompletedWait = RuntimeActionsTrusted::Tick(&Context, {0, 2, Tasks[2].Events});
		REQUIRE(CompletedWait.Status == HFSM::EHfsmTaskStatus::Succeeded && CompletedWait.WakeMask == 0);
		RuntimeActionsTrusted::Enter(&Context, {0, 3, 0});
		REQUIRE(Context.OperationCount == 1 && Operations[0].Kind == ERuntimeDeferredAction::Begin && Operations[0].Binding == 3);
		REQUIRE(State[3].bActive);
		Waiting = RuntimeActionsTrusted::Tick(&Context, {0, 3, 0});
		REQUIRE(Waiting.Status == HFSM::EHfsmTaskStatus::Waiting && Waiting.WakeMask == ActionCompletionEvent && Context.OperationCount == 1);
		State[3].Invocation = 17;
		RuntimeActionsTrusted::Exit(&Context, {0, 3, 0}, HFSM::EHfsmExitReason::Stopped);
		REQUIRE(Context.OperationCount == 2 && Operations[1].Kind == ERuntimeDeferredAction::End && Operations[1].Invocation == 17 && !State[3].bActive);
		RuntimeActionsTrusted::Exit(&Context, {0, 3, 0}, HFSM::EHfsmExitReason::Stopped);
		REQUIRE(Context.OperationCount == 2);
		RuntimeActionsTrusted::Enter(&Context, {0, 3, 0});
		REQUIRE(Context.OperationCount == 3 && !State[3].bResultReady && !State[3].bConsumed);
		State[3].bResultReady = true; State[3].bSucceeded = true;
		REQUIRE(RuntimeActionsTrusted::Tick(&Context, {0, 3, 0}).Status == HFSM::EHfsmTaskStatus::Succeeded && State[3].bConsumed);
		State[3].bSucceeded = false;
		REQUIRE(RuntimeActionsTrusted::Tick(&Context, {0, 3, 0}).Status == HFSM::EHfsmTaskStatus::Failed);
		REQUIRE(!RuntimeActionsTrusted::Guard(&Context, {1, 2, 1, 0, 0}));
		REQUIRE(RuntimeActionsTrusted::Guard(&Context, {1, 2, 1, 0, 1}) && Context.GuardsUsed == 3);
	}
	const auto Allocations = Probe::End();
	REQUIRE(Allocations == 0 && Support::FFallibleAllocation::AllocationAttempts() == Attempts);
}
}
int main(int ArgumentCount, char** Arguments)
{
	if (ArgumentCount != 2)
	{
		std::fprintf(stderr, "Expected preparation/canonical/limits/faults/lifetime/callbacks\n");
		return 2;
	}
	if (std::strcmp(Arguments[1], "preparation") == 0) { Preparation(); }
	else if (std::strcmp(Arguments[1], "canonical") == 0) { Canonical(); }
	else if (std::strcmp(Arguments[1], "limits") == 0) { Limits(); }
	else if (std::strcmp(Arguments[1], "faults") == 0) { Faults(); }
	else if (std::strcmp(Arguments[1], "lifetime") == 0) { Lifetime(); }
	else if (std::strcmp(Arguments[1], "callbacks") == 0) { Callbacks(); }
	else { return 2; }
	std::printf("PASS %s\n", Arguments[1]);
	return 0;
}
