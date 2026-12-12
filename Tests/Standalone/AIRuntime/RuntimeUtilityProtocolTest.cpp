#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "../Utility/UtilityProfileFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <cstdio>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
bool Protocol()
{
	std::array<std::byte, 4096> Payload;
	std::array<std::byte, UtilityProtocolMaxProfileBytes> Snapshot;
	std::array<std::byte, UtilityProtocolMaxProfileBytes> ProfileBytes;
	ProfileBytes.fill(std::byte{19});
	const std::array<std::uint32_t, 2> Bindings{{501, 502}};
	const std::array<Utility::FUtilityFactSample, 2> Facts{{{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::OwnBody, 0.25},
		{14, Utility::EUtilityFactType::Bool, Utility::EUtilityFactSource::OwnBody, 1}}};
	FUtilityCommandScratch Scratch{};
	for (std::uint8_t Kind = 0; Kind <= static_cast<std::uint8_t>(EUtilityCommand::SetFar); ++Kind)
	{
		FUtilityCommandView Command;
		Command.Kind = static_cast<EUtilityCommand>(Kind); Command.LogicalId = 42;
		Command.Incarnation = Command.Kind == EUtilityCommand::Register ? 0 : 7;
		Command.Revision = {11, 99}; Command.ProfileBytes = ProfileBytes;
		Command.Bindings = Bindings; Command.Facts = Facts; Command.bFar = true; Command.bWake = false; Command.TargetSequence = 1;
		FUtilityCommandSizes Sizes;
		REQUIRE(EncodeUtilityCommand(Command, Payload, Snapshot, Sizes) == ERuntimeStatus::Ready);
		FUtilityCommandView Decoded;
		REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(Sizes.PayloadBytes), std::span{Snapshot}.first(Sizes.SnapshotBytes), Scratch, Decoded) == ERuntimeStatus::Ready);
		REQUIRE(Decoded.Kind == Command.Kind && Decoded.LogicalId == 42 && Decoded.Incarnation == Command.Incarnation);
		if (Command.Kind == EUtilityCommand::Register) { REQUIRE(Decoded.bFar && Decoded.Bindings.size() == 2 && Decoded.Bindings[1] == 502); }
		if (Command.Kind == EUtilityCommand::SetFacts) { REQUIRE(!Decoded.bWake && Decoded.Facts.size() == 2 && Decoded.Facts[0].Value == 0.25); }
		if (Command.Kind == EUtilityCommand::Register || Command.Kind == EUtilityCommand::SelectRevision)
		{
			REQUIRE(Decoded.Revision == Command.Revision && Decoded.ProfileBytes.size() == UtilityProtocolMaxProfileBytes && Decoded.ProfileBytes[999] == std::byte{19});
		}
	}
	FUtilityCommandView Command;
	Command.Kind = EUtilityCommand::SetFar; Command.LogicalId = 42; Command.Incarnation = 7; Command.bFar = true;
	FUtilityCommandSizes Sizes;
	REQUIRE(EncodeUtilityCommand(Command, Payload, Snapshot, Sizes) == ERuntimeStatus::Ready);
	const auto SavedPayload = Payload;
	Sizes = {999, 999};
	REQUIRE(EncodeUtilityCommand(Command, std::span{Payload}.first(1), Snapshot, Sizes) == ERuntimeStatus::CapacityExceeded && Sizes.PayloadBytes == 999 && Payload == SavedPayload);
	Payload[19] = std::byte{2};
	Scratch.Bindings[0] = 999;
	FUtilityCommandView Decoded;
	Decoded.LogicalId = 999;
	REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(20), {}, Scratch, Decoded) == ERuntimeStatus::InvalidConfiguration
		&& Scratch.Bindings[0] == 999 && Decoded.LogicalId == 999);
	Payload = SavedPayload; Payload[2] = std::byte{255};
	REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(20), {}, Scratch, Decoded) == ERuntimeStatus::InvalidConfiguration && Decoded.LogicalId == 999);
	Payload = SavedPayload;
	REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(19), {}, Scratch, Decoded) == ERuntimeStatus::InvalidConfiguration);
	REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(21), {}, Scratch, Decoded) == ERuntimeStatus::InvalidConfiguration);

	std::array<Utility::FUtilityFactSample, UtilityProtocolMaxFacts> TargetFacts{};
	for (std::size_t Index = 0; Index < TargetFacts.size(); ++Index)
	{
		TargetFacts[Index] = {static_cast<std::uint32_t>(Index + 1), Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::SanitizedTarget, 0.25};
	}
	std::array<Utility::FUtilityTargetSample, UtilityProtocolMaxTargets> Targets;
	for (std::size_t Index = 0; Index < Targets.size(); ++Index)
	{
		Targets[Index] = {{static_cast<std::uint32_t>(Index + 1), 2}, 999, 0.5F, TargetFacts};
	}
	Command.Kind = EUtilityCommand::ReplaceTargets; Command.TargetSequence = 17; Command.Targets = Targets;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(EncodeUtilityCommand(Command, Payload, Snapshot, Sizes) == ERuntimeStatus::Ready && Sizes.SnapshotBytes > 4096);
	REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(Sizes.PayloadBytes), std::span{Snapshot}.first(Sizes.SnapshotBytes), Scratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.Targets.size() == 16 && Decoded.Targets[15].Facts.size() == 64 && Decoded.Targets[15].Facts[63].Id == 64
		&& Decoded.TargetSequence == 17 && Decoded.Targets[15].Facts.data() == Scratch.TargetFacts[15].data());
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Snapshot[0] = std::byte{17};
	REQUIRE(DecodeUtilityCommand(std::span{Payload}.first(Sizes.PayloadBytes), std::span{Snapshot}.first(Sizes.SnapshotBytes), Scratch, Decoded) == ERuntimeStatus::InvalidConfiguration);
	FUtilityCommandReply Reply;
	Reply.Kind = EUtilityCommand::ReadObservation; Reply.Tick = 91; Reply.Decision.Key = {{41, 2, 3}, 42, 7};
	Reply.Decision.Observation.Choice = {{75, {9, 2}}, 501, 123, 80};
	Reply.Decision.Observation.EvaluationCount = 99; Reply.Decision.AdjustedScore = 0.75;
	Reply.Decision.Result = Utility::EUtilityResultStatus::Selected;
	std::array<std::byte, UtilityProtocolReplyBytes> Bytes;
	std::size_t Written = 0;
	REQUIRE(EncodeUtilityReply(Reply, Bytes, Written) == ERuntimeStatus::Ready && Written == Bytes.size());
	FUtilityCommandReply Copy;
	REQUIRE(DecodeUtilityReply(Bytes, Copy) == ERuntimeStatus::Ready && Copy.Tick == 91 && Copy.Decision.Key == Reply.Decision.Key
		&& Copy.Decision.Observation.Choice == Reply.Decision.Observation.Choice && Copy.Decision.AdjustedScore == 0.75);
	const auto SavedBytes = Bytes;
	Written = 999;
	REQUIRE(EncodeUtilityReply(Reply, std::span{Bytes}.first(1), Written) == ERuntimeStatus::CapacityExceeded && Bytes == SavedBytes && Written == 999);
	Bytes[2] = std::byte{255};
	REQUIRE(DecodeUtilityReply(Bytes, Copy) == ERuntimeStatus::InvalidConfiguration && Copy.Tick == 91);
	FUtilityCommandView Capture;
	Capture.Kind = EUtilityCommand::ReadCaptureChunk; Capture.LogicalId = 42; Capture.Incarnation = 7;
	Capture.CaptureGeneration = 9; Capture.CaptureLength = 3840; Capture.CaptureOffset = 100;
	REQUIRE(EncodeUtilityCommand(Capture, Payload, Snapshot, Sizes) == ERuntimeStatus::Ready
		&& DecodeUtilityCommand(std::span{Payload}.first(Sizes.PayloadBytes), {}, Scratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.CaptureGeneration == 9 && Decoded.CaptureLength == 3840 && Decoded.CaptureOffset == 100);
	Capture.CaptureLength = 0;
	REQUIRE(EncodeUtilityCommand(Capture, Payload, Snapshot, Sizes) == ERuntimeStatus::InvalidConfiguration);
	std::array<std::byte, 3840> Chunk;
	Chunk.fill(std::byte{91});
	Reply.Kind = EUtilityCommand::ReadCaptureChunk;
	Reply.Capture = {9, EUtilityCaptureState::Ready, 4000, 100, Chunk};
	std::array<std::byte, 4096> CaptureBytes;
	REQUIRE(EncodeUtilityReply(Reply, CaptureBytes, Written) == ERuntimeStatus::Ready && Written == 4082
		&& DecodeUtilityReply(std::span{CaptureBytes}.first(Written), Copy) == ERuntimeStatus::Ready
		&& Copy.Capture.Generation == 9 && Copy.Capture.Chunk.size() == 3840 && Copy.Capture.Chunk[0] == std::byte{91});
	CaptureBytes[231] = std::byte{2};
	REQUIRE(DecodeUtilityReply(std::span{CaptureBytes}.first(Written), Copy) == ERuntimeStatus::InvalidConfiguration && Copy.Capture.Generation == 9);
	CaptureBytes[231] = std::byte{1}; CaptureBytes[240] = std::byte{255}; CaptureBytes[241] = std::byte{255};
	REQUIRE(DecodeUtilityReply(std::span{CaptureBytes}.first(Written), Copy) == ERuntimeStatus::InvalidConfiguration && Copy.Capture.Generation == 9);
	FUtilityCommandView Clear;
	Clear.Kind = EUtilityCommand::SelectRevision; Clear.LogicalId = 42; Clear.Incarnation = 7;
	REQUIRE(EncodeUtilityCommand(Clear, Payload, {}, Sizes) == ERuntimeStatus::Ready && Sizes.SnapshotBytes == 0
		&& DecodeUtilityCommand(std::span{Payload}.first(Sizes.PayloadBytes), {}, Scratch, Decoded) == ERuntimeStatus::Ready
		&& Decoded.Revision == FUtilityRevisionKey{});
	Clear.Revision.Profile = 1;
	REQUIRE(EncodeUtilityCommand(Clear, Payload, {}, Sizes) == ERuntimeStatus::InvalidConfiguration);
	return true;
}
}
int main()
{
	return Nexus::AIRuntime::Tests::Protocol() ? 0 : 1;
}
