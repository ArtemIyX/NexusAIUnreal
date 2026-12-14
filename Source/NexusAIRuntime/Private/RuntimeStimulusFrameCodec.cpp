#include "RuntimeStimulusWire.h"
#include <algorithm>

namespace Nexus::AIRuntime
{
namespace StimulusFrameCodecDetail
{
std::size_t SourceIndex(std::span<const FAgentSourceKey> Sources, FAgentSourceKey Source) noexcept
{
	for (std::size_t Index = 0; Index < Sources.size(); ++Index) { if (Sources[Index] == Source) { return Index; } }
	return Sources.size();
}
void Header(StimulusWire::FWriter& W, const FStimulusFrameView& V) noexcept
{
	W.Put(StimulusWire::FrameMagic, 4); W.Put(StimulusProtocolVersion, 2); W.Put(V.Tick, 8); W.Put(V.PublicationTimeUs, 8);
	W.Put(V.Stats.UnknownCategories, 8); W.Put(V.Stats.RepresentedInputs, 8); W.Put(V.Stats.Candidates, 4);
	W.Put(V.Stats.DroppedForEventCap, 4); W.Put(V.Stats.DroppedForByteCap, 4);
	W.Put(V.Sources.size(), 2); W.Put(V.Events.size(), 4); W.Put(V.Ambient.size(), 4);
}
struct FHeader
{
	FStimulusFrameView View;
	std::size_t Sources = 0, Events = 0, Ambient = 0;
};
FHeader ReadHeader(StimulusWire::FReader& R) noexcept
{
	FHeader H;
	if (R.Get(4) != StimulusWire::FrameMagic || R.Get(2) != StimulusProtocolVersion) { R.bValid = false; return H; }
	auto& V = H.View;
	V.Tick = R.Get(8); V.PublicationTimeUs = R.Get(8); V.Stats.UnknownCategories = R.Get(8); V.Stats.RepresentedInputs = R.Get(8);
	V.Stats.Candidates = static_cast<std::uint32_t>(R.Get(4)); V.Stats.DroppedForEventCap = static_cast<std::uint32_t>(R.Get(4));
	V.Stats.DroppedForByteCap = static_cast<std::uint32_t>(R.Get(4)); H.Sources = static_cast<std::size_t>(R.Get(2));
	H.Events = static_cast<std::size_t>(R.Get(4)); H.Ambient = static_cast<std::size_t>(R.Get(4)); return H;
}
bool ReadBody(StimulusWire::FReader& R, const FHeader& H, FStimulusFrameScratch Scratch, bool bWrite) noexcept
{
	std::array<FAgentSourceKey, 16> Sources;
	for (std::size_t Index = 0; Index < H.Sources; ++Index)
	{
		Sources[Index] = StimulusWire::ReadSource(R);
		if (!StimulusWire::ValidSource(Sources[Index]) || (Index != 0 && !StimulusWire::SourceBefore(Sources[Index - 1], Sources[Index]))) { return false; }
		if (bWrite) { Scratch.Sources[Index] = Sources[Index]; }
	}
	for (std::size_t Index = 0; Index < H.Events; ++Index)
	{
		const auto Source = R.Get(2); std::size_t PayloadBytes = 0;
		FStimulusFrameEvent Value;
		Value.EmissionTimeUs = R.Get(8); Value.Input = StimulusWire::ReadInput(R, PayloadBytes); Value.Input.Payload = R.Raw(PayloadBytes);
		if (!R.bValid || Source >= H.Sources || Value.Input.EmissionTick > H.View.Tick
			|| !StimulusWire::ValidInput(Value.Input, Value.EmissionTimeUs, H.View.PublicationTimeUs)) { return false; }
		Value.Source = Sources[static_cast<std::size_t>(Source)];
		if (bWrite) { Scratch.Events[Index] = Value; }
	}
	for (std::size_t Index = 0; Index < H.Ambient; ++Index)
	{
		const auto Source = R.Get(2);
		FStimulusFrameAmbient Value;
		Value.EmissionTimeUs = R.Get(8); Value.ControlOrdinal = R.Get(8);
		Value.Operation = static_cast<StimulusBus::EAmbientOperation>(R.Get(1)); Value.Value = StimulusWire::ReadAmbient(R);
		if (!R.bValid || Source >= H.Sources || Value.ControlOrdinal == 0 || Value.Operation > StimulusBus::EAmbientOperation::Stop
			|| Value.EmissionTimeUs > H.View.PublicationTimeUs || Value.Value.EmissionTick > H.View.Tick || !StimulusWire::ValidAmbient(Value.Value)) { return false; }
		Value.Source = Sources[static_cast<std::size_t>(Source)];
		if (bWrite) { Scratch.Ambient[Index] = Value; }
	}
	return R.Done();
}
}
ERuntimeStatus MeasureStimulusFrame(const FStimulusFrameView& V, std::size_t& OutBytes) noexcept
{
	if (V.Sources.size() > 16 || V.Events.size() > 4096 || V.Ambient.size() > 1024) { return ERuntimeStatus::InvalidConfiguration; }
	std::size_t Count = StimulusWire::FrameHeaderBytes + V.Sources.size() * 24 + V.Events.size() * StimulusWire::FrameEventBytes + V.Ambient.size() * StimulusWire::FrameAmbientBytes;
	if (Count > StimulusMaxFrameBytes) { return ERuntimeStatus::CapacityExceeded; }
	for (std::size_t Index = 0; Index < V.Sources.size(); ++Index)
	{
		if (!StimulusWire::ValidSource(V.Sources[Index]) || (Index != 0 && !StimulusWire::SourceBefore(V.Sources[Index - 1], V.Sources[Index]))) { return ERuntimeStatus::InvalidConfiguration; }
	}
	for (const auto& Event : V.Events)
	{
		if (StimulusFrameCodecDetail::SourceIndex(V.Sources, Event.Source) == V.Sources.size()
			|| Event.Input.EmissionTick > V.Tick || !StimulusWire::ValidInput(Event.Input, Event.EmissionTimeUs, V.PublicationTimeUs)) { return ERuntimeStatus::InvalidConfiguration; }
		if (Event.Input.Payload.size() > StimulusMaxFrameBytes - Count) { return ERuntimeStatus::CapacityExceeded; }
		Count += Event.Input.Payload.size();
	}
	for (const auto& Control : V.Ambient)
	{
		if (StimulusFrameCodecDetail::SourceIndex(V.Sources, Control.Source) == V.Sources.size()
			|| !StimulusWire::ValidAmbient(Control.Value) || Control.ControlOrdinal == 0 || Control.Value.EmissionTick > V.Tick
			|| Control.EmissionTimeUs > V.PublicationTimeUs || Control.Operation > StimulusBus::EAmbientOperation::Stop) { return ERuntimeStatus::InvalidConfiguration; }
	}
	OutBytes = Count; return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeStimulusFrame(const FStimulusFrameView& V, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	std::size_t Need = 0;
	const auto Status = MeasureStimulusFrame(V, Need);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	if (Bytes.size() < Need) { return ERuntimeStatus::CapacityExceeded; }
	const auto Output = Bytes.first(Need);
	if (StimulusWire::Overlap(Output, std::as_bytes(V.Sources)) || StimulusWire::Overlap(Output, std::as_bytes(V.Events))
		|| StimulusWire::Overlap(Output, std::as_bytes(V.Ambient))) { return ERuntimeStatus::InvalidConfiguration; }
	for (const auto& Event : V.Events) { if (StimulusWire::Overlap(Output, Event.Input.Payload)) { return ERuntimeStatus::InvalidConfiguration; } }
	StimulusWire::FWriter W{Bytes}; StimulusFrameCodecDetail::Header(W, V);
	for (auto Source : V.Sources) { StimulusWire::WriteSource(W, Source); }
	for (const auto& Event : V.Events)
	{
		W.Put(StimulusFrameCodecDetail::SourceIndex(V.Sources, Event.Source), 2); W.Put(Event.EmissionTimeUs, 8);
		StimulusWire::WriteInput(W, Event.Input); W.Raw(Event.Input.Payload);
	}
	for (const auto& Control : V.Ambient)
	{
		W.Put(StimulusFrameCodecDetail::SourceIndex(V.Sources, Control.Source), 2); W.Put(Control.EmissionTimeUs, 8);
		W.Put(Control.ControlOrdinal, 8); W.Put(static_cast<std::uint8_t>(Control.Operation), 1); StimulusWire::WriteAmbient(W, Control.Value);
	}
	OutWritten = Need; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeStimulusFrame(std::span<const std::byte> Bytes, FStimulusFrameScratch Scratch, FStimulusFrameView& Out) noexcept
{
	if (Bytes.size() > StimulusMaxFrameBytes) { return ERuntimeStatus::CapacityExceeded; }
	StimulusWire::FReader R{Bytes};
	const auto H = StimulusFrameCodecDetail::ReadHeader(R);
	if (!R.bValid || H.Sources > 16 || H.Events > 4096 || H.Ambient > 1024
		|| H.Sources * 24 + H.Events * StimulusWire::FrameEventBytes + H.Ambient * StimulusWire::FrameAmbientBytes > Bytes.size() - R.Offset
		|| !StimulusFrameCodecDetail::ReadBody(R, H, {}, false)) { return ERuntimeStatus::InvalidConfiguration; }
	if (Scratch.Sources.size() < H.Sources || Scratch.Events.size() < H.Events || Scratch.Ambient.size() < H.Ambient) { return ERuntimeStatus::CapacityExceeded; }
	const auto Sources = std::as_bytes(Scratch.Sources.first(H.Sources));
	const auto Events = std::as_bytes(Scratch.Events.first(H.Events));
	const auto Ambient = std::as_bytes(Scratch.Ambient.first(H.Ambient));
	if (StimulusWire::Overlap(Bytes, Sources) || StimulusWire::Overlap(Bytes, Events) || StimulusWire::Overlap(Bytes, Ambient)
		|| StimulusWire::Overlap(Sources, Events) || StimulusWire::Overlap(Sources, Ambient) || StimulusWire::Overlap(Events, Ambient)) { return ERuntimeStatus::InvalidConfiguration; }
	StimulusWire::FReader Commit{Bytes}; static_cast<void>(StimulusFrameCodecDetail::ReadHeader(Commit));
	static_cast<void>(StimulusFrameCodecDetail::ReadBody(Commit, H, Scratch, true));
	auto V = H.View; V.Sources = Scratch.Sources.first(H.Sources); V.Events = Scratch.Events.first(H.Events); V.Ambient = Scratch.Ambient.first(H.Ambient);
	Out = V; return ERuntimeStatus::Ready;
}
}
