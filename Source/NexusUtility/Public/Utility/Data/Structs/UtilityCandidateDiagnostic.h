#pragma once

#include "Utility/Data/Enums/UtilityCandidateDisposition.h"
#include "Utility/Data/Structs/UtilityCandidateKey.h"
#include "Utility/Data/Structs/UtilityCandidateScores.h"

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
