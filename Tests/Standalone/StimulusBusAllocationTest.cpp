#include "StimulusBus/Data/Structs/AmbientMessage.h"
#include "StimulusBus/Data/Structs/StimulusBurstCategory.h"
#include "StimulusBus/Data/Structs/StimulusBurstConfig.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Producer/StimulusBurstCoalescer.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::StimulusBus::Tests
{
class FStimulusBusAllocationTest
{
public:
	[[nodiscard]] static bool Run();
	[[nodiscard]] static void* Allocate(std::size_t Bytes);
	[[nodiscard]] static void* AllocateAligned(std::size_t Bytes, std::size_t Alignment);
	static void FreeAligned(void* Pointer) noexcept;

private:
	using EStatus = EStimulusStatus;
	static constexpr std::array<FStimulusCategory, 1> Categories{{{1, EStimulusKind::Sound}}};
	static constexpr std::array<FStimulusBurstCategory, 1> BurstCategories{{{1, 1}}};
	static constexpr FStimulusFrameId Iterations = 128;
	static constexpr std::byte Payload = std::byte{1};
	static std::size_t AllocationCount;

	[[nodiscard]] bool Exercise(FStimulusFrameId Frame);
	[[nodiscard]] static bool Calibrate();
	[[nodiscard]] static bool CheckBusRecovery();
	[[nodiscard]] static bool CheckBurstRecovery();

	FStimulusBus Bus;
	FStimulusBurstCoalescer Burst;
};

std::size_t FStimulusBusAllocationTest::AllocationCount = 0;

void* FStimulusBusAllocationTest::Allocate(const std::size_t Bytes)
{
	void* const Pointer = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (Pointer == nullptr)
	{
		throw std::bad_alloc();
	}
	++AllocationCount;
	return Pointer;
}

void* FStimulusBusAllocationTest::AllocateAligned(const std::size_t Bytes, const std::size_t Alignment)
{
#if defined(_WIN32)
	void* const Pointer = _aligned_malloc(Bytes == 0 ? 1 : Bytes, Alignment);
#else
	const std::size_t Remainder = Bytes % Alignment;
	const std::size_t Rounded = Bytes + (Remainder == 0 ? 0 : Alignment - Remainder);
	void* const Pointer = std::aligned_alloc(Alignment, Rounded == 0 ? Alignment : Rounded);
#endif
	if (Pointer == nullptr)
	{
		throw std::bad_alloc();
	}
	++AllocationCount;
	return Pointer;
}

void FStimulusBusAllocationTest::FreeAligned(void* Pointer) noexcept
{
#if defined(_WIN32)
	_aligned_free(Pointer);
#else
	std::free(Pointer);
#endif
}

bool FStimulusBusAllocationTest::Calibrate()
{
	constexpr std::align_val_t Alignment{64};
	const std::size_t Before = AllocationCount;
	void* const Normal = ::operator new(sizeof(char));
	void* const Aligned = ::operator new(sizeof(char), Alignment);
	::operator delete(Normal);
	::operator delete(Aligned, Alignment);
	return AllocationCount == Before + 2;
}

bool FStimulusBusAllocationTest::Exercise(const FStimulusFrameId Frame)
{
	FStimulusInput Input;
	Input.Key = {Frame, {1, 1}, Categories.front().Id, 0, 1};
	const std::span<const std::byte> Bytes(&Payload, 1);
	if (Burst.TrySubmit(Input) != EStatus::Ok || Burst.TryFlush(Frame + 1U) != EStatus::Ok
		|| Burst.GetPending().size() != 1 || Bus.BeginFrame(Frame, Frame) != EStatus::Ok)
	{
		return false;
	}
	const FAmbientMessage Control{Input.Key, EAmbientOperation::Start, {}, 1.0F, 2.0F, 0};
	if (Bus.TryEmit(0, Burst.GetPending().front(), Bytes) != EStatus::Ok || Burst.ConsumePending(1) != EStatus::Ok
		|| Bus.TryEmitAmbient(Control) != EStatus::Ok || Bus.SealFrame() != EStatus::Ok
		|| Bus.TryPublish() != EStatus::Ok)
	{
		return false;
	}

	FStimulusConsumer Consumer = Bus.GetConsumer();
	FStimulusLease Lease;
	return Consumer.TryAcquireNext(Lease) == EStatus::Ok && Lease.GetEvents().size() == 1
		&& Lease.GetPayload().size() == 1 && Lease.GetAmbient().size() == 1;
}

bool FStimulusBusAllocationTest::CheckBusRecovery()
{
	constexpr FStimulusFrameId PublishedFrame = 10;
	constexpr std::array<FStimulusCategory, 1> Replacement{{{2, EStimulusKind::Sound}}};
	const FStimulusBusConfig Config;

	FStimulusBus Bus;
	if (Bus.Initialize(Config, Categories) != EStatus::Ok
		|| Bus.BeginFrame(PublishedFrame, PublishedFrame) != EStatus::Ok || Bus.DiscardFrame() != EStatus::Ok)
	{
		return false;
	}
	FStimulusBus Probe;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (Probe.Initialize(Config, Replacement) != EStatus::Ok)
	{
		return false;
	}
	const std::size_t Required = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	for (std::size_t FailureIndex = 0; FailureIndex < Required; ++FailureIndex)
	{
		{
			const RuntimeSupport::FAllocationFailureScope Failure(FailureIndex);
			if (Bus.Initialize(Config, Replacement) != EStatus::AllocationFailure)
			{
				return false;
			}
		}
		if (Bus.BeginFrame(PublishedFrame, PublishedFrame) != EStatus::InvalidInput)
		{
			return false;
		}
	}
	return Required > 0 && Bus.Initialize(Config, Replacement) == EStatus::Ok
		&& Bus.BeginFrame(PublishedFrame, PublishedFrame) == EStatus::Ok;
}

bool FStimulusBusAllocationTest::CheckBurstRecovery()
{
	constexpr std::array<FStimulusBurstCategory, 1> Replacement{{{2, 1}}};
	const FStimulusBurstConfig Config;

	FStimulusBurstCoalescer Burst;
	if (Burst.Initialize(Config, BurstCategories) != EStatus::Ok)
	{
		return false;
	}
	FStimulusBurstCoalescer Probe;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (Probe.Initialize(Config, Replacement) != EStatus::Ok)
	{
		return false;
	}
	const std::size_t Required = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	FStimulusInput Input;
	Input.Key = {0, {1, 1}, Replacement.front().Id, 0, 1};
	for (std::size_t FailureIndex = 0; FailureIndex < Required; ++FailureIndex)
	{
		{
			const RuntimeSupport::FAllocationFailureScope Failure(FailureIndex);
			if (Burst.Initialize(Config, Replacement) != EStatus::AllocationFailure)
			{
				return false;
			}
		}
		if (Burst.TrySubmit(Input) != EStatus::UnknownCategory)
		{
			return false;
		}
	}
	return Required > 0 && Burst.Initialize(Config, Replacement) == EStatus::Ok
		&& Burst.TrySubmit(Input) == EStatus::Ok;
}

bool FStimulusBusAllocationTest::Run()
{
	FStimulusBusAllocationTest Test;
	if (!Calibrate() || !CheckBusRecovery() || !CheckBurstRecovery()
		|| Test.Bus.Initialize(FStimulusBusConfig{}, Categories) != EStatus::Ok
		|| Test.Burst.Initialize(FStimulusBurstConfig{}, BurstCategories) != EStatus::Ok)
	{
		return false;
	}
	const std::size_t AfterInitialize = AllocationCount;
	const std::size_t FallibleAfterInitialize = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (FStimulusFrameId Frame = 0; Frame < Iterations; ++Frame)
	{
		if (!Test.Exercise(Frame))
		{
			return false;
		}
	}
	return AllocationCount == AfterInitialize
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == FallibleAfterInitialize;
}
} // namespace Nexus::StimulusBus::Tests

