#pragma once

#include "StimulusBus/Frame/StimulusBatch.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include "StimulusBus/Data/Enums/EStimulusStatus.h"

#include <atomic>
#if NEXUS_CHECKS_ENABLED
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
	[[nodiscard]] EStimulusStatus Prepare(const FStimulusBusConfig& Config, FCursor InitialCursor = 0) noexcept;
	[[nodiscard]] bool IsQuiescentAndEmpty() const noexcept;
	[[nodiscard]] EStimulusStatus TryPublish(FStimulusBatch& Batch) noexcept;
	[[nodiscard]] EStimulusStatus TryAcquireNext(FStimulusLease& Lease) noexcept;
	void Release(FCursor Cursor) noexcept;

private:
	static constexpr std::size_t CursorAlignment = 64;

	RuntimeSupport::FBuffer<FStimulusBatch> Slots;
	FCursor Capacity = 0;
	FCursor SlotMask = 0;
	alignas(CursorAlignment) std::atomic<FCursor> WriteCursor{0};
	alignas(CursorAlignment) std::atomic<FCursor> ReadCursor{0};
	// Consumer-thread state. Other threads may inspect only when quiescent.
	bool bHasLease = false;
#if NEXUS_CHECKS_ENABLED
	std::thread::id LeaseThread;
#endif
};
} // namespace Nexus::StimulusBus
