#include "ConditionHtnFixture.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"

namespace Nexus::ConditionVM::Tests
{
HTN::FHtnDomainDefinition FConditionHtnFixture::MakeDomain() noexcept
{
	using namespace HTN;
	static constexpr std::array<FHtnPrimitive, 2> Primitives{{
		{{}, {}, Patrol, 0},
		{{}, {0, Decision}, Investigate, 0},
	}};
	static constexpr std::array<FHtnCompound, 1> Compounds{{{0, 2}}};
	static constexpr std::array<FHtnMethod, 2> Methods{{
		{{}, 0, 0, 1},
		{{Decision, 0}, 1, 1, 1},
	}};
	static constexpr std::array<FHtnTaskRef, 2> Subtasks{{
		{EHtnTaskKind::Primitive, 0},
		{EHtnTaskKind::Primitive, 1},
	}};
	return {Baseline | Decision, Primitives, Compounds, Methods, Subtasks};
}

bool FConditionHtnFixture::Prepare()
{
	return PrepareBoards() && PreparePrograms();
}

bool FConditionHtnFixture::PrepareBoards()
{
	using namespace Blackboard;
	constexpr std::array<FBlackboardKeyDefinition, 2> AgentKeys{{
		{"HasThreat", EBlackboardValueType::Bool, false, Perception},
		{"Distance", EBlackboardValueType::Float32, 10.0F, Perception},
	}};
	constexpr std::array<FBlackboardKeyDefinition, 2> SquadKeys{{
		{"Assignment", EBlackboardValueType::Int32, std::int32_t{0}, Allocator},
		{"PriorityScale", EBlackboardValueType::Float32, 1.0F, Allocator},
	}};
	return AgentLayout.Prepare({EBlackboardKind::Agent, AgentKeys}).Error == EBlackboardLayoutError::None
		&& SquadLayout.Prepare({EBlackboardKind::Squad, SquadKeys}).Error == EBlackboardLayoutError::None
		&& AgentBoard.Initialize(AgentLayout, AgentBytes) == Ok && PeerBoard.Initialize(AgentLayout, PeerBytes) == Ok
		&& SquadBoard.Initialize(SquadLayout, SquadBytes) == Ok && AgentLayout.Resolve("HasThreat", HasThreat) == Ok
		&& AgentLayout.Resolve("Distance", Distance) == Ok && SquadLayout.Resolve("Assignment", Assignment) == Ok
		&& SquadLayout.Resolve("PriorityScale", PriorityScale) == Ok;
}

bool FConditionHtnFixture::PreparePrograms()
{
	using EOp = EConditionOpcode;
	constexpr std::uint8_t ThreatOffset = 4;
	constexpr std::uint8_t DistanceOffset = 0;
	constexpr std::uint8_t AssignmentOffset = 0;
	constexpr std::uint8_t ScaleOffset = 4;
	constexpr std::array<std::uint8_t, 14> BoolCode{static_cast<std::uint8_t>(EOp::LoadAgentBool), ThreatOffset, 0,
		static_cast<std::uint8_t>(EOp::LoadSquadInt32), AssignmentOffset, 0, static_cast<std::uint8_t>(EOp::PushInt32),
		AssignmentId, 0, 0, 0, static_cast<std::uint8_t>(EOp::CompareEqual), static_cast<std::uint8_t>(EOp::And),
		static_cast<std::uint8_t>(EOp::Return)};
	constexpr std::array<std::uint8_t, 8> FloatCode{static_cast<std::uint8_t>(EOp::LoadAgentFloat32), DistanceOffset, 0,
		static_cast<std::uint8_t>(EOp::LoadSquadFloat32), ScaleOffset, 0, static_cast<std::uint8_t>(EOp::Multiply),
		static_cast<std::uint8_t>(EOp::Return)};
	const FConditionLayoutBindings Bindings{&AgentLayout, &SquadLayout};
	const Blackboard::FBlackboardLayoutHash AgentHash = AgentLayout.GetHash();
	const Blackboard::FBlackboardLayoutHash SquadHash = SquadLayout.GetHash();
	constexpr FConditionAbiVersion Version = FConditionAbi::Version;
	return Guard.Prepare(
					{Version, EConditionResultKind::Bool, std::as_bytes(std::span{BoolCode}), AgentHash, SquadHash},
					Bindings)
				   .Error
			== EConditionPrepareError::None
		&& Score.Prepare(
					{Version, EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), AgentHash, SquadHash},
					Bindings)
				   .Error
			   == EConditionPrepareError::None;
}

bool FConditionHtnFixture::PublishAssignment() noexcept
{
	return SquadBoard.Write(Assignment, Allocator, static_cast<std::int32_t>(AssignmentId)) == Ok
		&& SquadBoard.Write(PriorityScale, Allocator, 2.0F) == Ok;
}

bool FConditionHtnFixture::PublishThreat() noexcept
{
	return AgentBoard.Write(Distance, Perception, 3.0F) == Ok && AgentBoard.Write(HasThreat, Perception, true) == Ok;
}

FConditionContext FConditionHtnFixture::MakeContext(const Blackboard::FBlackboardBoard& Agent) const noexcept
{
	return {Agent.GetView(), SquadBoard.GetView()};
}

bool FConditionHtnFixture::CaptureFacts(HTN::FHtnFactMask& InOutFacts) const noexcept
{
	return FConditionHtnAdapter::Capture(Guard, MakeContext(AgentBoard), InOutFacts);
}

bool FConditionHtnFixture::CheckScores(const float ExpectedAgent, const float ExpectedPeer) const noexcept
{
	float AgentScore = 0.0F;
	float PeerScore = 0.0F;
	return Score.Evaluate(MakeContext(AgentBoard), AgentScore).Error == EConditionEvalError::None
		&& Score.Evaluate(MakeContext(PeerBoard), PeerScore).Error == EConditionEvalError::None
		&& AgentScore == ExpectedAgent && PeerScore == ExpectedPeer;
}
}
