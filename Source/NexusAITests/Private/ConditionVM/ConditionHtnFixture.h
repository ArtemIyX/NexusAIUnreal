#pragma once

#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionHtnAdapter.h"
#include "ConditionVM/ConditionProgram.h"
#include "Htn/Data/Structs/HtnTaskRef.h"

#include <array>

namespace Nexus::HTN
{
struct FHtnDomainDefinition;
}

namespace Nexus::ConditionVM::Tests
{
class FConditionHtnFixture
{
public:
	static constexpr HTN::FHtnFactMask Decision = FConditionHtnAdapter::Decision;
	static constexpr HTN::FHtnFactMask Baseline = 1;
	static constexpr HTN::FHtnOperatorId Patrol = 101;
	static constexpr HTN::FHtnOperatorId Investigate = 102;
	static constexpr HTN::FHtnMethodId PatrolMethod = 0;
	static constexpr HTN::FHtnMethodId InvestigateMethod = 1;
	static constexpr HTN::FHtnTaskRef Root{HTN::EHtnTaskKind::Compound, 0};

	[[nodiscard]] static HTN::FHtnDomainDefinition MakeDomain() noexcept;
	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool PublishAssignment() noexcept;
	[[nodiscard]] bool PublishThreat() noexcept;
	[[nodiscard]] bool CaptureFacts(HTN::FHtnFactMask& InOutFacts) const noexcept;
	[[nodiscard]] bool CheckScores(float ExpectedAgent, float ExpectedPeer) const noexcept;

	using FBytes = std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment>;
	using FStorage = std::array<FBytes, 3>;
	static constexpr std::size_t PeerIndex = 1;
	static constexpr std::size_t SquadIndex = 2;
	[[nodiscard]] FStorage SnapshotBytes() const noexcept { return {AgentBytes, PeerBytes, SquadBytes}; }

private:
	static constexpr Blackboard::EBlackboardAccessError Ok = Blackboard::EBlackboardAccessError::None;
	static constexpr Blackboard::FBlackboardWriterId Perception = 1;
	static constexpr Blackboard::FBlackboardWriterId Allocator = 2;
	static constexpr std::uint8_t AssignmentId = 7;

	[[nodiscard]] bool PrepareBoards();
	[[nodiscard]] bool PreparePrograms();
	[[nodiscard]] FConditionContext MakeContext(const Blackboard::FBlackboardBoard& Agent) const noexcept;

	Blackboard::FBlackboardLayout AgentLayout;
	Blackboard::FBlackboardLayout SquadLayout;
	FBytes AgentBytes{};
	FBytes PeerBytes{};
	FBytes SquadBytes{};
	Blackboard::FBlackboardBoard AgentBoard;
	Blackboard::FBlackboardBoard PeerBoard;
	Blackboard::FBlackboardBoard SquadBoard;
	Blackboard::TBlackboardKey<bool> HasThreat;
	Blackboard::TBlackboardKey<float> Distance;
	Blackboard::TBlackboardKey<std::int32_t> Assignment;
	Blackboard::TBlackboardKey<float> PriorityScale;
	FConditionProgram Guard;
	FConditionProgram Score;
};
}
