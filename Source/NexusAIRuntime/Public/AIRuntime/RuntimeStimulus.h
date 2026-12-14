#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeTypes.h"
#include "AIRuntime/RuntimeAgents.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusVector.h"
#include "StimulusBus/Data/Structs/StimulusFrameStats.h"
#include "StimulusBus/Data/Enums/EAmbientOperation.h"
#include <array>
#include <span>

namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t StimulusStageId = 3;
inline constexpr std::uint32_t StimulusCommandSchema = 300, StimulusReplySchema = 301, StimulusFrameSchema = 302;
inline constexpr std::size_t StimulusMaxFrameBytes = 65536, StimulusFrameChunkBytes = 1024;
struct FRuntimeStimulusConfig
{
	bool bEnabled = false;
	std::uint32_t MaxSources = 4, MaxEmittersPerSource = 16, MaxEventsPerSource = 64, MaxPayloadBytesPerSource = 8192;
	std::uint32_t MaxAmbientKeysPerSource = 16, MaxAmbientControlsPerSource = 16;
	std::uint32_t MaxFrameEvents = 256, MaxFramePayloadBytes = 32768, MaxFrameAmbientControls = 64, MaxOutputEvents = 256;
	std::uint32_t RecentInputs = 4096, RecentPayloadBytes = 512 * 1024, MaxInputAgeTicks = 140;
	std::uint32_t MaxFramePins = 8, MaxPinsPerSource = 2, PinLifetimeTicks = 700, MaxFrameBytes = StimulusMaxFrameBytes;
	std::uint64_t MaxReservedBytes = 16ULL * 1024 * 1024;
	std::array<StimulusBus::FStimulusCategory, 256> Categories{};
	std::uint32_t CategoryCount = 0;
	NEXUSAIRUNTIME_API bool operator==(const FRuntimeStimulusConfig& Other) const noexcept;
};
struct FRuntimeStimulusSeeds
{
	std::uint64_t NextFramePin = 1, NextAmbientControl = 1;
	bool operator==(const FRuntimeStimulusSeeds&) const = default;
};
struct FStimulusLogicalKey
{
	FAgentSourceKey Source;
	std::uint64_t Emitter = 0, Generation = 0, Sequence = 0;
	bool operator==(const FStimulusLogicalKey&) const = default;
};
struct FRuntimeStimulusInput
{
	std::uint64_t Emitter = 0, Generation = 0, Sequence = 0, EmissionTick = 0;
	StimulusBus::FStimulusCategoryId Category = 0;
	StimulusBus::EStimulusKind Kind = StimulusBus::EStimulusKind::Sound;
	StimulusBus::FStimulusFlags Flags = 0;
	StimulusBus::FStimulusVector Position, Direction;
	float Strength = 0;
	std::uint32_t Count = 1, RoomId = 0;
	std::span<const std::byte> Payload;
};
struct FRuntimeStimulusAmbient
{
	std::uint64_t Id = 0, Generation = 0, Sequence = 0, EmissionTick = 0;
	StimulusBus::FStimulusCategoryId Category = 0;
	StimulusBus::FStimulusVector Position;
	float Strength = 0, Radius = 0;
	std::uint32_t RoomId = 0;
};
struct FStimulusFrameEvent
{
	FAgentSourceKey Source;
	FRuntimeStimulusInput Input;
	std::uint64_t EmissionTimeUs = 0;
};
struct FStimulusFrameAmbient
{
	FAgentSourceKey Source;
	FRuntimeStimulusAmbient Value;
	StimulusBus::EAmbientOperation Operation = StimulusBus::EAmbientOperation::Start;
	std::uint64_t EmissionTimeUs = 0, ControlOrdinal = 0;
};
struct FStimulusFrameView
{
	std::uint64_t Tick = 0, PublicationTimeUs = 0;
	StimulusBus::FStimulusFrameStats Stats;
	std::span<const FAgentSourceKey> Sources;
	std::span<const FStimulusFrameEvent> Events;
	std::span<const FStimulusFrameAmbient> Ambient;
};
struct FStimulusFrameScratch
{
	std::span<FAgentSourceKey> Sources;
	std::span<FStimulusFrameEvent> Events;
	std::span<FStimulusFrameAmbient> Ambient;
};
enum class EStimulusCommand : std::uint8_t
{
	Emit, StartAmbient, StopAmbient, ReplaceAmbient, ReconcileAmbientSnapshot, PinFrame, ReadFrameChunk, ReleaseFrame, ReadCounters
};
enum class EStimulusDisposition : std::uint8_t
{
	Selected, Dropped, Duplicate, Stale, Conflict, Invalid, Capacity, Closed, DesiredRecorded, Visible,
	Ready, UnknownFrame, StalePin, Expired, IdentityExhausted
};
struct FStimulusFramePin
{
	std::uint64_t Ordinal = 0, FrameTick = 0;
	bool operator==(const FStimulusFramePin&) const = default;
};
struct FStimulusCounters
{
	std::uint64_t Selected = 0, Dropped = 0, Duplicates = 0, Stale = 0, Conflicts = 0, Invalid = 0, Capacity = 0;
	bool operator==(const FStimulusCounters&) const = default;
};
struct FStimulusCommandView
{
	EStimulusCommand Kind = EStimulusCommand::ReadCounters;
	FRuntimeStimulusInput Event;
	FRuntimeStimulusAmbient Ambient, Replacement;
	std::span<const FRuntimeStimulusAmbient> Desired;
	std::uint64_t SnapshotSequence = 0, FrameTick = 0;
	FStimulusFramePin Pin;
	std::uint32_t Offset = 0;
	std::uint16_t Length = 0;
};
struct FStimulusCommandReply
{
	EStimulusCommand Kind = EStimulusCommand::ReadCounters;
	EStimulusDisposition Disposition = EStimulusDisposition::Invalid;
	std::uint64_t Tick = 0;
	FStimulusFramePin Pin;
	FStimulusCounters Counters;
	std::uint32_t TotalBytes = 0, Offset = 0;
	std::span<const std::byte> Chunk;
	// Visibility describes this source's current authoritative desired table.
	bool bDesiredVisible = false;
};
}
