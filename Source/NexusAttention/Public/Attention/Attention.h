#pragma once

#include "Attention/AttentionApi.h"
#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Enums/AttentionStatus.h"

#include "NexusRuntimeSupport/FallibleOwner.h"
#include <cstddef>

namespace Nexus::Attention
{
struct FAttentionProfile;
struct FAttentionScore;
struct FAttentionScoreRequest;
class FAttentionPrepared;
class FAttentionProfileLease;
class FAttentionListener;

// Prepare is a host-owned operation. Concurrent evaluations require an immutable
// evaluator or separate listeners already bound to the prepared revision.
class NEXUSATTENTION_API FAttention
{
public:
	FAttention() noexcept;
	~FAttention();
	FAttention(const FAttention&) = delete;
	FAttention& operator=(const FAttention&) = delete;

	// Counts the owned shared profile once; excludes this facade and allocator metadata.
	[[nodiscard]] static EAttentionStatus MeasurePreparation(const FAttentionProfile& Profile, std::size_t& OutBytes) noexcept;
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;
	// Cold deep copy. Failure preserves the previous output lease.
	[[nodiscard]] static EAttentionStatus PrepareProfile(const FAttentionProfile& Profile, FAttentionProfileLease& Out) noexcept;
	// Binds already prepared immutable storage without allocating. Revisions must advance.
	[[nodiscard]] EAttentionStatus BindProfile(const FAttentionProfileLease& Profile) noexcept;
	// Revisions are nonzero and strictly increasing. Failure preserves the current profile.
	[[nodiscard]] EAttentionStatus Prepare(const FAttentionProfile& Profile) noexcept;
	[[nodiscard]] FAttentionRevision GetRevision() const noexcept;
	[[nodiscard]] FAttentionScore Evaluate(const FAttentionScoreRequest& Request) const noexcept;

private:
	friend class FAttentionListener;

	RuntimeSupport::TShared<const FAttentionPrepared> Prepared;
};
} // namespace Nexus::Attention
