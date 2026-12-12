#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace Nexus::RuntimeSupport
{
struct alignas(64) FAlignedValue
{
	std::uint32_t Value = 0;
};

class FSharedProbe
{
public:
	explicit FSharedProbe(std::uint32_t& InDestructions) noexcept
		: Destructions(InDestructions)
	{
	}
	~FSharedProbe() { ++Destructions; }

private:
	std::uint32_t& Destructions;
};

class FRuntimeSupportTest
{
public:
	[[nodiscard]] static bool Buffer() noexcept
	{
		FBuffer<FAlignedValue> Values;
		if (!Values.TryResize(2))
		{
			return false;
		}
		Values[0].Value = 15;
		{
			const FAllocationFailureScope Failure(0);
			if (Values.TryReserve(4))
			{
				return false;
			}
		}
		if (Values.size() != 2 || Values.capacity() != 2 || Values[0].Value != 15 || Values[1].Value != 0
			|| reinterpret_cast<std::uintptr_t>(Values.data()) % alignof(FAlignedValue) != 0)
		{
			return false;
		}
		if (!Values.TryReserve(4) || Values[0].Value != 15 || Values.TryReserve(Values.max_size() + 1))
		{
			return false;
		}
		Values.push_back(FAlignedValue{42});
		Values.erase(Values.begin() + 1, Values.begin() + 2);
		return Values.size() == 2 && Values.back().Value == 42;
	}

	[[nodiscard]] static bool Owners() noexcept
	{
		std::uint32_t Destructions = 0;
		{
			const FAllocationFailureScope Failure(0);
			if (TryMakeUnique<FSharedProbe>(Destructions) || TryMakeShared<FSharedProbe>(Destructions))
			{
				return false;
			}
		}
		TShared<FSharedProbe> First = TryMakeShared<FSharedProbe>(Destructions);
		if (!First.IsUnique() || TShared<FSharedProbe>{}.IsUnique())
		{
			return false;
		}
		TShared<const FSharedProbe> Retained = First;
		if (First.IsUnique() || Retained.IsUnique())
		{
			return false;
		}
		TUnique<FSharedProbe> Unique = TryMakeUnique<FSharedProbe>(Destructions);
		if (!First || !Unique || Retained.get() != First.get())
		{
			return false;
		}
		First.reset();
		if (Destructions != 0 || !Retained.IsUnique())
		{
			return false;
		}
		Retained.reset();
		Unique.reset();
		return Destructions == 2;
	}

	[[nodiscard]] static bool NonMovableBuffer() noexcept
	{
		FBuffer<std::atomic_uint> Values;
		return Values.TryResize(2) && !Values.TryReserve(4) && Values.size() == 2
			&& Values[0].load(std::memory_order_relaxed) == 0;
	}
};
}

int main()
{
	using Nexus::RuntimeSupport::FRuntimeSupportTest;
	return FRuntimeSupportTest::Buffer() && FRuntimeSupportTest::Owners() && FRuntimeSupportTest::NonMovableBuffer()
			 ? 0
			 : 1;
}
