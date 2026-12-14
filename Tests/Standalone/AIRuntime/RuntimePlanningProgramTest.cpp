#include "AIRuntime/RuntimePlanningProgram.h"
#include "RuntimePlanningProgramCodec.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <type_traits>

using namespace Nexus::AIRuntime;
namespace VM = Nexus::ConditionVM;
namespace BB = Nexus::Blackboard;
namespace Support = Nexus::RuntimeSupport;
namespace
{
void Require(bool Value, const char* Message)
{
	if (!Value)
	{
		std::fprintf(stderr, "Planning program: %s\n", Message);
		std::exit(1);
	}
}
bool Equal(const FRuntimePlanningProgramCapacity& A, const FRuntimePlanningProgramCapacity& B)
{
	return A.ReservedBytes == B.ReservedBytes && A.CanonicalBytes == B.CanonicalBytes && A.ColdScratchBytes == B.ColdScratchBytes &&
		A.ColdPeakBytes == B.ColdPeakBytes && A.AllocationCount == B.AllocationCount;
}
void RoundTrip(const FRuntimePlanningProgramLease& Program)
{
	FRuntimePlanningProgramCapacity Capacity;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	Require(FRuntimePlanningProgram::MeasureCanonical(Program->GetCanonicalBytes(), {}, Capacity).Status == EPlanningProgramStatus::Ready &&
		Capacity.CanonicalBytes == Program->GetCanonicalBytes().size() && Capacity.ReservedBytes >= Program->GetRetainedBytes() &&
		Support::FFallibleAllocation::AllocationAttempts() == Attempts, "canonical measurement remains an allocation-free envelope");
	FRuntimePlanningProgramLease Decoded;
	Require(FRuntimePlanningProgram::Decode(Program->GetCanonicalBytes(), {}, Decoded).Status == EPlanningProgramStatus::Ready &&
		Decoded->GetKey() == Program->GetKey() && Decoded->GetKind() == Program->GetKind() &&
		std::ranges::equal(Decoded->GetCanonicalBytes(), Program->GetCanonicalBytes()), "canonical round trip owns equivalent program values");
}
}
int main()
{
	static_assert(std::is_final_v<FRuntimePlanningProgram>);
	static_assert(!std::is_default_constructible_v<FRuntimePlanningProgram>);
	static_assert(noexcept(FRuntimePlanningProgram::Prepare({}, {}, std::declval<FRuntimePlanningProgramLease&>())));
	std::array<Nexus::GOAP::FGoapAction, 2> Actions{{{1, {}, {1, 0}, 1}, {2, {1, 0}, {0, 1}, 2}}};
	FRuntimePlanningProgramInput Input;
	Input.Key = {25, 1}; Input.AllowedFacts = 1; Input.GoapActions = Actions;
	FRuntimePlanningProgramCapacity Capacity;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	Require(FRuntimePlanningProgram::Measure(Input, {}, Capacity).Status == EPlanningProgramStatus::Ready &&
		Support::FFallibleAllocation::AllocationAttempts() == Attempts, "explicit-fact GOAP measurement does not allocate");
	FRuntimePlanningProgramLease Explicit;
	Require(FRuntimePlanningProgram::Prepare(Input, {}, Explicit).Status == EPlanningProgramStatus::Ready &&
		Explicit->GetKind() == EPlanningProgramKind::Goap && Explicit->GetStats().GoapActions == 2 &&
		Explicit->GetStats().ReferencedFacts == 1 && !Explicit->GetStats().bUsesBoards &&
		Explicit->GetRetainedBytes() == Capacity.ReservedBytes, "explicit-fact GOAP owns its domain");
	RoundTrip(Explicit);

	const std::array<BB::FBlackboardKeyDefinition, 2> Fields{{
		{"Value", BB::EBlackboardValueType::Bool, true, 1}, {"Available", BB::EBlackboardValueType::Bool, true, 1}}};
	Require(VM::FConditionBundle::Prepare({{25, 2}, Fields, {}, {}}, {}, Input.Conditions).Status == VM::EConditionBundleStatus::Ready,
		"prepare an immutable schema without requiring a VM program");
	const auto ConditionBytes = Input.Conditions->GetCanonicalBytes();
	std::array<FRuntimePlanningFactBinding, 1> Bindings{{
		{EPlanningBoardRole::Agent, 0, 1, 0, Input.Conditions->GetAgentLayout().GetHash()}}};
	Input.Key.Revision = 2; Input.FactBindings = Bindings;
	Require(Input.Conditions.IsUnique(), "authoring schema starts with one owner");
	FRuntimePlanningProgramLease Bound;
	Require(FRuntimePlanningProgram::Measure(Input, {}, Capacity).Status == EPlanningProgramStatus::Ready &&
		FRuntimePlanningProgram::Prepare(Input, {}, Bound).Status == EPlanningProgramStatus::Ready && Input.Conditions.IsUnique() &&
		Bound->GetStats().bUsesBoards && Bound->GetStats().FactBindings == 1, "field zero binds without retaining the author schema lease");
	const auto Canonical = Bound->GetCanonicalBytes();
	Require(Canonical.size() == RuntimePlanningCanonical::HeaderBytes + Actions.size() * RuntimePlanningCanonical::GoapBytes +
		RuntimePlanningCanonical::BindingBytes + ConditionBytes.size() &&
		std::ranges::equal(Canonical.last(ConditionBytes.size()), ConditionBytes), "expected schema is stored once in canonical bytes");
	RoundTrip(Bound);

	const FRuntimePlanningProgramCapacity Sentinel{11, 22, 33, 44, 55};
	auto Untouched = Sentinel;
	Bindings[0].FieldId = std::uint32_t{1} << 16;
	Require(FRuntimePlanningProgram::Measure(Input, {}, Untouched).Status == EPlanningProgramStatus::InvalidInput && Equal(Untouched, Sentinel),
		"wide field identifiers cannot wrap to field zero");
	Bindings[0].FieldId = 0; Bindings[0].ValidityFieldId = (std::uint32_t{1} << 16) + 1;
	Require(FRuntimePlanningProgram::Measure(Input, {}, Untouched).Status == EPlanningProgramStatus::InvalidInput && Equal(Untouched, Sentinel),
		"wide validity identifiers cannot wrap to a valid field");
	Bindings[0].ValidityFieldId = 1;
	const auto* Previous = Bound.get();
	FRuntimePlanningProgramLimits Small; Small.MaxCanonicalBytes = Canonical.size() - 1;
	Require(FRuntimePlanningProgram::Prepare(Input, Small, Bound).Status == EPlanningProgramStatus::CapacityExceeded && Bound.get() == Previous,
		"canonical byte limit rejects before replacing a prior program");
	{
		std::array<Nexus::GOAP::FGoapAction, 65> ExcessActions{};
		auto TooMany = Input; TooMany.GoapActions = ExcessActions;
		Require(FRuntimePlanningProgram::Measure(TooMany, {}, Untouched).Status == EPlanningProgramStatus::InvalidInput && Equal(Untouched, Sentinel),
			"table count is rejected before alias byte-size calculations");
	}
	{
		Support::FAllocationFailureScope Failure(0);
		Require(FRuntimePlanningProgram::Prepare(Input, {}, Bound).Status == EPlanningProgramStatus::AllocationFailure && Bound.get() == Previous,
			"a failed candidate preserves the existing immutable program");
	}
	Require(FRuntimePlanningProgram::Decode(Canonical.first(Canonical.size() - 1), {}, Bound).Status != EPlanningProgramStatus::Ready && Bound.get() == Previous,
		"a truncated canonical program preserves output");
	Input.Conditions.reset(); Input.FactBindings = {}; Actions[0].Id = 99;
	Require(Bound->GetKey() == FRuntimePlanningProgramKey{25, 2}, "prepared program survives authoring schema release");
	RoundTrip(Bound);

	const std::array<Nexus::HTN::FHtnPrimitive, 1> Primitives{{{{}, {1, 0}, 7, 9}}};
	const std::array<Nexus::HTN::FHtnCompound, 1> Compounds{{{0, 1}}};
	const std::array<Nexus::HTN::FHtnMethod, 1> Methods{{{{}, 2, 0, 1}}};
	const std::array<Nexus::HTN::FHtnTaskRef, 1> Subtasks{{{Nexus::HTN::EHtnTaskKind::Primitive, 0}}};
	FRuntimePlanningProgramInput Htn;
	Htn.Key = {26, 1}; Htn.Kind = EPlanningProgramKind::Htn; Htn.AllowedFacts = 1; Htn.Htn = {1, Primitives, Compounds, Methods, Subtasks};
	FRuntimePlanningProgramLease Hierarchical;
	Require(FRuntimePlanningProgram::Measure(Htn, {}, Capacity).Status == EPlanningProgramStatus::Ready &&
		FRuntimePlanningProgram::Prepare(Htn, {}, Hierarchical).Status == EPlanningProgramStatus::Ready &&
		Hierarchical->GetKind() == EPlanningProgramKind::Htn && Hierarchical->GetStats().HtnPrimitives == 1 &&
		Hierarchical->GetStats().HtnMethods == 1 && Hierarchical->GetStats().ReferencedFacts == 1 &&
		Hierarchical->GetRetainedBytes() <= Capacity.ReservedBytes, "HTN program owns its bounded definitions");
	RoundTrip(Hierarchical);

	const std::array<Nexus::HTN::FHtnCompound, 1> PackedCompounds{{{0, 4}}};
	const std::array<Nexus::HTN::FHtnMethod, 4> PackedMethods{{
		{{}, 4, 0, 1}, {{}, 3, 0, 1}, {{}, 2, 0, 1}, {{}, 1, 0, 1}}};
	Htn.Key.Revision = 2; Htn.Htn.Compounds = PackedCompounds; Htn.Htn.Methods = PackedMethods;
	Require(VM::FConditionBundle::Prepare({{26, 2}, Fields, {}, {}}, {}, Htn.Conditions).Status == VM::EConditionBundleStatus::Ready,
		"prepare the schema retained transiently during canonical decode");
	const std::array<FRuntimePlanningFactBinding, 1> HtnBindings{{
		{EPlanningBoardRole::Agent, 0, 1, 0, Htn.Conditions->GetAgentLayout().GetHash()}}};
	Htn.FactBindings = HtnBindings;
	FRuntimePlanningProgramCapacity PackedCapacity;
	FRuntimePlanningProgramLease PackedProgram;
	Require(FRuntimePlanningProgram::Measure(Htn, {}, PackedCapacity).Status == EPlanningProgramStatus::Ready &&
		FRuntimePlanningProgram::Prepare(Htn, {}, PackedProgram).Status == EPlanningProgramStatus::Ready,
		"prepare a board-bound HTN with optional packed guards");
	Nexus::HTN::FHtnPreparationCapacity PackedDomain, ScalarDomain;
	Nexus::HTN::FHtnPreparationLimits ScalarLimits; ScalarLimits.bEnablePackedGuards = false;
	Require(Nexus::HTN::FHtnDomain::MeasurePreparation(Htn.Htn, {}, PackedDomain).Error == Nexus::HTN::EHtnValidationError::None &&
		Nexus::HTN::FHtnDomain::MeasurePreparation(Htn.Htn, ScalarLimits, ScalarDomain).Error == Nexus::HTN::EHtnValidationError::None &&
		PackedDomain.ReservedBytes > ScalarDomain.ReservedBytes, "the fixture has distinct scalar and packed envelopes");
	VM::FConditionBundleCapacity Schema;
	Require(VM::FConditionBundle::MeasureCanonical(Htn.Conditions->GetCanonicalBytes(), {}, Schema).Status == VM::EConditionBundleStatus::Ready,
		"measure the decoded schema envelope");
	const auto FactoryBase = PackedCapacity.ReservedBytes - (PackedDomain.ReservedBytes - sizeof(Nexus::HTN::FHtnDomain));
	FRuntimePlanningProgramLimits DecodeLimits;
	DecodeLimits.MaxColdPeakBytes = (std::max)(Schema.ColdPeakBytes, Schema.ReservedBytes + FactoryBase + ScalarDomain.ColdPeakBytes);
	const auto CallerLimits = DecodeLimits;
	Require(FactoryBase + PackedDomain.ColdPeakBytes <= DecodeLimits.MaxColdPeakBytes &&
		Schema.ReservedBytes + FactoryBase + PackedDomain.ColdPeakBytes > DecodeLimits.MaxColdPeakBytes,
		"only the transient schema makes packed construction exceed the caller budget");
	FRuntimePlanningProgramCapacity DecodeCapacity;
	FRuntimePlanningProgramLease ScalarDecoded;
	Require(FRuntimePlanningProgram::MeasureCanonical(PackedProgram->GetCanonicalBytes(), DecodeLimits, DecodeCapacity).Status == EPlanningProgramStatus::Ready &&
		DecodeCapacity.ReservedBytes == FactoryBase + ScalarDomain.ReservedBytes - sizeof(Nexus::HTN::FHtnDomain) &&
		DecodeCapacity.ColdPeakBytes <= DecodeLimits.MaxColdPeakBytes &&
		FRuntimePlanningProgram::Decode(PackedProgram->GetCanonicalBytes(), DecodeLimits, ScalarDecoded).Status == EPlanningProgramStatus::Ready &&
		ScalarDecoded->GetRetainedBytes() == DecodeCapacity.ReservedBytes && DecodeLimits == CallerLimits &&
		std::ranges::equal(ScalarDecoded->GetCanonicalBytes(), PackedProgram->GetCanonicalBytes()),
		"canonical measurement and construction both select scalar guards around the transient schema");

	std::array<char, 20 * 1024> LongName;
	LongName.fill('x');
	const std::array<BB::FBlackboardKeyDefinition, 1> BroadFields{{
		{std::string_view{LongName.data(), LongName.size()}, BB::EBlackboardValueType::Bool, true, 1}}};
	VM::FConditionBundleLimits BroadLimits; BroadLimits.MaxNameBytes = LongName.size();
	auto BroadInput = Htn;
	Require(VM::FConditionBundle::Prepare({{26, 3}, BroadFields, {}, {}}, BroadLimits, BroadInput.Conditions).Status == VM::EConditionBundleStatus::Ready,
		"author a valid schema using broader nested name limits");
	const std::array<FRuntimePlanningFactBinding, 1> BroadBindings{{
		{EPlanningBoardRole::Agent, 0, PlanningNoValidityField, 0, BroadInput.Conditions->GetAgentLayout().GetHash()}}};
	BroadInput.FactBindings = BroadBindings;
	auto Preserved = Sentinel;
	const auto* PreviousDecoded = ScalarDecoded.get();
	const auto RejectionAttempts = Support::FFallibleAllocation::AllocationAttempts();
	Require(FRuntimePlanningProgram::Measure(BroadInput, {}, Preserved).Status == EPlanningProgramStatus::InvalidInput && Equal(Preserved, Sentinel) &&
		FRuntimePlanningProgram::Prepare(BroadInput, {}, ScalarDecoded).Status == EPlanningProgramStatus::InvalidInput &&
		ScalarDecoded.get() == PreviousDecoded && Support::FFallibleAllocation::AllocationAttempts() == RejectionAttempts,
		"input preparation rejects schemas outside the fixed canonical nested recipe without replacing outputs");
	return 0;
}
