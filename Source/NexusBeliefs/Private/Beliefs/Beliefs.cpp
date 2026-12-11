#include "Beliefs/Beliefs.h"

#include "BeliefStorage.h"

#include <utility>

namespace Nexus::Beliefs
{
FBeliefs::FBeliefs() noexcept = default;
FBeliefs::~FBeliefs() = default;

EBeliefStatus FBeliefs::MeasurePreparation(const FBeliefSettings& Settings, std::size_t& OutBytes) noexcept
{
	return FBeliefStorage::Measure(Settings, OutBytes);
}

EBeliefStatus FBeliefs::Prepare(const FBeliefAudienceId Audience, const FBeliefSettings& Settings) noexcept
{
	if (Audience == 0)
	{
		return EBeliefStatus::InvalidSettings;
	}
	std::size_t Bytes = 0;
	const EBeliefStatus Status = MeasurePreparation(Settings, Bytes);
	if (Status != EBeliefStatus::Ok)
	{
		return Status;
	}
	RuntimeSupport::TUnique<FBeliefStorage> Candidate = RuntimeSupport::TryMakeUnique<FBeliefStorage>();
	if (!Candidate || !Candidate->TryPrepare(Audience, Settings, Bytes, Storage.get()))
	{
		return EBeliefStatus::AllocationFailure;
	}
	Storage = std::move(Candidate);
	return EBeliefStatus::Ok;
}

EBeliefStatus FBeliefs::Update(const FBeliefUpdate& Update) noexcept
{
	return Storage ? Storage->Update(Update) : EBeliefStatus::NotPrepared;
}

std::span<const FBeliefTrack> FBeliefs::GetTracks() const noexcept
{
	return Storage ? std::span<const FBeliefTrack>{Storage->GetActive().Published} : std::span<const FBeliefTrack>{};
}

const FBeliefTrack* FBeliefs::FindTrack(const FBeliefTrackHandle Handle) const noexcept
{
	if (!Storage || Handle.Generation == 0 || Handle.Slot >= Storage->GetActive().Slots.size())
	{
		return nullptr;
	}
	for (const FBeliefTrack& Track : GetTracks())
	{
		if (Track.Handle == Handle)
		{
			return &Track;
		}
	}
	return nullptr;
}

std::span<const FBeliefTransition> FBeliefs::GetTransitions() const noexcept
{
	return Storage ? std::span<const FBeliefTransition>{Storage->GetActive().Transitions}
				   : std::span<const FBeliefTransition>{};
}

std::span<const FBeliefMode> FBeliefs::GetModes(const FBeliefTrackHandle Handle) const noexcept
{
	if (!Storage || Handle.Slot >= Storage->GetActive().Slots.size() || Handle.Generation == 0)
	{
		return {};
	}
	const FBeliefState& State = Storage->GetActive();
	const FBeliefTrackRecord& Record = State.Slots[Handle.Slot];
	if (Record.Filtered.Handle != Handle)
	{
		return {};
	}
	return {State.Modes.data() + Handle.Slot * FBeliefState::MaxModes, Record.ModeCount};
}

std::span<const FBeliefReappearance> FBeliefs::GetReappearance(const FBeliefTrackHandle Handle) const noexcept
{
	if (!Storage || Handle.Slot >= Storage->GetActive().Slots.size() || Handle.Generation == 0)
	{
		return {};
	}
	const FBeliefState& State = Storage->GetActive();
	const FBeliefTrackRecord& Record = State.Slots[Handle.Slot];
	if (!State.bPublishesReappearance || Record.Filtered.Handle != Handle)
	{
		return {};
	}
	return {State.Reappearance.data() + Handle.Slot * FBeliefState::MaxModes, Record.ReappearanceCount};
}

FBeliefCounters FBeliefs::GetCounters() const noexcept
{
	return Storage ? Storage->GetActive().Counters : FBeliefCounters{};
}
}
