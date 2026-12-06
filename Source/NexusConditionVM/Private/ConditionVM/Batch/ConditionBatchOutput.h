#pragma once

#include "ConditionVM/Data/Structs/ConditionBatchFailure.h"
#include "ConditionVM/Data/Structs/ConditionBatchLane.h"

#include <bit>
#include <cstdint>
#include <span>
#include <type_traits>

namespace Nexus::ConditionVM
{
template <typename T, bool bHasLaneDiagnostics> class TConditionBatchOutput
{
public:
	using FLane = std::conditional_t<bHasLaneDiagnostics, FConditionBatchLane<T>, T>;

	explicit TConditionBatchOutput(
		const std::span<FLane> InLanes, const std::span<FConditionBatchFailure> InFailures = {}) noexcept
		: Lanes(InLanes)
		, Failures(InFailures)
	{
	}

	[[nodiscard]] std::size_t GetCapacity() const noexcept { return Lanes.size(); }
	[[nodiscard]] std::size_t GetFailureCount() const noexcept { return FailureCount; }

	[[nodiscard]] T& GetValue(const std::size_t Lane) const noexcept
	{
		if constexpr (bHasLaneDiagnostics)
		{
			return Lanes[Lane].Value;
		}
		else
		{
			return Lanes[Lane];
		}
	}

	void StoreSuccess(const std::size_t Lane, const T Value) const noexcept
	{
		if constexpr (bHasLaneDiagnostics)
		{
			Lanes[Lane] = {Value, {}};
		}
		else
		{
			Lanes[Lane] = Value;
		}
	}

	void StoreWord(const std::size_t Lane, const std::uint32_t Word) const noexcept
	{
		if constexpr (std::is_same_v<T, bool>)
		{
			StoreSuccess(Lane, Word != 0);
		}
		else
		{
			StoreSuccess(Lane, std::bit_cast<float>(Word));
		}
	}

	void StoreWords(const std::size_t FirstLane, const std::span<const std::uint32_t> Words) const noexcept
	{
		for (std::size_t Lane = 0; Lane < Words.size(); ++Lane)
		{
			StoreWord(FirstLane + Lane, Words[Lane]);
		}
	}

	void StoreDiagnostic(const std::size_t Lane, const FConditionEvalDiagnostic& Diagnostic) noexcept
	{
		if constexpr (bHasLaneDiagnostics)
		{
			Lanes[Lane].Diagnostic = Diagnostic;
		}
		else if (Diagnostic.Error != EConditionEvalError::None)
		{
			if (FailureCount < Failures.size())
			{
				Failures[FailureCount] = {Lane, Diagnostic};
			}
			++FailureCount;
		}
	}

private:
	std::span<FLane> Lanes;
	std::span<FConditionBatchFailure> Failures;
	std::size_t FailureCount = 0;
};
}