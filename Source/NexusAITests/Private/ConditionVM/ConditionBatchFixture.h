#pragma once

#include "ConditionBatchWorkload.h"
#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"

#include <cstddef>
#include <span>
#include <vector>

namespace Nexus::ConditionVM::Tests
{
class FConditionBatchFixture
{
public:
	[[nodiscard]] bool Prepare(EConditionBatchWorkload Workload, std::size_t Count);
	[[nodiscard]] const FConditionProgram& GetProgram() const noexcept { return Program; }
	[[nodiscard]] std::span<const FConditionContext> GetContexts() const noexcept { return Contexts; }
	[[nodiscard]] std::span<const std::byte> GetAgentBytes() const noexcept { return AgentBytes; }
	[[nodiscard]] std::span<const std::byte> GetSquadBytes() const noexcept { return SquadBytes; }
	[[nodiscard]] std::span<std::byte> GetMutableAgentBytes() noexcept { return AgentBytes; }
	[[nodiscard]] std::span<std::byte> GetMutableSquadBytes() noexcept { return SquadBytes; }

private:
	[[nodiscard]] bool PrepareLayouts();
	[[nodiscard]] bool Initialize(std::size_t Count);
	[[nodiscard]] bool InitializeContext(std::size_t Index);
	[[nodiscard]] bool PrepareProgram(EConditionBatchWorkload Workload);
	[[nodiscard]] static std::span<const std::byte> GetBytecode(EConditionBatchWorkload Workload) noexcept;

	static constexpr Blackboard::FBlackboardWriterId Producer = 1;
	static constexpr Blackboard::EBlackboardAccessError Ok = Blackboard::EBlackboardAccessError::None;

	Blackboard::FBlackboardLayout AgentLayout;
	Blackboard::FBlackboardLayout SquadLayout;
	Blackboard::TBlackboardKey<std::int32_t> CountKey;
	Blackboard::TBlackboardKey<float> Distance;
	Blackboard::TBlackboardKey<float> Health;
	Blackboard::TBlackboardKey<bool> Enabled;
	Blackboard::TBlackboardKey<float> Budget;
	Blackboard::TBlackboardKey<float> Factor;
	Blackboard::TBlackboardKey<bool> Ready;
	std::vector<std::byte> AgentBytes;
	std::vector<std::byte> SquadBytes;
	std::vector<FConditionContext> Contexts;
	FConditionProgram Program;
};
}
