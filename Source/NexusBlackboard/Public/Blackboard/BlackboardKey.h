#pragma once

#include "Blackboard/Data/Enums/BlackboardValueType.h"
#include "Blackboard/Data/Structs/BlackboardKeyReference.h"

#include <type_traits>

namespace Nexus::Blackboard
{
class FBlackboardBoard;
class FBlackboardLayout;
class FBlackboardView;

// A resolved key remains valid only while its exact prepared layout is alive.
template <typename T> class TBlackboardKey
{
	static_assert(std::is_same_v<T, bool> || std::is_same_v<T, std::int32_t> || std::is_same_v<T, float>);

	friend class FBlackboardBoard;
	friend class FBlackboardLayout;
	friend class FBlackboardView;

	[[nodiscard]] static constexpr EBlackboardValueType GetType() noexcept
	{
		if constexpr (std::is_same_v<T, bool>)
		{
			return EBlackboardValueType::Bool;
		}
		else if constexpr (std::is_same_v<T, std::int32_t>)
		{
			return EBlackboardValueType::Int32;
		}
		else
		{
			return EBlackboardValueType::Float32;
		}
	}

	FBlackboardKeyReference Reference;
};
}
