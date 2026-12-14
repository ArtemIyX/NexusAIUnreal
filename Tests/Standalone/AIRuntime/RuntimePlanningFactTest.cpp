#include "RuntimeBlackboardTestSupport.h"
#include "AIRuntime/RuntimePlanning.h"
#include <cstring>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
ConditionVM::FConditionBundleLease PlanningFactBundle()
{
	using namespace Blackboard;
	using namespace ConditionVM;
	const std::array<FBlackboardKeyDefinition, 4> Agent{{
		{"Available", EBlackboardValueType::Bool, true, 1}, {"Selected", EBlackboardValueType::Bool, true, 1},
		{"Unrelated", EBlackboardValueType::Bool, false, 1}, {"Integer", EBlackboardValueType::Int32, std::int32_t{0}, 1}}};
	const std::array<FBlackboardKeyDefinition, 1> Squad{{{"Selected", EBlackboardValueType::Bool, false, 2}}};
	const std::array<std::uint8_t, 3> Code{0x01, 1, 0x7f};
	const std::array<FConditionBundleProgramInput, 1> Programs{{
		{1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Code}), {}, {}}}}};
	FConditionBundleLease Out;
	if (FConditionBundle::Prepare({{25, 1}, Agent, Squad, Programs}, {}, Out).Status != EConditionBundleStatus::Ready) { return {}; }
	return Out;
}
struct FPlanningFactFixture
{
	FBlackboardTestFixture Base;
	FRuntimeBoardKey Agent, Squad;
	std::array<FRuntimePlanningFactBinding, 2> Bindings{};
	FRuntimeBlackboardState& State() { return *FRuntimeAgentTestAccess::Get(Base.Runtime).Blackboard; }
	std::uint64_t Tick() const
	{
		FRuntimeObservation Out;
		return Base.Runtime.TryObserve(Out) == ERuntimeStatus::Ready ? Out.Clock.Tick : 0;
	}
	bool Prepare()
	{
		Base.Bundle = PlanningFactBundle(); Base.Config.Blackboard.MaxFields = 4;
		BB_REQUIRE(Base.Bundle && Base.Prepare() && Base.Register(0, Agent));
		FRuntimeBlackboardCommand Bind; Bind.Kind = ERuntimeBlackboardCommand::BindBoard; Bind.Subject = Agent.Subject;
		Bind.Board.Id = 2; Bind.BoardKind = Blackboard::EBlackboardKind::Squad; Bind.Bundle = Base.Bundle->GetKey();
		const FRuntimeBoardWriterBinding Writer{2, EBlackboardWriterBinding::ExternalPeer, Base.Ports[0].Source, 0}; Bind.Writers = {&Writer, 1};
		FRuntimeBlackboardReply Reply; BB_REQUIRE(Base.Call(0, Bind, Reply) && Reply.Disposition == EBlackboardDisposition::Ready); Squad = Reply.Board;
		const auto& A = Base.Bundle->GetAgentLayout(); const auto& S = Base.Bundle->GetSquadLayout();
		Bindings[0] = {EPlanningBoardRole::Agent, A.FindKey("Selected")->Id, A.FindKey("Available")->Id, 0, A.GetHash()};
		Bindings[1] = {EPlanningBoardRole::Squad, S.FindKey("Selected")->Id, PlanningNoValidityField, 63, S.GetHash()};
		return true;
	}
	bool Capture(FRuntimePlanningFactSnapshot& Out)
	{
		return State().CaptureTrustedBoolFacts(Base.Ports[0].Source, Agent, Squad, Base.Bundle, Bindings, Tick(), 0, Out) == EBlackboardDisposition::Ready;
	}
	bool Write(std::string_view Name, bool Value)
	{
		FRuntimeBoardFieldValue Field{Base.Bundle->GetAgentLayout().FindKey(Name)->Id, {Blackboard::EBlackboardValueType::Bool, Value ? 1u : 0u}};
		FRuntimeBlackboardCommand Command; Command.Kind = ERuntimeBlackboardCommand::WriteBatch; Command.Board = Agent;
		Command.Bundle = Base.Bundle->GetKey(); Command.Writes = {&Field, 1};
		FRuntimeBlackboardReply Reply;
		return Base.Call(0, Command, Reply) && Reply.Disposition == EBlackboardDisposition::Ready;
	}
	~FPlanningFactFixture() { static_cast<void>(Base.Runtime.Stop()); }
};
bool PlanningFactCapture()
{
	FPlanningFactFixture F; BB_REQUIRE(F.Prepare());
	FRuntimePlanningFactSnapshot First, Next;
	BB_REQUIRE(F.Capture(First) && First.TrueBits == 1 && First.ValidBits == (std::uint64_t{1} | (std::uint64_t{1} << 63))
		&& First.BindingMask == First.ValidBits && First.CaptureTick == F.Tick() && First.BoardCount == 2
		&& First.Boards[0].Key == F.Agent && First.Boards[1].Key == F.Squad);
	BB_REQUIRE(F.Write("Unrelated", true) && F.Capture(Next) && Next.Epoch != First.Epoch
		&& Next.TrueBits == First.TrueBits && Next.ValidBits == First.ValidBits);
	BB_REQUIRE(F.Write("Selected", true) && F.Capture(Next) && Next.TrueBits == First.TrueBits && Next.ValidBits == First.ValidBits);
	BB_REQUIRE(F.Write("Selected", false) && F.Capture(Next) && Next.TrueBits == 0 && Next.ValidBits == First.ValidBits);
	BB_REQUIRE(F.Write("Available", false) && F.Capture(Next) && !(Next.ValidBits & 1)
		&& F.State().ValidateTrustedBoolFactContext(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle,
			F.Bindings, F.Tick()) == EBlackboardDisposition::Ready);
	const auto Before = Next;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), First.Epoch, Next) == EBlackboardDisposition::StaleRevision && Next == Before);
	return true;
}
bool PlanningFactValidation()
{
	FPlanningFactFixture F; BB_REQUIRE(F.Prepare()); FRuntimePlanningFactSnapshot Out; Out.TrueBits = 123; Out.Epoch = 456;
	const auto Before = Out; const auto Foreign = PlanningFactBundle();
	BB_REQUIRE(Foreign && F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, Foreign, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::InvalidBinding && Out == Before);
	auto Stale = F.Agent; ++Stale.Incarnation;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, Stale, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::StaleBoard && Out == Before);
	const auto Original = F.Bindings[1]; F.Bindings[1].FactBit = 0;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::DuplicateField && Out == Before);
	F.Bindings[1] = F.Bindings[0]; F.Bindings[1].FactBit = 1;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::DuplicateField && Out == Before);
	F.Bindings[1] = Original; F.Bindings[0].FieldId = F.Base.Bundle->GetAgentLayout().FindKey("Integer")->Id;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::TypeMismatch && Out == Before);
	F.Bindings[0].FieldId = 65536;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::InvalidBinding && Out == Before);
	F.Bindings[0].FieldId = F.Base.Bundle->GetAgentLayout().FindKey("Selected")->Id; F.Bindings[0].ValidityFieldId = 65536;
	BB_REQUIRE(F.State().CaptureTrustedBoolFacts(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, F.Bindings,
		F.Tick(), 0, Out) == EBlackboardDisposition::InvalidBinding && Out == Before);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	if (Case == "capture") { return PlanningFactCapture() ? 0 : 1; }
	if (Case == "validation") { return PlanningFactValidation() ? 0 : 1; }
	return 2;
}
