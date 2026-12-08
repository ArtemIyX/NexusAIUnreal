#pragma once

#include "StimulusBus/Frame/StimulusBatch.h"
#include "StimulusBus/Data/Enums/EStimulusStatus.h"

#include <atomic>
#include <memory>
#ifndef NDEBUG
#include <thread>
#endif

namespace Nexus::StimulusBus
{
class FStimulusLease;
struct FStimulusBusConfig;

class FStimulusRing
{
public:
	using FCursor = std::uint64_t;

	~FStimulusRing();

	// InitialCursor is a private-module seam for wraparound tests.
	[[nodiscard]] EStimulusStatus Prepare(const FStimulusBusConfig& Config, FCursor InitialCursor = 0);
	[[nodiscard]] bool IsQuiescentAndEmpty() const noexcept;
	[[nodiscard]] EStimulusStatus TryPublish(FStimulusBatch& Batch) noexcept;
	[[nodiscard]] EStimulusStatus TryAcquireNext(FStimulusLease& Lease) noexcept;
	void Release(FCursor Cursor) noexcept;

private:
	static constexpr std::size_t CursorAlignment = 64;

	std::unique_ptr<FStimulusBatch[]> Slots;
	FCursor Capacity = 0;
	FCursor SlotMask = 0;
	alignas(CursorAlignment) std::atomic<FCursor> WriteCursor{0};
	alignas(CursorAlignment) std::atomic<FCursor> ReadCursor{0};
	// Consumer-thread state. Other threads may inspect only when quiescent.
	bool bHasLease = false;
#ifndef NDEBUG
	std::thread::id LeaseThread;
#endif
};
} // namespace Nexus::StimulusBus
