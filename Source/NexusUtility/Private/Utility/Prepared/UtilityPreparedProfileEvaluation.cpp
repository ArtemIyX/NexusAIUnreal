#include "Utility/Prepared/UtilityPreparedProfile.h"

#include "UtilityPreparedEvaluation.h"

#include <algorithm>

namespace Nexus::Utility
{
FUtilityResult FUtilityPreparedProfile::Evaluate(const FUtilityPreparedInput& Input) const
{
	if (!Data)
	{
		return {EUtilityResultStatus::InvalidRequest, std::nullopt,
			FUtilityValidationFailure{EUtilityValidationReason::PreparedProfileMissing}};
	}

	FUtilityResult Result;
	FUtilityPreparedEvaluation::Run(*Data, std::span{&Input, 1}, std::span{&Result, 1});
	return Result;
}

bool FUtilityPreparedProfile::EvaluateBatch(
	std::span<const FUtilityPreparedInput> Inputs, std::span<FUtilityResult> Results) const
{
	if (Inputs.size() != Results.size())
	{
		return false;
	}
	if (!Data)
	{
		const FUtilityResult Result{EUtilityResultStatus::InvalidRequest, std::nullopt,
			FUtilityValidationFailure{EUtilityValidationReason::PreparedProfileMissing}};
		std::fill(Results.begin(), Results.end(), Result);
		return true;
	}

	constexpr FUtilityIndex Lanes = FUtilityPreparedWork::LaneCount;
	for (FUtilityIndex Offset = 0; Offset < Inputs.size();)
	{
		const FUtilityIndex Count = std::min<FUtilityIndex>(Lanes, Inputs.size() - Offset);
		FUtilityPreparedEvaluation::Run(*Data, Inputs.subspan(Offset, Count), Results.subspan(Offset, Count));
		Offset += Count;
	}
	return true;
}

}
