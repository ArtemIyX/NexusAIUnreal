#include "Utility/UtilityDecisionCaptureCodec.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

namespace Nexus::Utility
{
namespace
{
constexpr std::uint32_t CaptureMagic = 0x50414355;
constexpr std::uint32_t CaptureVersion = 1;

FUtilityProfileError ValidateProfile(const FUtilityDecisionCapture& Capture) noexcept
{
	if (Capture.TargetCount > Capture.Targets.size() || Capture.CooldownCount > Capture.Cooldowns.size())
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	if (!Capture.Profile)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	const auto& Profile = Capture.Profile->GetCooked();
	const auto Schema = Profile.GetSchemaFingerprint();
	if (Capture.Agent.GetSchemaFingerprint() != Schema)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	for (const auto& Target : std::span{Capture.Targets}.first(Capture.TargetCount))
	{
		if (Target.bHasValidFacts && Target.ValidThrough >= Capture.Tick
			&& Target.Facts.GetSchemaFingerprint() != Schema)
		{
			return {EUtilityProfileStatus::InvalidLayout};
		}
	}
	const auto& Result = Capture.Result.Evaluation;
	switch (Result.Status)
	{
	case EUtilityResultStatus::NoChoice:
		return !Result.Selection && !Result.Failure && Capture.Result.Target == FUtilityTargetKey{}
			? FUtilityProfileError{} : FUtilityProfileError{EUtilityProfileStatus::InvalidSelection};
	case EUtilityResultStatus::Selected:
		break;
	case EUtilityResultStatus::InvalidRequest:
	default:
		return {EUtilityProfileStatus::InvalidSelection};
	}
	if (!Result.Selection || Result.Failure)
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	const auto& Selection = *Result.Selection;
	if (Selection.Reason < EUtilitySelectionReason::BestScore || Selection.Reason > EUtilitySelectionReason::SwitchMargin)
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	const auto* Option = Profile.FindOption(Selection.Key.OptionId);
	if (!Option)
	{
		return {EUtilityProfileStatus::InvalidOption, Selection.Key.OptionId};
	}
	const auto Buckets = Profile.GetBuckets();
	const auto Bucket = std::find_if(Buckets.begin(), Buckets.end(),
		[Option](const auto& Entry) { return Entry.Id == Option->BucketId; });
	if (Bucket == Buckets.end() || Selection.Rank != Bucket->Rank
		|| Selection.Key.SubjectId != Capture.Result.Target.Subject)
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	if (Option->Target == EUtilityTargetBinding::None)
	{
		return Capture.Result.Target == FUtilityTargetKey{} ? FUtilityProfileError{}
			: FUtilityProfileError{EUtilityProfileStatus::InvalidSelection};
	}
	for (const auto& Target : std::span{Capture.Targets}.first(Capture.TargetCount))
	{
		if (Target.Key == Capture.Result.Target && Target.Key.Subject != 0
			&& Target.bHasValidFacts && Target.ValidThrough >= Capture.Tick)
		{
			return {};
		}
	}
	return {EUtilityProfileStatus::InvalidSelection};
}
}

struct FUtilityDecisionCaptureCodec::FWire
{
	std::span<const std::byte> Input;
	std::span<std::byte> Output;
	std::span<const std::byte> ProfileBytes;
	std::size_t Offset = 0;
	std::size_t Position = 0;
	std::uint32_t ProfileId = 0;
	std::uint64_t Revision = 0;
	bool bRead = false;
	bool bValid = true;

	void Bytes(std::span<const std::byte> Source) noexcept
	{
		const std::size_t Begin = std::max(Position, Offset);
		const std::size_t End = std::min(Position + Source.size(), Offset + Output.size());
		if (Begin < End)
		{
			std::memcpy(Output.data() + Begin - Offset, Source.data() + Begin - Position, End - Begin);
		}
		Position += Source.size();
	}

	template <typename T> void UInt(T& Value) noexcept
	{
		if (bRead)
		{
			if (Position > Input.size() || sizeof(T) > Input.size() - Position)
			{
				bValid = false;
				return;
			}
			Value = 0;
			for (std::size_t Index = 0; Index < sizeof(T); ++Index)
			{
				Value |= static_cast<T>(std::to_integer<std::uint8_t>(Input[Position++])) << (Index * 8);
			}
		}
		else
		{
			std::array<std::byte, sizeof(T)> Encoded{};
			for (std::size_t Index = 0; Index < sizeof(T); ++Index)
			{
				Encoded[Index] = static_cast<std::byte>((Value >> (Index * 8)) & 0xFF);
			}
			Bytes(Encoded);
		}
	}

	void Flag(bool& Value) noexcept
	{
		std::uint8_t Encoded = Value ? 1 : 0;
		UInt(Encoded);
		bValid &= Encoded <= 1;
		if (bRead)
		{
			Value = Encoded != 0;
		}
	}

