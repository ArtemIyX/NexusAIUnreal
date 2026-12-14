#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Attention::Tests
{
struct FAttentionBenchCounters
{
	std::size_t Offered = 0;
	std::size_t InboxDropped = 0;
	std::size_t ReflexDropped = 0;
	std::size_t ReflexReplaced = 0;
	std::size_t ReflexReleased = 0;
	std::size_t ReflexDeferred = 0;
	std::size_t CognitiveDropped = 0;
	std::size_t CognitiveReplaced = 0;
	std::size_t CognitiveReleased = 0;
	std::size_t CognitiveDeferred = 0;
	std::size_t LateInputs = 0;
	std::size_t LateReleases = 0;
	std::size_t Allocations = 0;
	std::size_t NearBytesPerListener = 0;
	std::size_t FarBytesPerListener = 0;
	std::uint64_t Digest = 14695981039346656037ULL;
};
}
