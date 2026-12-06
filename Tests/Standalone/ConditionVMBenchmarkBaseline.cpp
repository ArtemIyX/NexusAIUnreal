#include "ConditionVMBenchmarkBaseline.h"

#include "ConditionVMBenchmarkInputs.h"

#include <cmath>

namespace Nexus::ConditionVM::Tests
{
EConditionEvalError FConditionVMBenchmarkBaseline::LiteralBool(
	const FConditionVMBenchmarkInputs&, bool& OutValue) noexcept
{
	OutValue = true;
	return EConditionEvalError::None;
}

EConditionEvalError FConditionVMBenchmarkBaseline::CheckViews(const FConditionVMBenchmarkInputs& Inputs) noexcept
{
	const Blackboard::FBlackboardLayout* const Agent = Inputs.Context.Agent.GetLayout();
	const Blackboard::FBlackboardLayout* const Squad = Inputs.Context.Squad.GetLayout();
	if (Agent != Inputs.Layouts.Agent)
	{
		return Agent == nullptr ? EConditionEvalError::MissingAgentView : EConditionEvalError::AgentLayoutMismatch;
	}
	if (Squad != Inputs.Layouts.Squad)
	{
		return Squad == nullptr ? EConditionEvalError::MissingSquadView : EConditionEvalError::SquadLayoutMismatch;
	}
	return EConditionEvalError::None;
}

EConditionEvalError FConditionVMBenchmarkBaseline::BoardsBool(
	const FConditionVMBenchmarkInputs& Inputs, bool& OutValue) noexcept
{
	const EConditionEvalError Preflight = CheckViews(Inputs);
	if (Preflight != EConditionEvalError::None)
	{
		return Preflight;
	}
	bool bIsAgentReady = false;
	bool bIsSquadReady = false;
	if (Inputs.Context.Agent.Read(Inputs.AgentFlag, bIsAgentReady) != Blackboard::EBlackboardAccessError::None
		|| Inputs.Context.Squad.Read(Inputs.SquadFlag, bIsSquadReady) != Blackboard::EBlackboardAccessError::None)
	{
		return EConditionEvalError::BlackboardReadFailed;
	}
	constexpr FConditionEventMask Requested = 1;
	OutValue = bIsAgentReady && bIsSquadReady && (Inputs.Context.PendingEvents & Requested) != 0;
	return EConditionEvalError::None;
}

EConditionEvalError FConditionVMBenchmarkBaseline::BoardsFloat(
	const FConditionVMBenchmarkInputs& Inputs, float& OutValue) noexcept
{
	const EConditionEvalError Preflight = CheckViews(Inputs);
	if (Preflight != EConditionEvalError::None)
	{
		return Preflight;
	}
	float Agent = 0.0F;
	float Squad = 0.0F;
	const EConditionEvalError Error = ReadWeights(Inputs, Agent, Squad);
	if (Error != EConditionEvalError::None)
	{
		return Error;
	}
	const float Difference = Agent - Squad;
	if (!std::isfinite(Difference))
	{
		return EConditionEvalError::NonFiniteResult;
	}
	const float Fraction = Difference / 2.0F;
	const float UpperBounded = Fraction > 1.0F ? 1.0F : Fraction;
	OutValue = Fraction <= 0.0F ? 0.0F : UpperBounded;
	return EConditionEvalError::None;
}

EConditionEvalError FConditionVMBenchmarkBaseline::ShortCircuit(
	const FConditionVMBenchmarkInputs& Inputs, bool& OutValue) noexcept
{
	const EConditionEvalError Preflight = CheckViews(Inputs);
	if (Preflight != EConditionEvalError::None)
	{
		return Preflight;
	}
	constexpr FConditionEventMask Requested = 1;
	if ((Inputs.Context.PendingEvents & Requested) == 0)
	{
		OutValue = false;
		return EConditionEvalError::None;
	}
	float Agent = 0.0F;
	float Squad = 0.0F;
	const EConditionEvalError Error = ReadWeights(Inputs, Agent, Squad);
	if (Error == EConditionEvalError::None)
	{
		OutValue = Agent > Squad;
	}
	return Error;
}

EConditionEvalError FConditionVMBenchmarkBaseline::ReadWeights(
	const FConditionVMBenchmarkInputs& Inputs, float& OutAgent, float& OutSquad) noexcept
{
	const EConditionEvalError Agent = ReadFloat(Inputs.Context.Agent, Inputs.AgentWeight, OutAgent);
	return Agent == EConditionEvalError::None ? ReadFloat(Inputs.Context.Squad, Inputs.SquadWeight, OutSquad) : Agent;
}

EConditionEvalError FConditionVMBenchmarkBaseline::ReadFloat(
	const Blackboard::FBlackboardView& View, const Blackboard::TBlackboardKey<float>& Key, float& OutValue) noexcept
{
	const Blackboard::EBlackboardAccessError Error = View.Read(Key, OutValue);
	if (Error == Blackboard::EBlackboardAccessError::None)
	{
		return EConditionEvalError::None;
	}
	return Error == Blackboard::EBlackboardAccessError::InvalidValue ? EConditionEvalError::NonFiniteInput
																	 : EConditionEvalError::BlackboardReadFailed;
}
}