	void Double(double& Value) noexcept
	{
		auto Bits = std::bit_cast<std::uint64_t>(Value);
		UInt(Bits);
		if (bRead)
		{
			Value = std::bit_cast<double>(Bits);
		}
		bValid &= std::isfinite(Value);
	}

	void Key(FUtilityTargetKey& Value) noexcept
	{
		UInt(Value.Subject);
		UInt(Value.Generation);
		bValid &= (Value.Subject == 0) == (Value.Generation == 0);
	}

	void Snapshot(FUtilityFactSnapshot& Snapshot) noexcept
	{
		UInt(Snapshot.Schema);
		for (std::size_t Index = 0; Index < FUtilityProfileLimits::MaxFacts; ++Index)
		{
			std::uint8_t Flags = (Snapshot.Values[Index] ? 1 : 0) | (Snapshot.bIsExplicit[Index] ? 2 : 0);
			UInt(Flags);
			bValid &= Flags == 0 || Flags == 1 || Flags == 3;
			double Value = Snapshot.Values[Index].value_or(0.0);
			Double(Value);
			bValid &= (Flags & 1) != 0 || std::bit_cast<std::uint64_t>(Value) == 0;
			if (bRead)
			{
				Snapshot.Values[Index] = (Flags & 1) != 0 ? std::optional<double>{Value} : std::nullopt;
				Snapshot.bIsExplicit[Index] = (Flags & 2) != 0;
			}
		}
	}
};

FUtilityProfileError FUtilityDecisionCaptureCodec::Transfer(FWire& Wire, FUtilityDecisionCapture& Capture) noexcept
{
	std::uint32_t Magic = CaptureMagic;
	std::uint32_t Version = CaptureVersion;
	Wire.UInt(Magic);
	Wire.UInt(Version);
	if (!Wire.bValid || Magic != CaptureMagic || Version != CaptureVersion)
	{
		return {EUtilityProfileStatus::InvalidHeader};
	}
	if (!Wire.bRead)
	{
		if (!Capture.Profile)
		{
			return {EUtilityProfileStatus::InvalidLayout};
		}
		Wire.ProfileId = Capture.Profile->GetCooked().GetSettings().Id;
		Wire.Revision = Capture.Profile->GetCooked().GetRevision();
		Wire.ProfileBytes = Capture.Profile->GetCooked().GetBytes();
		if (Capture.Agent.GetSchemaFingerprint() != Capture.Profile->GetCooked().GetSchemaFingerprint())
		{
			return {EUtilityProfileStatus::InvalidLayout};
		}
	}
	Wire.UInt(Wire.ProfileId);
	Wire.UInt(Wire.Revision);
	std::uint32_t ProfileLength = static_cast<std::uint32_t>(Wire.ProfileBytes.size());
	Wire.UInt(ProfileLength);
	if (ProfileLength > FUtilityProfileLimits::MaxCookedBytes
		|| Capture.TargetCount > Capture.Targets.size() || Capture.CooldownCount > Capture.Cooldowns.size())
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	Wire.UInt(Capture.Tick);
	Wire.UInt(Capture.Seed);
	Wire.UInt(Capture.Current.Option);
	Wire.Key(Capture.Current.Target);
	Wire.UInt(Capture.Entered);
	Wire.Flag(Capture.bHasTargetFrame);
	std::uint32_t TargetCount = static_cast<std::uint32_t>(Capture.TargetCount);
	std::uint32_t CooldownCount = static_cast<std::uint32_t>(Capture.CooldownCount);
	Wire.UInt(TargetCount);
	Wire.UInt(CooldownCount);
	if (TargetCount > Capture.Targets.size() || CooldownCount > Capture.Cooldowns.size())
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	if (Wire.bRead)
	{
		Capture.TargetCount = TargetCount;
		Capture.CooldownCount = CooldownCount;
	}
	Wire.Snapshot(Capture.Agent);
	FUtilitySubjectId PreviousSubject = 0;
	for (auto& Target : std::span{Capture.Targets}.first(TargetCount))
	{
		Wire.Key(Target.Key);
		Wire.UInt(Target.ValidThrough);
		Wire.Flag(Target.bHasValidFacts);
		Wire.Snapshot(Target.Facts);
		Wire.bValid &= Target.Key.Subject > PreviousSubject;
		PreviousSubject = Target.Key.Subject;
	}
	for (auto& Cooldown : std::span{Capture.Cooldowns}.first(CooldownCount))
	{
		Wire.UInt(Cooldown.Option);
		Wire.UInt(Cooldown.Until);
		Wire.bValid &= Cooldown.Option != 0;
	}
	auto& Result = Capture.Result.Evaluation;
	std::uint8_t Status = static_cast<std::uint8_t>(Result.Status);
	Wire.UInt(Status);
	bool bHasSelection = Result.Selection.has_value();
	Wire.Flag(bHasSelection);
	if (Wire.bRead)
	{
		Result.Status = static_cast<EUtilityResultStatus>(Status);
		if (bHasSelection)
		{
			Result.Selection.emplace();
		}
	}
	if (Status > static_cast<std::uint8_t>(EUtilityResultStatus::Selected)
		|| (Status == static_cast<std::uint8_t>(EUtilityResultStatus::Selected)) != bHasSelection || Result.Failure)
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	if (bHasSelection)
	{
		auto& Selection = *Result.Selection;
		Wire.UInt(Selection.Key.OptionId);
		Wire.UInt(Selection.Key.SubjectId);
		Wire.UInt(Selection.Rank);
		Wire.Double(Selection.AdjustedScore);
		std::uint8_t Reason = static_cast<std::uint8_t>(Selection.Reason);
		Wire.UInt(Reason);
		if (Reason > static_cast<std::uint8_t>(EUtilitySelectionReason::SwitchMargin) || Selection.Key.OptionId == 0)
		{
			return {EUtilityProfileStatus::InvalidSelection};
		}
		if (Wire.bRead)
		{
			Selection.Reason = static_cast<EUtilitySelectionReason>(Reason);
		}
	}
	Wire.Key(Capture.Result.Target);
	Wire.bValid &= !bHasSelection || Result.Selection->Key.SubjectId == Capture.Result.Target.Subject;
	if (!Wire.bValid)
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}
	if (Wire.bRead)
	{
		if (Wire.Position > Wire.Input.size() || ProfileLength != Wire.Input.size() - Wire.Position)
		{
			return {EUtilityProfileStatus::InvalidBytes};
		}
		Wire.ProfileBytes = Wire.Input.subspan(Wire.Position, ProfileLength);
		Wire.Position += ProfileLength;
	}
	else
	{
		Wire.Bytes(Wire.ProfileBytes);
	}
	return {};
}

