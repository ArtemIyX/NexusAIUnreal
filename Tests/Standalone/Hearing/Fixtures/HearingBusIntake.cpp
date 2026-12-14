#include "HearingBusIntake.h"

#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"
#include "StimulusBus/Data/Enums/EStimulusFlag.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::Hearing::Tests
{
bool FHearingBusIntake::Prepare(const FHearingCount InCapacity, const std::span<const FHearingCategoryId> Categories)
{
	FHearingBusIntake Candidate;
	if (!Categories.empty())
	{
		Candidate.Supported.assign(Categories.begin(), Categories.end());
	}
	std::sort(Candidate.Supported.begin(), Candidate.Supported.end());
	if ((!Candidate.Supported.empty() && Candidate.Supported.front() == 0)
		|| std::adjacent_find(Candidate.Supported.begin(), Candidate.Supported.end()) != Candidate.Supported.end())
	{
		return false;
	}
	Candidate.Sounds.reserve(InCapacity);
	Candidate.Capacity = InCapacity;
	*this = std::move(Candidate);
	return true;
}

bool FHearingBusIntake::IsSupported(const StimulusBus::FStimulusInput& Input) const noexcept
{
	constexpr StimulusBus::FStimulusFlags Indoor =
		static_cast<StimulusBus::FStimulusFlags>(StimulusBus::EStimulusFlag::Indoor);
	return Input.Kind == StimulusBus::EStimulusKind::Sound && Input.RoomId == 0 && (Input.Flags & Indoor) == 0
		&& std::binary_search(Supported.begin(), Supported.end(), Input.Key.Category);
}

EHearingFixtureStatus FHearingBusIntake::CopyNext(
	StimulusBus::FStimulusConsumer& Consumer, FHearingIntakeStats& Stats) noexcept
{
	using StimulusBus::EStimulusStatus;
	using StimulusBus::FStimulusEvent;
	Stats = {};
	StimulusBus::FStimulusLease Lease;
	const EStimulusStatus Status = Consumer.TryAcquireNext(Lease);
	if (Status != EStimulusStatus::Ok)
	{
		return Status == EStimulusStatus::Empty ? EHearingFixtureStatus::Empty : EHearingFixtureStatus::BusFailure;
	}
	const std::span<const FStimulusEvent> Rows = Lease.GetEvents();
	Stats.Rows = Rows.size();
	for (const FStimulusEvent& Row : Rows)
	{
		Stats.Supported += IsSupported(Row.Input) ? 1U : 0U;
	}
	Stats.Filtered = Stats.Rows - Stats.Supported;
	if (Stats.Supported > Capacity || Rows.size() > (std::numeric_limits<FHearingCount>::max)())
	{
		Stats.CapacityDropped = Stats.Supported;
		return EHearingFixtureStatus::SoundCap;
	}

	constexpr double CmToM = 0.01;
	const std::uint64_t Frame = Lease.GetFrame()->Id;
	Sounds.clear();
	for (FHearingCount Row = 0; Row < Rows.size(); ++Row)
	{
		const StimulusBus::FStimulusInput& Input = Rows[Row].Input;
		if (IsSupported(Input))
		{
			Sounds.push_back({{Frame, Row},
				{Input.Key.SimTimeUs, Input.Key.Category,
					{Input.Position.X * CmToM, Input.Position.Y * CmToM, Input.Position.Z * CmToM}, Input.Strength}});
		}
	}
	Lease.Release();
	return EHearingFixtureStatus::Ok;
}
} // namespace Nexus::Hearing::Tests
