#pragma once
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Data/Structs/StimulusInput.h"
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::AIRuntime::StimulusWire
{
inline constexpr std::uint32_t CommandMagic = 0x31544353, ReplyMagic = 0x31545253, FrameMagic = 0x31465453;
inline constexpr std::size_t EventBytes = 76, AmbientBytes = 58, FrameEventBytes = 86, FrameAmbientBytes = 77;
inline constexpr std::size_t FrameHeaderBytes = 60, ReplyHeaderBytes = 99;
struct FWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	void Put(std::uint64_t Value, std::size_t Width) noexcept
	{
		for (std::size_t Index = 0; Index < Width; ++Index) { Bytes[Offset++] = std::byte((Value >> (8 * Index)) & 255); }
	}
	void Real(float Value) noexcept { Put(std::bit_cast<std::uint32_t>(Value), 4); }
	void Vector(StimulusBus::FStimulusVector Value) noexcept { Real(Value.X); Real(Value.Y); Real(Value.Z); }
	void Raw(std::span<const std::byte> Value) noexcept { for (auto Byte : Value) { Bytes[Offset++] = Byte; } }
};
struct FReader
{
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;
	bool bValid = true;
	std::uint64_t Get(std::size_t Width) noexcept
	{
		if (Width > Bytes.size() - Offset) { bValid = false; return 0; }
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < Width; ++Index) { Value |= std::uint64_t(std::to_integer<unsigned>(Bytes[Offset++])) << (8 * Index); }
		return Value;
	}
	float Real() noexcept { return std::bit_cast<float>(static_cast<std::uint32_t>(Get(4))); }
	StimulusBus::FStimulusVector Vector() noexcept { const auto X = Real(), Y = Real(), Z = Real(); return {X, Y, Z}; }
	std::span<const std::byte> Raw(std::size_t Count) noexcept
	{
		if (Count > Bytes.size() - Offset) { bValid = false; return {}; }
		const auto Value = Bytes.subspan(Offset, Count); Offset += Count; return Value;
	}
	bool Done() const noexcept { return bValid && Offset == Bytes.size(); }
};
inline bool SourceBefore(FAgentSourceKey A, FAgentSourceKey B) noexcept
{
	if (A.Id != B.Id) { return A.Id < B.Id; }
	if (A.Generation != B.Generation) { return A.Generation < B.Generation; }
	return A.Connection < B.Connection;
}
inline bool ValidSource(FAgentSourceKey Value) noexcept { return Value.Id != 0 && Value.Generation != 0 && Value.Connection != 0; }
inline void WriteSource(FWriter& W, FAgentSourceKey Value) noexcept { W.Put(Value.Id, 8); W.Put(Value.Generation, 8); W.Put(Value.Connection, 8); }
inline FAgentSourceKey ReadSource(FReader& R) noexcept { const auto Id = R.Get(8), Generation = R.Get(8), Connection = R.Get(8); return {Id, Generation, Connection}; }
inline void WriteInput(FWriter& W, const FRuntimeStimulusInput& Value) noexcept
{
	W.Put(Value.Emitter, 8); W.Put(Value.Generation, 8); W.Put(Value.Sequence, 8); W.Put(Value.EmissionTick, 8);
	W.Put(Value.Category, 2); W.Put(static_cast<std::uint8_t>(Value.Kind), 1); W.Put(Value.Flags, 1);
	W.Vector(Value.Position); W.Vector(Value.Direction); W.Real(Value.Strength);
	W.Put(Value.Count, 4); W.Put(Value.RoomId, 4); W.Put(Value.Payload.size(), 4);
}
inline FRuntimeStimulusInput ReadInput(FReader& R, std::size_t& OutPayload) noexcept
{
	FRuntimeStimulusInput Value;
	Value.Emitter = R.Get(8); Value.Generation = R.Get(8); Value.Sequence = R.Get(8); Value.EmissionTick = R.Get(8);
	Value.Category = static_cast<std::uint16_t>(R.Get(2)); Value.Kind = static_cast<StimulusBus::EStimulusKind>(R.Get(1));
	Value.Flags = static_cast<std::uint8_t>(R.Get(1)); Value.Position = R.Vector(); Value.Direction = R.Vector(); Value.Strength = R.Real();
	Value.Count = static_cast<std::uint32_t>(R.Get(4)); Value.RoomId = static_cast<std::uint32_t>(R.Get(4));
	OutPayload = static_cast<std::size_t>(R.Get(4)); return Value;
}
inline void WriteAmbient(FWriter& W, const FRuntimeStimulusAmbient& Value) noexcept
{
	W.Put(Value.Id, 8); W.Put(Value.Generation, 8); W.Put(Value.Sequence, 8); W.Put(Value.EmissionTick, 8); W.Put(Value.Category, 2);
	W.Vector(Value.Position); W.Real(Value.Strength); W.Real(Value.Radius); W.Put(Value.RoomId, 4);
}
inline FRuntimeStimulusAmbient ReadAmbient(FReader& R) noexcept
{
	FRuntimeStimulusAmbient Value;
	Value.Id = R.Get(8); Value.Generation = R.Get(8); Value.Sequence = R.Get(8); Value.EmissionTick = R.Get(8);
	Value.Category = static_cast<std::uint16_t>(R.Get(2)); Value.Position = R.Vector(); Value.Strength = R.Real(); Value.Radius = R.Real();
	Value.RoomId = static_cast<std::uint32_t>(R.Get(4)); return Value;
}
inline bool ValidInput(const FRuntimeStimulusInput& Value, std::uint64_t EmissionUs = 0, std::uint64_t PublicationUs = 0) noexcept
{
	if (Value.Emitter == 0 || Value.Generation == 0 || Value.Sequence == 0 || Value.Payload.size() > StimulusMaxFrameBytes) { return false; }
	StimulusBus::FStimulusInput Domain;
	Domain.Key = {EmissionUs, {0, 1}, Value.Category, 1, 1}; Domain.Position = Value.Position; Domain.Direction = Value.Direction;
	Domain.RoomId = Value.RoomId; Domain.Strength = Value.Strength; Domain.Count = Value.Count; Domain.Kind = Value.Kind; Domain.Flags = Value.Flags;
	return StimulusBus::FStimulusBus::ValidateInput(Domain, PublicationUs, {}) != StimulusBus::EStimulusStatus::InvalidInput;
}
inline bool ValidAmbient(const FRuntimeStimulusAmbient& Value) noexcept
{
	return Value.Id != 0 && Value.Generation != 0 && Value.Sequence != 0 && Value.Category != 0
		&& std::isfinite(Value.Position.X) && std::isfinite(Value.Position.Y) && std::isfinite(Value.Position.Z)
		&& std::isfinite(Value.Strength) && std::isfinite(Value.Radius) && Value.Radius >= 0;
}
inline bool Overlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty()) { return false; }
	const auto First = reinterpret_cast<std::uintptr_t>(A.data()), Second = reinterpret_cast<std::uintptr_t>(B.data());
	return First <= Second ? Second - First < A.size() : First - Second < B.size();
}
inline void WriteCounters(FWriter& W, const FStimulusCounters& V) noexcept
{
	W.Put(V.Selected, 8); W.Put(V.Dropped, 8); W.Put(V.Duplicates, 8); W.Put(V.Stale, 8); W.Put(V.Conflicts, 8); W.Put(V.Invalid, 8); W.Put(V.Capacity, 8);
}
inline FStimulusCounters ReadCounters(FReader& R) noexcept
{
	FStimulusCounters V;
	V.Selected = R.Get(8); V.Dropped = R.Get(8); V.Duplicates = R.Get(8); V.Stale = R.Get(8);
	V.Conflicts = R.Get(8); V.Invalid = R.Get(8); V.Capacity = R.Get(8); return V;
}
}
