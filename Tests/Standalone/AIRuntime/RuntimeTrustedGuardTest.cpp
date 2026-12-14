#include "RuntimeBlackboardTestSupport.h"
#include <cstring>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
ConditionVM::FConditionBundleLease TrustedGuardBundle()
{
	using namespace Blackboard; using namespace ConditionVM;
	const std::array<FBlackboardKeyDefinition, 1> Agent{{{"Enabled", EBlackboardValueType::Bool, true, 1}}};
	const std::array<FBlackboardKeyDefinition, 1> Squad{{{"Enabled", EBlackboardValueType::Bool, false, 2}}};
	FBlackboardLayout A, S;
	if (A.Prepare({EBlackboardKind::Agent, Agent}).Error != EBlackboardLayoutError::None
		|| S.Prepare({EBlackboardKind::Squad, Squad}).Error != EBlackboardLayoutError::None) { return {}; }
	const std::array<std::uint8_t, 4> AgentCode{0x10, 0, 0, 0x7f};
	const std::array<std::uint8_t, 8> BothCode{0x10, 0, 0, 0x13, 0, 0, 0x30, 0x7f};
	const std::array<std::uint8_t, 6> FloatCode{0x03, 0, 0, 0x80, 0x3f, 0x7f};
	const std::array<std::uint8_t, 18> ErrorCode{0x03, 0, 0, 0x80, 0x3f, 0x03, 0, 0, 0, 0, 0x2b, 0x03, 0, 0, 0, 0, 0x22, 0x7f};
	const std::array<std::uint8_t, 6> EventsCode{0x33, 0, 0, 0, 0x80, 0x7f};
	const std::array<FConditionBundleProgramInput, 5> Programs{{
		{1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{AgentCode}), A.GetHash(), {}}},
		{2, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{BothCode}), A.GetHash(), S.GetHash()}},
		{3, {FConditionAbi::Version, EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), {}, {}}},
		{4, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{ErrorCode}), {}, {}}},
		{5, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{EventsCode}), {}, {}}}}};
	FConditionBundleLease Result;
	if (FConditionBundle::Prepare({{24, 1}, Agent, Squad, Programs}, {}, Result).Status != EConditionBundleStatus::Ready) { return {}; }
	return Result;
}
struct FTrustedGuardFixture
{
	FBlackboardTestFixture Base;
	FRuntimeBoardKey Agent, Squad;
	std::uint64_t Tick = 0, Epoch = 0;
	FRuntimeBlackboardState& State() { return *FRuntimeAgentTestAccess::Get(Base.Runtime).Blackboard; }
	bool Prepare()
	{
		Base.Bundle = TrustedGuardBundle(); BB_REQUIRE(Base.Bundle && Base.Prepare() && Base.Register(0, Agent));
		FRuntimeBlackboardCommand Bind; Bind.Kind = ERuntimeBlackboardCommand::BindBoard; Bind.Subject = Agent.Subject;
		Bind.Board.Id = 2; Bind.BoardKind = Blackboard::EBlackboardKind::Squad; Bind.Bundle = Base.Bundle->GetKey();
		const FRuntimeBoardWriterBinding Writer{2, EBlackboardWriterBinding::ExternalPeer, Base.Ports[0].Source, 0}; Bind.Writers = std::span{&Writer, 1};
		FRuntimeBlackboardReply Reply; BB_REQUIRE(Base.Call(0, Bind, Reply) && Reply.Disposition == EBlackboardDisposition::Ready); Squad = Reply.Board;
		std::array<FRuntimeBoardFieldValue, 2> Values; FRuntimeBoardRevision Revision; std::size_t Count = 0;
		BB_REQUIRE(State().ReadBoardValues(Agent, Values, Revision, Count) == EBlackboardDisposition::Ready);
		Tick = Revision.CommitTick; Epoch = Revision.Epoch; return true;
	}
	~FTrustedGuardFixture() { static_cast<void>(Base.Runtime.Stop()); }
};
bool TrustedGuardContexts()
{
	FTrustedGuardFixture F; BB_REQUIRE(F.Prepare()); auto& State = F.State(); const auto Source = F.Base.Ports[0].Source;
	std::uint64_t Epoch = 987; FRuntimeBlackboardEvaluation Out;
	BB_REQUIRE(State.ValidateTrustedGuardContext(Source, F.Agent, F.Squad, F.Base.Bundle, 2, F.Tick, 0, Epoch) == EBlackboardDisposition::Ready && Epoch == F.Epoch);
	BB_REQUIRE(State.EvaluateTrustedGuard(Source, F.Agent, {}, F.Base.Bundle, 1, 0, F.Tick, Epoch, Out) == EBlackboardDisposition::Ready
		&& Out.ResultBits == 1 && Out.Epoch == Epoch && Out.Agent == F.Agent);
	BB_REQUIRE(State.EvaluateTrustedGuard(Source, F.Agent, F.Squad, F.Base.Bundle, 2, 0, F.Tick, Epoch, Out) == EBlackboardDisposition::Ready && Out.ResultBits == 0);
	BB_REQUIRE(State.EvaluateTrustedGuard(Source, {}, {}, F.Base.Bundle, 5, 0x80000000, F.Tick, Epoch, Out) == EBlackboardDisposition::Ready && Out.ResultBits == 1);
	BB_REQUIRE(State.EvaluateTrustedGuard(Source, {}, {}, F.Base.Bundle, 5, 0, F.Tick, Epoch, Out) == EBlackboardDisposition::Ready && Out.ResultBits == 0);
	FRuntimeBoardFieldValue Value{F.Base.Bundle->GetSquadLayout().FindKey("Enabled")->Id, {Blackboard::EBlackboardValueType::Bool, 1}};
	FRuntimeBlackboardCommand Write; Write.Kind = ERuntimeBlackboardCommand::WriteBatch; Write.Board = F.Squad; Write.Bundle = F.Base.Bundle->GetKey(); Write.Writes = std::span{&Value, 1};
	FRuntimeBlackboardReply Reply; BB_REQUIRE(F.Base.Call(0, Write, Reply) && Reply.Disposition == EBlackboardDisposition::Ready);
	std::array<FRuntimeBoardFieldValue, 2> Values; FRuntimeBoardRevision Revision; std::size_t Count = 0;
	BB_REQUIRE(State.ReadBoardValues(F.Agent, Values, Revision, Count) == EBlackboardDisposition::Ready && Revision.Epoch != Epoch
		&& State.EvaluateTrustedGuard(Source, F.Agent, F.Squad, F.Base.Bundle, 2, 0, Revision.CommitTick, Revision.Epoch, Out) == EBlackboardDisposition::Ready && Out.ResultBits == 1);
	return true;
}
bool TrustedGuardValidation()
{
	FTrustedGuardFixture F; BB_REQUIRE(F.Prepare()); auto& State = F.State(); const auto Source = F.Base.Ports[0].Source;
	const auto Foreign = TrustedGuardBundle(); BB_REQUIRE(Foreign && Foreign.get() != F.Base.Bundle.get()
		&& Foreign->GetAgentLayout().GetHash() == F.Base.Bundle->GetAgentLayout().GetHash());
	FRuntimeBlackboardEvaluation Out; Out.Program = 987; Out.Epoch = 654; Out.ResultBits = 123;
	std::array<std::byte, sizeof(Out)> Previous; std::memcpy(Previous.data(), &Out, sizeof(Out));
	auto Reject = [&](FAgentSourceKey Peer, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad, const ConditionVM::FConditionBundleLease& Bundle,
		std::uint64_t Program, std::uint64_t Tick, std::uint64_t Epoch, EBlackboardDisposition Expected)
	{
		std::uint64_t Captured = 987;
		return State.ValidateTrustedGuardContext(Peer, Agent, Squad, Bundle, Program, Tick, Epoch, Captured) == Expected && Captured == 987
			&& State.EvaluateTrustedGuard(Peer, Agent, Squad, Bundle, Program, 0, Tick, Epoch, Out) == Expected
			&& std::memcmp(Previous.data(), &Out, sizeof(Out)) == 0;
	};
	BB_REQUIRE(Reject({20, 1, 1}, F.Agent, F.Squad, F.Base.Bundle, 2, F.Tick, F.Epoch, EBlackboardDisposition::Forbidden));
	BB_REQUIRE(Reject(Source, F.Agent, F.Squad, Foreign, 2, F.Tick, F.Epoch, EBlackboardDisposition::InvalidBinding));
	auto Stale = F.Agent; ++Stale.Incarnation;
	BB_REQUIRE(Reject(Source, Stale, F.Squad, F.Base.Bundle, 2, F.Tick, F.Epoch, EBlackboardDisposition::StaleBoard));
	Stale = F.Agent; ++Stale.Subject.Incarnation;
	BB_REQUIRE(Reject(Source, Stale, F.Squad, F.Base.Bundle, 2, F.Tick, F.Epoch, EBlackboardDisposition::StaleBoard));
	BB_REQUIRE(Reject(Source, F.Squad, F.Agent, F.Base.Bundle, 2, F.Tick, F.Epoch, EBlackboardDisposition::InvalidBinding));
	BB_REQUIRE(Reject(Source, {}, F.Squad, F.Base.Bundle, 2, F.Tick, F.Epoch, EBlackboardDisposition::InvalidBinding));
	BB_REQUIRE(Reject(Source, F.Agent, {}, F.Base.Bundle, 2, F.Tick, F.Epoch, EBlackboardDisposition::InvalidBinding));
	BB_REQUIRE(Reject(Source, F.Agent, F.Squad, F.Base.Bundle, 2, F.Tick + 1, F.Epoch, EBlackboardDisposition::StaleRevision));
	BB_REQUIRE(Reject(Source, F.Agent, F.Squad, F.Base.Bundle, 2, F.Tick, F.Epoch + 1, EBlackboardDisposition::StaleRevision));
	BB_REQUIRE(Reject(Source, F.Agent, F.Squad, F.Base.Bundle, 3, F.Tick, F.Epoch, EBlackboardDisposition::InvalidBinding));
	BB_REQUIRE(Reject(Source, F.Agent, F.Squad, F.Base.Bundle, 99, F.Tick, F.Epoch, EBlackboardDisposition::UnknownProgram));
	return true;
}
bool TrustedGuardDiagnostics()
{
	FTrustedGuardFixture F; BB_REQUIRE(F.Prepare()); FRuntimeBlackboardEvaluation Out; Out.Program = 987; std::uint64_t Epoch = 0;
	BB_REQUIRE(F.State().ValidateTrustedGuardContext(F.Base.Ports[0].Source, {}, {}, F.Base.Bundle, 4, F.Tick, F.Epoch, Epoch) == EBlackboardDisposition::Ready);
	BB_REQUIRE(F.State().EvaluateTrustedGuard(F.Base.Ports[0].Source, {}, {}, F.Base.Bundle, 4, 0, F.Tick, Epoch, Out) == EBlackboardDisposition::EvaluationFailed
		&& Out.Disposition == EBlackboardDisposition::EvaluationFailed && Out.Program == 4 && Out.Epoch == Epoch
		&& Out.Diagnostic.Error != ConditionVM::EConditionEvalError::None);
	return true;
}
bool TrustedGuardHot()
{
	FTrustedGuardFixture F; BB_REQUIRE(F.Prepare() && AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = FRuntimeBlackboardTestAccess::Get(F.State()).Counters; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AITransport::Tests::AllocationProbe::Begin(); bool Good = true;
	{
		RuntimeSupport::FAllocationFailureScope Fail(0);
		for (unsigned Index = 0; Index < 1000; ++Index)
		{
			std::uint64_t Epoch = 0; FRuntimeBlackboardEvaluation Out;
			Good &= F.State().ValidateTrustedGuardContext(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, 2, F.Tick, F.Epoch, Epoch) == EBlackboardDisposition::Ready;
			Good &= F.State().EvaluateTrustedGuard(F.Base.Ports[0].Source, F.Agent, F.Squad, F.Base.Bundle, 2, 0, F.Tick, Epoch, Out) == EBlackboardDisposition::Ready && Out.ResultBits == 0;
		}
	}
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	BB_REQUIRE(Good && !Allocations && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts
		&& FRuntimeBlackboardTestAccess::Get(F.State()).Counters == Before);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; } const std::string_view Case = Argv[1];
	if (Case == "contexts") { return TrustedGuardContexts() ? 0 : 1; }
	if (Case == "validation") { return TrustedGuardValidation() ? 0 : 1; }
	if (Case == "diagnostics") { return TrustedGuardDiagnostics() ? 0 : 1; }
	if (Case == "hot") { return TrustedGuardHot() ? 0 : 1; }
	return 2;
}
