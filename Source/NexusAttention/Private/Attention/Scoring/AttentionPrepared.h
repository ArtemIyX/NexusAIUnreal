#pragma once

#include "Attention/Data/Enums/AttentionStatus.h"
#include "Attention/Data/Structs/AttentionProfile.h"

#include <cstddef>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Attention
{
struct FAttentionCue;
struct FAttentionSnapshot;

class FAttentionPrepared
{
public:
	FAttentionPrepared() noexcept = default;
	[[nodiscard]] bool Prepare(const FAttentionProfile& InProfile) noexcept;
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

	FAttentionPrepared(const FAttentionPrepared&) = delete;
	FAttentionPrepared& operator=(const FAttentionPrepared&) = delete;

	[[nodiscard]] const FAttentionProfile& GetProfile() const noexcept;
	[[nodiscard]] const FAttentionCategory* FindCategory(FAttentionCategoryId Id) const noexcept;
	[[nodiscard]] std::size_t GetCategorySlot(const FAttentionCategory& Category) const noexcept;

	[[nodiscard]] static bool IsValidProfile(const FAttentionProfile& Candidate) noexcept;
	[[nodiscard]] static bool IsValidSnapshot(const FAttentionSnapshot& Snapshot) noexcept;
	[[nodiscard]] static bool IsValidCue(const FAttentionCue& Cue, FAttentionTimeUs SampleUs) noexcept;

private:
	[[nodiscard]] static bool IsValidCategory(const FAttentionCategory& Category) noexcept;
	[[nodiscard]] static bool IsValidCurve(const FAttentionCurve& Curve, bool bIsNonnegativeInput) noexcept;
	[[nodiscard]] static bool IsValidLatency(const FAttentionLatency& Latency) noexcept;
	[[nodiscard]] static bool IsCategoryBefore(const FAttentionCategory& Left, const FAttentionCategory& Right) noexcept;
	[[nodiscard]] static bool IsCategoryBeforeId(const FAttentionCategory& Left, FAttentionCategoryId Id) noexcept;

	RuntimeSupport::FBuffer<FAttentionCategory> Categories;
	FAttentionProfile Profile;
};
} // namespace Nexus::Attention
