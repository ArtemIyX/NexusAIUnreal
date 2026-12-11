#pragma once

#include "StimulusBus/Data/Enums/EStimulusStatus.h"
#include "StimulusBus/Data/StimulusIds.h"
#include "StimulusBus/StimulusBusApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::StimulusBus
{
class FStimulusBurstState;
struct FStimulusBurstCategory;
struct FStimulusBurstConfig;
struct FStimulusInput;

// Optional producer-side policy for payload-free raw events. Use one thread
// and submit in strictly increasing complete-key order (merge emitters first
// if they share a helper). Only single-count samples are accepted. Supply kinds
// and flags consistent with the bus category definitions; the policy knows
// only category windows.
class NEXUSSTIMULUSBUS_API FStimulusBurstCoalescer
{
public:
	FStimulusBurstCoalescer() noexcept;
	~FStimulusBurstCoalescer();
	FStimulusBurstCoalescer(const FStimulusBurstCoalescer&) = delete;
	FStimulusBurstCoalescer& operator=(const FStimulusBurstCoalescer&) = delete;

	[[nodiscard]] EStimulusStatus Initialize(
		const FStimulusBurstConfig& Config, std::span<const FStimulusBurstCategory> Categories) noexcept;
	// Expired groups close before this sample is admitted. Capacity failure
	// leaves the stream unchanged. Drain outputs before retrying PendingOutputsFull.
	// ActiveGroupsFull needs a watermark that closes groups, an explicit end of
	// stream, or a host decision about capacity or loss.
	[[nodiscard]] EStimulusStatus TrySubmit(const FStimulusInput& Input) noexcept;
	// Close windows whose end is at or before the watermark. For a quiet
	// emitter, call with simulation time to bound latency by the window and
	// polling interval when pending capacity is available.
	[[nodiscard]] EStimulusStatus TryFlush(FStimulusTime WatermarkUs) noexcept;
	[[nodiscard]] EStimulusStatus TryFinish() noexcept;
	// This view expires on the next mutation. Consume rows only after the
	// producer has committed to forwarding them.
	[[nodiscard]] std::span<const FStimulusInput> GetPending() const noexcept;
	[[nodiscard]] EStimulusStatus ConsumePending(std::size_t Count) noexcept;
	[[nodiscard]] std::uint64_t GetCountSplits() const noexcept;

private:
	RuntimeSupport::TUnique<FStimulusBurstState> State;
};
} // namespace Nexus::StimulusBus