// Override allocation only in this test executable to count all library calls.
void* operator new(const std::size_t Bytes)
{
	return Nexus::StimulusBus::Tests::FStimulusBusAllocationTest::Allocate(Bytes);
}

void* operator new[](const std::size_t Bytes)
{
	return ::operator new(Bytes);
}

void* operator new(const std::size_t Bytes, const std::align_val_t Alignment)
{
	return Nexus::StimulusBus::Tests::FStimulusBusAllocationTest::AllocateAligned(
		Bytes, static_cast<std::size_t>(Alignment));
}

void* operator new[](const std::size_t Bytes, const std::align_val_t Alignment)
{
	return ::operator new(Bytes, Alignment);
}

void operator delete(void* Pointer) noexcept
{
	std::free(Pointer);
}

void operator delete[](void* Pointer) noexcept
{
	::operator delete(Pointer);
}

void operator delete(void* Pointer, std::size_t) noexcept
{
	::operator delete(Pointer);
}

void operator delete[](void* Pointer, std::size_t) noexcept
{
	::operator delete(Pointer);
}

void operator delete(void* Pointer, std::align_val_t) noexcept
{
	Nexus::StimulusBus::Tests::FStimulusBusAllocationTest::FreeAligned(Pointer);
}

void operator delete[](void* Pointer, const std::align_val_t Alignment) noexcept
{
	::operator delete(Pointer, Alignment);
}

void operator delete(void* Pointer, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Pointer, Alignment);
}

void operator delete[](void* Pointer, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Pointer, Alignment);
}

int main()
{
	const bool bIsPass = Nexus::StimulusBus::Tests::FStimulusBusAllocationTest::Run();
	if (!bIsPass)
	{
		std::fputs("Stimulus hot-path allocation fixture failed\n", stderr);
	}
	return bIsPass ? 0 : 1;
}
