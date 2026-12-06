#pragma once

namespace NexusUtility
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
