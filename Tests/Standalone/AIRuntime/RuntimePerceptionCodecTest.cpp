#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

namespace
{
using namespace Nexus::AIRuntime;
using namespace Nexus;
namespace Probe = AITransport::Tests::AllocationProbe;
void Require(bool bPassed, const char* Message)
{
	if (!bPassed) { std::fprintf(stderr, "Perception codec: %s\n", Message); std::exit(1); }
}
template <typename T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value) { std::memcpy(Bytes.data(), &Value, sizeof(T)); }
	bool Matches(const T& Value) const { return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0; }
};
struct FScratch
{
	std::array<FAgentSourceKey, 257> Sources{};
	std::array<FStimulusFrameEvent, 257> Events{};
	std::array<FStimulusFrameAmbient, 65> Ambient{};
	std::array<FRuntimeStimulusAmbient, 257> Desired{};
	std::array<FHearingGroupDisposition, 1025> Groups{};
	std::array<FHearingTerminalResult, 129> Receptions{};
	std::array<FAgentSourceKey, 3000> AliasSources{};
};
static_assert(std::is_trivially_copyable_v<FScratch>);
struct FStorage
{
	std::array<std::byte, StimulusMaxFrameBytes + 1> Wire{}, Twin{}, Before{}, Snapshot{}, Input{}, SnapshotBefore{};
	FScratch Scratch, SavedScratch;
	std::array<FAgentSourceKey, 4> Sources{{{11, 2, 3}, {21, 4, 5}, {31, 6, 7}, {41, 8, 9}}};
	std::array<FStimulusFrameEvent, 256> Events{};
	std::array<FStimulusFrameAmbient, 64> Ambient{};
	std::array<FRuntimeStimulusAmbient, 256> Desired{};
	std::array<FHearingGroupDisposition, 1024> Groups{};
	std::array<FHearingTerminalResult, 128> Receptions{};
	FStimulusFrameScratch StimulusScratch() { return {Scratch.Sources, Scratch.Events, Scratch.Ambient}; }
	FHearingFrameScratch HearingScratch() { return {Scratch.Sources, Scratch.Groups, Scratch.Receptions}; }
	void SaveScratch() { std::memcpy(&SavedScratch, &Scratch, sizeof(Scratch)); }
	bool SameScratch() const { return std::memcmp(&SavedScratch, &Scratch, sizeof(Scratch)) == 0; }
};
auto Storage()
{
	auto Value = RuntimeSupport::TryMakeUnique<FStorage>();
	Require(static_cast<bool>(Value), "cold heap storage");
	return Value;
}
FRuntimeStimulusInput Input(std::uint64_t Sequence = 1)
{
	FRuntimeStimulusInput Value;
	Value.Emitter = 1; Value.Generation = 2; Value.Sequence = Sequence; Value.EmissionTick = 7;
	Value.Category = 1; Value.Position = {1, 2, 3}; Value.Strength = 0.5F;
	return Value;
}
FRuntimeStimulusAmbient Ambient(std::uint64_t Id = 1)
{
	FRuntimeStimulusAmbient Value;
	Value.Id = Id; Value.Generation = 2; Value.Sequence = 3; Value.EmissionTick = 7;
	Value.Category = 1; Value.Position = {1, 2, 3}; Value.Strength = 0.5F; Value.Radius = 4;
	return Value;
}
FHearingTerminalResult Reception(FAgentSourceKey Source, std::uint64_t Index)
{
	FHearingTerminalResult Value;
	Value.Ordinal = Index + 1; Value.TerminalTick = 100;
	Value.InitialSampleRevision = 1; Value.ReceptionSampleRevision = 2; Value.ReceptionSampleUs = 101;
	Value.Sound = {Source, 3, 4, Index + 1}; Value.Listener = {Source, 5, Index + 1};
	Value.AcousticCategory = 2;
	Value.Disposition = EHearingDisposition::Heard;
	Value.Propagation.Status = Hearing::EHearingStatus::Ok;
	Value.Propagation.TerrainUse = Hearing::EHearingTerrainUse::Flat;
	Value.Propagation.ArrivalUs = 99; Value.Propagation.ReceivedDb = 81;
	Value.Reception.Status = Hearing::EHearingReceptionStatus::Heard;
	Value.Reception.EffectiveFloorDb = 10; Value.Reception.SnrDb = 71;
	return Value;
}
std::size_t SingleDifference(std::span<const std::byte> A, std::span<const std::byte> B)
{
	Require(A.size() == B.size(), "equal public encodings");
	std::size_t Found = A.size();
	for (std::size_t Index = 0; Index < A.size(); ++Index)
	{
		if (A[Index] != B[Index]) { Require(Found == A.size(), "one-field enum changes one byte"); Found = Index; }
	}
	Require(Found != A.size(), "public enum change visible");
	return Found;
}

