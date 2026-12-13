#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

namespace
{
using namespace Nexus;
using namespace Nexus::AIRuntime;
namespace Probe = AITransport::Tests::AllocationProbe;
constexpr std::size_t BufferBytes = 524289;
void Require(bool Passed, const char* Message)
{
	if (!Passed)
	{
		std::fprintf(stderr, "Cognition codec: %s\n", Message);
		std::exit(1);
	}
}
template<class T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value)
	{
		std::memcpy(Bytes.data(), &Value, sizeof(T));
	}
	bool Matches(const T& Value) const
	{
		return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0;
	}
};
struct FRows
{
	std::array<FRuntimeCueAdmission, 513> Admissions{};
	std::array<FRuntimeAttentionReflex, 129> Reflex{};
	std::array<FRuntimeAttentionCognitive, 129> Cognitive{};
	std::array<FRuntimeBeliefAudience, 9> Audiences{};
	std::array<FRuntimeBeliefTrackRecord, 129> Tracks{};
	std::array<Beliefs::FBeliefMode, 4097> Modes{};
	std::array<Beliefs::FBeliefReappearance, 4097> Reappearances{};
	std::array<FRuntimeBeliefTransition, 513> Transitions{};
};
struct FStorage
{
	std::array<std::byte, BufferBytes> Wire{}, Twin{}, SavedWire{}, Other{};
	FRows Input, Scratch;
	std::array<std::byte, sizeof(FRows)> SavedScratch{};
	void SaveScratch()
	{
		std::memcpy(SavedScratch.data(), &Scratch, sizeof(Scratch));
	}
	bool ScratchUnchanged() const
	{
		return std::memcmp(SavedScratch.data(), &Scratch, sizeof(Scratch)) == 0;
	}
	FRuntimeAttentionFrameScratch AttentionScratch()
	{
		return {Scratch.Admissions, Scratch.Reflex, Scratch.Cognitive};
	}
	FRuntimeBeliefsFrameScratch BeliefsScratch()
	{
		return {Scratch.Audiences, Scratch.Tracks, Scratch.Modes, Scratch.Reappearances, Scratch.Transitions};
	}
};
auto Storage()
{
	auto Value = RuntimeSupport::TryMakeUnique<FStorage>();
	Require(static_cast<bool>(Value), "cold heap storage");
	return Value;
}
FRuntimeAudienceKey Audience(std::uint64_t Index = 1)
{
	return {{11 + (Index - 1) / 2, 12, 13}, Index, 0x100000001ULL + Index};
}
void Initialize(FStorage& S)
{
	for (std::size_t Index = 0; Index < S.Input.Admissions.size(); ++Index)
	{
		const FRuntimeCueKey Key{Audience(Index % 8 + 1), Index + 1};
		S.Input.Admissions[Index] = {Key, ECognitionDisposition::Pending};
	}
	for (std::size_t Index = 0; Index < S.Input.Reflex.size(); ++Index)
	{
		S.Input.Reflex[Index].Cue = S.Input.Admissions[Index].Cue;
		S.Input.Reflex[Index].Salience = .25;
		S.Input.Cognitive[Index].Cue = S.Input.Admissions[Index].Cue;
		S.Input.Cognitive[Index].Salience = .5;
	}
	for (std::size_t Index = 0; Index < S.Input.Audiences.size(); ++Index)
	{
		S.Input.Audiences[Index].Key = Audience(Index + 1);
		S.Input.Audiences[Index].Navigation = {91, 92};
	}
	for (std::size_t Index = 0; Index < S.Input.Tracks.size(); ++Index)
	{
		auto& Row = S.Input.Tracks[Index];
		Row.Audience = Audience(Index % 8 + 1);
		Row.Track.Handle = {static_cast<std::uint32_t>(Index % 16), Index + 1};
		Row.Track.LatestSource = {31, 32, Index + 1};
		Row.Track.Position.MeanM = {1, 2, 3};
		Row.Track.Position.SigmaM = 2;
		Row.Track.Confidence = .5;
		Row.ModeOffset = static_cast<std::uint32_t>(Index);
		Row.ModeCount = 1;
		Row.ReappearanceOffset = static_cast<std::uint32_t>(Index);
		Row.ReappearanceCount = 1;
	}
	for (auto& Mode : S.Input.Modes)
	{
		Mode.PositionM = {1, 2, 3};
		Mode.SigmaM = 2;
		Mode.Weight = .25;
	}
	for (auto& Point : S.Input.Reappearances)
	{
		Point.PositionM = {3, 2, 1};
		Point.Weight = .5;
	}
	for (auto& Transition : S.Input.Transitions)
	{
		Transition.Audience = Audience();
		Transition.Transition.Handle = {0, 7};
	}
}
template<class T, class F> void RejectedDecode(T& Out, F&& Decode)
{
	const FSaved Saved(Out);
	Require(Decode() != ERuntimeStatus::Ready, "malformed fixed decode rejected");
	Require(Saved.Matches(Out), "failed fixed decode preserves entire output");
}
template<class F> void RejectedEncode(FStorage& S, F&& Encode)
{
	S.Wire.fill(std::byte{0xa5});
	S.SavedWire = S.Wire;
	std::size_t Written = 1234567;
	Require(Encode(Written) != ERuntimeStatus::Ready, "invalid encode rejected");
	Require(Written == 1234567 && S.Wire == S.SavedWire, "failed encode preserves entire bytes and count");
}
std::size_t FirstDifference(std::span<const std::byte> A, std::span<const std::byte> B)
{
	for (std::size_t Index = 0; Index < std::min(A.size(), B.size()); ++Index)
	{
		if (A[Index] != B[Index])
		{
			return Index;
		}
	}
	Require(false, "valid twins expose changed field");
	return 0;
}
template<class T, class Encode> void OutputAlias(FStorage& S, const T& Value, Encode EncodeValue)
{
	std::array<std::size_t, 2048> Counts{};
	Counts[0] = 1234567;
	auto Bytes = std::as_writable_bytes(std::span{Counts});
	std::size_t Written = 0;
	Require(EncodeValue(Value, std::span{S.Wire}.first(Bytes.size()), Written) == ERuntimeStatus::Ready, "same-capacity disjoint two-output control");
	const FSaved Saved(Counts);
	Require(EncodeValue(Value, Bytes, Counts[0]) != ERuntimeStatus::Ready, "overlapping byte/count outputs rejected");
	Require(Saved.Matches(Counts), "overlapping outputs preserve entire buffer and count");
}
template<class T, class Encode, class Decode> void Fixed(FStorage& S, T Value, std::size_t Expected, Encode EncodeValue, Decode DecodeValue)
{
	std::size_t Written = 0, Again = 0;
	OutputAlias(S, Value, EncodeValue);
	Require(EncodeValue(Value, S.Wire, Written) == ERuntimeStatus::Ready && Written == Expected, "fixed encode");
	T Out;
	Require(DecodeValue(std::span{S.Wire}.first(Written), Out) == ERuntimeStatus::Ready, "fixed decode");
	Require(Out.Audience == Value.Audience, "full source audience incarnation preserved");
	if constexpr (std::is_same_v<T, FRuntimeAttentionCommand>)
	{
		Require(Out.Cue == Value.Cue && Out.HearingListener == Value.HearingListener && Out.Sound == Value.Sound, "command full cue listener foreign sound identities");
	}
	if constexpr (std::is_same_v<T, FRuntimeAttentionReply>)
	{
		Require(Out.Cue.Key == Value.Cue.Key && Out.Cue.Sound == Value.Cue.Sound
			&& Out.Cue.HearingListener == Value.Cue.HearingListener && Out.Cue.AcousticCategory == Value.Cue.AcousticCategory
			&& Out.Cue.Cognitive.Disposition == Value.Cue.Cognitive.Disposition, "reply full retained identities acoustic category and cognitive disposition");
	}
	if constexpr (std::is_same_v<T, FRuntimeBeliefsReply>)
	{
		Require(Out.Common.Cue.Cognitive.Disposition == Value.Common.Cue.Cognitive.Disposition, "common reply cognitive disposition preserved");
	}
	if constexpr (std::is_same_v<T, FRuntimeBeliefsCommand>)
	{
		Require(Out.Coverage.Audience == Value.Coverage.Audience && Out.Coverage.Evidence == Value.Coverage.Evidence
			&& Out.Coverage.Navigation == Value.Coverage.Navigation && Out.Coverage.SampleUs == Value.Coverage.SampleUs
			&& Out.Coverage.ActualMediaSequence == Value.Coverage.ActualMediaSequence
			&& Out.Coverage.AbsenceClaim == Value.Coverage.AbsenceClaim, "coverage retains evidence navigation sample and explicit claim");
	}
	Require(EncodeValue(Out, S.Twin, Again) == ERuntimeStatus::Ready && Again == Written
		&& std::equal(S.Wire.begin(), S.Wire.begin() + Written, S.Twin.begin()), "fixed canonical bytes");
	for (std::size_t Prefix = 0; Prefix < Written; ++Prefix)
	{
		RejectedDecode(Out, [&] { return DecodeValue(std::span{S.Wire}.first(Prefix), Out); });
	}
	RejectedDecode(Out, [&] { return DecodeValue(std::span{S.Wire}.first(Written + 1), Out); });
	// Fixed packets end with canonical zero padding.
	S.Wire[Written - 1] = std::byte{1};
	RejectedDecode(Out, [&] { return DecodeValue(std::span{S.Wire}.first(Written), Out); });
	RejectedEncode(S, [&](auto& Count) { return EncodeValue(Value, std::span{S.Wire}.first(Written - 1), Count); });

	// Existing typed storage supplies legal writable bytes and sufficient capacity.
	std::array<T, (8192 / sizeof(T)) + 2> Typed{};
	Typed[0] = Value;
	auto Bytes = std::as_writable_bytes(std::span{Typed});
	Require(Bytes.size() >= Expected, "fixed alias has sufficient capacity");
	Require(EncodeValue(Value, std::span{S.Wire}.first(Bytes.size()), Written) == ERuntimeStatus::Ready, "same-capacity disjoint encode control");
	const FSaved Saved(Typed);
	Written = 777;
	Require(EncodeValue(Typed[0], Bytes, Written) != ERuntimeStatus::Ready, "fixed typed input/output alias rejected");
	Require(Written == 777 && Saved.Matches(Typed), "fixed alias preserves complete typed storage and count");

	Require(EncodeValue(Value, S.Wire, Written) == ERuntimeStatus::Ready, "fixed decode alias control bytes");
	Require(DecodeValue(std::span{S.Wire}.first(Written), Out) == ERuntimeStatus::Ready, "same-capacity disjoint decode control");
	std::memcpy(Bytes.data(), S.Wire.data(), Written);
	const FSaved DecodeSaved(Typed);
	Require(DecodeValue(std::span<const std::byte>{Bytes}.first(Written), Typed[0]) != ERuntimeStatus::Ready, "fixed decode output alias rejected");
	Require(DecodeSaved.Matches(Typed), "fixed decode alias preserves complete typed storage");
}
template<class T, class Encode, class Decode, class Change> void CorruptTwin(FStorage& S, T Value, Encode EncodeValue, Decode DecodeValue, Change ChangeValue, bool Real = false)
{
	std::size_t Written = 0, TwinCount = 0;
	Require(EncodeValue(Value, S.Wire, Written) == ERuntimeStatus::Ready, "corruption valid base");
	ChangeValue(Value);
	Require(EncodeValue(Value, S.Twin, TwinCount) == ERuntimeStatus::Ready && TwinCount == Written, "corruption valid twin");
	if (Real)
	{
		std::size_t Changed = 0;
		for (std::size_t Index = 0; Index < Written; ++Index)
		{
			if (S.Wire[Index] != S.Twin[Index])
			{
				Changed = Index;
			}
		}
		Require(Changed > 0, "finite twin locates exponent");
		S.Wire[Changed - 1] = std::byte{0xf0};
		S.Wire[Changed] = std::byte{0x7f};
	}
	else
	{
		S.Wire[FirstDifference(std::span{S.Wire}.first(Written), std::span{S.Twin}.first(TwinCount))] = std::byte{255};
	}
	T Out;
	RejectedDecode(Out, [&] { return DecodeValue(std::span{S.Wire}.first(Written), Out); });
}
template<class T, class Encode, class Decode, class Sample> void AbsentDirections(FStorage& S, T Value, Encode EncodeValue, Decode DecodeValue, Sample AccessSample)
{
	AccessSample(Value).FocusDirection.reset();
	AccessSample(Value).Heading.reset();
	std::size_t Written = 0;
	Require(EncodeValue(Value, S.Wire, Written) == ERuntimeStatus::Ready, "canonical absent directions encode");
	S.SavedWire = S.Wire;
	T Out;
	Require(DecodeValue(std::span{S.Wire}.first(Written), Out) == ERuntimeStatus::Ready
		&& !AccessSample(Out).FocusDirection && !AccessSample(Out).Heading, "canonical absent directions decode");
	for (unsigned Field = 0; Field < 2; ++Field)
	{
		auto Optional = [Field, &AccessSample](T& Command) -> auto&
		{
			auto& SampleValue = AccessSample(Command);
			return Field == 0 ? SampleValue.FocusDirection : SampleValue.Heading;
		};
		auto PresentZero = Value;
		Optional(PresentZero) = Attention::FAttentionDirection{};
		std::size_t TwinCount = 0;
		Require(EncodeValue(PresentZero, S.Twin, TwinCount) == ERuntimeStatus::Ready && TwinCount == Written, "present zero direction twin");
		const auto PresenceOffset = FirstDifference(std::span{S.SavedWire}.first(Written), std::span{S.Twin}.first(TwinCount));
		for (unsigned Component = 0; Component < 3; ++Component)
		{
			auto SetComponent = [Component](Attention::FAttentionDirection& Direction, double Number)
			{
				if (Component == 0) { Direction.X = Number; }
				if (Component == 1) { Direction.Y = Number; }
				if (Component == 2) { Direction.Z = Number; }
			};
			auto PresentFinite = PresentZero;
			SetComponent(*Optional(PresentFinite), 1);
			std::size_t OtherCount = 0;
			Require(EncodeValue(PresentFinite, S.Other, OtherCount) == ERuntimeStatus::Ready && OtherCount == Written, "finite component valid twin");
			S.Wire = S.SavedWire;
			bool Changed = false;
			for (std::size_t Index = 0; Index < Written; ++Index)
			{
				if (S.Twin[Index] != S.Other[Index])
				{
					S.Wire[Index] = S.Other[Index];
					Changed = true;
				}
			}
			Require(Changed && S.Wire[PresenceOffset] == std::byte{0}, "finite payload changed while presence stays absent");
			RejectedDecode(Out, [&] { return DecodeValue(std::span{S.Wire}.first(Written), Out); });

			auto PresentNegativeZero = PresentZero;
			SetComponent(*Optional(PresentNegativeZero), -0.0);
			Require(EncodeValue(PresentNegativeZero, S.Other, OtherCount) == ERuntimeStatus::Ready && OtherCount == Written, "negative zero component valid twin");
			const auto SignOffset = FirstDifference(std::span{S.Twin}.first(TwinCount), std::span{S.Other}.first(OtherCount));
			S.Wire = S.SavedWire;
			S.Wire[SignOffset] = S.Other[SignOffset];
			Require(S.Wire[PresenceOffset] == std::byte{0}, "negative zero payload retains absent presence");
			RejectedDecode(Out, [&] { return DecodeValue(std::span{S.Wire}.first(Written), Out); });
		}
	}
	S.Wire = S.SavedWire;
	Require(DecodeValue(std::span{S.Wire}.first(Written), Out) == ERuntimeStatus::Ready, "canonical absence survives malformed twins");
}
void Commands()
{
	auto S = Storage();
	FRuntimeAttentionCommand A;
	A.Audience = Audience();
	A.Cue = {A.Audience, 99};
	A.HearingListener = {A.Audience.Source, 42, 0x100000009ULL};
	A.Sound = {{21, 22, 23}, 24, 25, 26};
	A.Sample.FocusDirection = Attention::FAttentionDirection{1, 0, 0};
	for (unsigned Index = 0; Index <= static_cast<unsigned>(ERuntimeAttentionCommand::ReadCounters); ++Index)
	{
		A.Kind = static_cast<ERuntimeAttentionCommand>(Index);
		Fixed(*S, A, AttentionCommandBytes, EncodeAttentionCommand, DecodeAttentionCommand);
	}
	FRuntimeBeliefsCommand B;
	B.Audience = Audience();
	B.Coverage.Audience = B.Audience;
	B.Coverage.Evidence = {31, 32, 33};
	B.Coverage.Navigation = {41, 42};
	B.Coverage.CentreM = {1, 2, 3};
	B.Coverage.RadiusM = 4;
	B.Coverage.Solid = EBeliefSolidFact::Clear;
	B.Coverage.ActualMediaStatus = Foliage::ETransmittanceStatus::Exact;
	B.Coverage.ActualMediaRevision = 42;
	B.Coverage.ExpectedMediaRevision = 42;
	B.Coverage.ActualMediaSequence = 33;
	B.Coverage.Transmittance = .5;
	B.Coverage.AbsenceClaim = EBeliefAbsenceClaim::ConfirmedSearch;
	B.Common = A;
	AbsentDirections(*S, A, EncodeAttentionCommand, DecodeAttentionCommand, [](auto& V) -> auto& { return V.Sample; });
	auto Common = B;
	Common.Kind = ERuntimeBeliefsCommand::Common;
	AbsentDirections(*S, Common, EncodeBeliefsCommand, DecodeBeliefsCommand, [](auto& V) -> auto& { return V.Common.Sample; });
	for (unsigned Index = 0; Index <= static_cast<unsigned>(ERuntimeBeliefsCommand::Common); ++Index)
	{
		B.Kind = static_cast<ERuntimeBeliefsCommand>(Index);
		Fixed(*S, B, BeliefsCommandBytes, EncodeBeliefsCommand, DecodeBeliefsCommand);
	}
	CorruptTwin(*S, A, EncodeAttentionCommand, DecodeAttentionCommand, [](auto& V) { V.Sample.Heading = Attention::FAttentionDirection{1, 0, 0}; });
	CorruptTwin(*S, A, EncodeAttentionCommand, DecodeAttentionCommand, [](auto& V) { V.AbsenceAuthority = EBeliefAbsenceAuthority::ConfirmedSearch; });
	CorruptTwin(*S, A, EncodeAttentionCommand, DecodeAttentionCommand, [](auto& V) { V.Sample.CognitiveDelayFactor = 0; }, true);
	CorruptTwin(*S, B, EncodeBeliefsCommand, DecodeBeliefsCommand, [](auto& V) { V.Coverage.AbsenceClaim = EBeliefAbsenceClaim::None; });
	CorruptTwin(*S, B, EncodeBeliefsCommand, DecodeBeliefsCommand, [](auto& V) { V.Coverage.Transmittance = 0; }, true);
	A.Kind = static_cast<ERuntimeAttentionCommand>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionCommand(A, S->Wire, Count); });
	A.Kind = ERuntimeAttentionCommand::UpdateAttention;
	A.Sample.Tier = static_cast<Attention::EAttentionTier>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionCommand(A, S->Wire, Count); });
	A.Sample.Tier = Attention::EAttentionTier::Near;
	A.Sample.Arousal = 1.01;
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionCommand(A, S->Wire, Count); });
	A.Sample.Arousal = std::numeric_limits<double>::quiet_NaN();
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionCommand(A, S->Wire, Count); });
	B.Kind = static_cast<ERuntimeBeliefsCommand>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsCommand(B, S->Wire, Count); });
	B.Kind = ERuntimeBeliefsCommand::SubmitCoverage;
	B.Coverage.Solid = static_cast<EBeliefSolidFact>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsCommand(B, S->Wire, Count); });
	B.Coverage.Solid = EBeliefSolidFact::Unknown;
	B.Coverage.ActualMediaStatus = static_cast<Foliage::ETransmittanceStatus>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsCommand(B, S->Wire, Count); });
	B.Coverage.ActualMediaStatus = Foliage::ETransmittanceStatus::Unavailable;
	B.Coverage.AbsenceClaim = static_cast<EBeliefAbsenceClaim>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsCommand(B, S->Wire, Count); });
	B.Coverage.AbsenceClaim = EBeliefAbsenceClaim::None;
	B.Coverage.RadiusM = -1;
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsCommand(B, S->Wire, Count); });
	B.Coverage.RadiusM = std::numeric_limits<double>::infinity();
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsCommand(B, S->Wire, Count); });
	// Conflicting physical revisions remain facts; runtime independently decides authority/freshness.
	B.Coverage.RadiusM = 1;
	B.Coverage.ExpectedMediaRevision = 99;
	B.Coverage.SampleUs = 0;
	Fixed(*S, B, BeliefsCommandBytes, EncodeBeliefsCommand, DecodeBeliefsCommand);
}
void Replies()
{
	auto S = Storage();
	FRuntimeAttentionReply A;
	A.Audience = Audience();
	A.Cue.Key = {A.Audience, 19};
	A.Cue.Sound = {{21, 22, 23}, 24, 25, 26};
	A.Cue.HearingListener = {A.Audience.Source, 27, 28};
	A.Cue.AcousticCategory = 2;
	A.Cue.Reflex.Cue = A.Cue.Key;
	A.Cue.Cognitive.Cue = A.Cue.Key;
	Fixed(*S, A, AttentionReplyBytes, EncodeAttentionReply, DecodeAttentionReply);
	FRuntimeBeliefsReply B;
	B.Audience = Audience();
	B.Common = A;
	B.State.Key = B.Audience;
	B.ModeCount = RuntimeBeliefMaxTrackModes;
	B.ReappearanceCount = RuntimeBeliefMaxTrackReappearances;
	Fixed(*S, B, BeliefsReplyBytes, EncodeBeliefsReply, DecodeBeliefsReply);
	Require(AttentionReplyBytes == 512, "cognitive disposition preserves fixed 512-byte reply contract");
	for (const auto Disposition : {ECognitionDisposition::Pending, ECognitionDisposition::Ready, ECognitionDisposition::Unsupported, ECognitionDisposition::Cancelled})
	{
		A.Cue.Cognitive.Disposition = Disposition;
		B.Kind = ERuntimeBeliefsCommand::Common;
		B.Common = A;
		Fixed(*S, A, AttentionReplyBytes, EncodeAttentionReply, DecodeAttentionReply);
		Fixed(*S, B, BeliefsReplyBytes, EncodeBeliefsReply, DecodeBeliefsReply);
	}
	A.Cue.Cognitive.Disposition = ECognitionDisposition::Pending;
	B.Common.Cue.Cognitive.Disposition = ECognitionDisposition::Pending;
	CorruptTwin(*S, A, EncodeAttentionReply, DecodeAttentionReply, [](auto& V) { V.Cue.Cognitive.Disposition = ECognitionDisposition::Ready; });
	CorruptTwin(*S, B, EncodeBeliefsReply, DecodeBeliefsReply, [](auto& V) { V.Common.Cue.Cognitive.Disposition = ECognitionDisposition::Ready; });
	A.Cue.Cognitive.Disposition = static_cast<ECognitionDisposition>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionReply(A, S->Wire, Count); });
	A.Cue.Cognitive.Disposition = ECognitionDisposition::Pending;
	B.Common.Cue.Cognitive.Disposition = static_cast<ECognitionDisposition>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsReply(B, S->Wire, Count); });
	B.Common.Cue.Cognitive.Disposition = ECognitionDisposition::Pending;
	CorruptTwin(*S, A, EncodeAttentionReply, DecodeAttentionReply, [](auto& V) { V.Cue.Cognitive.Band = Attention::EAttentionBand::Startle; });
	CorruptTwin(*S, A, EncodeAttentionReply, DecodeAttentionReply, [](auto& V) { V.Cue.Cognitive.Salience = 1; }, true);
	CorruptTwin(*S, B, EncodeBeliefsReply, DecodeBeliefsReply, [](auto& V) { V.ModeCount = 0; });
	CorruptTwin(*S, B, EncodeBeliefsReply, DecodeBeliefsReply, [](auto& V) { V.Reappearances.back().Weight = 1; }, true);
	A.Disposition = static_cast<ECognitionDisposition>(255);
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionReply(A, S->Wire, Count); });
	B.ModeCount = RuntimeBeliefMaxTrackModes + 1;
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsReply(B, S->Wire, Count); });
	B.ModeCount = 0;
	B.ReappearanceCount = RuntimeBeliefMaxTrackReappearances + 1;
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsReply(B, S->Wire, Count); });
}
FRuntimeAttentionFrame AttentionFrame(FStorage& S, bool Maximum = false)
{
	return {7, {}, std::span{S.Input.Admissions}.first(Maximum ? 512 : 1),
		std::span{S.Input.Reflex}.first(Maximum ? 128 : 1), std::span{S.Input.Cognitive}.first(Maximum ? 128 : 1)};
}
FRuntimeBeliefsFrame BeliefsFrame(FStorage& S, bool Maximum = false)
{
	return {7, std::span{S.Input.Audiences}.first(Maximum ? 8 : 1),
		std::span{S.Input.Tracks}.first(Maximum ? 128 : 1), std::span{S.Input.Modes}.first(Maximum ? 2048 : 1),
		std::span{S.Input.Reappearances}.first(Maximum ? 2048 : 1), std::span{S.Input.Transitions}.first(Maximum ? 512 : 1)};
}
template<class T, class F> void RejectedFrame(FStorage& S, T& Out, F&& Decode)
{
	const FSaved Saved(Out);
	S.SaveScratch();
	Require(Decode() != ERuntimeStatus::Ready, "invalid frame decode rejected");
	Require(Saved.Matches(Out) && S.ScratchUnchanged(), "failed frame preserves complete scratch tails and output");
}
template<class T, class Encode, class Decode, class Scratch> void Frame(FStorage& S, T Value, Encode EncodeValue, Decode DecodeValue, Scratch ScratchValue)
{
	std::size_t Written = 0, Again = 0;
	OutputAlias(S, Value, EncodeValue);
	Require(EncodeValue(Value, S.Wire, Written) == ERuntimeStatus::Ready, "frame encode");
	T Out;
	Require(DecodeValue(std::span{S.Wire}.first(Written), ScratchValue, Out) == ERuntimeStatus::Ready, "frame decode");
	if constexpr (std::is_same_v<T, FRuntimeAttentionFrame>)
	{
		Require(Out.Admissions[0].Cue == Value.Admissions[0].Cue && Out.Reflex[0].Cue == Value.Reflex[0].Cue
			&& Out.Cognitive[0].Cue == Value.Cognitive[0].Cue
			&& Out.Cognitive[0].Disposition == Value.Cognitive[0].Disposition, "frame full cue identities and cognitive disposition");
	}
	else
	{
		Require(Out.Audiences[0].Key == Value.Audiences[0].Key
			&& Out.Tracks[0].Track.LatestSource == Value.Tracks[0].Track.LatestSource
			&& Out.Tracks[0].Track.Handle == Value.Tracks[0].Track.Handle
			&& Out.Tracks[0].ModeCount == 1 && Out.Tracks[0].ReappearanceCount == 1
			&& Out.Modes[0] == Value.Modes[0] && Out.Reappearances[0].Weight == Value.Reappearances[0].Weight, "frame complete track and nested views");
	}
	Require(EncodeValue(Out, S.Twin, Again) == ERuntimeStatus::Ready && Again == Written
		&& std::equal(S.Wire.begin(), S.Wire.begin() + Written, S.Twin.begin()), "frame canonical bytes");
	for (std::size_t Prefix = 0; Prefix < Written; ++Prefix)
	{
		RejectedFrame(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Prefix), ScratchValue, Out); });
	}
	RejectedFrame(S, Out, [&] { return DecodeValue(std::span{S.Wire}.first(Written + 1), ScratchValue, Out); });
	RejectedEncode(S, [&](auto& Count) { return EncodeValue(Value, std::span{S.Wire}.first(Written - 1), Count); });
}
void Frames()
{
	auto S = Storage();
	Initialize(*S);
	auto A = AttentionFrame(*S);
	auto B = BeliefsFrame(*S);
	for (const auto Disposition : {ECognitionDisposition::Pending, ECognitionDisposition::Ready, ECognitionDisposition::Unsupported, ECognitionDisposition::Cancelled})
	{
		S->Input.Cognitive[0].Disposition = Disposition;
		Frame(*S, A, EncodeAttentionFrame, DecodeAttentionFrame, S->AttentionScratch());
	}
	S->Input.Cognitive[0].Disposition = ECognitionDisposition::Pending;
	std::size_t EnumCount = 0, EnumTwinCount = 0;
	Require(EncodeAttentionFrame(A, S->Wire, EnumCount) == ERuntimeStatus::Ready, "cognitive disposition frame twin base");
	S->Input.Cognitive[0].Disposition = ECognitionDisposition::Ready;
	Require(EncodeAttentionFrame(A, S->Twin, EnumTwinCount) == ERuntimeStatus::Ready, "cognitive disposition frame valid twin");
	S->Wire[FirstDifference(std::span{S->Wire}.first(EnumCount), std::span{S->Twin}.first(EnumTwinCount))] = std::byte{255};
	FRuntimeAttentionFrame EnumOut;
	RejectedFrame(*S, EnumOut, [&] { return DecodeAttentionFrame(std::span{S->Wire}.first(EnumCount), S->AttentionScratch(), EnumOut); });
	S->Input.Cognitive[0].Disposition = static_cast<ECognitionDisposition>(255);
	std::size_t EnumMeasure = 1234567;
	Require(MeasureAttentionFrame(A, EnumMeasure) != ERuntimeStatus::Ready && EnumMeasure == 1234567, "invalid cognitive disposition preserves measure count");
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionFrame(A, S->Wire, Count); });
	S->Input.Cognitive[0].Disposition = ECognitionDisposition::Pending;
	Frame(*S, B, EncodeBeliefsFrame, DecodeBeliefsFrame, S->BeliefsScratch());
	std::size_t Written = 0, TwinCount = 0;
	Require(EncodeAttentionFrame(A, S->Wire, Written) == ERuntimeStatus::Ready, "attention late twin base");
	S->Input.Cognitive[0].Band = Attention::EAttentionBand::Startle;
	Require(EncodeAttentionFrame(A, S->Twin, TwinCount) == ERuntimeStatus::Ready, "attention late twin");
	S->Wire[FirstDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinCount))] = std::byte{255};
	FRuntimeAttentionFrame AOut;
	RejectedFrame(*S, AOut, [&] { return DecodeAttentionFrame(std::span{S->Wire}.first(Written), S->AttentionScratch(), AOut); });
	Require(EncodeBeliefsFrame(B, S->Wire, Written) == ERuntimeStatus::Ready, "belief late twin base");
	S->Input.Transitions[0].Transition.Reason = Beliefs::EBeliefTransitionReason::SearchExhausted;
	Require(EncodeBeliefsFrame(B, S->Twin, TwinCount) == ERuntimeStatus::Ready, "belief late twin");
	S->Wire[FirstDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinCount))] = std::byte{255};
	FRuntimeBeliefsFrame BOut;
	RejectedFrame(*S, BOut, [&] { return DecodeBeliefsFrame(std::span{S->Wire}.first(Written), S->BeliefsScratch(), BOut); });
	Require(EncodeBeliefsFrame(B, S->Wire, Written) == ERuntimeStatus::Ready, "late finite frame base");
	S->Input.Reappearances[0].Weight = 0;
	Require(EncodeBeliefsFrame(B, S->Twin, TwinCount) == ERuntimeStatus::Ready, "late finite frame twin");
	std::size_t FiniteOffset = 0;
	for (std::size_t Index = 0; Index < Written; ++Index)
	{
		if (S->Wire[Index] != S->Twin[Index])
		{
			FiniteOffset = Index;
		}
	}
	Require(FiniteOffset > 0, "frame finite twin exposes exponent");
	S->Wire[FiniteOffset - 1] = std::byte{0xf0};
	S->Wire[FiniteOffset] = std::byte{0x7f};
	RejectedFrame(*S, BOut, [&] { return DecodeBeliefsFrame(std::span{S->Wire}.first(Written), S->BeliefsScratch(), BOut); });
	Require(EncodeAttentionFrame(A, S->Wire, Written) == ERuntimeStatus::Ready, "short scratch control");
	for (unsigned Index = 0; Index < 3; ++Index)
	{
		auto AScratch = S->AttentionScratch();
		if (Index == 0) { AScratch.Admissions = {}; }
		if (Index == 1) { AScratch.Reflex = {}; }
		if (Index == 2) { AScratch.Cognitive = {}; }
		RejectedFrame(*S, AOut, [&] { return DecodeAttentionFrame(std::span{S->Wire}.first(Written), AScratch, AOut); });
	}
	Require(EncodeBeliefsFrame(B, S->Wire, Written) == ERuntimeStatus::Ready, "belief short scratch control");
	for (unsigned Index = 0; Index < 5; ++Index)
	{
		auto BScratch = S->BeliefsScratch();
		if (Index == 0) { BScratch.Audiences = {}; }
		if (Index == 1) { BScratch.Tracks = {}; }
		if (Index == 2) { BScratch.Modes = {}; }
		if (Index == 3) { BScratch.Reappearances = {}; }
		if (Index == 4) { BScratch.Transitions = {}; }
		RejectedFrame(*S, BOut, [&] { return DecodeBeliefsFrame(std::span{S->Wire}.first(Written), BScratch, BOut); });
	}
	// Count locations come from valid twins, never assumed offsets.
	auto BCountTwin = B;
	BCountTwin.Transitions = {};
	Require(EncodeBeliefsFrame(BCountTwin, S->Twin, TwinCount) == ERuntimeStatus::Ready, "belief count twin");
	auto CountOffset = FirstDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinCount));
	for (std::size_t Index = 0; Index < sizeof(std::uint32_t); ++Index)
	{
		S->Wire[CountOffset + Index] = std::byte{255};
	}
	RejectedFrame(*S, BOut, [&] { return DecodeBeliefsFrame(std::span{S->Wire}.first(Written), S->BeliefsScratch(), BOut); });
	Require(EncodeAttentionFrame(A, S->Wire, Written) == ERuntimeStatus::Ready, "attention count base");
	auto ACountTwin = A;
	ACountTwin.Admissions = {};
	Require(EncodeAttentionFrame(ACountTwin, S->Twin, TwinCount) == ERuntimeStatus::Ready, "attention count twin");
	CountOffset = FirstDifference(std::span{S->Wire}.first(Written), std::span{S->Twin}.first(TwinCount));
	for (std::size_t Index = 0; Index < sizeof(std::uint32_t); ++Index)
	{
		S->Wire[CountOffset + Index] = std::byte{255};
	}
	RejectedFrame(*S, AOut, [&] { return DecodeAttentionFrame(std::span{S->Wire}.first(Written), S->AttentionScratch(), AOut); });
	S->Input.Tracks[0].ModeCount = 2;
	std::size_t Measured = 1234567;
	Require(MeasureBeliefsFrame(B, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "cross-field range measure preserves count");
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsFrame(B, S->Wire, Count); });
	S->Input.Tracks[0].ModeCount = 1;
	S->Input.Cognitive[0].Salience = std::numeric_limits<double>::infinity();
	Measured = 1234567;
	Require(MeasureAttentionFrame(A, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "nonfinite attention measure preserves count");
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionFrame(A, S->Wire, Count); });
	S->Input.Cognitive[0].Salience = .5;
	S->Input.Reappearances[0].Weight = std::numeric_limits<double>::quiet_NaN();
	Measured = 1234567;
	Require(MeasureBeliefsFrame(B, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "nonfinite belief measure preserves count");
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsFrame(B, S->Wire, Count); });
	S->Input.Reappearances[0].Weight = .5;
	auto TooManyAdmissions = RuntimeSupport::TryMakeUnique<std::array<FRuntimeCueAdmission, 4097>>();
	Require(static_cast<bool>(TooManyAdmissions), "cold count limit fixture");
	A.Admissions = *TooManyAdmissions;
	Measured = 1234567;
	Require(MeasureAttentionFrame(A, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "attention input count cap preserves measure");
	RejectedEncode(*S, [&](auto& Count) { return EncodeAttentionFrame(A, S->Wire, Count); });
	std::array<FRuntimeBeliefAudience, 65> TooManyAudiences{};
	B.Audiences = TooManyAudiences;
	Measured = 1234567;
	Require(MeasureBeliefsFrame(B, Measured) != ERuntimeStatus::Ready && Measured == 1234567, "belief audience input cap preserves measure");
	RejectedEncode(*S, [&](auto& Count) { return EncodeBeliefsFrame(B, S->Wire, Count); });
}
template<class T, std::size_t Extent, class FrameType, class Encode> void FrameEncodeAlias(FStorage& S, std::span<T, Extent> Typed, const FrameType& Value, Encode EncodeValue)
{
	auto Bytes = std::as_writable_bytes(Typed);
	std::size_t Written = 0;
	Require(EncodeValue(Value, std::span{S.Wire}.first(Bytes.size()), Written) == ERuntimeStatus::Ready, "same-capacity disjoint frame encode control");
	Require(Bytes.size() >= Written, "frame alias sufficient capacity");
	Require(Bytes.size() <= S.SavedScratch.size(), "alias snapshot capacity");
	std::memcpy(S.SavedScratch.data(), Bytes.data(), Bytes.size());
	Written = 777;
	Require(EncodeValue(Value, Bytes, Written) != ERuntimeStatus::Ready, "frame typed input/output alias rejected");
	Require(Written == 777 && std::memcmp(S.SavedScratch.data(), Bytes.data(), Bytes.size()) == 0, "frame encode alias preserves entire output and count");
}
template<class T, std::size_t Extent, class FrameType, class Decode, class Scratch> void FrameDecodeAlias(FStorage& S, std::span<T, Extent> Typed, FrameType& Out, Decode DecodeValue, Scratch ScratchValue, std::size_t Written)
{
	Require(DecodeValue(std::span{S.Wire}.first(Written), ScratchValue, Out) == ERuntimeStatus::Ready, "same-capacity disjoint frame decode control");
	auto Bytes = std::as_writable_bytes(Typed);
	Require(Bytes.size() >= Written, "frame decode alias sufficient capacity");
	std::memcpy(Bytes.data(), S.Wire.data(), Written);
	Require(Bytes.size() <= S.Other.size(), "alias complete input snapshot capacity");
	std::memcpy(S.Other.data(), Bytes.data(), Bytes.size());
	RejectedFrame(S, Out, [&] { return DecodeValue(std::span<const std::byte>{Bytes}.first(Written), ScratchValue, Out); });
	Require(std::memcmp(S.Other.data(), Bytes.data(), Bytes.size()) == 0, "frame decode alias preserves entire input byte region");
}
void Aliases()
{
	auto S = Storage();
	Initialize(*S);
	auto A = AttentionFrame(*S);
	auto B = BeliefsFrame(*S);
	FrameEncodeAlias(*S, std::span{S->Input.Reflex}, A, EncodeAttentionFrame);
	FrameEncodeAlias(*S, std::span{S->Input.Cognitive}, A, EncodeAttentionFrame);
	FrameEncodeAlias(*S, std::span{S->Input.Audiences}, B, EncodeBeliefsFrame);
	FrameEncodeAlias(*S, std::span{S->Input.Tracks}, B, EncodeBeliefsFrame);
	FrameEncodeAlias(*S, std::span{S->Input.Reappearances}, B, EncodeBeliefsFrame);
	FrameEncodeAlias(*S, std::span{S->Input.Transitions}, B, EncodeBeliefsFrame);
	std::array<FRuntimeAttentionFrame, 64> AFrames{};
	AFrames[0] = A;
	FrameEncodeAlias(*S, std::span{AFrames}, AFrames[0], EncodeAttentionFrame);
	std::array<FRuntimeBeliefsFrame, 64> BFrames{};
	BFrames[0] = B;
	FrameEncodeAlias(*S, std::span{BFrames}, BFrames[0], EncodeBeliefsFrame);
	std::size_t Written = 0;
	Require(EncodeAttentionFrame(A, S->Wire, Written) == ERuntimeStatus::Ready, "attention output object alias bytes");
	FrameDecodeAlias(*S, std::span{AFrames}, AFrames[0], DecodeAttentionFrame, S->AttentionScratch(), Written);
	Require(EncodeBeliefsFrame(B, S->Wire, Written) == ERuntimeStatus::Ready, "belief output object alias bytes");
	FrameDecodeAlias(*S, std::span{BFrames}, BFrames[0], DecodeBeliefsFrame, S->BeliefsScratch(), Written);
	auto ABytes = std::as_writable_bytes(std::span{S->Input.Admissions});
	Require(EncodeAttentionFrame(A, std::span{S->Wire}.first(ABytes.size()), Written) == ERuntimeStatus::Ready, "attention same-capacity disjoint alias control");
	std::memcpy(S->SavedScratch.data(), &S->Input, sizeof(S->Input));
	Written = 777;
	Require(EncodeAttentionFrame(A, ABytes, Written) != ERuntimeStatus::Ready, "attention frame typed input alias rejected");
	Require(Written == 777 && std::memcmp(S->SavedScratch.data(), &S->Input, sizeof(S->Input)) == 0, "attention alias preserves all input and count");
	auto BBytes = std::as_writable_bytes(std::span{S->Input.Modes});
	Require(EncodeBeliefsFrame(B, std::span{S->Wire}.first(BBytes.size()), Written) == ERuntimeStatus::Ready, "belief same-capacity disjoint alias control");
	std::memcpy(S->SavedScratch.data(), &S->Input, sizeof(S->Input));
	Written = 777;
	Require(EncodeBeliefsFrame(B, BBytes, Written) != ERuntimeStatus::Ready, "belief frame typed input alias rejected");
	Require(Written == 777 && std::memcmp(S->SavedScratch.data(), &S->Input, sizeof(S->Input)) == 0, "belief alias preserves all input and count");

	FRuntimeAttentionFrame AOut;
	Require(EncodeAttentionFrame(A, S->Wire, Written) == ERuntimeStatus::Ready, "attention decoder alias bytes");
	FrameDecodeAlias(*S, std::span{S->Scratch.Reflex}, AOut, DecodeAttentionFrame, S->AttentionScratch(), Written);
	FrameDecodeAlias(*S, std::span{S->Scratch.Cognitive}, AOut, DecodeAttentionFrame, S->AttentionScratch(), Written);
	Require(DecodeAttentionFrame(std::span{S->Wire}.first(Written), S->AttentionScratch(), AOut) == ERuntimeStatus::Ready, "attention same-capacity disjoint decode control");
	auto ScratchBytes = std::as_writable_bytes(std::span{S->Scratch.Admissions});
	Require(ScratchBytes.size() >= Written, "attention typed scratch holds wire");
	std::memcpy(ScratchBytes.data(), S->Wire.data(), Written);
	RejectedFrame(*S, AOut, [&] { return DecodeAttentionFrame(std::span<const std::byte>{ScratchBytes}.first(Written), S->AttentionScratch(), AOut); });
	FRuntimeBeliefsFrame BOut;
	Require(EncodeBeliefsFrame(B, S->Wire, Written) == ERuntimeStatus::Ready, "belief decoder alias bytes");
	FrameDecodeAlias(*S, std::span{S->Scratch.Audiences}, BOut, DecodeBeliefsFrame, S->BeliefsScratch(), Written);
	FrameDecodeAlias(*S, std::span{S->Scratch.Tracks}, BOut, DecodeBeliefsFrame, S->BeliefsScratch(), Written);
	FrameDecodeAlias(*S, std::span{S->Scratch.Reappearances}, BOut, DecodeBeliefsFrame, S->BeliefsScratch(), Written);
	FrameDecodeAlias(*S, std::span{S->Scratch.Transitions}, BOut, DecodeBeliefsFrame, S->BeliefsScratch(), Written);
	Require(DecodeBeliefsFrame(std::span{S->Wire}.first(Written), S->BeliefsScratch(), BOut) == ERuntimeStatus::Ready, "belief same-capacity disjoint decode control");
	auto BeliefBytes = std::as_writable_bytes(std::span{S->Scratch.Modes});
	Require(BeliefBytes.size() >= Written, "belief typed scratch holds wire");
	std::memcpy(BeliefBytes.data(), S->Wire.data(), Written);
	RejectedFrame(*S, BOut, [&] { return DecodeBeliefsFrame(std::span<const std::byte>{BeliefBytes}.first(Written), S->BeliefsScratch(), BOut); });
}
void Limits()
{
	auto S = Storage();
	Initialize(*S);
	auto A = AttentionFrame(*S, true);
	for (std::size_t Index = 0; Index < 128; ++Index)
	{
		auto& Track = S->Input.Tracks[Index];
		Track.ModeOffset = static_cast<std::uint32_t>(Index * 16);
		Track.ModeCount = 16;
		Track.ReappearanceOffset = static_cast<std::uint32_t>(Index * 16);
		Track.ReappearanceCount = 16;
	}
	auto B = BeliefsFrame(*S, true);
	std::size_t Measured = 0, Written = 0;
	Require(MeasureAttentionFrame(A, Measured) == ERuntimeStatus::Ready, "actual configured attention maximum measure");
	Require(EncodeAttentionFrame(A, std::span{S->Wire}.first(65536), Written) == ERuntimeStatus::Ready && Written == Measured, "actual configured attention maximum fits");
	FRuntimeAttentionFrame AOut;
	Require(DecodeAttentionFrame(std::span{S->Wire}.first(Written), S->AttentionScratch(), AOut) == ERuntimeStatus::Ready
		&& AOut.Admissions.size() == 512 && AOut.Reflex.size() == 128 && AOut.Cognitive.size() == 128, "complete attention maximum decode");
	std::size_t Again = 0;
	Require(EncodeAttentionFrame(AOut, S->Twin, Again) == ERuntimeStatus::Ready && Again == Written
		&& std::equal(S->Wire.begin(), S->Wire.begin() + Written, S->Twin.begin()), "attention maximum canonical bytes");
	std::printf("Attention configured maximum: %zu bytes\n", Written);
	Require(MeasureBeliefsFrame(B, Measured) == ERuntimeStatus::Ready, "configured belief cardinalities measure");
	Require(EncodeBeliefsFrame(B, std::span{S->Wire}.first(262144), Written) == ERuntimeStatus::Ready && Written == Measured, "configured belief cardinalities fit");
	FRuntimeBeliefsFrame BOut;
	Require(DecodeBeliefsFrame(std::span{S->Wire}.first(Written), S->BeliefsScratch(), BOut) == ERuntimeStatus::Ready
		&& BOut.Audiences.size() == 8 && BOut.Tracks.size() == 128 && BOut.Modes.size() == 2048
		&& BOut.Reappearances.size() == 2048 && BOut.Transitions.size() == 512, "complete belief cardinalities decode");
	Require(EncodeBeliefsFrame(BOut, S->Twin, Again) == ERuntimeStatus::Ready && Again == Written
		&& std::equal(S->Wire.begin(), S->Wire.begin() + Written, S->Twin.begin()), "belief maximum canonical bytes");
	std::printf("Beliefs configured maximum: %zu bytes\n", Written);
}
void Allocations()
{
	auto S = Storage();
	Initialize(*S);
	Require(Probe::Calibrate(), "ordinary and aligned allocation probe calibration");
	FRuntimeAttentionCommand AC, ACO;
	FRuntimeAttentionReply AR, ARO;
	FRuntimeBeliefsCommand BC, BCO;
	FRuntimeBeliefsReply BR, BRO;
	AR.Cue.Cognitive.Disposition = ECognitionDisposition::Ready;
	BR.Kind = ERuntimeBeliefsCommand::Common;
	BR.Common.Cue.Cognitive.Disposition = ECognitionDisposition::Cancelled;
	S->Input.Cognitive[0].Disposition = ECognitionDisposition::Unsupported;
	auto AF = AttentionFrame(*S);
	auto BF = BeliefsFrame(*S);
	FRuntimeAttentionFrame AFO;
	FRuntimeBeliefsFrame BFO;
	auto Run = [&]
	{
		std::size_t Count = 0;
		Require(EncodeAttentionCommand(AC, S->Wire, Count) == ERuntimeStatus::Ready, "hot attention command encode");
		Require(DecodeAttentionCommand(std::span{S->Wire}.first(Count), ACO) == ERuntimeStatus::Ready, "hot attention command decode");
		Require(EncodeAttentionReply(AR, S->Wire, Count) == ERuntimeStatus::Ready, "hot attention reply encode");
		Require(DecodeAttentionReply(std::span{S->Wire}.first(Count), ARO) == ERuntimeStatus::Ready
			&& ARO.Cue.Cognitive.Disposition == ECognitionDisposition::Ready, "hot attention reply decode");
		Require(MeasureAttentionFrame(AF, Count) == ERuntimeStatus::Ready, "hot attention measure");
		Require(EncodeAttentionFrame(AF, S->Wire, Count) == ERuntimeStatus::Ready, "hot attention frame encode");
		Require(DecodeAttentionFrame(std::span{S->Wire}.first(Count), S->AttentionScratch(), AFO) == ERuntimeStatus::Ready
			&& AFO.Cognitive[0].Disposition == ECognitionDisposition::Unsupported, "hot attention frame decode");
		Require(EncodeBeliefsCommand(BC, S->Wire, Count) == ERuntimeStatus::Ready, "hot belief command encode");
		Require(DecodeBeliefsCommand(std::span{S->Wire}.first(Count), BCO) == ERuntimeStatus::Ready, "hot belief command decode");
		Require(EncodeBeliefsReply(BR, S->Wire, Count) == ERuntimeStatus::Ready, "hot belief reply encode");
		Require(DecodeBeliefsReply(std::span{S->Wire}.first(Count), BRO) == ERuntimeStatus::Ready
			&& BRO.Common.Cue.Cognitive.Disposition == ECognitionDisposition::Cancelled, "hot belief reply decode");
		Require(MeasureBeliefsFrame(BF, Count) == ERuntimeStatus::Ready, "hot belief measure");
		Require(EncodeBeliefsFrame(BF, S->Wire, Count) == ERuntimeStatus::Ready, "hot belief frame encode");
		Require(DecodeBeliefsFrame(std::span{S->Wire}.first(Count), S->BeliefsScratch(), BFO) == ERuntimeStatus::Ready, "hot belief frame decode");
	};
	Run();
	Probe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Fail(0);
		for (unsigned Index = 0; Index < 16; ++Index)
		{
			Run();
		}
	}
	Require(Probe::End() == 0, "all public codec calls allocate zero ordinary/aligned bytes");
}
}
int main(int Argc, char** Argv)
{
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	if (Case == "commands") { Commands(); }
	else if (Case == "replies") { Replies(); }
	else if (Case == "frames") { Frames(); }
	else if (Case == "aliases") { Aliases(); }
	else if (Case == "limits") { Limits(); }
	else if (Case == "allocations") { Allocations(); }
	else { return 2; }
	std::puts("Cognition codec passed");
	return 0;
}
