#pragma once

#include "ConditionVM/Data/Enums/ConditionEvalError.h"

namespace Nexus::Blackboard
{
class FBlackboardView;
template <typename T> class TBlackboardKey;
}

namespace Nexus::ConditionVM::Tests
{
struct FConditionVMBenchmarkInputs;

class FConditionVMBenchmarkBaseline
{
public:
	[[nodiscard]] static EConditionEvalError LiteralBool(
		const FConditionVMBenchmarkInputs& Inputs, bool& OutValue) noexcept;
	[[nodiscard]] static EConditionEvalError BoardsBool(
		const FConditionVMBenchmarkInputs& Inputs, bool& OutValue) noexcept;
	[[nodiscard]] static EConditionEvalError BoardsFloat(
		const FConditionVMBenchmarkInputs& Inputs, float& OutValue) noexcept;
	[[nodiscard]] static EConditionEvalError ShortCircuit(
		const FConditionVMBenchmarkInputs& Inputs, bool& OutValue) noexcept;

private:
	[[nodiscard]] static EConditionEvalError CheckViews(const FConditionVMBenchmarkInputs& Inputs) noexcept;
	[[nodiscard]] static EConditionEvalError ReadWeights(
		const FConditionVMBenchmarkInputs& Inputs, float& OutAgent, float& OutSquad) noexcept;
	[[nodiscard]] static EConditionEvalError ReadFloat(const Blackboard::FBlackboardView& View,
		const Blackboard::TBlackboardKey<float>& Key, float& OutValue) noexcept;
};
}
