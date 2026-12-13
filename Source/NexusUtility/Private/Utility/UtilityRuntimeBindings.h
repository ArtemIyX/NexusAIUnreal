#pragma once

#include "UtilityBoundFact.h"
#include "Utility/UtilityRuntimeProfile.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"
#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"

namespace Nexus::Utility
{
class FUtilityRuntimeBindings
{
public:
	FUtilityRuntimeBindings() noexcept = default;

	[[nodiscard]] static FUtilityProfileError MeasureScalar(std::span<const FUtilityProfileFact> Facts,
		std::span<const FUtilityProfileOption> Options, Blackboard::FBlackboardLayoutHash LayoutHash,
		FUtilityRuntimeProfileCapacity& OutCapacity) noexcept;
	[[nodiscard]] FUtilityProfileError PrepareLayout(std::span<const FUtilityProfileFact> Facts) noexcept;
	[[nodiscard]] FUtilityProfileError Bind(const FUtilityCookedProfile& Profile) noexcept;

	[[nodiscard]] bool WriteFact(Blackboard::FBlackboardBoard& Board, FUtilityIndex Index,
		const FUtilityProfileFact& Fact, double Value) const noexcept;
	[[nodiscard]] FUtilityProfileError EvaluateGate(FUtilityIndex Index, const FUtilityCookedProfile& Profile,
		const FUtilityFactSnapshot& Facts, bool& bOutEligible) const noexcept;
	[[nodiscard]] FUtilityProfileError EvaluateGates(const FUtilityCookedProfile& Profile,
		const FUtilityFactSnapshot& Agent, const FUtilityFactSnapshot* Target, std::span<std::uint8_t> Out) const noexcept;

	void PrepareStaticEvaluator(const FUtilityCookedProfile& Profile) noexcept;
	[[nodiscard]] const FUtilityPreparedProfile* GetStaticEvaluator() const noexcept
	{
		return bHasStaticEvaluator ? &StaticEvaluator : nullptr;
	}

	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

	Blackboard::FBlackboardLayout Layout;

private:
	[[nodiscard]] static FUtilityProfileError LayoutRecipe(std::span<const FUtilityProfileFact> Facts,
		Blackboard::FBlackboardLayout* Prepared, Blackboard::FBlackboardPreparation& OutCapacity) noexcept;
	[[nodiscard]] FUtilityProfileError SetBoardFacts(Blackboard::FBlackboardBoard& Board, const FUtilityCookedProfile& Profile,
		const FUtilityFactSnapshot& Agent, const FUtilityFactSnapshot* Target) const noexcept;
	[[nodiscard]] FUtilityProfileError BindGate(FUtilityIndex Index, const FUtilityCookedProfile& Profile) noexcept;
	[[nodiscard]] bool BindFact(FUtilityIndex Index, const FUtilityProfileFact& Fact) noexcept;
	[[nodiscard]] static Blackboard::FBlackboardWriterId WriterFor(EUtilityFactSource Source) noexcept;
	[[nodiscard]] static Blackboard::FBlackboardDefaultValue DefaultFor(const FUtilityProfileFact& Fact) noexcept;
	[[nodiscard]] static Blackboard::EBlackboardValueType ToBlackboardType(EUtilityFactType Type) noexcept;

	FUtilityPreparedProfile StaticEvaluator;
	bool bHasStaticEvaluator = false;

	std::array<FUtilityBoundFact, FUtilityProfileLimits::MaxFacts> BoundFacts;
	std::array<ConditionVM::FConditionProgram, FUtilityProfileLimits::MaxOptions> Programs;
};
}
