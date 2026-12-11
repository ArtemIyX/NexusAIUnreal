#include "StimulusBus/Frame/StimulusBusState.h"

#include "StimulusBus/Validation/StimulusValidation.h"

#include <algorithm>
#include <limits>

namespace Nexus::StimulusBus
{
bool FStimulusBusState::IsConfigValid(
	const FStimulusBusConfig& Config, const std::span<const FStimulusCategory> Categories) noexcept
{
	constexpr FStimulusLaneId MaxLanes = 64;
	constexpr FStimulusCount MinRingSlots = 2;
	constexpr FStimulusCount MaxRingSlots = 8;
	const std::uint64_t LaneEvents = std::uint64_t{Config.WriterLanes} * Config.EventsPerLane;
	if (Config.WriterLanes == 0 || Config.WriterLanes > MaxLanes || Config.CandidateEvents > LaneEvents
		|| Config.OutputEvents > Config.CandidateEvents || Config.RingSlots < MinRingSlots
		|| Config.RingSlots > MaxRingSlots || (Config.RingSlots & (Config.RingSlots - 1)) != 0
		|| Categories.size() > (std::numeric_limits<FStimulusCategoryId>::max)())
	{
		return false;
	}
	std::size_t Total = sizeof(FStimulusBusState);
	for (FStimulusLaneId Lane = 0; Lane < Config.WriterLanes; ++Lane)
	{
		if (!FStimulusValidation::AddStorageBytes(Config.EventsPerLane, sizeof(FStimulusLaneRow), Total)
			|| !FStimulusValidation::AddStorageBytes(Config.BytesPerLane, sizeof(std::byte), Total))
		{
			return false;
		}
	}
	if (!FStimulusValidation::AddStorageBytes(Config.RingSlots, sizeof(FStimulusBatch), Total))
	{
		return false;
	}
	for (FStimulusCount Batch = 0; Batch <= Config.RingSlots; ++Batch)
	{
		if (!FStimulusValidation::AddStorageBytes(Config.OutputEvents, sizeof(FStimulusEvent), Total)
			|| !FStimulusValidation::AddStorageBytes(Config.OutputBytes, sizeof(std::byte), Total)
			|| !FStimulusValidation::AddStorageBytes(Config.AmbientOperations, sizeof(FAmbientMessage), Total))
		{
			return false;
		}
	}
	return FStimulusValidation::AddStorageBytes(Config.WriterLanes, sizeof(FStimulusLane), Total)
		&& FStimulusValidation::AddStorageBytes(Config.CandidateEvents, sizeof(FStimulusCandidate), Total)
		&& FStimulusValidation::AddStorageBytes(Config.CandidateEvents, sizeof(FStimulusRankedCandidate), Total)
		&& FStimulusValidation::AddStorageBytes(Config.CandidateEvents, sizeof(std::uint8_t), Total)
		&& FStimulusValidation::AddStorageBytes(Categories.size(), sizeof(FStimulusCategory), Total)
		&& std::all_of(Categories.begin(), Categories.end(), FStimulusValidation::IsCategoryValid);
}

EStimulusStatus FStimulusBusState::Prepare(
	const FStimulusBusConfig& InConfig, const std::span<const FStimulusCategory> InCategories) noexcept
{
	Config = InConfig;
	if (!Categories.TryAssign(InCategories.begin(), InCategories.end()))
	{
		return EStimulusStatus::AllocationFailure;
	}
	std::sort(Categories.begin(), Categories.end(), FStimulusValidation::IsCategoryBefore);
	for (std::size_t Index = 1; Index < Categories.size(); ++Index)
	{
		if (Categories[Index - 1].Id == Categories[Index].Id)
		{
			return EStimulusStatus::InvalidConfig;
		}
	}

	if (!Lanes.TryResize(Config.WriterLanes))
	{
		return EStimulusStatus::AllocationFailure;
	}
	for (FStimulusLane& Lane : Lanes)
	{
		if (!Lane.Prepare(Config.EventsPerLane, Config.BytesPerLane))
		{
			return EStimulusStatus::AllocationFailure;
		}
	}
	if (!Candidates.TryReserve(Config.CandidateEvents) || !RankedCandidates.TryReserve(Config.CandidateEvents)
		|| !Retained.TryResize(Config.CandidateEvents) || !Sealed.TryReserve(Config))
	{
		return EStimulusStatus::AllocationFailure;
	}
	return Ring.Prepare(Config);
}

EStimulusStatus FStimulusBusState::BeginFrame(const FStimulusFrameId Id, const FStimulusTime PublicationTimeUs) noexcept
{
	if (Mode != EStimulusFrameState::Idle)
	{
		return EStimulusStatus::WrongState;
	}
	if (bHasHistory && (Id <= LastFrame || PublicationTimeUs < LastTimeUs))
	{
		return EStimulusStatus::InvalidInput;
	}

	for (FStimulusLaneId Lane = 0; Lane < Config.WriterLanes; ++Lane)
	{
		Lanes[Lane].Reset();
	}
	InvalidLane.store(false, std::memory_order_relaxed);
	Sealed.Frame = {Id, PublicationTimeUs, DiscardedFrames, RejectedFrames, {}};
	Candidates.clear();
	Sealed.Events.clear();
	Sealed.Bytes.clear();
	Sealed.Ambient.clear();
	AmbientFailure = EStimulusStatus::Ok;
	Mode = EStimulusFrameState::Open;
	return EStimulusStatus::Ok;
}

EStimulusStatus FStimulusBusState::DiscardFrame() noexcept
{
	if (Mode == EStimulusFrameState::Idle)
	{
		return EStimulusStatus::WrongState;
	}
#if NEXUS_CHECKS_ENABLED
	for (FStimulusLaneId Lane = 0; Lane < Config.WriterLanes; ++Lane)
	{
		Lanes[Lane].AssertIdle();
	}
#endif
	if (Mode != EStimulusFrameState::Rejected && !Sealed.Ambient.empty())
	{
		return EStimulusStatus::AmbientReconciliationRequired;
	}
	DiscardedFrames = FStimulusValidation::AddSaturating(DiscardedFrames, 1);
	FinishFrame();
	return EStimulusStatus::Ok;
}

void FStimulusBusState::FinishFrame() noexcept
{
	LastFrame = Sealed.Frame.Id;
	LastTimeUs = Sealed.Frame.PublicationTimeUs;
	bHasHistory = true;
	Mode = EStimulusFrameState::Idle;
}

const FStimulusCategory* FStimulusBusState::FindCategory(const FStimulusCategoryId Id) const noexcept
{
	const RuntimeSupport::FBuffer<FStimulusCategory>::const_iterator Found =
		std::lower_bound(Categories.begin(), Categories.end(), Id, FStimulusValidation::IsCategoryBeforeId);
	return Found != Categories.end() && Found->Id == Id ? &*Found : nullptr;
}

EStimulusStatus FStimulusBusState::Emit(
	const FStimulusLaneId Lane, const FStimulusInput& Input, const std::span<const std::byte> Payload) noexcept
{
	if (Mode != EStimulusFrameState::Open)
	{
		return EStimulusStatus::WrongState;
	}
	if (Lane >= Config.WriterLanes)
	{
		InvalidLane.store(true, std::memory_order_relaxed);
		return EStimulusStatus::InvalidInput;
	}

	FStimulusLane& Writer = Lanes[Lane];
#if NEXUS_CHECKS_ENABLED
	Writer.TakeWriter();
#endif
	const EStimulusStatus Status = EmitToLane(Writer, Input, Payload);
#if NEXUS_CHECKS_ENABLED
	Writer.EndWriter();
#endif
	return Status;
}

EStimulusStatus FStimulusBusState::EmitToLane(
	FStimulusLane& Lane, const FStimulusInput& Input, const std::span<const std::byte> Payload) const noexcept
{
	if (!FStimulusValidation::IsEventShapeValid(Input, Sealed.Frame.PublicationTimeUs))
	{
		Lane.Reject(EStimulusStatus::InvalidInput);
		return EStimulusStatus::InvalidInput;
	}

	const FStimulusCategory* const Category = FindCategory(Input.Key.Category);
	if (Category == nullptr)
	{
		Lane.DropUnknown();
		return EStimulusStatus::UnknownCategory;
	}
	if (!FStimulusValidation::DoesEventMatchCategory(Input, *Category))
	{
		Lane.Reject(EStimulusStatus::InvalidInput);
		return EStimulusStatus::InvalidInput;
	}
	return Lane.Emit(Input, Payload, Category->Priority);
}
} // namespace Nexus::StimulusBus
