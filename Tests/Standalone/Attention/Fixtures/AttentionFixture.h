#pragma once

#include "Attention/Attention.h"
#include "Attention/AttentionListener.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionListenerConfig.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <array>

namespace Nexus::Attention::Tests
{
class FAttentionFixture
{
public:
	static constexpr FAttentionBinding Binding{{42, 1}, 1};
	static constexpr FAttentionDirection Front{1.0, 0.0, 0.0};
	static constexpr FAttentionDirection Rear{-1.0, 0.0, 0.0};
	static constexpr FAttentionDirection Left{0.0, 1.0, 0.0};
	static constexpr FAttentionDirection Right{0.0, -1.0, 0.0};
	static constexpr FAttentionCategoryId OrdinaryId = 1;
	static constexpr FAttentionCategoryId StartleId = 2;
	static constexpr FAttentionCategoryId CurveId = 3;
	static constexpr FAttentionTimeUs ReflexUs = 150'000;
	static constexpr FAttentionTimeUs CognitiveUs = 450'000;

	[[nodiscard]] static std::array<FAttentionCategory, 3> Categories() noexcept;
	[[nodiscard]] static FAttentionSnapshot Snapshot(FAttentionTimeUs SimTimeUs) noexcept;
	[[nodiscard]] static FAttentionCue Cue(std::uint64_t Ordinal) noexcept;
	[[nodiscard]] static FAttentionProfile Profile(std::span<const FAttentionCategory> Categories) noexcept;
	[[nodiscard]] static bool Prepare(FAttention& Attention, FAttentionListener& Listener,
		const FAttentionListenerConfig& Config = {Binding.Listener}) noexcept;
	[[nodiscard]] static bool Check(bool bIsExpected, const char* Description) noexcept;
};
}
