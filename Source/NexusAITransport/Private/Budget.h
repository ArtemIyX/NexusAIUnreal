#pragma once

#include "AITransport/SpscChannel.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace Nexus::AITransport::Detail
{
struct Budget
{
	Size RemainingBytes;
	FChannelCapacity cost;

	explicit Budget(Size Limit)
		: RemainingBytes((std::min)(Limit, static_cast<Size>((std::numeric_limits<std::ptrdiff_t>::max)())))
	{
	}

	bool add(Size Bytes, Size Count = 1, Size Allocations = 1)
	{
		if (Count == 0)
		{
			return true;
		}
		if (Bytes > RemainingBytes / Count)
		{
			return false;
		}
		const Size Reserved = Bytes * Count;
		RemainingBytes -= Reserved;
		cost.ReservedBytes += Reserved;
		cost.AllocationCount += Allocations;
		return true;
	}

	bool duplex(FChannelCapacity Capacity, Size Pairs)
	{
		return add(Capacity.ReservedBytes, Pairs * 2, Capacity.AllocationCount * Pairs * 2);
	}
};

template <typename MessageType> void Fill(MessageType& Message, ByteView Payload) noexcept
{
	Message.PayloadBytes = static_cast<U32>(Payload.size());
	if (!Payload.empty())
	{
		std::memcpy(Message.Payload.data(), Payload.data(), Payload.size());
	}
}
}
