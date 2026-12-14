#include "AIRuntime/RuntimeVisionProtocol.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>

namespace
{
using namespace Nexus;
using namespace Nexus::AIRuntime;
namespace Probe = AITransport::Tests::AllocationProbe;
void Require(bool Passed, const char* Message)
{
	if (!Passed)
	{
		std::fprintf(stderr, "Vision codec: %s\n", Message);
		std::exit(1);
	}
}
template <typename T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value) { std::memcpy(Bytes.data(), &Value, sizeof(T)); }
	bool Matches(const T& Value) const { return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0; }
};
struct FScratch
{
	std::array<Vision::FVisionObserver, 9> Observers{};
	std::array<Vision::FVisionTarget, 33> Targets{};
	std::array<Vision::FVisionCandidateRef, 257> Discoveries{};
	std::array<Vision::FVisionObservation, 65> Observations{};
	std::array<Vision::FVisionTransition, 641> Transitions{};
	std::array<Vision::FVisionRayRequest, 129> SolidRequests{};
	std::array<Foliage::FTransmittanceQuery, 129> MediaRequests{};
	std::array<Vision::FVisionRayResult, 129> SolidResults{};
	std::array<Foliage::FTransmittanceResult, 129> MediaResults{};
};
struct FStorage
{
	std::array<std::byte, 65537> Wire{}, Twin{}, Snapshot{}, Other{};
	FScratch Input, Scratch;
	std::array<std::byte, 65> Context{};
	FVisionFrameScratch FrameScratch() { return {Scratch.Observers, Scratch.Targets, Scratch.Discoveries}; }
	FVisionOutputScratch OutputScratch() { return {Scratch.Observations, Scratch.Transitions}; }
	FVisionProviderScratch ProviderScratch() { return {Scratch.SolidRequests, Scratch.MediaRequests, Scratch.SolidResults, Scratch.MediaResults}; }
};
auto Storage()
{
	auto Result = RuntimeSupport::TryMakeUnique<FStorage>();
	Require(static_cast<bool>(Result), "cold test storage");
	return Result;
}
void Initialize(FStorage& S)
{
	for (std::size_t Index = 0; Index < S.Input.Targets.size(); ++Index)
	{
		auto& Target = S.Input.Targets[Index];
		Target.Entity = {100 + Index, 1};
		for (auto& Point : Target.Points) { Point = {20, 1, 2}; }
	}
	for (std::size_t Index = 0; Index < S.Input.Discoveries.size(); ++Index)
	{
		S.Input.Discoveries[Index] = {S.Input.Targets[Index % 32].Entity, Index % 32, Vision::EVisionPrefilter::Unknown};
	}
	for (std::size_t Index = 0; Index < S.Input.Observers.size(); ++Index)
	{
		auto& Observer = S.Input.Observers[Index];
		Observer.Entity = {1 + Index, 1}; Observer.Audience = 1 + Index;
		Observer.Nearby = std::span{S.Input.Discoveries}.subspan(Index * 32, Index < 8 ? 32 : 1);
	}
	for (std::size_t Index = 0; Index < S.Input.Observations.size(); ++Index)
	{
		auto& Observation = S.Input.Observations[Index];
		Observation.Id = Index + 1; Observation.Audience = 1;
		Observation.Stage = Vision::EVisionStage::Noticed; Observation.LastVisibleUs = 10;
		Observation.bHasFreshVisibility = true;
		Observation.PositionEstimate = Vision::FVisionPositionEstimate{{1, 2, 3}, Index + 1, 10, 20};
	}
	for (std::size_t Index = 0; Index < S.Input.Transitions.size(); ++Index)
	{
		S.Input.Transitions[Index] = {S.Input.Observations[Index % 64], Vision::EVisionStage::Glimpse, 10};
	}
	for (std::size_t Index = 0; Index < S.Input.SolidRequests.size(); ++Index)
	{
		auto& Ray = S.Input.SolidRequests[Index];
		Ray.Observer = {1, 1}; Ray.Target = {100, 1}; Ray.To = {20, 1, 2};
		Ray.SampleUs = 10; Ray.SubmitFrame = 1; Ray.Sequence = Index + 1; Ray.PairGeneration = 1; Ray.PairSlot = Index % 64;
		S.Input.SolidResults[Index] = {Index + 1, Vision::EVisionRayOutcome::Clear, 1};
		S.Input.MediaRequests[Index] = {Index + 1, 3, 10, {0, 0, 0}, {20, 1, 2}};
		auto& Media = S.Input.MediaResults[Index];
		Media.Sequence = Index + 1; Media.Revision = 3; Media.Status = Foliage::ETransmittanceStatus::Exact; Media.Transmittance = 1;
	}
	S.Context.fill(std::byte{0x41});
}
FVisionCommandView Command(FStorage& S, bool Maximum = false)
{
	FVisionCommandView Value;
	Value.Kind = EVisionCommand::SubmitFrame;
	Value.Frame.Sequence = 1; Value.Frame.SampleTick = 7; Value.Frame.SolidProvider = 11;
	Value.Frame.Observers = std::span{S.Input.Observers}.first(Maximum ? 8 : 1);
	Value.Frame.Targets = std::span{S.Input.Targets}.first(32);
	return Value;
}
FRuntimeVisionOutputView Output(FStorage& S, bool Maximum = false)
{
	FRuntimeVisionOutputView Value;
	Value.Owner = {1, 2, 3}; Value.DomainIncarnation = 1; Value.FrameSequence = 1; Value.Tick = 7; Value.SampleTick = 7;
	Value.DomainStatus = Vision::EVisionStatus::Ok;
	Value.SolidContextRevision = std::span{S.Context}.first(64);
	if (Maximum)
	{
		Value.Mode = EVisionBackendMode::SolidAndMedia; Value.SceneRevision = 3;
		Value.MediaContextRevision = std::span{S.Context}.first(64);
	}
	Value.Observations = std::span{S.Input.Observations}.first(Maximum ? 64 : 1);
	Value.Transitions = std::span{S.Input.Transitions}.first(Maximum ? 640 : 1);
	return Value;
}
FVisionProviderRequestView Request(FStorage& S, bool Media, bool Maximum = false)
{
	FVisionProviderRequestView Value;
	Value.Record.Tick = 7; Value.Record.Key = {11, 1, 1}; Value.Record.ExpiryTick = 77;
	Value.Record.Capability = Media ? 2 : 1; Value.Record.Schema = Media ? VisionMediaRequestSchema : VisionSolidRequestSchema;
	Value.Record.Elements = Maximum ? 128 : 1;
	Value.Owner = {1, 2, 3}; Value.DomainIncarnation = 1; Value.SceneRevision = 3;
	Value.ContextRevision = std::span{S.Context}.first(64);
	if (Media) { Value.Media = std::span{S.Input.MediaRequests}.first(Value.Record.Elements); }
	else { Value.Solid = std::span{S.Input.SolidRequests}.first(Value.Record.Elements); }
	return Value;
}
FVisionProviderResultView Result(FStorage& S, bool Media, bool Maximum = false)
{
	FVisionProviderResultView Value;
	Value.Key = {11, 1, 1}; Value.Capability = Media ? 2 : 1;
	Value.Schema = Media ? VisionMediaResultSchema : VisionSolidResultSchema;
	Value.Outcome = EProviderStatus::Ready; Value.ContextRevision = std::span{S.Context}.first(64);
	if (Media) { Value.Media = std::span{S.Input.MediaResults}.first(Maximum ? 128 : 1); }
	else { Value.Solid = std::span{S.Input.SolidResults}.first(Maximum ? 128 : 1); }
	return Value;
}
// Byte snapshots include padding, unused tail elements, and span metadata.
template <typename T, typename F> void RejectedDecode(FStorage& S, T& Out, F&& Decode)
{
	const FSaved Saved(Out); const FSaved Scratch(S.Scratch);
	Require(Decode() != ERuntimeStatus::Ready, "malformed decode rejected");
	Require(Saved.Matches(Out) && Scratch.Matches(S.Scratch), "failed decode preserves entire output and scratch");
}
template <typename T, typename F> void Prefixes(FStorage& S, std::size_t Count, T& Out, F&& Decode)
{
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		RejectedDecode(S, Out, [&] { return Decode(std::span{S.Wire}.first(Index)); });
	}
	RejectedDecode(S, Out, [&] { return Decode(std::span{S.Wire}.first(Count + 1)); });
}
template <typename F> void RejectedEncode(FStorage& S, F&& Encode)
{
	S.Wire.fill(std::byte{0xa5}); S.Snapshot.fill(std::byte{0x5a});
	const FSaved Wire(S.Wire); const FSaved Snapshot(S.Snapshot);
	std::size_t Count = 1234567, OtherCount = 7654321;
	Require(Encode(Count, OtherCount) != ERuntimeStatus::Ready, "invalid encode rejected");
	Require(Count == 1234567 && OtherCount == 7654321 && Wire.Matches(S.Wire) && Snapshot.Matches(S.Snapshot), "failed encode preserves both complete buffers and count sentinels");
}
std::size_t Difference(std::span<const std::byte> A, std::span<const std::byte> B)
{
	Require(A.size() == B.size(), "valid twins same size");
	std::size_t Last = A.size();
	for (std::size_t Index = 0; Index < A.size(); ++Index)
	{
		if (A[Index] != B[Index]) { Last = Index; }
	}
	Require(Last != A.size(), "valid twin exposes changed field");
	return Last;
}
std::size_t FirstDifference(std::span<const std::byte> A, std::span<const std::byte> B)
{
	const auto Common = std::min(A.size(), B.size());
	for (std::size_t Index = 0; Index < Common; ++Index)
	{
		if (A[Index] != B[Index]) { return Index; }
	}
	Require(false, "count twin exposes header field");
	return 0;
}
void Commands()
{
	auto S = Storage(); Initialize(*S);
	for (unsigned Kind = 0; Kind <= static_cast<unsigned>(EVisionCommand::ReadCounters); ++Kind)
	{
		auto Value = Command(*S); Value.Kind = static_cast<EVisionCommand>(Kind); Value.Provider = 11; Value.ExpectedSequence = 1;
		std::size_t P = 0, N = 0;
		Require(EncodeVisionCommand(Value, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready, "command encode");
		FVisionCommandView Out;
		Require(DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), S->FrameScratch(), Out) == ERuntimeStatus::Ready, "command decode");
		Require(Out.Kind == Value.Kind, "command roundtrip kind");
		Prefixes(*S, P, Out, [&](auto Bytes) { return DecodeVisionCommand(Bytes, std::span{S->Snapshot}.first(N), S->FrameScratch(), Out); });
		for (std::size_t Index = 0; Index < N; ++Index)
		{
			RejectedDecode(*S, Out, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(Index), S->FrameScratch(), Out); });
		}
		RejectedDecode(*S, Out, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N + 1), S->FrameScratch(), Out); });
		if (Kind == 0)
		{
			Require(Out.Frame.Observers.size() == 1 && Out.Frame.Targets.size() == 32 && Out.Frame.Observers[0].Nearby.size() == 32, "nested discoveries roundtrip");
			RejectedDecode(*S, Out, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), {}, Out); });
			auto Short = S->FrameScratch(); Short.Targets = Short.Targets.first(31);
			RejectedDecode(*S, Out, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), Short, Out); });
			Short = S->FrameScratch(); Short.Discoveries = Short.Discoveries.first(31);
			RejectedDecode(*S, Out, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), Short, Out); });
		}
	}
	// Change the last target's contrast through the public encoder, then replace that finite field with infinity.
	auto Value = Command(*S); std::size_t P = 0, N = 0, P2 = 0, N2 = 0;
	Require(EncodeVisionCommand(Value, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready, "command valid twin base");
	S->Input.Targets[31].Contrast = 2;
	Require(EncodeVisionCommand(Value, S->Twin, S->Other, P2, N2) == ERuntimeStatus::Ready, "command finite twin");
	const auto Changed = Difference(std::span{S->Snapshot}.first(N), std::span{S->Other}.first(N2));
	Require(Changed > 0, "finite double twin field offset");
	S->Snapshot[Changed - 1] = std::byte{0xf0}; S->Snapshot[Changed] = std::byte{0x7f};
	FVisionCommandView Out;
	RejectedDecode(*S, Out, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), S->FrameScratch(), Out); });
}
void Replies()
{
	auto S = Storage(); FVisionCommandReply Value; Value.Disposition = EVisionDisposition::Ready;
	std::size_t N = 0;
	Require(EncodeVisionReply(Value, S->Wire, N) == ERuntimeStatus::Ready && N == VisionReplyBytes, "reply fixed bytes");
	FVisionCommandReply Out;
	Require(DecodeVisionReply(std::span{S->Wire}.first(N), Out) == ERuntimeStatus::Ready, "reply roundtrip");
	Prefixes(*S, N, Out, [&](auto Bytes) { return DecodeVisionReply(Bytes, Out); });
	Value.Disposition = EVisionDisposition::Pending; std::size_t TwinCount = 0;
	Require(EncodeVisionReply(Value, S->Twin, TwinCount) == ERuntimeStatus::Ready, "reply enum valid twin");
	S->Wire[Difference(std::span{S->Wire}.first(N), std::span{S->Twin}.first(TwinCount))] = std::byte{255};
	RejectedDecode(*S, Out, [&] { return DecodeVisionReply(std::span{S->Wire}.first(N), Out); });
	RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionReply(Value, std::span{S->Wire}.first(N - 1), Count); });
	Value.DomainStatus = static_cast<Vision::EVisionStatus>(255);
	RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionReply(Value, S->Wire, Count); });
}
void Outputs()
{
	auto S = Storage(); Initialize(*S); auto Value = Output(*S); std::size_t N = 0;
	Require(EncodeVisionOutput(Value, S->Wire, N) == ERuntimeStatus::Ready, "output encode");
	FRuntimeVisionOutputView Out;
	Require(DecodeVisionOutput(std::span{S->Wire}.first(N), S->OutputScratch(), Out) == ERuntimeStatus::Ready, "output decode");
	Require(Out.Observations[0].PositionEstimate->PositionM.Z == 3 && Out.Transitions.size() == 1, "output nested roundtrip");
	Prefixes(*S, N, Out, [&](auto Bytes) { return DecodeVisionOutput(Bytes, S->OutputScratch(), Out); });
	RejectedDecode(*S, Out, [&] { return DecodeVisionOutput(std::span{S->Wire}.first(N), {}, Out); });
	Value.MediaAccuracy = EVisionMediaAccuracyPolicy::AllowRegionalFallback; std::size_t TwinCount = 0;
	Require(EncodeVisionOutput(Value, S->Twin, TwinCount) == ERuntimeStatus::Ready, "accuracy valid twin");
	S->Wire[Difference(std::span{S->Wire}.first(N), std::span{S->Twin}.first(TwinCount))] = std::byte{255};
	RejectedDecode(*S, Out, [&] { return DecodeVisionOutput(std::span{S->Wire}.first(N), S->OutputScratch(), Out); });
	Value.MediaAccuracy = EVisionMediaAccuracyPolicy::ExactOnly;
	std::size_t BaseCount = 0;
	Require(EncodeVisionOutput(Value, S->Wire, BaseCount) == ERuntimeStatus::Ready, "late transition valid base");
	S->Input.Transitions[0].Previous = Vision::EVisionStage::None;
	Require(EncodeVisionOutput(Value, S->Twin, TwinCount) == ERuntimeStatus::Ready, "late transition valid twin");
	S->Wire[Difference(std::span{S->Wire}.first(BaseCount), std::span{S->Twin}.first(TwinCount))] = std::byte{255};
	RejectedDecode(*S, Out, [&] { return DecodeVisionOutput(std::span{S->Wire}.first(BaseCount), S->OutputScratch(), Out); });
	S->Input.Transitions[0].Previous = static_cast<Vision::EVisionStage>(255);
	RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionOutput(Value, S->Wire, Count); });
	std::size_t Count = 1234567;
	Require(MeasureVisionOutput(Value, Count) != ERuntimeStatus::Ready && Count == 1234567, "failed measure preserves count");
	S->Input.Transitions[0].Previous = Vision::EVisionStage::Glimpse;
	S->Input.Observations[0].PositionEstimate->PositionM.Z = std::numeric_limits<double>::quiet_NaN();
	RejectedEncode(*S, [&](auto& Bytes, auto&) { return EncodeVisionOutput(Value, S->Wire, Bytes); });
}
void Providers()
{
	auto S = Storage(); Initialize(*S);
	for (bool Media : {false, true})
	{
		auto Value = Request(*S, Media); std::size_t N = 0;
		Require(EncodeVisionProviderRequest(Value, S->Wire, N) == ERuntimeStatus::Ready, "independent provider request encode");
		FVisionProviderRequestView Out;
		Require(DecodeVisionProviderRequest(std::span{S->Wire}.first(N), S->ProviderScratch(), Out) == ERuntimeStatus::Ready, "provider request decode");
		Require(Out.Solid.size() == (Media ? 0 : 1) && Out.Media.size() == (Media ? 1 : 0), "provider independence");
		Prefixes(*S, N, Out, [&](auto Bytes) { return DecodeVisionProviderRequest(Bytes, S->ProviderScratch(), Out); });
		RejectedDecode(*S, Out, [&] { return DecodeVisionProviderRequest(std::span{S->Wire}.first(N), {}, Out); });
		Value.MediaAccuracy = EVisionMediaAccuracyPolicy::AllowRegionalFallback; std::size_t M = 0;
		Require(EncodeVisionProviderRequest(Value, S->Twin, M) == ERuntimeStatus::Ready, "request accuracy twin");
		S->Wire[Difference(std::span{S->Wire}.first(N), std::span{S->Twin}.first(M))] = std::byte{255};
		RejectedDecode(*S, Out, [&] { return DecodeVisionProviderRequest(std::span{S->Wire}.first(N), S->ProviderScratch(), Out); });
		Value.MediaAccuracy = EVisionMediaAccuracyPolicy::ExactOnly;
		Require(EncodeVisionProviderRequest(Value, S->Wire, N) == ERuntimeStatus::Ready, "late request valid base");
		if (Media) { S->Input.MediaRequests[0].Tier = Foliage::ETransmittanceTier::Far; }
		else { S->Input.SolidRequests[0].Tier = Vision::EVisionTier::Far; }
		Require(EncodeVisionProviderRequest(Value, S->Twin, M) == ERuntimeStatus::Ready, "late request valid twin");
		S->Wire[Difference(std::span{S->Wire}.first(N), std::span{S->Twin}.first(M))] = std::byte{255};
		RejectedDecode(*S, Out, [&] { return DecodeVisionProviderRequest(std::span{S->Wire}.first(N), S->ProviderScratch(), Out); });
		if (Media) { S->Input.MediaRequests[0].Tier = Foliage::ETransmittanceTier::Near; }
		else { S->Input.SolidRequests[0].Tier = Vision::EVisionTier::Near; }
		Value.ContextRevision = S->Context;
		RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionProviderRequest(Value, S->Wire, Count); });
		auto Reply = Result(*S, Media);
		Require(EncodeVisionProviderResult(Reply, S->Wire, N) == ERuntimeStatus::Ready, "independent provider result encode");
		FVisionProviderResultView ResultOut;
		Require(DecodeVisionProviderResult(std::span{S->Wire}.first(N), S->ProviderScratch(), ResultOut) == ERuntimeStatus::Ready, "provider result decode");
		Prefixes(*S, N, ResultOut, [&](auto Bytes) { return DecodeVisionProviderResult(Bytes, S->ProviderScratch(), ResultOut); });
		RejectedDecode(*S, ResultOut, [&] { return DecodeVisionProviderResult(std::span{S->Wire}.first(N), {}, ResultOut); });
		if (Media) { S->Input.MediaResults[0].Status = Foliage::ETransmittanceStatus::RegionalFallback; }
		else { S->Input.SolidResults[0].Outcome = Vision::EVisionRayOutcome::Blocked; }
		Require(EncodeVisionProviderResult(Reply, S->Twin, M) == ERuntimeStatus::Ready, "late provider result enum valid twin");
		S->Wire[Difference(std::span{S->Wire}.first(N), std::span{S->Twin}.first(M))] = std::byte{255};
		RejectedDecode(*S, ResultOut, [&] { return DecodeVisionProviderResult(std::span{S->Wire}.first(N), S->ProviderScratch(), ResultOut); });
		if (Media) { S->Input.MediaResults[0].Status = Foliage::ETransmittanceStatus::Exact; }
		else { S->Input.SolidResults[0].Outcome = Vision::EVisionRayOutcome::Clear; }
		Reply.ContextRevision = S->Context;
		RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionProviderResult(Reply, S->Wire, Count); });
		Reply.ContextRevision = std::span{S->Context}.first(64);
		if (Media) { S->Input.MediaResults[0].Transmittance = std::numeric_limits<double>::infinity(); }
		else { S->Input.SolidResults[0].MediaTransmittance = std::numeric_limits<double>::quiet_NaN(); }
		RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionProviderResult(Reply, S->Wire, Count); });
	}
	std::size_t N = 0; FProviderWireKey Key{11, 2, 3}, Out;
	Require(EncodeVisionProviderAck(Key, S->Wire, N) == ERuntimeStatus::Ready, "ack encode");
	Require(DecodeVisionProviderAck(std::span{S->Wire}.first(N), Out) == ERuntimeStatus::Ready && Out == Key, "ack roundtrip");
	Prefixes(*S, N, Out, [&](auto Bytes) { return DecodeVisionProviderAck(Bytes, Out); });
	RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionProviderAck(Key, std::span{S->Wire}.first(N - 1), Count); });
	RejectedEncode(*S, [&](auto& Count, auto&) { return EncodeVisionProviderAck({}, S->Wire, Count); });
}
void Aliases(FStorage& S)
{
	auto Value = Command(S);
	auto Observer = Value.Frame.Observers.front(); Observer.Nearby = Observer.Nearby.first(1);
	Value.Frame.Observers = std::span{&Observer, std::size_t{1}}; Value.Frame.Targets = Value.Frame.Targets.first(1);
	const FSaved Input(S.Input);
	const FSaved SavedObserver(Observer);
	std::size_t P = 0, N = 0;
	// Character access to existing typed objects is legal; no overlapping typed objects are constructed.
	auto LiveTargets = std::as_writable_bytes(std::span{S.Input.Targets});
	Require(EncodeVisionCommand(Value, S.Wire, std::span{S.Twin}.first(LiveTargets.size()), P, N) == ERuntimeStatus::Ready, "live target alias control with identical capacities");
	const FSaved Wire(S.Wire);
	P = 1234567; N = 7654321;
	Require(EncodeVisionCommand(Value, S.Wire, LiveTargets, P, N) != ERuntimeStatus::Ready, "live target input cannot be overwritten by snapshot");
	Require(Input.Matches(S.Input) && SavedObserver.Matches(Observer) && Wire.Matches(S.Wire) && P == 1234567 && N == 7654321, "live input alias preserves entire storage and counts");
	Require(EncodeVisionCommand(Value, std::span{S.Wire}.first(512), S.Twin, P, N) == ERuntimeStatus::Ready, "overlapping outputs control with identical capacities");
	P = 1234567; N = 7654321;
	const FSaved Snapshot(S.Snapshot);
	Require(EncodeVisionCommand(Value, std::span{S.Snapshot}.first(512), S.Snapshot, P, N) != ERuntimeStatus::Ready, "both encoder outputs overlap rejected");
	Require(Snapshot.Matches(S.Snapshot) && Input.Matches(S.Input) && P == 1234567 && N == 7654321, "overlapping encoder outputs preserve storage and counts");
	auto Publication = Output(S);
	auto LiveObservations = std::as_writable_bytes(std::span{S.Input.Observations});
	Require(EncodeVisionOutput(Publication, std::span{S.Wire}.first(LiveObservations.size()), N) == ERuntimeStatus::Ready, "live observation alias control with identical capacity");
	N = 7654321;
	Require(EncodeVisionOutput(Publication, LiveObservations, N) != ERuntimeStatus::Ready && Input.Matches(S.Input) && N == 7654321, "live observation alias preserved");
	for (bool Media : {false, true})
	{
		auto In = Request(S, Media);
		std::span<std::byte> LiveRequests = Media ? std::span<std::byte>{std::as_writable_bytes(std::span{S.Input.MediaRequests})} : std::span<std::byte>{std::as_writable_bytes(std::span{S.Input.SolidRequests})};
		Require(EncodeVisionProviderRequest(In, std::span{S.Wire}.first(LiveRequests.size()), N) == ERuntimeStatus::Ready, "live request alias control with identical capacity");
		N = 7654321;
		Require(EncodeVisionProviderRequest(In, LiveRequests, N) != ERuntimeStatus::Ready && Input.Matches(S.Input) && N == 7654321, "live provider request alias preserved");
		auto Reply = Result(S, Media);
		std::span<std::byte> LiveResults = Media ? std::span<std::byte>{std::as_writable_bytes(std::span{S.Input.MediaResults})} : std::span<std::byte>{std::as_writable_bytes(std::span{S.Input.SolidResults})};
		Require(EncodeVisionProviderResult(Reply, std::span{S.Wire}.first(LiveResults.size()), N) == ERuntimeStatus::Ready, "live result alias control with identical capacity");
		N = 7654321;
		Require(EncodeVisionProviderResult(Reply, LiveResults, N) != ERuntimeStatus::Ready && Input.Matches(S.Input) && N == 7654321, "live provider result alias preserved");
	}
}
void Limits()
{
	auto S = Storage(); Initialize(*S); Aliases(*S); auto Frame = Command(*S, true); std::size_t P = 0, N = 0;
	Require(EncodeVisionCommand(Frame, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready && N <= 65536, "8 observers 32 targets 256 visits fit frame");
	FVisionCommandView Decoded;
	Require(DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), S->FrameScratch(), Decoded) == ERuntimeStatus::Ready, "max frame decode");
	std::size_t P2 = 0, N2 = 0;
	Require(EncodeVisionCommand(Decoded, S->Twin, S->Other, P2, N2) == ERuntimeStatus::Ready && P == P2 && N == N2 && std::equal(S->Wire.begin(), S->Wire.begin() + P, S->Twin.begin()) && std::equal(S->Snapshot.begin(), S->Snapshot.begin() + N, S->Other.begin()), "max command canonical roundtrip");
	RejectedEncode(*S, [&](auto& A, auto& B) { return EncodeVisionCommand(Frame, std::span{S->Wire}.first(P - 1), S->Snapshot, A, B); });
	RejectedEncode(*S, [&](auto& A, auto& B) { return EncodeVisionCommand(Frame, S->Wire, std::span{S->Snapshot}.first(N - 1), A, B); });
	Frame.Frame.Mode = static_cast<EVisionBackendMode>(255);
	RejectedEncode(*S, [&](auto& A, auto& B) { return EncodeVisionCommand(Frame, S->Wire, S->Snapshot, A, B); });
	Frame = Command(*S, true); S->Input.Targets[31].Contrast = std::numeric_limits<double>::quiet_NaN();
	RejectedEncode(*S, [&](auto& A, auto& B) { return EncodeVisionCommand(Frame, S->Wire, S->Snapshot, A, B); });
	S->Input.Targets[31].Contrast = 1;
	Frame = Command(*S, true);
	Require(EncodeVisionCommand(Frame, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready, "count mutation base");
	Frame.Frame.Observers = Frame.Frame.Observers.first(7);
	Require(EncodeVisionCommand(Frame, S->Twin, S->Other, P2, N2) == ERuntimeStatus::Ready, "count mutation valid twin");
	const auto CountOffset = FirstDifference(std::span{S->Snapshot}.first(N), std::span{S->Other}.first(N2));
	Require(CountOffset + 4 <= N, "count mutation bounded");
	std::fill_n(S->Snapshot.begin() + CountOffset, 4, std::byte{255});
	RejectedDecode(*S, Decoded, [&] { return DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), S->FrameScratch(), Decoded); });
	auto Publication = Output(*S, true);
	Require(EncodeVisionOutput(Publication, S->Wire, N) == ERuntimeStatus::Ready && N == VisionFrameHeaderBytes + 64 * VisionObservationWireBytes + 640 * VisionTransitionWireBytes && N <= 65536, "configured maximum output exact wire size fits");
	FRuntimeVisionOutputView OutputOut;
	Require(DecodeVisionOutput(std::span{S->Wire}.first(N), S->OutputScratch(), OutputOut) == ERuntimeStatus::Ready, "max output decode");
	Require(EncodeVisionOutput(OutputOut, S->Twin, N2) == ERuntimeStatus::Ready && N == N2 && std::equal(S->Wire.begin(), S->Wire.begin() + N, S->Twin.begin()), "max output canonical roundtrip");
	RejectedEncode(*S, [&](auto& A, auto&) { return EncodeVisionOutput(Publication, std::span{S->Wire}.first(N - 1), A); });
	for (bool Media : {false, true})
	{
		auto In = Request(*S, Media, true);
		Require(EncodeVisionProviderRequest(In, std::span{S->Wire}.first(32768), N) == ERuntimeStatus::Ready, "128 provider requests fit configured cap");
		FVisionProviderRequestView Out;
		Require(DecodeVisionProviderRequest(std::span{S->Wire}.first(N), S->ProviderScratch(), Out) == ERuntimeStatus::Ready, "max request decode");
		Require(EncodeVisionProviderRequest(Out, S->Twin, N2) == ERuntimeStatus::Ready && N == N2 && std::equal(S->Wire.begin(), S->Wire.begin() + N, S->Twin.begin()), "max request canonical roundtrip");
		RejectedEncode(*S, [&](auto& A, auto&) { return EncodeVisionProviderRequest(In, std::span{S->Wire}.first(N - 1), A); });
		auto Reply = Result(*S, Media, true);
		Require(EncodeVisionProviderResult(Reply, std::span{S->Wire}.first(8192), N) == ERuntimeStatus::Ready, "128 provider results fit configured cap");
		FVisionProviderResultView ReplyOut;
		Require(DecodeVisionProviderResult(std::span{S->Wire}.first(N), S->ProviderScratch(), ReplyOut) == ERuntimeStatus::Ready, "max result decode");
		Require(EncodeVisionProviderResult(ReplyOut, S->Twin, N2) == ERuntimeStatus::Ready && N == N2 && std::equal(S->Wire.begin(), S->Wire.begin() + N, S->Twin.begin()), "max result canonical roundtrip");
		RejectedEncode(*S, [&](auto& A, auto&) { return EncodeVisionProviderResult(Reply, std::span{S->Wire}.first(N - 1), A); });
	}
}
void Allocations()
{
	auto S = Storage(); Initialize(*S);
	auto Frame = Command(*S, true); auto Publication = Output(*S, true);
	Require(Probe::Calibrate(), "allocation probe calibration");
	bool Passed = true;
	auto Calls = [&]
	{
		std::size_t P = 0, N = 0;
		FVisionCommandView CommandOut; FRuntimeVisionOutputView OutputOut; FVisionCommandReply Reply, ReplyOut; FProviderWireKey Ack;
		Passed &= EncodeVisionCommand(Frame, S->Wire, S->Snapshot, P, N) == ERuntimeStatus::Ready;
		Passed &= DecodeVisionCommand(std::span{S->Wire}.first(P), std::span{S->Snapshot}.first(N), S->FrameScratch(), CommandOut) == ERuntimeStatus::Ready;
		Passed &= MeasureVisionOutput(Publication, N) == ERuntimeStatus::Ready;
		Passed &= EncodeVisionOutput(Publication, S->Wire, N) == ERuntimeStatus::Ready;
		Passed &= DecodeVisionOutput(std::span{S->Wire}.first(N), S->OutputScratch(), OutputOut) == ERuntimeStatus::Ready;
		Passed &= EncodeVisionReply(Reply, S->Wire, N) == ERuntimeStatus::Ready;
		Passed &= DecodeVisionReply(std::span{S->Wire}.first(N), ReplyOut) == ERuntimeStatus::Ready;
		for (bool Media : {false, true})
		{
			auto In = Request(*S, Media, true); auto ResultIn = Result(*S, Media, true);
			FVisionProviderRequestView RequestOut; FVisionProviderResultView ResultOut;
			Passed &= EncodeVisionProviderRequest(In, S->Wire, N) == ERuntimeStatus::Ready;
			Passed &= DecodeVisionProviderRequest(std::span{S->Wire}.first(N), S->ProviderScratch(), RequestOut) == ERuntimeStatus::Ready;
			Passed &= EncodeVisionProviderResult(ResultIn, S->Wire, N) == ERuntimeStatus::Ready;
			Passed &= DecodeVisionProviderResult(std::span{S->Wire}.first(N), S->ProviderScratch(), ResultOut) == ERuntimeStatus::Ready;
		}
		Passed &= EncodeVisionProviderAck({11, 1, 1}, S->Wire, N) == ERuntimeStatus::Ready;
		Passed &= DecodeVisionProviderAck(std::span{S->Wire}.first(N), Ack) == ERuntimeStatus::Ready;
	};
	Calls(); Require(Passed, "all public codec warmup calls succeed");
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::size_t Ordinary = 0;
	{
		RuntimeSupport::FAllocationFailureScope Fault(0); Probe::Begin();
		for (int Index = 0; Index < 8; ++Index) { Calls(); }
		Ordinary = Probe::End();
	}
	Require(Passed && Ordinary == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "all public codecs zero ordinary aligned and RuntimeSupport allocations");
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	if (Case == "commands") { Commands(); }
	else if (Case == "replies") { Replies(); }
	else if (Case == "outputs") { Outputs(); }
	else if (Case == "providers") { Providers(); }
	else if (Case == "limits") { Limits(); }
	else if (Case == "allocations") { Allocations(); }
	else { return 2; }
	return 0;
}
