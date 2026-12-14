#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Frame/StimulusBusState.h"
#include "StimulusBus/Validation/StimulusValidation.h"
#include <algorithm>
#include <array>

namespace Nexus::StimulusBus
{
EStimulusStatus FStimulusBus::MeasurePreparation(const FStimulusBusConfig& Config,
	std::span<const FStimulusCategory> Categories, FStimulusPreparationCapacity& Out) noexcept
{
	if (!FStimulusBusState::IsConfigValid(Config, Categories)) { return EStimulusStatus::InvalidConfig; }
	std::array<std::uint64_t, 1024> Seen{};
	for (const auto& Category : Categories)
	{
		auto& Word = Seen[Category.Id / 64];
		const auto Bit = std::uint64_t{1} << (Category.Id % 64);
		if ((Word & Bit) != 0) { return EStimulusStatus::InvalidConfig; }
		Word |= Bit;
	}
	std::size_t Bytes = sizeof(FStimulusBusState);
	std::uint64_t Allocations = 1;
	auto Add = [&](std::size_t Count, std::size_t Width)
	{
		if (!FStimulusValidation::AddStorageBytes(Count, Width, Bytes)) { return false; }
		if (Count != 0) { ++Allocations; }
		return true;
	};
	if (!Add(Categories.size(), sizeof(FStimulusCategory)) || !Add(Config.WriterLanes, sizeof(FStimulusLane))
		|| !Add(Config.CandidateEvents, sizeof(FStimulusCandidate))
		|| !Add(Config.CandidateEvents, sizeof(FStimulusRankedCandidate)) || !Add(Config.CandidateEvents, 1)
		|| !Add(Config.RingSlots, sizeof(FStimulusBatch))) { return EStimulusStatus::InvalidConfig; }
	for (std::uint32_t Lane = 0; Lane < Config.WriterLanes; ++Lane)
	{
		if (!Add(Config.EventsPerLane, sizeof(FStimulusLaneRow)) || !Add(Config.BytesPerLane, 1)) { return EStimulusStatus::InvalidConfig; }
	}
	for (std::uint32_t Batch = 0; Batch <= Config.RingSlots; ++Batch)
	{
		if (!Add(Config.OutputEvents, sizeof(FStimulusEvent)) || !Add(Config.OutputBytes, 1)
			|| !Add(Config.AmbientOperations, sizeof(FAmbientMessage))) { return EStimulusStatus::InvalidConfig; }
	}
	Out = {Bytes, Bytes, Allocations};
	return EStimulusStatus::Ok;
}
std::uint64_t FStimulusBusState::GetPreparedStorageBytes() const noexcept
{
	FStimulusPreparationCapacity Capacity;
	return FStimulusBus::MeasurePreparation(Config, Categories, Capacity) == EStimulusStatus::Ok ? Capacity.RetainedBytes : 0;
}
std::uint64_t FStimulusBus::GetPreparedStorageBytes() const noexcept
{
	return State ? State->GetPreparedStorageBytes() : 0;
}
EStimulusStatus FStimulusBus::ValidateInput(const FStimulusInput& Input, FStimulusTime PublicationTimeUs,
	std::span<const FStimulusCategory> Categories) noexcept
{
	if (!FStimulusValidation::IsEventShapeValid(Input, PublicationTimeUs)) { return EStimulusStatus::InvalidInput; }
	const auto Category = std::find_if(Categories.begin(), Categories.end(), [&](const auto& Value) { return Value.Id == Input.Key.Category; });
	if (Category == Categories.end()) { return EStimulusStatus::UnknownCategory; }
	return FStimulusValidation::DoesEventMatchCategory(Input, *Category) ? EStimulusStatus::Ok : EStimulusStatus::InvalidInput;
}
bool FStimulusBus::ValidateAmbient(const FAmbientMessage& Message, FStimulusTime PublicationTimeUs,
	std::span<const FStimulusCategory> Categories) noexcept
{
	return FStimulusValidation::IsAmbientValid(Message, PublicationTimeUs, Categories);
}
}
