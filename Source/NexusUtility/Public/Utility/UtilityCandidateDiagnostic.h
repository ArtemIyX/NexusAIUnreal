#pragma once

#include "Utility/UtilityCandidateDisposition.h"
#include "Utility/UtilityCandidateKey.h"
#include "Utility/UtilityCandidateScores.h"

#include <optional>

namespace NexusUtility
{
struct FUtilityCandidateDiagnostic
{
	FUtilityCandidateKey Key;
	EUtilityCandidateDisposition Disposition = EUtilityCandidateDisposition::Ineligible;
	std::optional<FUtilityCandidateScores> Scores; // Engaged only for candidates that were scored.
};
}
