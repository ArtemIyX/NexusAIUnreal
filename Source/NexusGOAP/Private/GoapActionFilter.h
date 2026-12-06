#pragma once

#include "Goap/Data/Structs/GoapCondition.h"
#include "Goap/Data/Structs/GoapLimits.h"
#include "Goap/GoapTypes.h"

#include <array>
#include <limits>
#include <span>

namespace Nexus::GOAP
{
struct FGoapAction;
struct FGoapRequest;

class FGoapActionFilter
{
public:
	using FMatchWord = std::uint64_t;
	static constexpr std::size_t BitsPerWord = std::numeric_limits<FMatchWord>::digits;
	static constexpr std::size_t MaxWords = (FGoapLimits::MaxActions + BitsPerWord - 1) / BitsPerWord;
	using FMatchWords = std::array<FMatchWord, MaxWords>;

	explicit FGoapActionFilter(const std::span<const FGoapAction>& Actions) noexcept;
	[[nodiscard]] static bool ShouldPrepare(const FGoapRequest& Request) noexcept;
	[[nodiscard]] std::size_t GetWordCount() const noexcept { return (ActionCount + BitsPerWord - 1) / BitsPerWord; }
	void CollectMatches(FGoapFactMask State, FMatchWords& Matches) const noexcept;

private:
	[[nodiscard]] static bool DetectAvx2() noexcept;

	std::array<FGoapFactMask, FGoapLimits::MaxActions> RequiredTrue;
	std::array<FGoapFactMask, FGoapLimits::MaxActions> CareMask;
	std::array<FGoapCondition, MaxWords> CommonPreconditions;
	std::size_t ActionCount;
};
}