void StimulusCommands()
{
	auto S = Storage();
	for (std::size_t Index = 0; Index < S->Input.size(); ++Index) { S->Input[Index] = static_cast<std::byte>(Index % 251); }
	for (std::size_t Index = 0; Index < S->Desired.size(); ++Index) { S->Desired[Index] = Ambient(Index + 1); }
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(EStimulusCommand::ReadCounters); ++Kind)
	{
		FStimulusCommandView Value;
		Value.Kind = static_cast<EStimulusCommand>(Kind); Value.Event = Input();
		Value.Event.Payload = std::span{S->Input}.first(8192);
		Value.Ambient = Ambient(); Value.Replacement = Ambient(); ++Value.Replacement.Generation;
		Value.Desired = S->Desired; Value.SnapshotSequence = 9; Value.FrameTick = 7;
		Value.Pin = {8, 7}; Value.Offset = 0; Value.Length = StimulusFrameChunkBytes;
		std::size_t P = 0, N = 0;
		Require(EncodeStimulusCommand(Value, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready, "stimulus command encode");
		FStimulusCommandView Out;
		Require(DecodeStimulusCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), {S->Scratch.Desired}, Out) == ERuntimeStatus::Ready, "stimulus command decode");
		Require(Out.Kind == Value.Kind, "stimulus command kind");
		if (Value.Kind == EStimulusCommand::Emit)
		{
			Require(Out.Event.Payload.data() == S->Snapshot.data() && Out.Event.Payload.size() == 8192, "opaque payload borrows encoded snapshot");
			const auto Byte = Out.Event.Payload[0]; S->Input[0] ^= std::byte{1};
			Require(Out.Event.Payload[0] == Byte, "encoded payload owns copy of source bytes");
			S->Input[0] ^= std::byte{1};
		}
		if (Value.Kind == EStimulusCommand::ReconcileAmbientSnapshot)
		{
			Require(Out.Desired.size() == 256 && Out.Desired.data() == S->Scratch.Desired.data() && Out.Desired.back().Id == 256, "max desired table owns decoded values");
		}
		const FSaved Saved(Out); S->SaveScratch();
		for (std::size_t Count = 0; Count < P; ++Count)
		{
			Require(DecodeStimulusCommand(std::span{S->Wire}.first(Count), std::span{S->Snapshot}.first(N), {S->Scratch.Desired}, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "stimulus every command prefix preserves output/scratch");
		}
		Require(DecodeStimulusCommand(std::span{S->Wire}.first(P + 1), std::span{S->Snapshot}.first(N), {S->Scratch.Desired}, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "stimulus extra command byte");
		if (N)
		{
			for (std::size_t Count = 0; Count < N; ++Count)
			{
				Require(DecodeStimulusCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(Count), {S->Scratch.Desired}, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "stimulus snapshot prefixes rollback");
			}
			Require(DecodeStimulusCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N + 1), {S->Scratch.Desired}, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "stimulus extra snapshot byte");
		}
		if (Value.Kind == EStimulusCommand::ReconcileAmbientSnapshot)
		{
			Require(DecodeStimulusCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), {std::span{S->Scratch.Desired}.first(255)}, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "desired short scratch rollback");
			S->Desired.back().Category = 2;
			std::size_t TwinP = 0, TwinN = 0;
			Require(EncodeStimulusCommand(Value, S->Before, S->Twin, TwinP, TwinN) == ERuntimeStatus::Ready, "alternate last desired category");
			const auto Offset = SingleDifference(std::span{S->Snapshot}.first(N), std::span{S->Twin}.first(TwinN));
			const auto Byte = S->Snapshot[Offset]; S->Snapshot[Offset] = std::byte{0};
			Require(DecodeStimulusCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), {S->Scratch.Desired}, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "late desired corruption preserves previous borrowed table");
			S->Snapshot[Offset] = Byte; S->Desired.back().Category = 1;
		}
		S->Before = S->Wire; S->SnapshotBefore = S->Snapshot;
		std::size_t FailedP = 900, FailedN = 901;
		Require(EncodeStimulusCommand(Value, std::span{S->Wire}.first(P - 1), S->Snapshot, FailedP, FailedN) != ERuntimeStatus::Ready && FailedP == 900 && FailedN == 901 && S->Before == S->Wire && S->SnapshotBefore == S->Snapshot, "command short output rollback");
	}
	FStimulusCommandView Invalid; Invalid.Kind = static_cast<EStimulusCommand>(255);
	S->Before = S->Wire; S->SnapshotBefore = S->Snapshot;
	std::size_t P = 90, N = 91;
	Require(EncodeStimulusCommand(Invalid, S->Wire, S->Snapshot, P, N) != ERuntimeStatus::Ready && P == 90 && N == 91 && S->Wire == S->Before && S->Snapshot == S->SnapshotBefore, "unknown stimulus command rollback");
	Invalid.Kind = EStimulusCommand::Emit; Invalid.Event = Input(); Invalid.Event.Strength = std::numeric_limits<float>::quiet_NaN();
	Require(EncodeStimulusCommand(Invalid, S->Wire, S->Snapshot, P, N) != ERuntimeStatus::Ready && P == 90 && N == 91 && S->Wire == S->Before && S->Snapshot == S->SnapshotBefore, "NaN stimulus rollback");
	FStimulusCommandReply Reply;
	Reply.Kind = EStimulusCommand::ReadFrameChunk; Reply.Disposition = EStimulusDisposition::Ready;
	Reply.Tick = 8; Reply.Pin = {9, 7}; Reply.TotalBytes = StimulusFrameChunkBytes; Reply.Chunk = std::span{S->Input}.first(StimulusFrameChunkBytes); Reply.bDesiredVisible = true;
	std::size_t Written = 0;
	Require(EncodeStimulusReply(Reply, S->Wire, Written) == ERuntimeStatus::Ready, "max chunk reply encode");
	FStimulusCommandReply Out;
	Require(DecodeStimulusReply(std::span{S->Wire}.first(Written), Out) == ERuntimeStatus::Ready && Out.Chunk.size() == StimulusFrameChunkBytes && Out.bDesiredVisible && std::ranges::equal(Out.Chunk, Reply.Chunk), "max chunk reply decode");
	const FSaved Saved(Out);
	for (std::size_t Count = 0; Count < Written; ++Count) { Require(DecodeStimulusReply(std::span{S->Wire}.first(Count), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "reply prefixes preserve borrowed output"); }
	Require(DecodeStimulusReply(std::span{S->Wire}.first(Written + 1), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "reply trailing byte");
	S->Before = S->Wire; std::size_t Failed = 77;
	Require(EncodeStimulusReply(Reply, std::span{S->Wire}.first(Written - 1), Failed) != ERuntimeStatus::Ready && Failed == 77 && S->Wire == S->Before && Saved.Matches(Out), "reply capacity rollback preserves borrowed bytes");
	Reply.Disposition = static_cast<EStimulusDisposition>(255);
	Require(EncodeStimulusReply(Reply, S->Wire, Failed) != ERuntimeStatus::Ready && Failed == 77 && S->Wire == S->Before, "unknown stimulus reply disposition rollback");
	FStimulusCommandView Alias; Alias.Kind = EStimulusCommand::Emit; Alias.Event = Input(); Alias.Event.Payload = std::span{S->Input}.first(8192);
	P = 71; N = 72;
	Require(EncodeStimulusCommand(Alias, S->Wire, S->Wire, P, N) != ERuntimeStatus::Ready && P == 71 && N == 72 && S->Wire == S->Before, "overlapping command destinations reject without writes");
}

FStimulusFrameView StimulusFrame(FStorage& S)
{
	for (std::size_t Index = 0; Index < S.Input.size(); ++Index) { S.Input[Index] = static_cast<std::byte>(Index % 251); }
	for (std::size_t Index = 0; Index < S.Events.size(); ++Index)
	{
		S.Events[Index] = {S.Sources[Index % 4], Input(Index + 1), 100000};
		S.Events[Index].Input.Payload = std::span{S.Input}.subspan(Index * 128, 128);
	}
	for (std::size_t Index = 0; Index < S.Ambient.size(); ++Index) { S.Ambient[Index] = {S.Sources[Index % 4], Ambient(Index + 1), StimulusBus::EAmbientOperation::Start, 100000, Index + 1}; }
	return {7, 100000, {}, S.Sources, S.Events, S.Ambient};
}
void StimulusFrames()
{
	auto S = Storage(); auto Value = StimulusFrame(*S); std::size_t Written = 0, Measured = 0;
	Require(MeasureStimulusFrame(Value, Measured) == ERuntimeStatus::Ready && Measured <= StimulusMaxFrameBytes && EncodeStimulusFrame(Value, S->Wire, Written) == ERuntimeStatus::Ready && Written == Measured, "max default stimulus frame fits");
	FStimulusFrameView Out;
	Require(DecodeStimulusFrame(std::span{S->Wire}.first(Written), S->StimulusScratch(), Out) == ERuntimeStatus::Ready && Out.Events.size() == 256 && Out.Ambient.size() == 64 && Out.Events.back().Input.Payload.size() == 128 && Out.Sources.data() == S->Scratch.Sources.data(), "max frame decoded owned values");
	Require(std::ranges::equal(Out.Events.back().Input.Payload, S->Events.back().Input.Payload) && Out.Events.back().Input.Payload.data() != S->Events.back().Input.Payload.data(), "frame opaque payload borrows wire copy");
	const FSaved Saved(Out); S->SaveScratch();
	for (std::size_t Count = 0; Count < Written; ++Count) { Require(DecodeStimulusFrame(std::span{S->Wire}.first(Count), S->StimulusScratch(), Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "all stimulus frame prefixes rollback all storage"); }
	Require(DecodeStimulusFrame(std::span{S->Wire}.first(Written + 1), S->StimulusScratch(), Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "stimulus frame trailing byte");
	for (int Which = 0; Which < 3; ++Which)
	{
		auto Scratch = S->StimulusScratch();
		if (Which == 0) { Scratch.Sources = Scratch.Sources.first(3); }
		if (Which == 1) { Scratch.Events = Scratch.Events.first(255); }
		if (Which == 2) { Scratch.Ambient = Scratch.Ambient.first(63); }
		Require(DecodeStimulusFrame(std::span{S->Wire}.first(Written), Scratch, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "each stimulus scratch capacity rollback");
	}
	S->Events.back().Input.Kind = StimulusBus::EStimulusKind::Light;
	std::size_t TwinSize = 0;
	Require(EncodeStimulusFrame(Value, S->Twin, TwinSize) == ERuntimeStatus::Ready, "valid alternate last event kind");
	const auto Offset = SingleDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinSize));
	const auto Original = S->Wire[Offset]; S->Wire[Offset] = std::byte{255};
	Require(DecodeStimulusFrame(std::span{S->Wire}.first(Written), S->StimulusScratch(), Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "late event enum corruption rollback valid prefix");
	S->Wire[Offset] = Original;
	std::memcpy(S->Scratch.AliasSources.data(), S->Wire.data(), Written); S->SaveScratch();
	auto AliasScratch = S->StimulusScratch(); AliasScratch.Sources = S->Scratch.AliasSources;
	const auto AliasedBytes = std::as_bytes(std::span{S->Scratch.AliasSources}).first(Written);
	Require(DecodeStimulusFrame(AliasedBytes, AliasScratch, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "live primitive source-array input overlap rollback");
	S->Before = S->Wire; std::size_t Failed = 44;
	Require(EncodeStimulusFrame(Value, std::span{S->Wire}.first(Written - 1), Failed) != ERuntimeStatus::Ready && Failed == 44 && S->Before == S->Wire, "frame encode capacity preserves every byte");
	std::copy(S->Sources.begin(), S->Sources.end(), S->Scratch.AliasSources.begin()); S->SaveScratch();
	auto AliasValue = Value; AliasValue.Sources = std::span{S->Scratch.AliasSources}.first(4);
	Require(EncodeStimulusFrame(AliasValue, std::as_writable_bytes(std::span{S->Scratch.AliasSources}), Failed) != ERuntimeStatus::Ready && Failed == 44 && S->SameScratch(), "frame output overlapping live source objects preserves storage");
}

void HearingCommands()
{
	auto S = Storage();
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(EHearingCommand::ReadCounters); ++Kind)
	{
		FHearingCommandView Value;
		Value.Kind = static_cast<EHearingCommand>(Kind); Value.ListenerId = 3; Value.ListenerIncarnation = 4;
		Value.ResultOrdinal = 5; Value.InitialSampleRevision = 6; Value.Sound = {S->Sources[0], 1, 2, 3};
		Value.Sample.Tick = 7; Value.Sample.Revision = 8; Value.Sample.Position = {1, 2, 3};
		Value.Sample.Reception.SampleTimeUs = 100000; Value.Sample.Reception.EnvironmentDb = 12.5;
		std::size_t Written = 0;
		Require(EncodeHearingCommand(Value, S->Wire, Written) == ERuntimeStatus::Ready && Written == HearingCommandBytes, "hearing command encode");
		FHearingCommandView Out;
		Require(DecodeHearingCommand(std::span{S->Wire}.first(Written), Out) == ERuntimeStatus::Ready && Out.Kind == Value.Kind, "hearing command decode");
		const FSaved Saved(Out);
		for (std::size_t Count = 0; Count < Written; ++Count) { Require(DecodeHearingCommand(std::span{S->Wire}.first(Count), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "all hearing command prefixes"); }
		Require(DecodeHearingCommand(std::span{S->Wire}.first(Written + 1), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "hearing extra command byte");
		S->Before = S->Wire; std::size_t Failed = 93;
		Require(EncodeHearingCommand(Value, std::span{S->Wire}.first(Written - 1), Failed) != ERuntimeStatus::Ready && Failed == 93 && S->Before == S->Wire, "hearing command short output rollback");
	}
	FHearingCommandView Invalid; Invalid.Kind = static_cast<EHearingCommand>(255);
	S->Before = S->Wire; std::size_t Failed = 94;
	Require(EncodeHearingCommand(Invalid, S->Wire, Failed) != ERuntimeStatus::Ready && Failed == 94 && S->Before == S->Wire, "unknown hearing command rollback");
	Invalid.Kind = EHearingCommand::RegisterListener; Invalid.ListenerId = 1; Invalid.Sample.Revision = 1;
	Invalid.Sample.Position.X = std::numeric_limits<double>::quiet_NaN();
	Require(EncodeHearingCommand(Invalid, S->Wire, Failed) != ERuntimeStatus::Ready && Failed == 94 && S->Before == S->Wire, "NaN hearing sample rollback");
	FHearingCommandReply Value; Value.Kind = EHearingCommand::ReadResult; Value.Disposition = EHearingDisposition::Heard;
	Value.Tick = 100; Value.Listener = {S->Sources[0], 5, 1}; Value.Result = Reception(S->Sources[0], 0);
	std::size_t Written = 0;
	Require(EncodeHearingReply(Value, S->Wire, Written) == ERuntimeStatus::Ready && Written == HearingReplyBytes, "hearing reply encode");
	FHearingCommandReply Out;
	Require(DecodeHearingReply(std::span{S->Wire}.first(Written), Out) == ERuntimeStatus::Ready && Out.Result.Sound == Value.Result.Sound && Out.Result.Ordinal == 1, "hearing reply decode");
	const FSaved Saved(Out);
	for (std::size_t Count = 0; Count < Written; ++Count) { Require(DecodeHearingReply(std::span{S->Wire}.first(Count), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "all hearing reply prefixes"); }
	Require(DecodeHearingReply(std::span{S->Wire}.first(Written + 1), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "hearing reply extra byte");
	S->Before = S->Wire; Failed = 97;
	Require(EncodeHearingReply(Value, std::span{S->Wire}.first(Written - 1), Failed) != ERuntimeStatus::Ready && Failed == 97 && S->Wire == S->Before, "hearing reply capacity rollback");
	Value.Disposition = static_cast<EHearingDisposition>(255);
	Require(EncodeHearingReply(Value, S->Wire, Failed) != ERuntimeStatus::Ready && Failed == 97 && S->Wire == S->Before, "unknown hearing reply disposition rollback");
}

FHearingFrameView HearingFrame(FStorage& S)
{
	for (std::size_t Index = 0; Index < S.Groups.size(); ++Index) { S.Groups[Index] = {{S.Sources[0], 1, 2, Index / 4 + 1}, S.Sources[Index % 4], EHearingDisposition::Ready}; }
	for (std::size_t Index = 0; Index < S.Receptions.size(); ++Index)
	{
		S.Receptions[Index] = Reception(S.Sources[Index % 4], Index);
		S.Receptions[Index].Sound.Source = S.Sources[0];
	}
	return {100, {}, S.Sources, S.Groups, S.Receptions};
}
void HearingFrames()
{
	auto S = Storage();
	auto Value = HearingFrame(*S);
	std::size_t Written = 0, Measured = 0;
	std::array<FAgentSourceKey, 64> MaxSources{};
	for (std::size_t I = 0; I < MaxSources.size(); ++I)
	{
		MaxSources[I] = I < S->Sources.size() ? S->Sources[I] : FAgentSourceKey{11 + I * 10, 2, 3};
	}
	Value.Sources = MaxSources;
	Require(MeasureHearingFrame(Value, Measured) == ERuntimeStatus::Ready && Measured == 65248, "exact maximum hearing version2 frame");
	Require(MeasureHearingFrame(Value, Measured) == ERuntimeStatus::Ready && Measured <= 65536 &&
				EncodeHearingFrame(Value, S->Wire, Written) == ERuntimeStatus::Ready && Written == Measured,
			"max default hearing groups/results fit frame");
	FHearingFrameView Out;
	Require(DecodeHearingFrame(std::span{S->Wire}.first(Written), S->HearingScratch(), Out) == ERuntimeStatus::Ready &&
				Out.Groups.size() == 1024 && Out.Receptions.size() == 128 && Out.Receptions.back().Ordinal == 128 &&
				Out.Groups.data() == S->Scratch.Groups.data() && Out.Receptions.data() == S->Scratch.Receptions.data() &&
				Out.Receptions.data() != S->Receptions.data(),
			"max hearing frame decode");
	Require(Out.Receptions[0].AcousticCategory == 2 && Out.Receptions.back().AcousticCategory == 2 && Out.Receptions[0].ReceptionSampleUs == 101,
			"acoustic category retained through frame");
	const FSaved Saved(Out);
	S->SaveScratch();
	S->Wire[4] = std::byte{1};
	Require(DecodeHearingFrame(std::span{S->Wire}.first(Written), S->HearingScratch(), Out) != ERuntimeStatus::Ready &&
				Saved.Matches(Out) && S->SameScratch(),
			"version1 rejected without mutation");
	S->Wire[4] = std::byte{2};
	for (std::size_t Count = 0; Count < Written; ++Count)
	{
		Require(DecodeHearingFrame(std::span{S->Wire}.first(Count), S->HearingScratch(), Out) != ERuntimeStatus::Ready &&
					Saved.Matches(Out) && S->SameScratch(),
				"every hearing frame prefix rollback all scratch/output");
	}
	Require(DecodeHearingFrame(std::span{S->Wire}.first(Written + 1), S->HearingScratch(), Out) != ERuntimeStatus::Ready &&
				Saved.Matches(Out) && S->SameScratch(),
			"hearing frame extra byte rollback");
	for (int Which = 0; Which < 3; ++Which)
	{
		auto Scratch = S->HearingScratch();
		if (Which == 0)
		{
			Scratch.Sources = Scratch.Sources.first(3);
		}
		if (Which == 1)
		{
			Scratch.Groups = Scratch.Groups.first(1023);
		}
		if (Which == 2)
		{
			Scratch.Receptions = Scratch.Receptions.first(127);
		}
		Require(DecodeHearingFrame(std::span{S->Wire}.first(Written), Scratch, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) &&
					S->SameScratch(),
				"each hearing scratch capacity rollback");
	}
	S->Groups.back().Disposition = EHearingDisposition::Capacity;
	std::size_t TwinSize = 0;
	Require(EncodeHearingFrame(Value, S->Twin, TwinSize) == ERuntimeStatus::Ready, "alternate group disposition");
	const auto Offset = SingleDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinSize));
	const auto Original = S->Wire[Offset]; S->Wire[Offset] = std::byte{255};
	Require(DecodeHearingFrame(std::span{S->Wire}.first(Written), S->HearingScratch(), Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "late hearing group enum rollback");
	S->Wire[Offset] = Original;
	S->Groups.back().Disposition = EHearingDisposition::Ready;
	S->Receptions.back().Propagation.TerrainUse = Hearing::EHearingTerrainUse::Vertical;
	Require(EncodeHearingFrame(Value, S->Twin, TwinSize) == ERuntimeStatus::Ready, "alternate last reception terrain mode");
	const auto LateOffset = SingleDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinSize));
	const auto LateByte = S->Wire[LateOffset]; S->Wire[LateOffset] = std::byte{255};
	Require(DecodeHearingFrame(std::span{S->Wire}.first(Written), S->HearingScratch(), Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "last reception enum rollback after valid groups and receptions");
	S->Wire[LateOffset] = LateByte;
	std::memcpy(S->Scratch.AliasSources.data(), S->Wire.data(), Written); S->SaveScratch();
	auto Scratch = S->HearingScratch(); Scratch.Sources = S->Scratch.AliasSources;
	Require(DecodeHearingFrame(std::as_bytes(std::span{S->Scratch.AliasSources}).first(Written), Scratch, Out) != ERuntimeStatus::Ready && Saved.Matches(Out) && S->SameScratch(), "hearing live primitive-array alias rollback");
	S->Before = S->Wire; std::size_t Failed = 91;
	Require(EncodeHearingFrame(Value, std::span{S->Wire}.first(Written - 1), Failed) != ERuntimeStatus::Ready && Failed == 91 && S->Before == S->Wire, "hearing frame short output rollback");
	std::copy(S->Sources.begin(), S->Sources.end(), S->Scratch.AliasSources.begin()); S->SaveScratch();
	auto AliasValue = Value; AliasValue.Sources = std::span{S->Scratch.AliasSources}.first(4);
	Require(EncodeHearingFrame(AliasValue, std::as_writable_bytes(std::span{S->Scratch.AliasSources}), Failed) != ERuntimeStatus::Ready && Failed == 91 && S->SameScratch(), "hearing output overlap primitive source storage rollback");
}

void Acoustic()
{
	auto S = Storage();
	for (double Db : {0.0, std::numeric_limits<double>::denorm_min(), 83.25})
	{
		std::size_t Written = 0;
		Require(EncodeHearingAcousticPayload({9, Db}, S->Wire, Written) == ERuntimeStatus::Ready && Written == HearingAcousticPayloadBytes, "explicit acoustic payload encode");
		FHearingAcousticPayload Out;
		Require(DecodeHearingAcousticPayload(std::span{S->Wire}.first(Written), Out) == ERuntimeStatus::Ready && Out.Category == 9 && std::bit_cast<std::uint64_t>(Out.SourceDbAtReference) == std::bit_cast<std::uint64_t>(Db), "tiny dB bits preserved");
		const FSaved Saved(Out);
		for (std::size_t Count = 0; Count < Written; ++Count) { Require(DecodeHearingAcousticPayload(std::span{S->Wire}.first(Count), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "acoustic prefix rollback"); }
		Require(DecodeHearingAcousticPayload(std::span{S->Wire}.first(Written + 1), Out) != ERuntimeStatus::Ready && Saved.Matches(Out), "acoustic trailing byte");
	}
	S->Before = S->Wire; std::size_t Failed = 88;
	Require(EncodeHearingAcousticPayload({9, std::numeric_limits<double>::quiet_NaN()}, S->Wire, Failed) != ERuntimeStatus::Ready && Failed == 88 && S->Before == S->Wire, "acoustic NaN output rollback");
	std::size_t AcousticBytes = 0;
	Require(EncodeHearingAcousticPayload({9, 83.25}, S->Input, AcousticBytes) == ERuntimeStatus::Ready, "sound explicit dB payload");
	FStimulusCommandView Value; Value.Kind = EStimulusCommand::Emit; Value.Event = Input(); Value.Event.Strength = 0; Value.Event.Payload = std::span{S->Input}.first(AcousticBytes);
	std::size_t P = 0, N = 0;
	Require(EncodeStimulusCommand(Value, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready, "zero generic strength emit encode");
	FStimulusCommandView Out;
	FHearingAcousticPayload Db;
	Require(DecodeStimulusCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), {}, Out) == ERuntimeStatus::Ready && Out.Event.Strength == 0 && DecodeHearingAcousticPayload(Out.Event.Payload, Db) == ERuntimeStatus::Ready && Db.SourceDbAtReference == 83.25, "generic strength remains separate from explicit acoustic dB");
}

void Allocations()
{
	auto S = Storage(); auto Stimulus = StimulusFrame(*S); auto Hearing = HearingFrame(*S);
	Require(Probe::Calibrate(), "ordinary/aligned allocation probe calibration");
	std::size_t StimulusBytes = 0, HearingBytes = 0;
	FStimulusFrameView StimulusOut; FHearingFrameView HearingOut;
	Require(EncodeStimulusFrame(Stimulus, S->Wire, StimulusBytes) == ERuntimeStatus::Ready && EncodeHearingFrame(Hearing, S->Twin, HearingBytes) == ERuntimeStatus::Ready, "warm frame encoders");
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool bPassed = true;
	{
		RuntimeSupport::FAllocationFailureScope Fault(0);
		Probe::Begin();
		for (int Index = 0; Index < 8; ++Index)
		{
			std::size_t Count = 0;
			bPassed &= EncodeStimulusFrame(Stimulus, S->Wire, Count) == ERuntimeStatus::Ready;
			bPassed &= DecodeStimulusFrame(std::span{S->Wire}.first(StimulusBytes), S->StimulusScratch(), StimulusOut) == ERuntimeStatus::Ready;
			bPassed &= EncodeHearingFrame(Hearing, S->Twin, Count) == ERuntimeStatus::Ready;
			bPassed &= DecodeHearingFrame(std::span{S->Twin}.first(HearingBytes), S->HearingScratch(), HearingOut) == ERuntimeStatus::Ready;
			FHearingAcousticPayload Decoded; std::size_t Written = 0;
			bPassed &= EncodeHearingAcousticPayload({1, 0.0}, S->Snapshot, Written) == ERuntimeStatus::Ready;
			bPassed &= DecodeHearingAcousticPayload(std::span{S->Snapshot}.first(Written), Decoded) == ERuntimeStatus::Ready;
		}
		const auto Allocated = Probe::End();
		bPassed &= Allocated == 0;
	}
	Require(bPassed && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "warmed public codecs zero ordinary/aligned/fallible allocations");
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	if (Case == "stimulus_commands") { StimulusCommands(); }
	else if (Case == "stimulus_frames") { StimulusFrames(); }
	else if (Case == "hearing_commands") { HearingCommands(); }
	else if (Case == "hearing_frames") { HearingFrames(); }
	else if (Case == "acoustic") { Acoustic(); }
	else if (Case == "allocations") { Allocations(); }
	else { return 2; }
	return 0;
}
