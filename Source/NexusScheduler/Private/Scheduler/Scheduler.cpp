#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Scheduler/SchedulerLimits.h"

#include <algorithm>
#include <utility>

namespace Nexus::Scheduler
{
bool FScheduler::SortBySliceId(const FSchedulerSliceDefinition& First, const FSchedulerSliceDefinition& Second) noexcept
{
	return First.SliceId < Second.SliceId;
}

bool FScheduler::IsPolicyValid(const FSchedulerSliceDefinition& Slice, const FSchedulerLevel LevelCount) noexcept
{
	if (Slice.OptionalPolicies.size() != LevelCount)
	{
		return false;
	}
	const FSchedulerOptionalPolicy& First = Slice.OptionalPolicies.front();
	if (!First.bIsEnabled || First.PeriodTicks != Slice.BasePeriodTicks)
	{
		return false;
	}
	for (const FSchedulerOptionalPolicy& Policy : Slice.OptionalPolicies)
	{
		if (Policy.PeriodTicks == 0)
		{
			return false;
		}
	}
	return true;
}

ESchedulerStatus FScheduler::ValidateConfig(const FSchedulerConfig& Config) noexcept
{
	if (Config.MaxRequests > FSchedulerLimits::MaxRequests || Config.Slices.size() > FSchedulerLimits::MaxSlices)
	{
		return ESchedulerStatus::InvalidLimit;
	}
	const FSchedulerDegradationConfig& Degradation = Config.Degradation;
	if (Degradation.LevelCount == 0 || Degradation.LevelCount > FSchedulerLimits::MaxLevels
		|| Degradation.ExitPermille >= Degradation.EnterPermille
		|| Degradation.EnterPermille > FSchedulerDegradationConfig::PermilleScale || Degradation.RecoveryTicks == 0)
	{
		return ESchedulerStatus::InvalidDegradation;
	}
	for (const FSchedulerSliceDefinition& Slice : Config.Slices)
	{
		if (Slice.BasePeriodTicks == 0)
		{
			return ESchedulerStatus::InvalidSlice;
		}
		if (!FScheduler::IsPolicyValid(Slice, Degradation.LevelCount))
		{
			return ESchedulerStatus::InvalidSlicePolicy;
		}
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::Initialize(const FSchedulerConfig& Config)
{
	const ESchedulerStatus Status = FScheduler::ValidateConfig(Config);
	if (Status != ESchedulerStatus::Success)
	{
		return Status;
	}

	std::vector<FSchedulerSliceDefinition> Candidate;
	Candidate.reserve(Config.Slices.size());
	for (const FSchedulerSliceDefinition& Slice : Config.Slices)
	{
		Candidate.push_back(Slice);
	}
	std::sort(Candidate.begin(), Candidate.end(), FScheduler::SortBySliceId);
	for (std::size_t Index = 1; Index < Candidate.size(); ++Index)
	{
		if (Candidate[Index - 1].SliceId == Candidate[Index].SliceId)
		{
			return ESchedulerStatus::DuplicateSlice;
		}
	}

	Slices = std::move(Candidate);
	MaxRequests = Config.MaxRequests;
	AgingWaitTicks = Config.AgingWaitTicks;
	Degradation = Config.Degradation;
	State = {};
	bIsInitialized = true;
	return ESchedulerStatus::Success;
}

FSchedulerTickResult FScheduler::PlanTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output)
{
	const ESchedulerStatus Status = ValidateTick(Input, Output);
	return {Status == ESchedulerStatus::Success ? ESchedulerStatus::PlanningUnavailable : Status};
}

std::size_t FScheduler::FindSliceIndex(const FSchedulerSliceId SliceId) const noexcept
{
	for (std::size_t Index = 0; Index < Slices.size(); ++Index)
	{
		if (Slices[Index].SliceId == SliceId)
		{
			return Index;
		}
	}
	return Slices.size();
}
}
