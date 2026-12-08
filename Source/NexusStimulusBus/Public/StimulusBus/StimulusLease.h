#pragma once

#include "StimulusBus/StimulusBusApi.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::StimulusBus
{
class FStimulusRing;
struct FAmbientMessage;
struct FStimulusBatch;
struct FStimulusEvent;
struct FStimulusFrameInfo;

// One live lease per ring. Move, release, and destroy on the acquiring thread.
// All derived spans and references expire when the lease releases its slot.
class NEXUSSTIMULUSBUS_API FStimulusLease
{
public:
	FStimulusLease() noexcept;
	~FStimulusLease();
	FStimulusLease(FStimulusLease&& Other) noexcept;
	FStimulusLease& operator=(FStimulusLease&& Other) noexcept;
	FStimulusLease(const FStimulusLease&) = delete;
	FStimulusLease& operator=(const FStimulusLease&) = delete;

	void Release() noexcept;
	[[nodiscard]] const FStimulusFrameInfo* GetFrame() const noexcept;
	[[nodiscard]] std::span<const FStimulusEvent> GetEvents() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetPayload() const noexcept;
	// For merged chronological traversal, take a control before an event when
	// their complete keys are equal. Apply ambient state in frame order.
	[[nodiscard]] std::span<const FAmbientMessage> GetAmbient() const noexcept;

private:
	friend class FStimulusRing;

	FStimulusRing* Ring = nullptr;
	const FStimulusBatch* Batch = nullptr;
	std::uint64_t Cursor = 0;
};
} // namespace Nexus::StimulusBus
