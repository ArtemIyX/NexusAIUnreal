#pragma once
#include <cstddef>
#include <cstdint>

namespace Nexus::AITransport
{
struct FRequestLimits
{
	std::uint32_t MaxOutstanding = 16;
	std::uint32_t RequestQueueSlots = 16;
	std::uint32_t CancelQueueSlots = 16;
	std::uint32_t TraceRecords = 32;
	std::size_t MaxRequestBytes = 4096;
	std::size_t MaxReplyBytes = 4096;
	std::size_t MaxSnapshotBytes = 65536;
	std::size_t MaxReservedBytes = 16 * 1024 * 1024;
	// Lifetime clone operations per accepted snapshot, reserved before publication. Range 0..64.
	std::uint32_t InputSnapshotClones = 2;
};
}
