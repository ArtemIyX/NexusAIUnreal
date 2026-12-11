#include "StimulusBus/Transport/StimulusRing.h"

#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Consumer/StimulusLease.h"

namespace Nexus::StimulusBus
{
FStimulusRing::~FStimulusRing()
{
	NEXUS_CHECKF(!bHasLease, "A stimulus ring cannot be destroyed with a live lease");
}

EStimulusStatus FStimulusRing::Prepare(const FStimulusBusConfig& Config, const FCursor InitialCursor) noexcept
{
	if (!WriteCursor.is_lock_free() || !ReadCursor.is_lock_free())
	{
		return EStimulusStatus::UnsupportedPlatform;
	}

	RuntimeSupport::FBuffer<FStimulusBatch> Candidate;
	if (!Candidate.TryResize(Config.RingSlots))
	{
		return EStimulusStatus::AllocationFailure;
	}
	for (FStimulusBatch& Slot : Candidate)
	{
		if (!Slot.TryReserve(Config))
		{
			return EStimulusStatus::AllocationFailure;
		}
	}
	Slots.swap(Candidate);
	Capacity = Config.RingSlots;
	SlotMask = Capacity - 1;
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
	NEXUS_CHECKF(Write - Read <= Capacity, "Stimulus ring cursors exceed the prepared capacity");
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
#if NEXUS_CHECKS_ENABLED
	LeaseThread = std::this_thread::get_id();
#endif
	return EStimulusStatus::Ok;
}

void FStimulusRing::Release(const FCursor Cursor) noexcept
{
	NEXUS_CHECKF(bHasLease, "Releasing a stimulus slot requires a live lease");
	NEXUS_CHECKF(ReadCursor.load(std::memory_order_relaxed) == Cursor, "A stimulus lease must match the read cursor");
#if NEXUS_CHECKS_ENABLED
	NEXUS_CHECKF(LeaseThread == std::this_thread::get_id(), "A stimulus lease must be released by its consumer");
#endif
	bHasLease = false;
	ReadCursor.store(Cursor + 1, std::memory_order_release);
}
} // namespace Nexus::StimulusBus
