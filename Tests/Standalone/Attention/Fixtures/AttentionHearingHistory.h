#pragma once

#include "AttentionHearingObservation.h"
#include "AttentionHearingScenario.h"

#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionBinding.h"
#include "Hearing/Hearing.h"

#include <array>

namespace Nexus::Attention
{
struct FAttentionSnapshot;
}

namespace Nexus::Attention::Tests
{
class FAttentionHearingHistory
{
public:
	static constexpr std::size_t Seeds = 32;
	static constexpr std::size_t ScenarioCount = 7;
	static constexpr std::size_t WorkCount = Seeds * ScenarioCount;
	static constexpr std::size_t PrimedScenario = 5;
	static constexpr std::size_t UnprimedScenario = 6;

	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool Run(
		std::size_t Index, FAttentionHearingObservation& Record, bool bIsPositionMirrored) const noexcept;
	[[nodiscard]] static bool Verify(const FAttentionHearingObservation& Record) noexcept;

private:
	static constexpr FAttentionTimeUs TickRate = 60;
	static constexpr FAttentionTimeUs UsPerSecond = 1'000'000;
	static constexpr std::size_t FinalTick = 90;
	static constexpr double HearingThreshold = 3.0;
	static constexpr FAttentionTimeUs ReflexMin = 100'000;
	static constexpr FAttentionTimeUs ReflexSpan = 150'000;
	static constexpr FAttentionTimeUs CognitiveMin = 300'000;
	static constexpr FAttentionTimeUs CognitiveSpan = 700'000;

	static const std::array<FAttentionHearingScenario, ScenarioCount> Scenarios;

	[[nodiscard]] static FAttentionTimeUs TickUs(std::size_t Tick) noexcept;
	[[nodiscard]] static bool IsCognitiveTick(std::size_t Tick, std::size_t Index) noexcept;
	[[nodiscard]] static FAttentionTimeUs FirstRelease(
		FAttentionTimeUs ReadyUs, std::size_t Index, bool bIsCognitive) noexcept;
	[[nodiscard]] static FAttentionBinding MakeBinding(std::size_t Index) noexcept;
	[[nodiscard]] static FAttentionSnapshot MakeSnapshot(
		const FAttentionHearingObservation& Record, FAttentionTimeUs NowUs) noexcept;
	[[nodiscard]] static FAttentionTimeUs ExpectedReflexLatency(std::size_t Index) noexcept;
	[[nodiscard]] static FAttentionTimeUs ExpectedCognitiveLatency(std::size_t Index) noexcept;
	[[nodiscard]] Hearing::FHearingPropagationResult Propagate(
		std::size_t Index, bool bIsPositionMirrored) const noexcept;
	[[nodiscard]] static bool Receive(FAttentionListener& Listener,
		const Hearing::FHearingPropagationResult& Propagation, FAttentionHearingObservation& Record,
		FAttentionTimeUs NowUs) noexcept;
	[[nodiscard]] static bool Release(
		FAttentionListener& Listener, FAttentionHearingObservation& Record, std::size_t Tick) noexcept;
	[[nodiscard]] static bool VerifyReflex(const FAttentionHearingObservation& Record) noexcept;
	[[nodiscard]] static bool VerifyCognitive(const FAttentionHearingObservation& Record) noexcept;

	FAttention Attention;
	Hearing::FHearing HearingEngine;
};
}
