#include "ConditionBundleCodec.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::ConditionVM
{
namespace ConditionBundleCodecDetail
{
void FWriter::Put(std::uint64_t Value, unsigned Width) noexcept
{
	for (unsigned Index = 0; Index < Width; ++Index) { Bytes[Offset++] = std::byte((Value >> (8 * Index)) & 255); }
}
void FWriter::Raw(std::span<const std::byte> Value) noexcept { std::copy(Value.begin(), Value.end(), Bytes.begin() + Offset); Offset += Value.size(); }
bool ValidLimits(const FConditionBundleLimits& L) noexcept
{
	return L.MaxFieldsPerLayout != 0 && L.MaxFieldsPerLayout <= ConditionBundleMaxFieldsPerLayout && L.MaxPrograms <= ConditionBundleMaxPrograms
		&& L.MaxAgentBytes <= UINT16_MAX && L.MaxSquadBytes <= UINT16_MAX && L.MaxCanonicalBytes >= HeaderBytes && L.MaxCanonicalBytes <= UINT32_MAX
		&& L.MaxPreparedBytes <= static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
}
struct FReader
{
	std::span<const std::byte> Bytes; std::size_t Offset = 0; bool Valid = true;
	std::uint64_t Get(unsigned Width) noexcept
	{
		if (Width > Bytes.size() - Offset) { Valid = false; return 0; }
		std::uint64_t Value = 0;
		for (unsigned Index = 0; Index < Width; ++Index) { Value |= std::uint64_t(std::to_integer<unsigned>(Bytes[Offset++])) << (8 * Index); }
		return Value;
	}
	std::span<const std::byte> Raw(std::size_t Size) noexcept
	{
		if (Size > Bytes.size() - Offset) { Valid = false; return {}; }
		const auto Value = Bytes.subspan(Offset, Size); Offset += Size; return Value;
	}
};
FConditionBundleDiagnostic Failure(EConditionBundleStatus Status) noexcept { FConditionBundleDiagnostic D; D.Status = Status; return D; }
std::uint32_t DefaultBits(const Blackboard::FBlackboardKeyMetadata& F) noexcept
{
	switch (F.Type)
	{
	case Blackboard::EBlackboardValueType::Bool: return std::get<bool>(F.DefaultValue) ? 1 : 0;
	case Blackboard::EBlackboardValueType::Int32: return std::bit_cast<std::uint32_t>(std::get<std::int32_t>(F.DefaultValue));
	case Blackboard::EBlackboardValueType::Float32: return std::bit_cast<std::uint32_t>(std::get<float>(F.DefaultValue));
	}
	return 0;
}
std::size_t LayoutBytes(const Blackboard::FBlackboardLayout& Layout) noexcept
{
	std::size_t Bytes = 0; for (const auto& F : Layout.GetKeys()) { Bytes += FieldBytes + F.Name.size(); } return Bytes;
}
void WriteLayout(FWriter& W, const Blackboard::FBlackboardLayout& Layout) noexcept
{
	for (const auto& F : Layout.GetKeys())
	{
		W.Put(F.Name.size(), 2); W.Put(static_cast<std::uint8_t>(F.Type), 1); W.Put(F.Writer, 1); W.Put(DefaultBits(F), 4);
		W.Raw(std::as_bytes(std::span{F.Name.data(), F.Name.size()}));
	}
}
bool ReadFields(FReader& R, std::span<Blackboard::FBlackboardKeyDefinition> Fields, std::size_t& Names, const FConditionBundleLimits& Limits) noexcept
{
	for (auto& F : Fields)
	{
		const auto Size = R.Get(2); F.Type = static_cast<Blackboard::EBlackboardValueType>(R.Get(1)); F.Writer = static_cast<Blackboard::FBlackboardWriterId>(R.Get(1));
		const auto Bits = static_cast<std::uint32_t>(R.Get(4));
		if (Names > Limits.MaxNameBytes || Size > Limits.MaxNameBytes - Names) { return false; }
		Names += static_cast<std::size_t>(Size);
		const auto Name = R.Raw(static_cast<std::size_t>(Size)); F.Name = {reinterpret_cast<const char*>(Name.data()), Name.size()};
		switch (F.Type)
		{
		case Blackboard::EBlackboardValueType::Bool: if (Bits > 1) { return false; } F.DefaultValue = Bits != 0; break;
		case Blackboard::EBlackboardValueType::Int32: F.DefaultValue = std::bit_cast<std::int32_t>(Bits); break;
		case Blackboard::EBlackboardValueType::Float32:
		{
			const auto V = std::bit_cast<float>(Bits); if (!std::isfinite(V)) { return false; } F.DefaultValue = V; break;
		}
		default: return false;
		}
		if (!R.Valid) { return false; }
	}
	return R.Valid && R.Offset == R.Bytes.size();
}
FConditionBundleDiagnostic Read(std::span<const std::byte> Bytes, const FConditionBundleLimits& Limits, FDecoded& Out) noexcept
{
	if (!ValidLimits(Limits)) { return Failure(EConditionBundleStatus::InvalidConfiguration); }
	if (Bytes.size() < HeaderBytes || Bytes.size() > Limits.MaxCanonicalBytes) { return Failure(EConditionBundleStatus::CorruptData); }
	FReader R{Bytes};
	if (R.Get(4) != Magic) { return Failure(EConditionBundleStatus::CorruptData); }
	if (R.Get(2) != ConditionBundleFormatVersion) { return Failure(EConditionBundleStatus::UnsupportedVersion); }
	if (R.Get(2) != 0 || R.Get(4) != Bytes.size()) { return Failure(EConditionBundleStatus::CorruptData); }
	FDecoded Candidate; Candidate.Key.Id = R.Get(8); Candidate.Key.Revision = R.Get(8);
	if (R.Get(2) != Blackboard::FBlackboardAbi::Version || R.Get(2) != FConditionAbi::Version) { return Failure(EConditionBundleStatus::UnsupportedVersion); }
	Candidate.AgentCount = static_cast<std::size_t>(R.Get(2)); Candidate.SquadCount = static_cast<std::size_t>(R.Get(2)); Candidate.ProgramCount = static_cast<std::size_t>(R.Get(2));
	if (R.Get(2) != 0 || Candidate.AgentCount > Limits.MaxFieldsPerLayout || Candidate.SquadCount > Limits.MaxFieldsPerLayout || Candidate.ProgramCount > Limits.MaxPrograms) { return Failure(EConditionBundleStatus::CorruptData); }
	const auto AgentStride = R.Get(2), SquadStride = R.Get(2);
	static_cast<void>(R.Get(4)); static_cast<void>(R.Get(4));
	const auto AgentBytes = static_cast<std::size_t>(R.Get(4)), SquadBytes = static_cast<std::size_t>(R.Get(4)), ProgramSectionBytes = static_cast<std::size_t>(R.Get(4));
	if (!R.Valid || AgentStride > Limits.MaxAgentBytes || SquadStride > Limits.MaxSquadBytes) { return Failure(EConditionBundleStatus::CorruptData); }
	const auto Agent = R.Raw(AgentBytes), Squad = R.Raw(SquadBytes), Programs = R.Raw(ProgramSectionBytes);
	if (!R.Valid || R.Offset != Bytes.size()) { return Failure(EConditionBundleStatus::CorruptData); }
	FReader AR{Agent}, SR{Squad}, PR{Programs}; std::size_t Names = 0;
	if (!ReadFields(AR, std::span{Candidate.Agent}.first(Candidate.AgentCount), Names, Limits)
		|| !ReadFields(SR, std::span{Candidate.Squad}.first(Candidate.SquadCount), Names, Limits)) { return Failure(EConditionBundleStatus::CorruptData); }
	std::uint64_t Previous = 0;
	for (std::size_t Index = 0; Index < Candidate.ProgramCount; ++Index)
	{
		auto& P = Candidate.Programs[Index]; P.Id = PR.Get(8); P.Definition.Version = static_cast<FConditionAbiVersion>(PR.Get(2));
		P.Definition.ResultKind = static_cast<EConditionResultKind>(PR.Get(1));
		const auto Flags = PR.Get(1); const auto AgentHash = static_cast<Blackboard::FBlackboardLayoutHash>(PR.Get(4));
		const auto SquadHash = static_cast<Blackboard::FBlackboardLayoutHash>(PR.Get(4)); const auto Length = static_cast<std::size_t>(PR.Get(4));
		if (!PR.Valid || P.Id == 0 || P.Id <= Previous || Flags > 3 || ((Flags & 1) == 0 && AgentHash != 0) || ((Flags & 2) == 0 && SquadHash != 0)
			|| Length > FConditionAbi::MaxBytecodeBytes) { return Failure(EConditionBundleStatus::CorruptData); }
		if ((Flags & 1) != 0) { P.Definition.AgentHash = AgentHash; }
		if ((Flags & 2) != 0) { P.Definition.SquadHash = SquadHash; }
		P.Definition.Bytes = PR.Raw(Length); Previous = P.Id;
	}
	if (!PR.Valid || PR.Offset != Programs.size()) { return Failure(EConditionBundleStatus::CorruptData); }
	Out = Candidate; return {};
}
}
FConditionBundleDiagnostic FConditionBundle::MeasureCanonical(std::span<const std::byte> Bytes, const FConditionBundleLimits& Limits, FConditionBundleCapacity& Out) noexcept
{
	ConditionBundleCodecDetail::FDecoded Input;
	const auto Read = ConditionBundleCodecDetail::Read(Bytes, Limits, Input);
	return Read.Status == EConditionBundleStatus::Ready ? Measure(Input.View(), Limits, Out) : Read;
}
FConditionBundleDiagnostic FConditionBundle::Decode(std::span<const std::byte> Bytes, const FConditionBundleLimits& Limits, FConditionBundleLease& Out) noexcept
{
	ConditionBundleCodecDetail::FDecoded Input;
	const auto Read = ConditionBundleCodecDetail::Read(Bytes, Limits, Input);
	if (Read.Status != EConditionBundleStatus::Ready) { return Read; }
	FConditionBundleLease Candidate;
	const auto Status = Prepare(Input.View(), Limits, Candidate);
	if (Status.Status != EConditionBundleStatus::Ready) { return Status; }
	const auto Canonical = Candidate->GetCanonicalBytes();
	if (!std::equal(Bytes.begin(), Bytes.end(), Canonical.begin(), Canonical.end())) { return ConditionBundleCodecDetail::Failure(EConditionBundleStatus::CorruptData); }
	Out = std::move(Candidate); return {};
}
}
