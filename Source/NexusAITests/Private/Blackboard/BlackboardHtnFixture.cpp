#include "BlackboardHtnFixture.h"
#include "BlackboardHtnAdapter.h"
#include "BlackboardHtnFactBinding.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"

namespace Nexus::Blackboard::Tests
{
HTN::FHtnDomainDefinition FBlackboardHtnFixture::MakeDomain() noexcept
{
	using namespace HTN;
	static constexpr std::array<FHtnPrimitive, 2> Primitives{{
		{{}, {}, Patrol, 0},
		{{}, {0, Threat}, Investigate, 0},
	}};
	static constexpr std::array<FHtnCompound, 1> Compounds{{{0, 2}}};
	static constexpr std::array<FHtnMethod, 2> Methods{{
		{{}, 0, 0, 1},
		{{Threat | Assignment, 0}, 1, 1, 1},
	}};
	static constexpr std::array<FHtnTaskRef, 2> Subtasks{{
		{EHtnTaskKind::Primitive, 0},
		{EHtnTaskKind::Primitive, 1},
	}};
	return {Threat | Assignment, Primitives, Compounds, Methods, Subtasks};
}

bool FBlackboardHtnFixture::Prepare()
{
	constexpr std::array<FBlackboardKeyDefinition, 2> AgentKeys{{
		{"HasThreat", EBlackboardValueType::Bool, false, Perception},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, Perception},
	}};
	constexpr std::array<FBlackboardKeyDefinition, 2> SquadKeys{{
		{"HasAssignment", EBlackboardValueType::Bool, false, Allocator},
		{"Assignment", EBlackboardValueType::Int32, std::int32_t{0}, Allocator},
	}};
	return AgentLayout.Prepare({EBlackboardKind::Agent, AgentKeys}).Error == EBlackboardLayoutError::None
		&& SquadLayout.Prepare({EBlackboardKind::Squad, SquadKeys}).Error == EBlackboardLayoutError::None
		&& AgentBoard.Initialize(AgentLayout, AgentBytes) == Ok && PeerBoard.Initialize(AgentLayout, PeerBytes) == Ok
		&& SquadBoard.Initialize(SquadLayout, SquadBytes) == Ok && AgentLayout.Resolve("HasThreat", HasThreat) == Ok
		&& AgentLayout.Resolve("ThreatDistance", Distance) == Ok
		&& SquadLayout.Resolve("HasAssignment", HasAssignment) == Ok
		&& SquadLayout.Resolve("Assignment", AssignmentNumber) == Ok;
}

bool FBlackboardHtnFixture::PublishAssignment() noexcept
{
	return SquadBoard.Write(AssignmentNumber, Allocator, AssignmentId) == Ok
		&& SquadBoard.Write(HasAssignment, Allocator, true) == Ok;
}

bool FBlackboardHtnFixture::PublishThreat() noexcept
{
	return AgentBoard.Write(Distance, Perception, ThreatDistance) == Ok
		&& AgentBoard.Write(HasThreat, Perception, true) == Ok;
}

bool FBlackboardHtnFixture::CheckProducerIsolation() const noexcept
{
	const FBlackboardView Agent = AgentBoard.GetView();
	const FBlackboardView Peer = PeerBoard.GetView();
	const FBlackboardView Squad = SquadBoard.GetView();
	bool bHasAgentThreat = false;
	bool bHasPeerThreat = true;
	bool bHasSquadAssignment = false;
	float AgentDistance = 0.0F;
	float PeerDistance = ThreatDistance;
	std::int32_t SquadAssignment = 0;
	return Agent.Read(HasThreat, bHasAgentThreat) == Ok && bHasAgentThreat && Agent.Read(Distance, AgentDistance) == Ok
		&& AgentDistance == ThreatDistance && Peer.Read(HasThreat, bHasPeerThreat) == Ok && !bHasPeerThreat
		&& Peer.Read(Distance, PeerDistance) == Ok && PeerDistance == 0.0F
		&& Squad.Read(HasAssignment, bHasSquadAssignment) == Ok && bHasSquadAssignment
		&& Squad.Read(AssignmentNumber, SquadAssignment) == Ok && SquadAssignment == AssignmentId;
}

bool FBlackboardHtnFixture::CaptureFacts(HTN::FHtnFactMask& OutFacts) const noexcept
{
	const std::array<FBlackboardHtnFactBinding, 2> Bindings{{
		{AgentBoard.GetView(), HasThreat, Threat},
		{SquadBoard.GetView(), HasAssignment, Assignment},
	}};
	return FBlackboardHtnAdapter::Capture(Bindings, OutFacts);
}
}
