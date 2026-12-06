#include "Utility/Prepared/UtilityPreparedProfile.h"

#include "../Data/Structs/UtilityPreparedWork.h"
#include "Utility/Prepared/UtilityEvaluationSchedule.h"
#include "Utility/Data/Structs/UtilityScheduledInput.h"

#include <array>

namespace Nexus::Utility
{
std::optional<FUtilityResult> FUtilityPreparedProfile::EvaluateIfDue(const FUtilityPreparedInput& Input,
	FUtilityEvaluationSchedule& Schedule, const FUtilityEvaluationTiming& Timing) const
{
	if (!Schedule.IsDue(Timing))
	{
		return std::nullopt;
	}
	const FUtilityResult Result = Evaluate(Input);
	if (Result.Status != EUtilityResultStatus::InvalidRequest)
	{
		Schedule.RecordEvaluation(Timing.Now);
	}
	return Result;
}

bool FUtilityPreparedProfile::EvaluateBatchIfDue(
	std::span<const FUtilityScheduledInput> Inputs, std::span<std::optional<FUtilityResult>> Results) const
{
	if (Inputs.size() != Results.size())
	{
		return false;
	}

	constexpr FUtilityIndex LaneCount = FUtilityPreparedWork::LaneCount;
	std::array<FUtilityIndex, LaneCount> Due{};
	FUtilityIndex Count = 0;
	for (FUtilityIndex Index = 0; Index < Inputs.size(); ++Index)
	{
		const FUtilityScheduledInput& Input = Inputs[Index];
		Results[Index].reset();
		if (Input.Schedule && !Input.Schedule->IsDue(Input.Timing))
		{
			continue;
		}

		Due[Count++] = Index;
		if (Count == LaneCount)
		{
			EvaluateDue(Inputs, Results, Due);
			Count = 0;
		}
	}

	if (Count != 0)
	{
		EvaluateDue(Inputs, Results, std::span<const FUtilityIndex>(Due).first(Count));
	}
	return true;
}

void FUtilityPreparedProfile::EvaluateDue(std::span<const FUtilityScheduledInput> Inputs,
	std::span<std::optional<FUtilityResult>> Results, std::span<const FUtilityIndex> Due) const
{
	constexpr FUtilityIndex LaneCount = FUtilityPreparedWork::LaneCount;
	std::array<FUtilityPreparedInput, LaneCount> Batch;
	std::array<FUtilityResult, LaneCount> Evaluated;
	for (FUtilityIndex Lane = 0; Lane < Due.size(); ++Lane)
	{
		Batch[Lane] = Inputs[Due[Lane]].Input;
	}

	const bool bCompleted = EvaluateBatch(std::span<const FUtilityPreparedInput>(Batch).first(Due.size()),
		std::span<FUtilityResult>(Evaluated).first(Due.size()));
	if (!bCompleted)
	{
		return;
	}

	for (FUtilityIndex Lane = 0; Lane < Due.size(); ++Lane)
	{
		const FUtilityIndex Index = Due[Lane];
		const FUtilityScheduledInput& Input = Inputs[Index];
		Results[Index] = Evaluated[Lane];
		if (Input.Schedule && Evaluated[Lane].Status != EUtilityResultStatus::InvalidRequest)
		{
			Input.Schedule->RecordEvaluation(Input.Timing.Now);
		}
	}
}
}
