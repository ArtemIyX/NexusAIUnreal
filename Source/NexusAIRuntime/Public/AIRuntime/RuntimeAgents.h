#pragma once

#include <cstdint>

namespace Nexus::AIRuntime
{
struct FInstanceState;
namespace Tests { struct FRuntimeAgentTestAccess; }

struct FAgentSourceKey
{
	std::uint64_t Id = 0;
	std::uint64_t Generation = 0;
	std::uint64_t Connection = 0;
	bool operator==(const FAgentSourceKey&) const = default;
};
struct FAgentLogicalKey
{
	FAgentSourceKey Source;
	std::uint64_t Id = 0;
	std::uint64_t Incarnation = 0;
	bool operator==(const FAgentLogicalKey&) const = default;
};
class FAgentHandle
{
public:
	FAgentHandle() noexcept = default;
	bool operator==(const FAgentHandle&) const = default;
private:
	friend struct FInstanceState;
	friend class FRuntimeInstance;
	friend struct Tests::FRuntimeAgentTestAccess;
	FAgentHandle(std::uint64_t InInstance, std::uint64_t InEpoch, std::uint32_t InSlot, std::uint64_t InGeneration) noexcept
		: Instance(InInstance), Epoch(InEpoch), Slot(InSlot), Generation(InGeneration) {}
	std::uint64_t Instance = 0;
	std::uint64_t Epoch = 0;
	std::uint32_t Slot = 0;
	std::uint64_t Generation = 0;
};
struct FAgentRegistration
{
	FAgentSourceKey Source;
	std::uint64_t LogicalId = 0;
};
struct FAgentRegistrationResult
{
	FAgentHandle Handle;
	FAgentLogicalKey Key;
	bool operator==(const FAgentRegistrationResult&) const = default;
};
}
