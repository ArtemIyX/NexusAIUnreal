#pragma once

#include "Attention/AttentionApi.h"
#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Enums/AttentionStatus.h"

#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Attention
{
struct FAttentionProfile;
struct FAttentionScore;
struct FAttentionScoreRequest;
class FAttentionPrepared;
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

	// Revisions are nonzero and strictly increasing. Failure preserves the current profile.
	[[nodiscard]] EAttentionStatus Prepare(const FAttentionProfile& Profile) noexcept;
	[[nodiscard]] FAttentionRevision GetRevision() const noexcept;
	[[nodiscard]] FAttentionScore Evaluate(const FAttentionScoreRequest& Request) const noexcept;

private:
	friend class FAttentionListener;

	RuntimeSupport::TShared<const FAttentionPrepared> Prepared;
};
}
