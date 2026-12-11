#include "Utility/UtilityFixtureRunner.h"

namespace Nexus::Utility
{
bool FUtilityFixtureRunner::IsInvalid(EUtilityFixtureOutcome Outcome) noexcept
{
	return Outcome >= EUtilityFixtureOutcome::InvalidSet && Outcome <= EUtilityFixtureOutcome::InvalidExpectation;
}

const TCHAR* FUtilityFixtureRunner::Describe(EUtilityFixtureOutcome Outcome) noexcept
{
	switch (Outcome)
	{
	case EUtilityFixtureOutcome::Passed: return TEXT("pass");
	case EUtilityFixtureOutcome::InvalidSet: return TEXT("invalid-set");
	case EUtilityFixtureOutcome::InvalidFixture: return TEXT("invalid-fixture");
	case EUtilityFixtureOutcome::InvalidProfile: return TEXT("invalid-profile");
	case EUtilityFixtureOutcome::InvalidFact: return TEXT("invalid-fact");
	case EUtilityFixtureOutcome::InvalidTarget: return TEXT("invalid-target");
	case EUtilityFixtureOutcome::InvalidExpectation: return TEXT("invalid-expectation");
	case EUtilityFixtureOutcome::ExpectationUnavailable: return TEXT("expectation-unavailable");
	case EUtilityFixtureOutcome::WinnerMismatch: return TEXT("winner-mismatch");
	case EUtilityFixtureOutcome::OrderMismatch: return TEXT("order-mismatch");
	case EUtilityFixtureOutcome::Tie: return TEXT("tie");
	case EUtilityFixtureOutcome::Margin: return TEXT("margin");
	}
	return TEXT("unknown");
}

const TCHAR* FUtilityFixtureRunner::Describe(const FUtilityFixtureRow& Row) noexcept
{
	switch (Row.Input.Rejection)
	{
	case EUtilityRejection::TargetUnavailable: return TEXT("target-provider-unavailable");
	case EUtilityRejection::NoTarget: return TEXT("empty-target-frame");
	case EUtilityRejection::StaleTarget: return TEXT("stale-target");
	case EUtilityRejection::IncompatibleTargetFacts: return TEXT("incompatible-target-facts");
	case EUtilityRejection::GateRejected: return TEXT("gate-rejected");
	case EUtilityRejection::MissingFact: return TEXT("missing-fact");
	case EUtilityRejection::MissingPersonality: return TEXT("missing-personality");
	case EUtilityRejection::Cooldown: return TEXT("cooldown");
	case EUtilityRejection::None: break;
	}
	switch (Row.Evaluation.Disposition)
	{
	case EUtilityCandidateDisposition::Ineligible: return TEXT("ineligible");
	case EUtilityCandidateDisposition::OnCooldown: return TEXT("cooldown");
	case EUtilityCandidateDisposition::NonFiniteInput: return TEXT("nonfinite-fact");
	case EUtilityCandidateDisposition::ZeroPreference: return TEXT("zero-score");
	case EUtilityCandidateDisposition::BelowThreshold: return TEXT("below-threshold");
	case EUtilityCandidateDisposition::Qualified: return TEXT("qualified");
	}
	return TEXT("unknown");
}
}
