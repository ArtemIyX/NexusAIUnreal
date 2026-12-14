#pragma once

#include "AITransport/SpscChannel.h"

namespace Nexus::AITransport
{
struct FSnapshotConfig
{
	// The current publication owns a pin, so one slot permits one publication until close/reset.
	std::uint32_t Slots = 3;
	std::size_t MaxBytes = 1024 * 1024;
	std::uint32_t MaxLeases = 128;
	std::size_t MaxReservedBytes = 4 * 1024 * 1024;
};

// Identity only. A key never keeps bytes alive; retain a moved or explicitly cloned lease instead.
struct FSnapshotKey
{
	std::uint64_t Pool = 0;
	std::uint64_t Revision = 0;
	std::uint32_t Slot = 0;
	bool operator==(const FSnapshotKey&) const = default;
};
}