FUtilityProfileError FUtilityDecisionCaptureCodec::Measure(const FUtilityDecisionCapture& Capture,
	std::size_t& OutBytes) noexcept
{
	if (const auto Error = ValidateProfile(Capture))
	{
		return Error;
	}
	FWire Wire;
	// Encoding only reads capture fields; the same field walk validates a cold decode candidate.
	if (const auto Error = Transfer(Wire, const_cast<FUtilityDecisionCapture&>(Capture)))
	{
		return Error;
	}
	if (Wire.Position > MaxEncodedBytes)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	OutBytes = Wire.Position;
	return {};
}

FUtilityProfileError FUtilityDecisionCaptureCodec::Write(const FUtilityDecisionCapture& Capture,
	std::span<std::byte> Out, std::size_t& OutWritten) noexcept
{
	std::size_t Size = 0;
	if (const auto Error = Measure(Capture, Size))
	{
		return Error;
	}
	if (Out.size() < Size)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	return WriteRange(Capture, 0, Out.first(Size), OutWritten);
}

FUtilityProfileError FUtilityDecisionCaptureCodec::WriteRange(const FUtilityDecisionCapture& Capture,
	std::size_t Offset, std::span<std::byte> Out, std::size_t& OutWritten) noexcept
{
	std::size_t Size = 0;
	if (const auto Error = Measure(Capture, Size))
	{
		return Error;
	}
	if (Offset > Size)
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}
	const std::size_t Count = std::min(Out.size(), Size - Offset);
	FWire Wire{.Output = Out.first(Count), .Offset = Offset};
	if (const auto Error = Transfer(Wire, const_cast<FUtilityDecisionCapture&>(Capture)))
	{
		return Error;
	}
	OutWritten = Count;
	return {};
}

FUtilityProfileError FUtilityDecisionCaptureCodec::LoadScalar(std::span<const std::byte> Bytes,
	FUtilityDecisionCapture& OutCapture) noexcept
{
	if (Bytes.size() > MaxEncodedBytes)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	FUtilityDecisionCapture Candidate;
	FWire Wire{.Input = Bytes, .bRead = true};
	if (const auto Error = Transfer(Wire, Candidate))
	{
		return Error;
	}
	if (const auto Error = FUtilityRuntimeProfile::LoadScalar(Wire.ProfileBytes, Candidate.Profile))
	{
		return Error;
	}
	const auto& Cooked = Candidate.Profile->GetCooked();
	if (Cooked.GetSettings().Id != Wire.ProfileId || Cooked.GetRevision() != Wire.Revision
		|| Candidate.Agent.GetSchemaFingerprint() != Cooked.GetSchemaFingerprint())
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (const auto Error = ValidateProfile(Candidate))
	{
		return Error;
	}
	OutCapture = std::move(Candidate);
	return {};
}
}
