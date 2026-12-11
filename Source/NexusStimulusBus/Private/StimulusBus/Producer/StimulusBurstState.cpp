#include "StimulusBus/Producer/StimulusBurstState.h"

#include "StimulusBus/Validation/StimulusValidation.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <algorithm>
#include <limits>

namespace Nexus::StimulusBus
{
bool FStimulusBurstState::IsConfigValid(
	const FStimulusBurstConfig& Config, const std::span<const FStimulusBurstCategory> Categories) noexcept
{
	// A drained output queue must be able to close every group at once.
	if (Config.ActiveGroups == 0 || Config.PendingOutputs < Config.ActiveGroups || Config.MaxCount == 0
		|| Categories.size() > (std::numeric_limits<FStimulusCategoryId>::max)())
	{
		return false;
	}
	std::size_t Total = sizeof(FStimulusBurstState);
	return FStimulusValidation::AddStorageBytes(Config.ActiveGroups, sizeof(FStimulusBurstGroup), Total)
		&& FStimulusValidation::AddStorageBytes(Config.PendingOutputs, sizeof(FStimulusInput), Total)
		&& FStimulusValidation::AddStorageBytes(Categories.size(), sizeof(FStimulusBurstCategory), Total)
		&& std::all_of(Categories.begin(), Categories.end(), IsCategoryValid);
}

EStimulusStatus FStimulusBurstState::Prepare(
	const FStimulusBurstConfig& InConfig, const std::span<const FStimulusBurstCategory> InCategories) noexcept
{
	Config = InConfig;
	if (!Categories.TryAssign(InCategories.begin(), InCategories.end()))
	{
		return EStimulusStatus::AllocationFailure;
	}
	std::sort(Categories.begin(), Categories.end(), IsCategoryBefore);
	for (std::size_t Index = 1; Index < Categories.size(); ++Index)
	{
		if (Categories[Index - 1].Id == Categories[Index].Id)
		{
			return EStimulusStatus::InvalidConfig;
		}
	}
	if (!Groups.TryReserve(Config.ActiveGroups) || !Pending.TryReserve(Config.PendingOutputs))
	{
		return EStimulusStatus::AllocationFailure;
	}
	return EStimulusStatus::Ok;
}

bool FStimulusBurstState::IsCategoryBefore(
	const FStimulusBurstCategory& Left, const FStimulusBurstCategory& Right) noexcept
{
	return Left.Id < Right.Id;
}

bool FStimulusBurstState::IsCategoryBeforeId(
	const FStimulusBurstCategory& Left, const FStimulusCategoryId Right) noexcept
{
	return Left.Id < Right;
}

bool FStimulusBurstState::IsCategoryValid(const FStimulusBurstCategory& Category) noexcept
{
	return Category.Id != 0 && Category.WindowUs != 0;
}

const FStimulusBurstCategory* FStimulusBurstState::FindCategory(const FStimulusCategoryId Category) const noexcept
{
	const RuntimeSupport::FBuffer<FStimulusBurstCategory>::const_iterator Found =
		std::lower_bound(Categories.begin(), Categories.end(), Category, IsCategoryBeforeId);
	return Found != Categories.end() && Found->Id == Category ? &*Found : nullptr;
}

std::size_t FStimulusBurstState::FindGroup(const FStimulusKey& Key) const noexcept
{
	for (std::size_t Index = 0; Index < Groups.size(); ++Index)
	{
		const FStimulusKey& First = Groups[Index].Aggregate.Key;
		if (Key.Source == First.Source && Key.Emitter == First.Emitter && Key.Category == First.Category)
		{
			return Index;
		}
	}
	return Groups.size();
}

void FStimulusBurstState::Merge(FStimulusBurstGroup& Group, const FStimulusInput& Input) const noexcept
{
	const FStimulusKey FirstKey = Group.Aggregate.Key;
	const FStimulusCount CombinedCount = Group.Aggregate.Count + 1U;
	// Equal strength retains the earlier representative in the ordered stream.
	if (Input.Strength > Group.Aggregate.Strength)
	{
		Group.Aggregate = Input;
		Group.Aggregate.Key = FirstKey;
	}
	Group.Aggregate.Count = CombinedCount;
}

EStimulusStatus FStimulusBurstState::Submit(const FStimulusInput& Input) noexcept
{
	if (bIsFinished)
	{
		return EStimulusStatus::WrongState;
	}
	const FStimulusTime Time = Input.Key.SimTimeUs;
	if (Input.Count != 1 || Time < Watermark || (bHasLastKey && Input.Key <= LastKey)
		|| !FStimulusValidation::IsEventShapeValid(Input, Time))
	{
		return EStimulusStatus::InvalidInput;
	}
	const FStimulusBurstCategory* const Category = FindCategory(Input.Key.Category);
	if (Category == nullptr)
	{
		return EStimulusStatus::UnknownCategory;
	}
	const std::size_t Found = FindGroup(Input.Key);
	const bool bHasLiveGroup = Found != Groups.size() && !IsExpired(Groups[Found], Time);
	const bool bIsSplit = bHasLiveGroup && Groups[Found].Aggregate.Count == Config.MaxCount;
	const std::size_t Removed = CountExpirations(Time) + (bIsSplit ? 1U : 0U);
	if (!HasPendingRoom(Removed))
	{
		return EStimulusStatus::PendingOutputsFull;
	}
	if (!bHasLiveGroup && Groups.size() - Removed >= Config.ActiveGroups)
	{
		return EStimulusStatus::ActiveGroupsFull;
	}

	const std::size_t PreviousSize = Groups.size();
	const std::size_t Retained = FlushGroups(Time, bIsSplit ? Found : PreviousSize);
	Groups.resize(Retained);
	if (bHasLiveGroup && !bIsSplit)
	{
		const std::size_t Index = FindGroup(Input.Key);
		NEXUS_CHECKF(Index < Groups.size(), "A live stimulus group must remain after expiration");
		Merge(Groups[Index], Input);
	}
	else
	{
		Groups.push_back({Input, Category->WindowUs});
	}
	CountSplits = FStimulusValidation::AddSaturating(CountSplits, bIsSplit ? 1U : 0U);
	LastKey = Input.Key;
	bHasLastKey = true;
	return EStimulusStatus::Ok;
}
} // namespace Nexus::StimulusBus
