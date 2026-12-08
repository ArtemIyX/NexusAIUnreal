#include "StimulusBus/Producer/StimulusBurstState.h"

namespace Nexus::StimulusBus
{
bool FStimulusBurstState::IsExpired(const FStimulusBurstGroup& Group, const FStimulusTime Time) noexcept
{
	const FStimulusTime Start = Group.Aggregate.Key.SimTimeUs;
	return Time >= Start && Time - Start >= Group.WindowUs;
}

std::size_t FStimulusBurstState::CountExpirations(const FStimulusTime Time) const noexcept
{
	std::size_t Expired = 0;
	for (const FStimulusBurstGroup& Group : Groups)
	{
		if (IsExpired(Group, Time))
		{
			++Expired;
		}
	}
	return Expired;
}

bool FStimulusBurstState::HasPendingRoom(const std::size_t Count) const noexcept
{
	return Count <= Config.PendingOutputs - Pending.size();
}

std::size_t FStimulusBurstState::FlushGroups(const FStimulusTime Time, const std::size_t SplitIndex) noexcept
{
	std::size_t Retained = 0;
	for (std::size_t Index = 0; Index < Groups.size(); ++Index)
	{
		const FStimulusBurstGroup& Group = Groups[Index];
		if (Index == SplitIndex || IsExpired(Group, Time))
		{
			Pending.push_back(Group.Aggregate);
			continue;
		}
		Groups[Retained] = Group;
		++Retained;
	}
	return Retained;
}

EStimulusStatus FStimulusBurstState::Flush(const FStimulusTime WatermarkUs) noexcept
{
	if (bIsFinished)
	{
		return EStimulusStatus::WrongState;
	}
	if (WatermarkUs < Watermark || (bHasLastKey && WatermarkUs < LastKey.SimTimeUs))
	{
		return EStimulusStatus::InvalidInput;
	}
	if (!HasPendingRoom(CountExpirations(WatermarkUs)))
	{
		return EStimulusStatus::PendingOutputsFull;
	}

	const std::size_t Retained = FlushGroups(WatermarkUs, Groups.size());
	Groups.resize(Retained);
	Watermark = WatermarkUs;
	return EStimulusStatus::Ok;
}

EStimulusStatus FStimulusBurstState::Finish() noexcept
{
	if (bIsFinished)
	{
		return EStimulusStatus::WrongState;
	}
	if (!HasPendingRoom(Groups.size()))
	{
		return EStimulusStatus::PendingOutputsFull;
	}

	for (const FStimulusBurstGroup& Group : Groups)
	{
		Pending.push_back(Group.Aggregate);
	}
	Groups.clear();
	bIsFinished = true;
	return EStimulusStatus::Ok;
}

EStimulusStatus FStimulusBurstState::ConsumePending(const std::size_t Count) noexcept
{
	if (Count > Pending.size())
	{
		return EStimulusStatus::InvalidInput;
	}
	Pending.erase(Pending.begin(), Pending.begin() + static_cast<std::ptrdiff_t>(Count));
	return EStimulusStatus::Ok;
}
} // namespace Nexus::StimulusBus
