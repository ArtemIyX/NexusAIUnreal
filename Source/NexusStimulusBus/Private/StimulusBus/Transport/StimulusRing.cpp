#include "StimulusBus/Transport/StimulusRing.h"

#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Consumer/StimulusLease.h"

#include <cassert>

namespace Nexus::StimulusBus
{
FStimulusRing::~FStimulusRing()
{
	assert(!bHasLease);
}

EStimulusStatus FStimulusRing::Prepare(const FStimulusBusConfig& Config, const FCursor InitialCursor)
{
	if (!WriteCursor.is_lock_free() || !ReadCursor.is_lock_free())
	{
		return EStimulusStatus::UnsupportedPlatform;
	}

	Capacity = Config.RingSlots;
	SlotMask = Capacity - 1;
	Slots = std::make_unique<FStimulusBatch[]>(Config.RingSlots);
	for (FStimulusCount Index = 0; Index < Config.RingSlots; ++Index)
	{
		Slots[Index].Events.reserve(Config.OutputEvents);
		Slots[Index].Bytes.reserve(Config.OutputBytes);
		Slots[Index].Ambient.reserve(Config.AmbientOperations);
	}
	WriteCursor.store(InitialCursor, std::memory_order_relaxed);
	ReadCursor.store(InitialCursor, std::memory_order_relaxed);
	return EStimulusStatus::Ok;
}

bool FStimulusRing::IsQuiescentAndEmpty() const noexcept
{
	return !bHasLease && ReadCursor.load(std::memory_order_relaxed) == WriteCursor.load(std::memory_order_relaxed);
}

EStimulusStatus FStimulusRing::TryPublish(FStimulusBatch& Batch) noexcept
{
	const FCursor Write = WriteCursor.load(std::memory_order_relaxed);
	// A slot may be touched again only after the consumer's release of its reads.
	const FCursor Read = ReadCursor.load(std::memory_order_acquire);
	assert(Write - Read <= Capacity);
	if (Write - Read == Capacity)
	{
		return EStimulusStatus::RingFull;
	}

	FStimulusBatch& Slot = Slots[static_cast<std::size_t>(Write & SlotMask)];
	Slot.Frame = Batch.Frame;
	Slot.Events.swap(Batch.Events);
	Slot.Bytes.swap(Batch.Bytes);
	Slot.Ambient.swap(Batch.Ambient);
	WriteCursor.store(Write + 1, std::memory_order_release);
	return EStimulusStatus::Ok;
}

EStimulusStatus FStimulusRing::TryAcquireNext(FStimulusLease& Lease) noexcept
{
	if (bHasLease || Lease.Ring != nullptr)
	{
		return EStimulusStatus::LeaseActive;
	}

	const FCursor Read = ReadCursor.load(std::memory_order_relaxed);
	// Pairs with publish to expose all writes to the selected slot.
	const FCursor Write = WriteCursor.load(std::memory_order_acquire);
	if (Read == Write)
	{
		return EStimulusStatus::Empty;
	}

	Lease.Ring = this;
	Lease.Batch = &Slots[static_cast<std::size_t>(Read & SlotMask)];
	Lease.Cursor = Read;
	bHasLease = true;
#ifndef NDEBUG
	LeaseThread = std::this_thread::get_id();
#endif
	return EStimulusStatus::Ok;
}

void FStimulusRing::Release(const FCursor Cursor) noexcept
{
	assert(bHasLease);
	assert(ReadCursor.load(std::memory_order_relaxed) == Cursor);
	assert(LeaseThread == std::this_thread::get_id());
	bHasLease = false;
	ReadCursor.store(Cursor + 1, std::memory_order_release);
}
} // namespace Nexus::StimulusBus
