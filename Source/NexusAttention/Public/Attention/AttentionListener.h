#pragma once

#include "Attention/AttentionApi.h"

#include <cstddef>
#include <cstdint>
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Attention
{
class FAttention;
class FAttentionListenerStorage;
struct FAttentionListenerConfig;
struct FAttentionProfile;
struct FAttentionListenerKey;
struct FAttentionBinding;
struct FAttentionCueKey;
enum class EAttentionStatus : std::uint8_t;
struct FAttentionReleaseRequest;
struct FAttentionResult;
struct FAttentionSubmitRequest;

// One writer owns a listener. Bound profiles are immutable and shared by ownership.
// Listeners keep their bound profile valid across evaluator destruction or reprepare.
class NEXUSATTENTION_API FAttentionListener
{
public:
	FAttentionListener() noexcept;
	~FAttentionListener();
	FAttentionListener(const FAttentionListener&) = delete;
	FAttentionListener& operator=(const FAttentionListener&) = delete;

	// Excludes this facade and the shared profile, which the owner counts once.
	[[nodiscard]] static EAttentionStatus MeasurePreparation(const FAttentionProfile& Profile, const FAttentionListenerConfig& Config,
															 std::size_t& OutBytes) noexcept;
	// Reuses prepared storage/profile, clears both lanes and habituation, and preserves the clock floor.
	[[nodiscard]] FAttentionResult ResetBinding(FAttentionListenerKey Next) noexcept;
	// Idempotent for a valid key/binding. Other cues, habituation and clocks remain unchanged.
	[[nodiscard]] EAttentionStatus CancelCue(FAttentionBinding Binding, FAttentionCueKey Cue) noexcept;
	// Bind once per generation or revision. Successful rebind resets state and both queues.
	// Older generations/revisions and failed preparations preserve the active state.
	[[nodiscard]] FAttentionResult Prepare(const FAttention& Attention, const FAttentionListenerConfig& Config) noexcept;
	// At most one successful submit per listener sample tick. Across ticks the host submits each
	// cue once. Repeating a failed request is safe. Request failures preserve state and output.
	[[nodiscard]] FAttentionResult Submit(const FAttentionSubmitRequest& Request) noexcept;
	// Release may repeat on the same tick. Insufficient output cannot partially release either lane.
	[[nodiscard]] FAttentionResult Release(const FAttentionReleaseRequest& Request) noexcept;
	// Reserved dynamic bytes for this listener. Shared profile storage is excluded.
	[[nodiscard]] std::size_t GetReservedBytes() const noexcept;
	// Same-build diagnostic digest of the binding, clocks, buckets and queues.
	[[nodiscard]] std::uint64_t GetStateDigest() const noexcept;

private:
	RuntimeSupport::TUnique<FAttentionListenerStorage> Storage;
};
} // namespace Nexus::Attention
