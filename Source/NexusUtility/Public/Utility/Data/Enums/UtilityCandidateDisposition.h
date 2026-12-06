#pragma once

namespace Nexus::Utility
{
enum class EUtilityCandidateDisposition
{
	Ineligible,
	OnCooldown,
	NonFiniteInput,
	ZeroPreference,
	BelowThreshold,
	Qualified,
};
}
