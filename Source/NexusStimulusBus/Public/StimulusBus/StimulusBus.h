#pragma once

#include "StimulusBus/Data/Enums/EStimulusStatus.h"
#include "StimulusBus/Data/StimulusIds.h"
#include "StimulusBus/StimulusBusApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <cstddef>
#include <span>

namespace Nexus::StimulusBus
{
struct FAmbientMessage;
struct FAmbientReplacement;
struct FStimulusBusConfig;
struct FStimulusCategory;
struct FStimulusInput;
class FStimulusBusState;
class FStimulusConsumer;
class FStimulusLease;

// New preparation graph only, excluding this facade and allocator overhead. Transactional replacement also retains the old graph.
struct FStimulusPreparationCapacity
{
	std::uint64_t RetainedBytes = 0, PeakBytes = 0, AllocationCount = 0;
};

// Initialize and destroy with producers and consumer quiescent. Reinitialization
// requires no pending frame, batches, or leases, and resets frame history.
// Ownership transfer and reinitialization must synchronize with previous users.
// Coordinator owns frame operations. Join (or synchronize) every lane writer
// before SealFrame or DiscardFrame. Do not start writers until BeginFrame succeeds.
class NEXUSSTIMULUSBUS_API FStimulusBus
{
public:
	FStimulusBus() noexcept;
	~FStimulusBus();
	FStimulusBus(const FStimulusBus&) = delete;
	FStimulusBus& operator=(const FStimulusBus&) = delete;

	[[nodiscard]] static EStimulusStatus MeasurePreparation(const FStimulusBusConfig& Config,
		std::span<const FStimulusCategory> Categories, FStimulusPreparationCapacity& Out) noexcept;
	[[nodiscard]] std::uint64_t GetPreparedStorageBytes() const noexcept;
	[[nodiscard]] static EStimulusStatus ValidateInput(const FStimulusInput& Input, FStimulusTime PublicationTimeUs,
		std::span<const FStimulusCategory> Categories) noexcept;
	[[nodiscard]] static bool ValidateAmbient(const FAmbientMessage& Message, FStimulusTime PublicationTimeUs,
		std::span<const FStimulusCategory> Categories) noexcept;
	[[nodiscard]] EStimulusStatus Initialize(
		const FStimulusBusConfig& Config, std::span<const FStimulusCategory> Categories) noexcept;
	[[nodiscard]] EStimulusStatus BeginFrame(FStimulusFrameId Id, FStimulusTime PublicationTimeUs) noexcept;

	// One writer owns each lane during a frame. Lane IDs are zero-based. The bus
	// copies the finalized event and opaque payload during the call.
	[[nodiscard]] EStimulusStatus TryEmit(
		FStimulusLaneId Lane, const FStimulusInput& Input, std::span<const std::byte> Payload = {}) noexcept;

	// Coordinator-only ambient intake. A replacement must use the same source
	// index, a nondecreasing generation, and keys with Stop strictly first.
	// Use different times if category ordering would place Start first.
	[[nodiscard]] EStimulusStatus TryEmitAmbient(const FAmbientMessage& Message) noexcept;
	[[nodiscard]] EStimulusStatus TryReplaceAmbient(const FAmbientReplacement& Replacement) noexcept;
	[[nodiscard]] EStimulusStatus SealFrame() noexcept;
	// RingFull leaves the sealed frame unchanged and ready for retry.
	[[nodiscard]] EStimulusStatus TryPublish() noexcept;
	// A frame with admitted ambient changes must publish unless sealing rejects it.
	// Before continuing after a rejected frame with ambient changes, the host
	// must resubmit the authoritative controls or reconcile ambient state.
	[[nodiscard]] EStimulusStatus DiscardFrame() noexcept;

	[[nodiscard]] FStimulusConsumer GetConsumer() noexcept;

private:
	friend class FStimulusConsumer;

	[[nodiscard]] EStimulusStatus TryAcquireNext(FStimulusLease& OutLease) noexcept;

	RuntimeSupport::TUnique<FStimulusBusState> State;
};
}
