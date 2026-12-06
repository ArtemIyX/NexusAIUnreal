#pragma once

#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "Htn/Data/Structs/HtnTaskRef.h"
#include "Htn/HtnTypes.h"

#include <array>

namespace Nexus::HTN
{
struct FHtnDomainDefinition;
}

namespace Nexus::Blackboard::Tests
{
class FBlackboardHtnFixture
{
public:
	static constexpr HTN::FHtnFactMask Threat = 1;
	static constexpr HTN::FHtnFactMask Assignment = HTN::FHtnFactMask{1} << 63;
	static constexpr HTN::FHtnOperatorId Patrol = 101;
	static constexpr HTN::FHtnOperatorId Investigate = 102;
	static constexpr HTN::FHtnMethodId PatrolMethod = 0;
	static constexpr HTN::FHtnMethodId InvestigateMethod = 1;
	static constexpr HTN::FHtnTaskRef Root{HTN::EHtnTaskKind::Compound, 0};

	[[nodiscard]] static HTN::FHtnDomainDefinition MakeDomain() noexcept;
	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool PublishAssignment() noexcept;
	[[nodiscard]] bool PublishThreat() noexcept;
	[[nodiscard]] bool CheckProducerIsolation() const noexcept;
	[[nodiscard]] bool CaptureFacts(HTN::FHtnFactMask& OutFacts) const noexcept;

	using FBytes = std::array<std::byte, 16>;
	using FStorage = std::array<FBytes, 3>;
	[[nodiscard]] FStorage SnapshotBytes() const noexcept { return {AgentBytes, PeerBytes, SquadBytes}; }

private:
	static constexpr EBlackboardAccessError Ok = EBlackboardAccessError::None;
	static constexpr FBlackboardWriterId Perception = 1;
	static constexpr FBlackboardWriterId Allocator = 2;
	static constexpr float ThreatDistance = 13.5F;
	static constexpr std::int32_t AssignmentId = 19;

	FBlackboardLayout AgentLayout;
	FBlackboardLayout SquadLayout;
	FBytes AgentBytes{};
	FBytes PeerBytes{};
	FBytes SquadBytes{};
	FBlackboardBoard AgentBoard;
	FBlackboardBoard PeerBoard;
	FBlackboardBoard SquadBoard;
	TBlackboardKey<bool> HasThreat;
	TBlackboardKey<float> Distance;
	TBlackboardKey<bool> HasAssignment;
	TBlackboardKey<std::int32_t> AssignmentNumber;
};
}
