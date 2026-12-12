#pragma once

#include "Utility/NexusUtilityFixtureSet.h"
#include "Utility/UtilityFixtureReport.h"
#include "Utility/UtilityRuntimeEvaluator.h"

namespace Nexus::Utility
{
struct FUtilityFixtureInputs;
struct FUtilityDecisionCapture;

// The game-thread caller owns scratch and may reuse it for preview, CI and proposed weight validation.
class NEXUSAIEDITOR_API FUtilityFixtureRunner
{
public:
	static constexpr int32 MaxFixtures = 128;

	[[nodiscard]] FUtilityFixtureResult Run(const FUtilityRuntimeProfile& Profile, const FNexusUtilityDecisionFixture& Fixture);
	[[nodiscard]] FUtilityFixtureReport RunSet(const UNexusUtilityFixtureSet& Set);
	[[nodiscard]] FUtilityFixtureResult Preview(const FUtilityRuntimeProfile& Profile, const FNexusUtilityDecisionFixture& Input);
	[[nodiscard]] FUtilityFixtureResult Replay(const FUtilityDecisionCapture& Capture);

	[[nodiscard]] static bool IsInvalid(EUtilityFixtureOutcome Outcome) noexcept;
	[[nodiscard]] static const TCHAR* Describe(EUtilityFixtureOutcome Outcome) noexcept;
	[[nodiscard]] static const TCHAR* Describe(const FUtilityFixtureRow& Row) noexcept;

private:
	[[nodiscard]] FUtilityFixtureResult RunInput(const FUtilityRuntimeProfile& Profile,
		const FNexusUtilityDecisionFixture& Fixture, bool bCheckExpectations);
	void EvaluateInput(const FUtilityRuntimeProfile& Profile, const FUtilityRuntimeInput& Input, FUtilityFixtureResult& Result);
	[[nodiscard]] static EUtilityFixtureOutcome BuildInputs(const FUtilityRuntimeProfile& Profile,
		const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureInputs& Out, FUtilityProfileError& Error,
		bool bRequireAuthoredCooldown);
	[[nodiscard]] static bool IsExpectationValid(const FUtilityCookedProfile& Profile, const FNexusUtilityDecisionFixture& Fixture);
	[[nodiscard]] static EUtilityFixtureOutcome CheckExpectations(
		const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureResult& Result);
	[[nodiscard]] static EUtilityFixtureOutcome CheckWinner(const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureResult& Result);
	[[nodiscard]] static EUtilityFixtureOutcome CheckOrder(const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureResult& Result);
	[[nodiscard]] static EUtilityFixtureOutcome Compare(
		const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Follower, double Minimum, FUtilityFixtureResult& Result);

	static void CollectRows(const FUtilityCookedProfile& Profile, FUtilityFixtureResult& Result,
		std::span<const FUtilityRuntimeRow> Rows, std::span<const FUtilityCandidateDiagnostic> Diagnostics);
	[[nodiscard]] static FUtilityCandidateKey ToKey(const FNexusUtilityFixtureChoice& Choice) noexcept;

	FUtilityRuntimeEvaluator Evaluator;
};
}
