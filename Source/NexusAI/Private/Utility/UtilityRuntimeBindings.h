#pragma once

#include "UtilityBoundFact.h"
#include "Utility/UtilityRuntimeProfile.h"
#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"

namespace Nexus::Utility
{
class FUtilityRuntimeBindings
{
public:
	FUtilityRuntimeBindings() noexcept = default;

	[[nodiscard]] FUtilityProfileError PrepareLayout(std::span<const FUtilityProfileFact> Facts);
	[[nodiscard]] FUtilityProfileError Bind(const FUtilityCookedProfile& Profile);

	[[nodiscard]] bool WriteFact(Blackboard::FBlackboardBoard& Board, FUtilityIndex Index,
		const FUtilityProfileFact& Fact, double Value) const noexcept;
	[[nodiscard]] FUtilityProfileError EvaluateGate(FUtilityIndex Index, const FUtilityCookedProfile& Profile,
		const FUtilityFactSnapshot& Facts, bool& bOutEligible) const noexcept;

	Blackboard::FBlackboardLayout Layout;

private:
	[[nodiscard]] FUtilityProfileError BindGate(FUtilityIndex Index, const FUtilityCookedProfile& Profile);
	[[nodiscard]] bool BindFact(FUtilityIndex Index, const FUtilityProfileFact& Fact) noexcept;
	[[nodiscard]] static Blackboard::FBlackboardWriterId WriterFor(EUtilityFactSource Source) noexcept;
	[[nodiscard]] static Blackboard::FBlackboardDefaultValue DefaultFor(const FUtilityProfileFact& Fact) noexcept;
	[[nodiscard]] static Blackboard::EBlackboardValueType ToBlackboardType(EUtilityFactType Type) noexcept;

	std::array<FUtilityBoundFact, FUtilityProfileLimits::MaxFacts> BoundFacts;
	std::array<ConditionVM::FConditionProgram, FUtilityProfileLimits::MaxOptions> Programs;
};
}
