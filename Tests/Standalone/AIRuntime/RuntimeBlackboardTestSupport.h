#pragma once
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "RuntimeBlackboardState.h"
#include "RuntimeBlackboardData.h"
#include "RuntimeInstanceState.h"
#include "RuntimeConditionBundleCatalogState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <array>
#include <bit>
#include <cstdio>
#include <thread>
namespace Nexus::AIRuntime::Tests
{
struct FRuntimeBlackboardTestAccess
{
	static FRuntimeBlackboardData& Get(FRuntimeBlackboardState& State) noexcept
	{
		return *State.Data;
	}
};
struct FRuntimeAgentTestAccess
{
	static FInstanceState& Get(FRuntimeInstance& Runtime) noexcept
	{
		return *Runtime.State;
	}
};
#define BB_REQUIRE(...)                                                                                                                    \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
inline FRuntimeBlackboardConfig BlackboardTestConfig()
{
	FRuntimeBlackboardConfig C;
	C.bEnabled = true;
	C.MaxSources = 2;
	C.MaxBoards = 4;
	C.MaxBoardsPerSource = 2;
	C.MaxFields = 2;
	C.MaxBatchWrites = 2;
	C.WritesPerSource = 8;
	C.WritesPerTick = 16;
	C.EvaluationsPerSource = 2;
	C.EvaluationsPerTick = 2;
	C.PendingEvaluationsPerSource = 4;
	C.InstructionsPerTick = 8;
	C.MaxOutputBytes = 4096;
	return C;
}
inline ConditionVM::FConditionBundleLease BlackboardTestBundle(std::uint64_t Revision = 1)
{
	using namespace Blackboard;
	using namespace ConditionVM;
	std::array<FBlackboardKeyDefinition, 1> Agent{{{"Enabled", EBlackboardValueType::Bool, true, 1}}},
		Squad{{{"Enabled", EBlackboardValueType::Bool, false, 2}}};
	FBlackboardLayout A, S;
	if (A.Prepare({EBlackboardKind::Agent, Agent}).Error != EBlackboardLayoutError::None ||
		S.Prepare({EBlackboardKind::Squad, Squad}).Error != EBlackboardLayoutError::None)
	{
		return {};
	}
	std::array<std::uint8_t, 4> AgentCode{0x10, 0, 0, 0x7f};
	std::array<std::uint8_t, 8> BothCode{0x10, 0, 0, 0x13, 0, 0, 0x30, 0x7f};
	std::array<std::uint8_t, 3> ConstantCode{0x01, 1, 0x7f};
	std::array<FConditionBundleProgramInput, 3> Programs{
		{{1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{AgentCode}), A.GetHash(), {}}},
		 {2, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{BothCode}), A.GetHash(), S.GetHash()}},
		 {3, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{ConstantCode}), {}, {}}}}};
	FConditionBundleLease Out;
	if (FConditionBundle::Prepare({{10, Revision}, Agent, Squad, Programs}, {}, Out).Status != EConditionBundleStatus::Ready)
	{
		return {};
	}
	return Out;
}
struct FBlackboardTestPort
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply WireReply;
	FAgentSourceKey Source;
	std::uint64_t Sequence = 0;
	std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> Fields{};
	bool Prepare(FRuntimeInstance& R, FRuntimeOwner O, std::uint64_t Id)
	{
		AITransport::FRequestLimits L;
		L.MaxOutstanding = 16;
		L.RequestQueueSlots = 16;
		L.CancelQueueSlots = 16;
		L.MaxSnapshotBytes = 65536;
		L.MaxRequestBytes = BlackboardCommandBytes;
		L.MaxReplyBytes = BlackboardReplyBytes;
		L.InputSnapshotClones = 0;
		L.TraceRecords = 0;
		AITransport::FRequestReader Reader;
		AITransport::FReplyWriter Writer;
		Source = {Id, 1, 1};
		return Channel.Prepare(L, {90, 1, 0}, {90, Id, 1}, {90, 99, 1}) == AITransport::ETransportStatus::Success &&
			   Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success &&
			   R.AttachRequestServer(O, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FRuntimeBlackboardCommand& C)
	{
		return SendAt(C, Sequence + 1, 0);
	}
	bool SendAt(const FRuntimeBlackboardCommand& C, std::uint64_t RequestSequence, std::uint64_t Target)
	{
		std::array<std::byte, BlackboardCommandBytes> Bytes{};
		std::size_t N = 0;
		AITransport::FRequestTicket Ticket;
		if (EncodeBlackboardCommand(C, Bytes, N) != ERuntimeStatus::Ready ||
			Producer.TryRequest({RequestSequence, Target, BlackboardStageId, BlackboardCommandSchema, std::span{Bytes}.first(N)}, nullptr,
								Ticket) != AITransport::ETransportStatus::Success)
		{
			return false;
		}
		Sequence = RequestSequence;
		return true;
	}
	bool Receive(FRuntimeBlackboardReply& Out)
	{
		return Replies.TryReceive(WireReply) == AITransport::ETransportStatus::Success &&
			   WireReply.Completion.Outcome == AITransport::ERequestOutcome::Completed &&
			   DecodeBlackboardReply(WireReply.GetPayload(), Fields, Out) == ERuntimeStatus::Ready;
	}
};
struct FBlackboardTestFixture
{
	FRuntimeConfig Config;
	FRuntimeInstance Runtime;
	FRuntimeOwner Owner;
	ConditionVM::FConditionBundleLease Bundle = BlackboardTestBundle();
	FConditionBundlePublisher Publisher;
	std::array<FBlackboardTestPort, 2> Ports;
	FBlackboardTestFixture()
	{
		Config.Blackboard = BlackboardTestConfig();
		Config.ConditionBundles.bEnabled = true;
		Config.MaxAgents = 4;
		Config.MaxStages = 1;
		Config.StageBudget = 0;
		Config.MaxStageOutputBytes = 4096;
		Config.MaxReservedBytes = 16 * 1024 * 1024;
		Config.Admission.MaxStreams = 2;
		Config.Admission.MaxPendingPerStream = 16;
		Config.Admission.IntakePerStream = 16;
		Config.Admission.StageAdmissionsPerStream = 16;
		Config.Admission.MaxSnapshotClonesPerRequest = 0;
	}
	bool Prepare()
	{
		ConditionVM::FConditionBundleKey Key;
		BB_REQUIRE(Bundle);
		BB_REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready);
		BB_REQUIRE(Runtime.Start(Owner) == ERuntimeStatus::Ready);
		BB_REQUIRE(Runtime.AcquireConditionBundlePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
		BB_REQUIRE(Publisher.TryPublish(Bundle, Key) == EConditionBundlePublicationStatus::Ready);
		BB_REQUIRE(Ports[0].Prepare(Runtime, Owner, 10));
		BB_REQUIRE(Ports[1].Prepare(Runtime, Owner, 20));
		return true;
	}
	bool Step()
	{
		FRuntimeAdvanceResult Out;
		return Runtime.StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready;
	}
	bool Call(std::size_t Port, const FRuntimeBlackboardCommand& C, FRuntimeBlackboardReply& Out)
	{
		return Ports[Port].Send(C) && Step() && Ports[Port].Receive(Out);
	}
	bool Register(std::size_t Port, FRuntimeBoardKey& Out, std::uint64_t Id = 1)
	{
		FRuntimeBlackboardCommand C;
		C.Kind = ERuntimeBlackboardCommand::RegisterSubject;
		C.Subject.Id = Id;
		C.Board.Id = 1;
		C.Bundle = Bundle->GetKey();
		FRuntimeBoardWriterBinding W{1, EBlackboardWriterBinding::ExternalPeer, Ports[Port].Source, 0};
		C.Writers = {&W, 1};
		FRuntimeBlackboardReply R;
		if (!Call(Port, C, R) || R.Disposition != EBlackboardDisposition::Ready)
		{
			return false;
		}
		Out = R.Board;
		return true;
	}
};
} // namespace Nexus::AIRuntime::Tests
