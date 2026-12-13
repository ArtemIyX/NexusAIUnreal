#include "RuntimeBlackboardTestSupport.h"
#include <string_view>
namespace Nexus::AIRuntime::Tests
{
bool BlackboardPreparation()
{
	auto C = BlackboardTestConfig();
	std::size_t Bytes = 0;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(FRuntimeBlackboardState::Measure(C, Bytes) == ERuntimeStatus::Ready && Bytes > 0 &&
			   RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	auto Bad = C;
	Bad.MaxAgentStride = 17;
	std::size_t Out = 123;
	BB_REQUIRE(FRuntimeBlackboardState::Measure(Bad, Out) == ERuntimeStatus::InvalidConfiguration && Out == 123);
	Bad = C;
	Bad.MaxReservedBytes = Bytes - 1;
	BB_REQUIRE(FRuntimeBlackboardState::Measure(Bad, Out) == ERuntimeStatus::CapacityExceeded && Out == 123);
	Bad = C;
	Bad.MaxOutputBytes = 1;
	BB_REQUIRE(FRuntimeBlackboardState::Measure(Bad, Out) == ERuntimeStatus::CapacityExceeded && Out == 123 &&
			   RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> Catalog;
	FRuntimeConditionBundleCatalogConfig CC;
	CC.bEnabled = true;
	BB_REQUIRE(FRuntimeConditionBundleCatalogState::Prepare(CC, Catalog) == EConditionBundlePublicationStatus::Ready);
	FRuntimeBlackboardState State;
	const auto Initial = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(State.Prepare(C, 1, 1, Catalog, {}) == ERuntimeStatus::Ready);
	const auto Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Initial;
	BB_REQUIRE(Sites == 10 && State.SetSeeds({9}) == ERuntimeStatus::Ready);
	for (std::size_t I = 0; I < Sites; ++I)
	{
		RuntimeSupport::FAllocationFailureScope Fail(I);
		BB_REQUIRE(State.Prepare(C, 1, 1, Catalog, {}) == ERuntimeStatus::AllocationFailure && State.GetSeeds().NextBoard == 9 &&
				   State.IsPristine());
	}
	C.MaxReservedBytes = Bytes;
	BB_REQUIRE(State.Prepare(C, 1, 1, Catalog, {}, {9}) == ERuntimeStatus::Ready && State.GetSeeds().NextBoard == 9);
	BB_REQUIRE(State.SetSeeds({UINT64_MAX}) == ERuntimeStatus::Ready);
	BB_REQUIRE(State.Prepare(C, 1, 1, Catalog, {}, {UINT64_MAX}) == ERuntimeStatus::Ready && State.IsPristine() &&
			   State.GetSeeds().NextBoard == UINT64_MAX);
	std::size_t EmptyCount = 123;
	FRuntimeBoardRevision EmptyRevision;
	BB_REQUIRE(State.ReadBoardValues({}, {}, EmptyRevision, EmptyCount) == EBlackboardDisposition::StaleBoard && EmptyCount == 123);
	BB_REQUIRE(State.Shutdown(0) == ERuntimeStatus::Ready);
	std::printf("Blackboard reserved=%zu; preparation sites=%zu; active-plus-candidate payload=%zu\n", Bytes, Sites,
				2 * Bytes - sizeof(State));
	return true;
}
bool BlackboardLifecycle()
{
	FBlackboardTestFixture F;
	BB_REQUIRE(F.Prepare());
	FRuntimeBlackboardCommand C;
	C.Kind = ERuntimeBlackboardCommand::RegisterSubject;
	C.Subject.Id = 1;
	C.Board.Id = 1;
	C.Bundle = F.Bundle->GetKey();
	FRuntimeBlackboardReply R;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::InvalidBinding);
	FRuntimeBoardKey Key;
	BB_REQUIRE(F.Register(0, Key) && Key.Subject.Incarnation == 1 && Key.Incarnation == 1);
	FRuntimeBoardWriterBinding W{1, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0};
	C.Writers = {&W, 1};
	C.Board.Id = 2;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::DuplicateSubject && R.Subject == Key.Subject);
	C.Kind = ERuntimeBlackboardCommand::ReadBoard;
	C.Board = Key;
	BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EBlackboardDisposition::Forbidden);
	C.Kind = ERuntimeBlackboardCommand::RemoveSubject;
	C.Subject = Key.Subject;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready);
	FRuntimeBoardKey New;
	BB_REQUIRE(F.Register(0, New) && New.Subject.Id == Key.Subject.Id && New.Subject.Incarnation != Key.Subject.Incarnation &&
			   New.Incarnation != Key.Incarnation);
	C = {};
	C.Kind = ERuntimeBlackboardCommand::WriteBatch;
	C.Board = Key;
	C.Bundle = F.Bundle->GetKey();
	FRuntimeBoardFieldValue V{0, {Blackboard::EBlackboardValueType::Bool, 0}};
	C.Writes = {&V, 1};
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::StaleSubject);
	C = {};
	C.Kind = ERuntimeBlackboardCommand::ReplaceBoard;
	C.Subject = New.Subject;
	C.Board = New;
	C.Bundle = {99, 1};
	C.Writers = {&W, 1};
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::UnknownBundle);
	C.Kind = ERuntimeBlackboardCommand::ReadBoard;
	C.Board = New;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready && R.Values.size() == 1 && R.Values[0].Value.Bits == 1);
	FRuntimeBoardKey Survivor;
	BB_REQUIRE(F.Register(1, Survivor));
	F.Ports[0].Producer.RequestClose();
	BB_REQUIRE(F.Step());
	std::array<FRuntimeBoardFieldValue, 2> ReadValues;
	FRuntimeBoardRevision ReadRevision;
	std::size_t ReadCount = 0;
	auto& LiveService = *FRuntimeAgentTestAccess::Get(F.Runtime).Blackboard;
	BB_REQUIRE(LiveService.ReadBoardValues(New, ReadValues, ReadRevision, ReadCount) == EBlackboardDisposition::StaleBoard);
	BB_REQUIRE(LiveService.ReadBoardValues(Survivor, ReadValues, ReadRevision, ReadCount) == EBlackboardDisposition::Ready);
	FBlackboardTestFixture Limit;
	BB_REQUIRE(Limit.Prepare());
	auto& LimitCore = FRuntimeAgentTestAccess::Get(Limit.Runtime);
	BB_REQUIRE(LimitCore.Blackboard->SetSeeds({UINT64_MAX - 1}) == ERuntimeStatus::Ready);
	FRuntimeBoardKey Last;
	BB_REQUIRE(Limit.Register(0, Last) && Last.Incarnation == UINT64_MAX - 1);
	const auto AgentOrdinal = LimitCore.NextAgentOrdinal;
	C = {};
	C.Kind = ERuntimeBlackboardCommand::RegisterSubject;
	C.Subject.Id = 2;
	C.Board.Id = 1;
	C.Bundle = Limit.Bundle->GetKey();
	FRuntimeBoardWriterBinding LimitWriter{1, EBlackboardWriterBinding::ExternalPeer, Limit.Ports[0].Source, 0};
	C.Writers = {&LimitWriter, 1};
	BB_REQUIRE(Limit.Call(0, C, R) && R.Disposition == EBlackboardDisposition::IdentityExhausted &&
			   LimitCore.NextAgentOrdinal == AgentOrdinal && LimitCore.Blackboard->GetSeeds().NextBoard == UINT64_MAX);
	C = {};
	C.Kind = ERuntimeBlackboardCommand::RemoveSubject;
	C.Subject = Last.Subject;
	BB_REQUIRE(Limit.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready && Limit.Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool BlackboardWrites()
{
	FBlackboardTestFixture F;
	BB_REQUIRE(F.Prepare());
	FRuntimeBoardKey Key;
	BB_REQUIRE(F.Register(0, Key));
	FRuntimeBlackboardCommand Read;
	Read.Kind = ERuntimeBlackboardCommand::ReadBoard;
	Read.Board = Key;
	FRuntimeBlackboardReply R;
	BB_REQUIRE(F.Call(0, Read, R));
	const auto InitialRevision = R.Revision.Revision;
	FRuntimeBlackboardCommand C;
	C.Kind = ERuntimeBlackboardCommand::WriteBatch;
	C.Board = Key;
	C.Bundle = F.Bundle->GetKey();
	std::array<FRuntimeBoardFieldValue, 2> Values{
		{{0, {Blackboard::EBlackboardValueType::Bool, 0}}, {0, {Blackboard::EBlackboardValueType::Bool, 1}}}};
	C.Writes = Values;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::DuplicateField);
	BB_REQUIRE(F.Call(0, Read, R) && R.Revision.Revision == InitialRevision && R.Values[0].Value.Bits == 1);
	C.Writes = std::span{Values}.first(1);
	Values[0].Value.Type = Blackboard::EBlackboardValueType::Int32;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::TypeMismatch);
	Values[0].Value.Type = Blackboard::EBlackboardValueType::Bool;
	BB_REQUIRE(F.Call(1, C, R) && R.Disposition == EBlackboardDisposition::Forbidden);
	C.ExpectedRevision = InitialRevision + 1;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::StaleRevision);
	C.ExpectedRevision = 0;
	BB_REQUIRE(F.Ports[0].Send(Read) && F.Ports[0].Send(C));
	Values[0].Value.Bits = 1;
	BB_REQUIRE(F.Ports[0].Send(C));
	Values[0].Value.Bits = 0;
	BB_REQUIRE(F.Ports[0].Send(C) && F.Step());
	BB_REQUIRE(F.Ports[0].Receive(R) && R.Kind == ERuntimeBlackboardCommand::ReadBoard && R.Disposition == EBlackboardDisposition::Ready &&
			   R.Values[0].Value.Bits == 0 && R.Revision.Revision == InitialRevision + 1);
	for (std::size_t I = 0; I < 3; ++I)
	{
		BB_REQUIRE(F.Ports[0].Receive(R) && R.Kind == ERuntimeBlackboardCommand::WriteBatch &&
				   R.Disposition == EBlackboardDisposition::Ready);
	}
	FRuntimeBoardKey Healthy;
	BB_REQUIRE(F.Register(1, Healthy));
	C.Writes = std::span{Values}.first(1);
	for (std::size_t I = 0; I < 9; ++I)
	{
		BB_REQUIRE(F.Ports[0].Send(C));
	}
	C.Board = Healthy;
	Values[0].Value.Bits = 1;
	BB_REQUIRE(F.Ports[1].Send(C) && F.Step());
	for (std::size_t I = 0; I < 9; ++I)
	{
		BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == (I < 8 ? EBlackboardDisposition::Ready : EBlackboardDisposition::Capacity));
	}
	BB_REQUIRE(F.Ports[1].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
	return true;
}
bool BlackboardRevisions()
{
	FBlackboardTestFixture F;
	BB_REQUIRE(F.Prepare());
	FRuntimeBoardKey Agent;
	BB_REQUIRE(F.Register(0, Agent));
	FRuntimeBoardWriterBinding W{2, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0};
	FRuntimeBlackboardCommand C;
	C.Kind = ERuntimeBlackboardCommand::BindBoard;
	C.Subject = Agent.Subject;
	C.Board.Id = 2;
	C.BoardKind = Blackboard::EBlackboardKind::Squad;
	C.Bundle = F.Bundle->GetKey();
	C.Writers = {&W, 1};
	FRuntimeBlackboardReply R;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready);
	const auto Squad = R.Board;
	C = {};
	C.Kind = ERuntimeBlackboardCommand::WriteBatch;
	C.Board = Squad;
	C.Bundle = F.Bundle->GetKey();
	FRuntimeBoardFieldValue V{0, {Blackboard::EBlackboardValueType::Bool, 1}};
	C.Writes = {&V, 1};
	BB_REQUIRE(F.Ports[0].Send(C));
	C = {};
	C.Kind = ERuntimeBlackboardCommand::ReadBoard;
	C.Board = Agent;
	BB_REQUIRE(F.Ports[0].Send(C));
	C.Board = Squad;
	BB_REQUIRE(F.Ports[0].Send(C) && F.Step());
	BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
	BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
	const auto Epoch = R.Revision.Epoch;
	BB_REQUIRE(F.Ports[0].Receive(R) && R.Revision.Epoch == Epoch && R.Values[0].Value.Bits == 1);
	C = {};
	C.Kind = ERuntimeBlackboardCommand::Evaluate;
	C.Board = Agent;
	C.Squad = Squad;
	C.Program = 2;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready && R.Evaluation.ResultBits == 1 &&
			   R.Evaluation.Epoch > Epoch);
	C.Squad = {};
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::InvalidBinding);
	C.Program = 1;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready && R.Evaluation.ResultBits == 1);
	C.Bundle = {10, 99};
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::InvalidBinding);
	C.Bundle = {};
	C.ExpectedEpoch = UINT64_MAX;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::StaleRevision);
	C = {};
	C.Kind = ERuntimeBlackboardCommand::Evaluate;
	C.Bundle = F.Bundle->GetKey();
	C.Program = 3;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready && R.Evaluation.ResultBits == 1);
	auto& Service = *FRuntimeAgentTestAccess::Get(F.Runtime).Blackboard;
	FRuntimeBoardFieldValue Deferred{0, {Blackboard::EBlackboardValueType::Bool, 0}};
	std::array<FRuntimeBoardFieldValue, 2> Copied{};
	FRuntimeBoardRevision BeforeRevision;
	std::size_t Count = 0;
	BB_REQUIRE(Service.ReadBoardValues(Agent, Copied, BeforeRevision, Count) == EBlackboardDisposition::Ready && Copied[0].Value.Bits == 1);
	BB_REQUIRE(Service.QueueDecisionWrites(F.Ports[0].Source, Agent, F.Bundle->GetKey(), std::span{&Deferred, 1}) ==
			   EBlackboardDisposition::Ready);
	Deferred.Value.Bits = 1;
	FRuntimeBoardRevision Unchanged;
	BB_REQUIRE(Service.ReadBoardValues(Agent, Copied, Unchanged, Count) == EBlackboardDisposition::Ready && Copied[0].Value.Bits == 1 &&
			   Unchanged == BeforeRevision);
	BB_REQUIRE(F.Step());
	FRuntimeBoardRevision After;
	BB_REQUIRE(Service.ReadBoardValues(Agent, Copied, After, Count) == EBlackboardDisposition::Ready && Copied[0].Value.Bits == 0 &&
			   After.Epoch == BeforeRevision.Epoch + 1 && After.Revision == BeforeRevision.Revision + 1);
	return true;
}
bool BlackboardEvaluation()
{
	FBlackboardTestFixture F;
	F.Config.Blackboard.EvaluationsPerSource = F.Config.Blackboard.EvaluationsPerTick = 1;
	F.Config.Blackboard.InstructionsPerTick = 2;
	BB_REQUIRE(F.Prepare());
	FRuntimeBoardKey A, B;
	BB_REQUIRE(F.Register(0, A) && F.Register(1, B));
	FRuntimeBlackboardCommand C;
	C.Kind = ERuntimeBlackboardCommand::Evaluate;
	C.Board = A;
	C.Program = 2;
	FRuntimeBlackboardReply R;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::InvalidBinding);
	// A program that needs both boards must never be treated as resumable work.
	FRuntimeBoardWriterBinding W{2, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0};
	C = {};
	C.Kind = ERuntimeBlackboardCommand::BindBoard;
	C.Subject = A.Subject;
	C.Board.Id = 2;
	C.BoardKind = Blackboard::EBlackboardKind::Squad;
	C.Bundle = F.Bundle->GetKey();
	C.Writers = {&W, 1};
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready);
	C = {};
	C.Kind = ERuntimeBlackboardCommand::Evaluate;
	C.Board = A;
	C.Squad = R.Board;
	C.Program = 2;
	BB_REQUIRE(F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::BudgetTooSmall);
	C.Squad = {};
	C.Program = 1;
	BB_REQUIRE(F.Ports[0].Send(C) && F.Ports[0].Send(C));
	C.Board = B;
	BB_REQUIRE(F.Ports[1].Send(C) && F.Step());
	BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
	BB_REQUIRE(F.Ports[1].Replies.TryReceive(F.Ports[1].WireReply) == AITransport::ETransportStatus::Empty);
	BB_REQUIRE(F.Step() && F.Ports[1].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
	BB_REQUIRE(F.Step() && F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
	BB_REQUIRE(F.Runtime.Stop() == ERuntimeStatus::Ready);
	FBlackboardTestFixture FIFO;
	FIFO.Config.Blackboard.EvaluationsPerSource = FIFO.Config.Blackboard.EvaluationsPerTick = 1;
	FIFO.Config.Blackboard.InstructionsPerTick = 2;
	BB_REQUIRE(FIFO.Prepare());
	FRuntimeBoardKey FA, FB;
	BB_REQUIRE(FIFO.Register(0, FA) && FIFO.Register(1, FB));
	C = {};
	C.Kind = ERuntimeBlackboardCommand::Evaluate;
	C.Board = FA;
	C.Program = 1;
	BB_REQUIRE(FIFO.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready);
	auto& FD = FRuntimeBlackboardTestAccess::Get(*FRuntimeAgentTestAccess::Get(FIFO.Runtime).Blackboard);
	const auto Tick = FD.Tick;
	BB_REQUIRE(FIFO.Ports[0].SendAt(C, 100, Tick + 2) && FIFO.Ports[0].SendAt(C, 900, Tick + 1));
	C.Board = FB;
	BB_REQUIRE(FIFO.Ports[1].Send(C) && FIFO.Step() && FIFO.Ports[1].Receive(R) && FD.EvaluationCount == 1 &&
			   FD.OutputEvaluations[0].Request.Source == 20);
	BB_REQUIRE(FIFO.Step() && FD.EvaluationCount == 1 && FD.OutputEvaluations[0].Request.Sequence == 900 && FIFO.Ports[0].Receive(R) &&
			   R.Evaluation.Request.Sequence == 900);
	C.Board = FA;
	BB_REQUIRE(FIFO.Ports[0].Send(C) && FIFO.Step() && FD.EvaluationCount == 1 && FD.OutputEvaluations[0].Request.Sequence == 100);
	BB_REQUIRE(FIFO.Ports[0].Receive(R) && R.Evaluation.Request.Sequence == 100);
	BB_REQUIRE(FIFO.Step() && FIFO.Ports[0].Receive(R) && R.Evaluation.Request.Sequence == 901);
	return true;
}
bool BlackboardProjectionExhaustion()
{
	for (const auto Removal : {ERuntimeBlackboardCommand::RemoveBoard, ERuntimeBlackboardCommand::RemoveSubject})
	{
		FBlackboardTestFixture F;
		F.Config.Beliefs.bEnabled = true;
		F.Config.Beliefs.HearingPolicy = EBeliefHearingPolicy::Disabled;
		F.Config.MaxStages = 2;
		F.Config.MaxStageOutputBytes = 262144;
		F.Config.MaxReservedBytes = 64 * 1024 * 1024;
		FRuntimeBlackboardBindingRow Row;
		Row.Field = 0;
		Row.Writer = 1;
		FRuntimeBlackboardBindingTemplate Template;
		Template.Source = {10, 1, 1};
		Template.AgentId = Template.BoardId = Template.AudienceId = 1;
		Template.Bundle = F.Bundle->GetKey();
		Template.Rows = {&Row, 1};
		BB_REQUIRE(FRuntimeBlackboardBindings::Prepare({std::span{&Template, 1}, std::span{&F.Bundle, 1}, {}}, {},
													   F.Config.BlackboardBindings) == ERuntimeBlackboardBindingsStatus::Ready);
		BB_REQUIRE(F.Prepare());
		FRuntimeBoardKey Exhausted, Healthy;
		BB_REQUIRE(F.Register(0, Exhausted) && F.Register(0, Healthy, 2));
		auto& Core = FRuntimeAgentTestAccess::Get(F.Runtime);
		auto& D = FRuntimeBlackboardTestAccess::Get(*Core.Blackboard);
		D.Boards[D.Find(Exhausted)].Revision.Revision = UINT64_MAX;
		const auto Epoch = D.Epoch, NextAgent = Core.NextAgentOrdinal;
		const auto Seeds = D.Seeds;
		const auto Counters = D.Counters;
		std::array<std::byte, 4096> Before{}, After{};
		FStagePublication Publication, Later;
		BB_REQUIRE(F.Runtime.CopyStagePublication(F.Owner, BlackboardStageId, Before, Publication) == ERuntimeStatus::Ready);
		FRuntimeBlackboardCommand C;
		C.Kind = ERuntimeBlackboardCommand::WriteBatch;
		C.Board = Healthy;
		C.Bundle = F.Bundle->GetKey();
		FRuntimeBoardFieldValue V{0, {Blackboard::EBlackboardValueType::Bool, 0}};
		C.Writes = {&V, 1};
		BB_REQUIRE(F.Ports[0].Send(C));
		FRuntimeAdvanceResult Advance;
		BB_REQUIRE(F.Runtime.StepTicks(F.Owner, 1, Advance) == ERuntimeStatus::Ready &&
				   Advance.FirstFailure == ERuntimeStatus::CounterOverflow && D.Epoch == Epoch && Core.NextAgentOrdinal == NextAgent &&
				   D.Seeds == Seeds && D.Counters == Counters);
		BB_REQUIRE(F.Ports[0].Replies.TryReceive(F.Ports[0].WireReply) == AITransport::ETransportStatus::Empty);
		C = {};
		C.Kind = Removal;
		C.Board = Exhausted;
		C.Subject = Exhausted.Subject;
		BB_REQUIRE(F.Ports[1].Send(C));
		C.Subject.Id = 99;
		BB_REQUIRE(F.Ports[0].Send(C));
		std::array<std::byte, BlackboardCommandBytes> Malformed{};
		std::size_t Written = 0;
		C.Subject = Exhausted.Subject;
		BB_REQUIRE(EncodeBlackboardCommand(C, Malformed, Written) == ERuntimeStatus::Ready);
		Malformed[4] = std::byte{2};
		AITransport::FRequestTicket Ticket;
		BB_REQUIRE(F.Ports[0].Producer.TryRequest({F.Ports[0].Sequence + 1, 0, BlackboardStageId, BlackboardCommandSchema, Malformed},
												  nullptr, Ticket) == AITransport::ETransportStatus::Success);
		++F.Ports[0].Sequence;
		BB_REQUIRE(F.Runtime.StepTicks(F.Owner, 1, Advance) == ERuntimeStatus::Ready &&
				   Advance.FirstFailure == ERuntimeStatus::CounterOverflow && D.Epoch == Epoch && D.Find(Exhausted) != UINT32_MAX &&
				   D.Find(Healthy) != UINT32_MAX);
		BB_REQUIRE(F.Runtime.CopyStagePublication(F.Owner, BlackboardStageId, After, Later) == ERuntimeStatus::Ready &&
				   Later == Publication &&
				   std::ranges::equal(std::span{Before}.first(Publication.ByteCount), std::span{After}.first(Later.ByteCount)));
		BB_REQUIRE(F.Ports[0].Send(C) && F.Step() && D.Find(Exhausted) == UINT32_MAX && D.Find(Healthy) != UINT32_MAX);
		FRuntimeBlackboardReply R;
		BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
		BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::StaleSubject);
		BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::InvalidValue);
		BB_REQUIRE(F.Ports[0].Receive(R) && R.Disposition == EBlackboardDisposition::Ready);
		BB_REQUIRE(F.Ports[1].Receive(R) && R.Disposition == EBlackboardDisposition::Forbidden);
		std::array<FRuntimeBoardFieldValue, 2> Values;
		FRuntimeBoardRevision Revision;
		std::size_t Count = 0;
		BB_REQUIRE(Core.Blackboard->ReadBoardValues(Healthy, Values, Revision, Count) == EBlackboardDisposition::Ready &&
				   Values[0].Value.Bits == 0 && Revision.Epoch == Epoch + 1);
	}
	return true;
}
bool BlackboardHot()
{
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Owner(
		[&]
		{
			FBlackboardTestFixture F;
			if (!F.Prepare())
			{
				return;
			}
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Cal = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				auto* P = RuntimeSupport::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !P && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Cal + 1;
				RuntimeSupport::FFallibleAllocation::Free(P, alignof(std::max_align_t));
			}
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				AITransport::Tests::AllocationProbe::Begin();
				for (std::uint64_t I = 0; I < 100 && Good; ++I)
				{
					FRuntimeBoardKey Key;
					Good &= F.Register(0, Key);
					FRuntimeBlackboardCommand C;
					C.Kind = ERuntimeBlackboardCommand::WriteBatch;
					C.Board = Key;
					C.Bundle = F.Bundle->GetKey();
					FRuntimeBoardFieldValue V{0, {Blackboard::EBlackboardValueType::Bool, static_cast<std::uint32_t>(I & 1)}};
					C.Writes = {&V, 1};
					FRuntimeBlackboardReply R;
					Good &= F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready;
					C = {};
					C.Kind = ERuntimeBlackboardCommand::Evaluate;
					C.Board = Key;
					C.Program = 1;
					Good &= F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready && R.Evaluation.ResultBits == V.Value.Bits;
					C = {};
					C.Kind = ERuntimeBlackboardCommand::RemoveSubject;
					C.Subject = Key.Subject;
					Good &= F.Call(0, C, R) && R.Disposition == EBlackboardDisposition::Ready;
				}
				Good &= F.Runtime.Stop() == ERuntimeStatus::Ready;
				NewCalls = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	BB_REQUIRE(Good && Attempts == 0 && NewCalls == 0);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
int main(int N, char** V)
{
	using namespace Nexus::AIRuntime::Tests;
	if (N != 2)
	{
		return 2;
	}
	const std::string_view C = V[1];
	return (C == "preparation"	? BlackboardPreparation()
			: C == "lifecycle"	? (BlackboardLifecycle() && BlackboardProjectionExhaustion())
			: C == "writes"		? BlackboardWrites()
			: C == "revisions"	? BlackboardRevisions()
			: C == "evaluation" ? BlackboardEvaluation()
			: C == "hot"		? BlackboardHot()
								: false)
			   ? 0
			   : 1;
}
