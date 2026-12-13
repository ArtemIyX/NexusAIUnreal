#include "UtilityRuntimeBindings.h"

#include "UtilityConditionCode.h"
#include "UtilityFactKeyName.h"

namespace Nexus::Utility
{
FUtilityProfileError FUtilityRuntimeBindings::MeasureScalar(std::span<const FUtilityProfileFact> Facts,
	std::span<const FUtilityProfileOption> Options, Blackboard::FBlackboardLayoutHash LayoutHash,
	FUtilityRuntimeProfileCapacity& OutCapacity) noexcept
{
	if (Options.size() > FUtilityProfileLimits::MaxOptions) { return {EUtilityProfileStatus::CountLimit}; }
	Blackboard::FBlackboardPreparation LayoutCapacity;
	if (const auto Error = LayoutRecipe(Facts, nullptr, LayoutCapacity)) { return Error; }
	FUtilityRuntimeProfileCapacity Capacity;
	Capacity.ReservedBytes = sizeof(FUtilityRuntimeBindings) + LayoutCapacity.ReservedBytes - sizeof(Blackboard::FBlackboardLayout);
	Capacity.AllocationCount = 1 + LayoutCapacity.AllocationCount;
	for (const auto& Option : Options)
	{
		if (Option.Gate > EUtilityGateMode::Any || Option.Target > EUtilityTargetBinding::SanitizedTarget ||
			Option.ClauseCount > FUtilityProfileLimits::MaxGateClauses || Option.ConsiderationCount > FUtilityProfileLimits::MaxConsiderations)
		{
			return {EUtilityProfileStatus::InvalidOption, Option.Id};
		}
		FUtilityConditionCode Code;
		if (Option.Gate == EUtilityGateMode::Always) { Code.LiteralBool(true); }
		for (FUtilityIndex Index = 0; Index < Option.ClauseCount; ++Index)
		{
			const auto& Clause = Option.Clauses[Index];
			const FUtilityProfileFact* Fact = nullptr;
			for (const auto& Candidate : Facts) { if (Candidate.Id == Clause.FactId) { Fact = &Candidate; break; } }
			if (!Fact || Clause.Comparison > EUtilityGateComparison::GreaterEqual) { return {EUtilityProfileStatus::InvalidGate, Option.Id}; }
			// Stream storage depends on opcode widths, not layout offsets or literal values.
			auto Shape = Clause; Shape.Operand = 0.0;
			Code.AddClause(FUtilityBoundFact{}, Fact->Type, Shape);
			if (Index > 0) { Code.Opcode(Option.Gate == EUtilityGateMode::All ? ConditionVM::EConditionOpcode::And : ConditionVM::EConditionOpcode::Or); }
		}
		Code.Opcode(ConditionVM::EConditionOpcode::Return);
		ConditionVM::FConditionPreparation ProgramCapacity;
		const ConditionVM::FConditionProgramDefinition Definition{ConditionVM::FConditionAbi::Version,
			ConditionVM::EConditionResultKind::Bool, Code.GetBytes(), LayoutHash};
		if (ConditionVM::FConditionProgram::MeasurePreparation(Definition, ProgramCapacity).Error != ConditionVM::EConditionPrepareError::None)
		{
			return {EUtilityProfileStatus::InvalidGate, Option.Id};
		}
		Capacity.ReservedBytes += ProgramCapacity.ReservedBytes - sizeof(ConditionVM::FConditionProgram);
		Capacity.AllocationCount += ProgramCapacity.AllocationCount;
	}
	Capacity.ColdPeakBytes = Capacity.ReservedBytes;
	OutCapacity = Capacity;
	return {};
}

std::size_t FUtilityRuntimeBindings::GetPreparedStorageBytes() const noexcept
{
	std::size_t Bytes = sizeof(*this) + Layout.GetPreparedStorageBytes() - sizeof(Layout)
		+ StaticEvaluator.GetPreparedStorageBytes() - sizeof(StaticEvaluator);
	for (const ConditionVM::FConditionProgram& Program : Programs)
	{
		Bytes += Program.GetPreparedStorageBytes() - sizeof(Program);
	}
	return Bytes;
}

FUtilityProfileError FUtilityRuntimeBindings::PrepareLayout(std::span<const FUtilityProfileFact> Facts) noexcept
{
	Blackboard::FBlackboardPreparation Capacity;
	return LayoutRecipe(Facts, &Layout, Capacity);
}

FUtilityProfileError FUtilityRuntimeBindings::LayoutRecipe(std::span<const FUtilityProfileFact> Facts,
	Blackboard::FBlackboardLayout* Prepared, Blackboard::FBlackboardPreparation& OutCapacity) noexcept
{
	using namespace Blackboard;
	if (Facts.size() > FUtilityProfileLimits::MaxFacts)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	constexpr FUtilityIndex KeysPerFact = 2;
	constexpr FUtilityIndex MaxKeys = FUtilityProfileLimits::MaxFacts * KeysPerFact;
	static_assert(MaxKeys <= FBlackboardAbi::DefaultKeyLimit);
	std::array<FUtilityFactKeyName, MaxKeys> Names;
	std::array<FBlackboardKeyDefinition, MaxKeys> Definitions;
	FUtilityIndex Count = 0;
	for (const FUtilityProfileFact& Fact : Facts)
	{
		if (Fact.Type > EUtilityFactType::Float32 || Fact.Source > EUtilityFactSource::Personality
			|| (Fact.bHasDefault && !Fact.Accepts(Fact.DefaultValue)))
		{
			return {EUtilityProfileStatus::InvalidFact, Fact.Id};
		}
		const FBlackboardWriterId Writer = WriterFor(Fact.Source);
		Names[Count].Assign(FUtilityFactKeyName::ValuePrefix, Fact.Id);
		Definitions[Count] = {Names[Count].View(), ToBlackboardType(Fact.Type), DefaultFor(Fact), Writer};
		++Count;
		Names[Count].Assign(FUtilityFactKeyName::AvailablePrefix, Fact.Id);
		Definitions[Count] = {Names[Count].View(), EBlackboardValueType::Bool, false, Writer};
		++Count;
	}
	const FBlackboardLayoutDefinition Definition{EBlackboardKind::Agent, std::span{Definitions}.first(Count)};
	const EBlackboardLayoutError Error = Prepared ? Prepared->Prepare(Definition).Error
		: FBlackboardLayout::MeasurePreparation(Definition, OutCapacity).Error;
	if (Error != EBlackboardLayoutError::None)
	{
		return {Error == EBlackboardLayoutError::AllocationFailure ? EUtilityProfileStatus::AllocationFailure
			: Error == EBlackboardLayoutError::CapacityExceeded ? EUtilityProfileStatus::CountLimit
			: EUtilityProfileStatus::InvalidLayout};
	}
	return {};
}

FUtilityProfileError FUtilityRuntimeBindings::Bind(const FUtilityCookedProfile& Profile) noexcept
{
	const std::span<const FUtilityProfileFact> Facts = Profile.GetFacts();
	for (FUtilityIndex Index = 0; Index < Facts.size(); ++Index)
	{
		if (!BindFact(Index, Facts[Index]))
		{
			return {EUtilityProfileStatus::InvalidLayout, Facts[Index].Id};
		}
	}
	for (FUtilityIndex Index = 0; Index < Profile.GetOptions().size(); ++Index)
	{
		if (const FUtilityProfileError Error = BindGate(Index, Profile))
		{
			return Error;
		}
	}
	return {};
}

bool FUtilityRuntimeBindings::BindFact(FUtilityIndex Index, const FUtilityProfileFact& Fact) noexcept
{
	using namespace Blackboard;
	FUtilityFactKeyName ValueName;
	FUtilityFactKeyName AvailableName;
	ValueName.Assign(FUtilityFactKeyName::ValuePrefix, Fact.Id);
	AvailableName.Assign(FUtilityFactKeyName::AvailablePrefix, Fact.Id);
	const FBlackboardKeyMetadata* Value = Layout.FindKey(ValueName.View());
	const FBlackboardKeyMetadata* Available = Layout.FindKey(AvailableName.View());
	FUtilityBoundFact& Bound = BoundFacts[Index];
	if (!Value || !Available || Layout.Resolve(AvailableName.View(), Bound.Available) != EBlackboardAccessError::None)
	{
		return false;
	}
	Bound.ValueOffset = Value->Offset;
	Bound.AvailableOffset = Available->Offset;
	switch (Fact.Type)
	{
	case EUtilityFactType::Bool:
		return Layout.Resolve(ValueName.View(), Bound.Value.emplace<TBlackboardKey<bool>>()) == EBlackboardAccessError::None;
	case EUtilityFactType::Int32:
		return Layout.Resolve(ValueName.View(), Bound.Value.emplace<TBlackboardKey<std::int32_t>>())
			== EBlackboardAccessError::None;
	case EUtilityFactType::Float32:
		return Layout.Resolve(ValueName.View(), Bound.Value.emplace<TBlackboardKey<float>>()) == EBlackboardAccessError::None;
	}
	return false;
}

FUtilityProfileError FUtilityRuntimeBindings::BindGate(FUtilityIndex Index, const FUtilityCookedProfile& Profile) noexcept
{
	using namespace ConditionVM;
	const FUtilityProfileOption& Option = Profile.GetOptions()[Index];
	FUtilityConditionCode Code;
	if (Option.Gate == EUtilityGateMode::Always)
	{
		Code.LiteralBool(true);
	}
	for (FUtilityIndex ClauseIndex = 0; ClauseIndex < Option.ClauseCount; ++ClauseIndex)
	{
		const FUtilityGateClause& Clause = Option.Clauses[ClauseIndex];
		const FUtilityProfileFact* Fact = Profile.FindFact(Clause.FactId);
		if (!Fact)
		{
			return {EUtilityProfileStatus::InvalidGate, Option.Id};
		}
		const FUtilityIndex FactIndex = static_cast<FUtilityIndex>(Fact - Profile.GetFacts().data());
		Code.AddClause(BoundFacts[FactIndex], Fact->Type, Clause);
		if (ClauseIndex > 0)
		{
			Code.Opcode(Option.Gate == EUtilityGateMode::All ? EConditionOpcode::And : EConditionOpcode::Or);
		}
	}
	Code.Opcode(EConditionOpcode::Return);
	const FConditionProgramDefinition Definition{FConditionAbi::Version, EConditionResultKind::Bool, Code.GetBytes(),
		Layout.GetHash()};
	const EConditionPrepareError Error = Programs[Index].Prepare(Definition, {.Agent = &Layout}).Error;
	if (Error != EConditionPrepareError::None)
	{
		return {Error == EConditionPrepareError::AllocationFailure ? EUtilityProfileStatus::AllocationFailure
			: EUtilityProfileStatus::InvalidGate, Option.Id};
	}
	return {};
}

Blackboard::FBlackboardWriterId FUtilityRuntimeBindings::WriterFor(EUtilityFactSource Source) noexcept
{
	return static_cast<Blackboard::FBlackboardWriterId>(static_cast<std::uint8_t>(Source) + 1);
}

Blackboard::FBlackboardDefaultValue FUtilityRuntimeBindings::DefaultFor(const FUtilityProfileFact& Fact) noexcept
{
	const double Value = Fact.bHasDefault ? Fact.DefaultValue : 0.0;
	switch (Fact.Type)
	{
	case EUtilityFactType::Bool:
		return Value != 0.0;
	case EUtilityFactType::Int32:
		return static_cast<std::int32_t>(Value);
	case EUtilityFactType::Float32:
		return static_cast<float>(Value);
	}
	return false;
}

Blackboard::EBlackboardValueType FUtilityRuntimeBindings::ToBlackboardType(EUtilityFactType Type) noexcept
{
	using FValueType = Blackboard::EBlackboardValueType;
	switch (Type)
	{
	case EUtilityFactType::Bool:
		return FValueType::Bool;
	case EUtilityFactType::Int32:
		return FValueType::Int32;
	case EUtilityFactType::Float32:
		return FValueType::Float32;
	}
	return FValueType::Bool;
}
}
