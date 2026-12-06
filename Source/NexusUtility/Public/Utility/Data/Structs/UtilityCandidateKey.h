#pragma once

#include "Utility/UtilityTypes.h"

#include <compare>

namespace Nexus::Utility
{
struct FUtilityCandidateKey
{
	static constexpr FUtilitySubjectId NoSubject = 0;

	FUtilityOptionId OptionId = 0;
	FUtilitySubjectId SubjectId = NoSubject;

	[[nodiscard]] std::strong_ordering operator<=>(const FUtilityCandidateKey&) const = default;
};
}
