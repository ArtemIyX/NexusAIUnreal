#include "AIRuntime/RuntimePlanningProtocol.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <type_traits>

using namespace Nexus::AIRuntime;
namespace
{
void Require(bool Value, const char* Message)
{
	if (!Value)
	{
		std::fprintf(stderr, "Planning codec: %s\n", Message);
		std::exit(1);
	}
}
template <typename T> auto Snapshot(const T& Value)
{
	std::array<std::byte, sizeof(T)> Result;
	std::memcpy(Result.data(), &Value, sizeof(T));
	return Result;
}
template <typename T> bool Preserved(const T& Value, const std::array<std::byte, sizeof(T)>& Before)
{
	return std::memcmp(&Value, Before.data(), sizeof(T)) == 0;
}
std::size_t Difference(std::span<const std::byte> First, std::span<const std::byte> Second)
{
	Require(First.size() == Second.size(), "valid twin length");
	for (std::size_t Index = 0; Index < First.size(); ++Index)
	{
		if (First[Index] != Second[Index])
		{
			return Index;
		}
	}
	Require(false, "valid twins differ");
	return 0;
}
FRuntimePlanningPlanValue Plan()
{
	FRuntimePlanningPlanValue Value;
	Value.Key = {{{{17, 3, 5}, 11, 13}, 7, 19}, 23};
	Value.Program = {29, 31};
	Value.Kind = EPlanningProgramKind::Htn;
	Value.Disposition = EPlanningDisposition::Found;
	Value.Facts.TrueBits = std::uint64_t{1} << 63;
	Value.Facts.ValidBits = UINT64_MAX;
	Value.Facts.BindingMask = 7;
	Value.Facts.CaptureTick = 37;
	Value.Facts.Epoch = 41;
	Value.Facts.BoardCount = 1;
	Value.Facts.Boards[0].Key = {Value.Key.Goal.Subject, 43, 47};
	Value.Facts.Boards[0].Revision = {41, 37, 53, {59, 61}};
	Value.StepCount = 2;
	Value.Steps[0] = {67, 71, 73};
	Value.Steps[1] = {79, 83, 89};
	Value.TotalCost = 97;
	Value.CompletedTick = 101;
	return Value;
}
void Commands()
{
	FRuntimePlanningCommand Value;
	Value.Kind = ERuntimePlanningCommand::Plan;
	Value.Subject = {{17, 3, 5}, 11, 13};
	Value.Goal = {Value.Subject, 7, 19};
	Value.Plan = {Value.Goal, 23};
	Value.Program = {29, 31};
	Value.HtnRoot = {Nexus::HTN::EHtnTaskKind::Compound, 7};
	Value.TrueBits = std::uint64_t{1} << 63;
	Value.ValidBits = UINT64_MAX;
	std::array<std::byte, PlanningCommandBytes> Bytes, TwinBytes;
	std::size_t Written = 999;
	Require(EncodePlanningCommand(Value, Bytes, Written) == ERuntimeStatus::Ready && Written == Bytes.size(), "full command");
	FRuntimePlanningCommand Decoded;
	Require(DecodePlanningCommand(Bytes, Decoded) == ERuntimeStatus::Ready && Decoded.TrueBits == Value.TrueBits &&
		Decoded.ValidBits == Value.ValidBits && Decoded.Goal == Value.Goal && Decoded.HtnRoot.Kind == Value.HtnRoot.Kind, "command values");
	Require(EncodePlanningCommand(Decoded, TwinBytes, Written) == ERuntimeStatus::Ready && Bytes == TwinBytes, "command canonical parity");
	const auto Before = Snapshot(Decoded);
	const auto SavedBytes = Bytes;
	Written = 777;
	Require(EncodePlanningCommand(Value, std::span{Bytes}.first(Bytes.size() - 1), Written) == ERuntimeStatus::CapacityExceeded &&
		Bytes == SavedBytes && Written == 777, "short encoder buffer preserves all bytes and count");
	Require(DecodePlanningCommand(std::span{Bytes}.first(Bytes.size() - 1), Decoded) != ERuntimeStatus::Ready &&
		Preserved(Decoded, Before), "truncated command preserves output");
	Bytes.back() = std::byte{1};
	Require(DecodePlanningCommand(Bytes, Decoded) != ERuntimeStatus::Ready && Preserved(Decoded, Before), "reserved command byte rejected");
}
void Replies()
{
	FRuntimePlanningReply Value;
	Value.Value = Plan();
	Value.Value.StepCount = PlanningMaxSteps;
	Value.Tick = 103;
	std::array<std::byte, PlanningReplyBytes> Bytes, TwinBytes;
	std::size_t Written = 0;
	Require(EncodePlanningReply(Value, Bytes, Written) == ERuntimeStatus::Ready && Written == Bytes.size(), "maximum step reply fits fixed packet");
	FRuntimePlanningReply Decoded;
	Require(DecodePlanningReply(Bytes, Decoded) == ERuntimeStatus::Ready && Decoded.Value == Value.Value, "owned reply roundtrip");
	Require(EncodePlanningReply(Decoded, TwinBytes, Written) == ERuntimeStatus::Ready && Bytes == TwinBytes, "reply canonical parity");
	auto Twin = Value;
	Twin.Value.Invalidation = EPlanningInvalidation::Shutdown;
	Require(EncodePlanningReply(Twin, TwinBytes, Written) == ERuntimeStatus::Ready, "valid enum twin");
	Bytes[Difference(Bytes, TwinBytes)] = std::byte{0xff};
	const auto Before = Snapshot(Decoded);
	Require(DecodePlanningReply(Bytes, Decoded) != ERuntimeStatus::Ready && Preserved(Decoded, Before), "late invalid enum preserves entire reply");
	Value.Value.StepCount = PlanningMaxSteps + 1;
	Bytes.fill(std::byte{0xcc});
	const auto InvalidCountBytes = Bytes;
	Written = 777;
	Require(EncodePlanningReply(Value, Bytes, Written) == ERuntimeStatus::InvalidConfiguration &&
		Bytes == InvalidCountBytes && Written == 777, "step count overflow preserves encoder outputs");
	Value.Value.StepCount = 1;
	Value.Value.Steps[1] = {};
	Value.Value.Steps[2].Primitive = 0;
	Bytes.fill(std::byte{0xcc});
	const auto SavedBytes = Bytes;
	Written = 777;
	Require(EncodePlanningReply(Value, Bytes, Written) == ERuntimeStatus::InvalidConfiguration &&
		Bytes == SavedBytes && Written == 777, "noncanonical unused step rejected transactionally");
	Value.Value.Steps[2] = {};
	Value.Value.Facts.Boards[1].Revision.Bundle.Id = 1;
	Require(EncodePlanningReply(Value, Bytes, Written) == ERuntimeStatus::InvalidConfiguration &&
		Bytes == SavedBytes && Written == 777, "absent board payload rejected");
	// Keep a nonzero present payload while changing only its presence count.
	Value.Value.Facts.BoardCount = 2;
	Require(EncodePlanningReply(Value, Bytes, Written) == ERuntimeStatus::Ready, "present board control");
	Twin = Value;
	Twin.Value.Facts.BoardCount = 1;
	Twin.Value.Facts.Boards[1] = {};
	Require(EncodePlanningReply(Twin, TwinBytes, Written) == ERuntimeStatus::Ready, "absent board control");
	Bytes[Difference(Bytes, TwinBytes)] = TwinBytes[Difference(Bytes, TwinBytes)];
	Require(DecodePlanningReply(Bytes, Decoded) != ERuntimeStatus::Ready && Preserved(Decoded, Before), "decoder rejects hidden absent board payload");
}
void Frames()
{
	std::array<FRuntimePlanningPlanValue, 32> Plans;
	for (auto& Value : Plans)
	{
		Value = Plan();
		Value.StepCount = PlanningMaxSteps;
	}
	FRuntimePlanningFrame Frame{107, {}, Plans};
	std::size_t Measured = 0;
	Require(MeasurePlanningFrame(Frame, Measured) == ERuntimeStatus::Ready && Measured == 35796, "default maximum publication envelope");
	Nexus::RuntimeSupport::FBuffer<std::byte> Bytes, Reencoded;
	Require(Bytes.TryResize(Measured + 1) && Reencoded.TryResize(Measured), "cold test storage");
	std::size_t Written = 0;
	Require(EncodePlanningFrame(Frame, Bytes, Written) == ERuntimeStatus::Ready && Written == Measured, "full maximum publication");
	std::array<FRuntimePlanningPlanValue, 33> Scratch;
	Scratch.back().CompletedTick = 0xabcdef;
	FRuntimePlanningFrame Decoded;
	Require(DecodePlanningFrame(std::span{Bytes}.first(Written), Scratch, Decoded) == ERuntimeStatus::Ready &&
		Decoded.Plans.size() == Plans.size() && Decoded.Plans[0] == Plans[0] && Scratch.back().CompletedTick == 0xabcdef, "frame decode leaves unused scratch intact");
	std::size_t Rewritten = 0;
	Require(EncodePlanningFrame(Decoded, Reencoded, Rewritten) == ERuntimeStatus::Ready &&
		std::ranges::equal(std::span{Bytes}.first(Written), Reencoded), "frame canonical parity");
	const auto OutputBefore = Snapshot(Decoded);
	const auto ScratchBefore = Snapshot(Scratch);
	Require(DecodePlanningFrame(std::span{Bytes}.first(Written - 1), Scratch, Decoded) != ERuntimeStatus::Ready &&
		Preserved(Decoded, OutputBefore) && Preserved(Scratch, ScratchBefore), "late truncation preserves all scratch and output");
	Bytes[Written] = std::byte{0};
	Require(DecodePlanningFrame(Bytes, Scratch, Decoded) != ERuntimeStatus::Ready &&
		Preserved(Decoded, OutputBefore) && Preserved(Scratch, ScratchBefore), "trailing frame byte rejected");
	Require(DecodePlanningFrame(std::span{Bytes}.first(Written), std::span{Scratch}.first(31), Decoded) != ERuntimeStatus::Ready &&
		Preserved(Decoded, OutputBefore) && Preserved(Scratch, ScratchBefore), "short scratch preserves all bytes");
}
void Aliases()
{
	struct FReplyStorage
	{
		FRuntimePlanningReply Value;
		std::array<std::byte, PlanningReplyBytes> Tail{};
	} Storage;
	Storage.Value.Value = Plan();
	auto AliasBytes = std::as_writable_bytes(std::span{&Storage, 1});
	Nexus::RuntimeSupport::FBuffer<std::byte> Disjoint;
	Require(Disjoint.TryResize(AliasBytes.size()), "cold alias control storage");
	std::size_t Written = 0;
	Require(EncodePlanningReply(Storage.Value, Disjoint, Written) == ERuntimeStatus::Ready, "same-capacity disjoint reply control");
	const auto Before = Snapshot(Storage);
	Written = 999;
	Require(EncodePlanningReply(Storage.Value, AliasBytes, Written) == ERuntimeStatus::InvalidConfiguration &&
		Preserved(Storage, Before) && Written == 999, "typed encoder overlap preserves entire input and count");
	std::array<FRuntimePlanningPlanValue, 1> Plans{Plan()}, Scratch;
	FRuntimePlanningFrame Frame{113, {}, Plans}, Decoded;
	std::array<std::byte, 4096> Bytes;
	Require(EncodePlanningFrame(Frame, Bytes, Written) == ERuntimeStatus::Ready, "frame disjoint control");
	Require(DecodePlanningFrame(std::span{Bytes}.first(Written), Scratch, Decoded) == ERuntimeStatus::Ready, "decoder disjoint control");
	const auto SavedScratch = Snapshot(Scratch);
	const auto OutputBefore = Snapshot(Decoded);
	const auto Encoded = std::span{Bytes}.first(Written);
	Require(Encoded.size() <= sizeof(Scratch), "legal typed scratch byte capacity");
	std::memcpy(Scratch.data(), Encoded.data(), Encoded.size());
	const auto AliasSnapshot = Snapshot(Scratch);
	Require(DecodePlanningFrame(std::as_bytes(std::span{Scratch}).first(Written), Scratch, Decoded) == ERuntimeStatus::InvalidConfiguration &&
		Preserved(Scratch, AliasSnapshot) && Preserved(Decoded, OutputBefore), "typed scratch/input overlap rejected without mutation");
	std::memcpy(Scratch.data(), SavedScratch.data(), SavedScratch.size());
	auto MeasureAlias = [&]<typename T>(T& Count)
	{
		if constexpr (std::is_same_v<T, std::size_t>)
		{
			std::size_t ControlCount = 0;
			Require(MeasurePlanningFrame(Frame, ControlCount) == ERuntimeStatus::Ready, "disjoint measurement control");
			const auto SavedPlans = Snapshot(Plans);
			Require(MeasurePlanningFrame(Frame, Count) == ERuntimeStatus::InvalidConfiguration && Preserved(Plans, SavedPlans),
				"measurement count may not overwrite an input row");
		}
	};
	MeasureAlias(Plans[0].CompletedTick);
	struct FOutputStorage
	{
		std::array<std::byte, PlanningReplyBytes> Payload{};
		std::size_t Count = 999;
	} Output;
	const auto OutputSnapshot = Snapshot(Output);
	auto OutputBytes = std::as_writable_bytes(std::span{&Output, 1});
	Require(EncodePlanningReply(Storage.Value, Disjoint, Written) == ERuntimeStatus::Ready &&
		Disjoint.size() >= OutputBytes.size(), "sufficient disjoint control storage");
	Require(EncodePlanningReply(Storage.Value, std::span{Disjoint}.first(OutputBytes.size()), Written) == ERuntimeStatus::Ready,
		"same-capacity output/count disjoint control");
	Require(EncodePlanningReply(Storage.Value, OutputBytes, Output.Count) == ERuntimeStatus::InvalidConfiguration &&
		Preserved(Output, OutputSnapshot), "both encoder outputs overlap transactionally");
}
}
int main(int ArgumentCount, char** Arguments)
{
	if (ArgumentCount != 2)
	{
		return 2;
	}
	const std::string_view Case = Arguments[1];
	if (Case == "commands") { Commands(); }
	else if (Case == "replies") { Replies(); }
	else if (Case == "frames") { Frames(); }
	else if (Case == "aliases") { Aliases(); }
	else { return 2; }
	return 0;
}
