#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::Blackboard::Tests
{
class FBlackboardAllocationTest
{
public:
	[[nodiscard]] static bool Run();
	static std::size_t AllocationCount;

private:
	using EError = EBlackboardAccessError;
	static constexpr FBlackboardWriterId Producer = 1;
	static constexpr std::size_t BoardBytes = 16;
	static constexpr std::size_t Iterations = 256;
	static constexpr std::size_t AlignedCalibrationBytes = 64;
	static constexpr std::int32_t DefaultCount = 14;
	static constexpr std::int32_t UpdatedCount = -33;
	static constexpr float DefaultDistance = 1.0F;
	static constexpr float UpdatedDistance = -5.0F;

	[[nodiscard]] static bool Calibrate();
	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool Exercise();
	[[nodiscard]] bool CheckSuccess(FBlackboardBoard& Board) const;
	[[nodiscard]] bool CheckFailures(FBlackboardBoard& Board, std::span<std::byte> Storage) const;

	FBlackboardLayout Layout;
	FBlackboardLayout Twin;
	TBlackboardKey<bool> Active;
	TBlackboardKey<std::int32_t> Count;
	TBlackboardKey<float> Distance;
	TBlackboardKey<bool> ForeignActive;
	std::array<std::byte, BoardBytes> Bytes{};
};

std::size_t FBlackboardAllocationTest::AllocationCount = 0;

bool FBlackboardAllocationTest::Calibrate()
{
	const std::size_t Before = AllocationCount;
	void* const Plain = ::operator new(sizeof(std::uint32_t));
	::operator delete(Plain);
	constexpr std::align_val_t Alignment{AlignedCalibrationBytes};
	void* const Aligned = ::operator new[](AlignedCalibrationBytes, Alignment);
	::operator delete[](Aligned, Alignment);
	return AllocationCount == Before + 2;
}

bool FBlackboardAllocationTest::Prepare()
{
	constexpr std::array<FBlackboardKeyDefinition, 3> Keys{{
		{"Active", EBlackboardValueType::Bool, false, Producer},
		{"Count", EBlackboardValueType::Int32, DefaultCount, Producer},
		{"Distance", EBlackboardValueType::Float32, DefaultDistance, Producer},
	}};
	return Layout.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None
		&& Twin.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None
		&& Layout.GetStride() == Bytes.size() && Layout.Resolve("Active", Active) == EError::None
		&& Layout.Resolve("Count", Count) == EError::None && Layout.Resolve("Distance", Distance) == EError::None
		&& Twin.Resolve("Active", ForeignActive) == EError::None;
}

bool FBlackboardAllocationTest::CheckSuccess(FBlackboardBoard& Board) const
{
	const FBlackboardView Read = Board.GetView();
	bool bIsActive = true;
	std::int32_t CurrentCount = 0;
	float CurrentDistance = 0.0F;
	return Read.Read(Active, bIsActive) == EError::None && !bIsActive && Read.Read(Count, CurrentCount) == EError::None
		&& CurrentCount == DefaultCount && Read.Read(Distance, CurrentDistance) == EError::None
		&& CurrentDistance == DefaultDistance && Board.Write(Active, Producer, true) == EError::None
		&& Board.Write(Count, Producer, UpdatedCount) == EError::None
		&& Board.Write(Distance, Producer, UpdatedDistance) == EError::None
		&& Read.Read(Active, bIsActive) == EError::None && bIsActive && Read.Read(Count, CurrentCount) == EError::None
		&& CurrentCount == UpdatedCount && Read.Read(Distance, CurrentDistance) == EError::None
		&& CurrentDistance == UpdatedDistance;
}

bool FBlackboardAllocationTest::CheckFailures(FBlackboardBoard& Board, const std::span<std::byte> Storage) const
{
	const FBlackboardView Read = Board.GetView();
	const FBlackboardView Unbound;
	const TBlackboardKey<bool> InvalidKey;
	TBlackboardKey<bool> ReusedKey = Active;
	bool bIsActive = true;
	return Unbound.Read(Active, bIsActive) == EError::UninitializedBoard && bIsActive
		&& Read.Read(InvalidKey, bIsActive) == EError::InvalidKey && bIsActive
		&& Read.Read(ForeignActive, bIsActive) == EError::LayoutMismatch && bIsActive
		&& Layout.Resolve("Missing", ReusedKey) == EError::KeyNotFound
		&& Layout.Resolve("Count", ReusedKey) == EError::TypeMismatch && Read.Read(ReusedKey, bIsActive) == EError::None
		&& bIsActive && Board.Initialize(Layout, Storage.first(BoardBytes - 1)) == EError::InsufficientStorage
		&& Board.Write(Active, FBlackboardAbi::InvalidWriter, false) == EError::WriterMismatch
		&& Board.Write(ForeignActive, Producer, false) == EError::LayoutMismatch
		&& Board.Write(Distance, Producer, std::numeric_limits<float>::infinity()) == EError::InvalidValue;
}

bool FBlackboardAllocationTest::Exercise()
{
	FBlackboardBoard Board;
	if (Board.Initialize(Layout, Bytes) != EError::None || !CheckSuccess(Board))
	{
		return false;
	}
	const std::array<std::byte, BoardBytes> BeforeFailures = Bytes;
	return CheckFailures(Board, Bytes) && Bytes == BeforeFailures && Board.Reset() == EError::None
		&& std::ranges::equal(Bytes, Layout.GetDefaultBytes());
}

bool FBlackboardAllocationTest::Run()
{
	FBlackboardAllocationTest Test;
	if (!Calibrate() || !Test.Prepare())
	{
		std::fputs("Blackboard allocation probe calibration or preparation failed\n", stderr);
		return false;
	}
	const std::size_t Before = AllocationCount;
	for (std::size_t Index = 0; Index < Iterations; ++Index)
	{
		if (!Test.Exercise())
		{
			std::fputs("Blackboard allocation probe behavior check failed\n", stderr);
			return false;
		}
	}
	const std::size_t Observed = AllocationCount - Before;
	std::printf(
		"Blackboard allocation probe: %zu iterations, %zu post-provisioning allocations\n", Iterations, Observed);
	return Observed == 0;
}
}

void* operator new(const std::size_t Size)
{
	void* const Allocation = std::malloc(Size == 0 ? 1 : Size);
	if (Allocation == nullptr)
	{
		throw std::bad_alloc{};
	}
	++Nexus::Blackboard::Tests::FBlackboardAllocationTest::AllocationCount;
	return Allocation;
}

void* operator new[](const std::size_t Size)
{
	return ::operator new(Size);
}

void operator delete(void* const Allocation) noexcept
{
	std::free(Allocation);
}

void operator delete[](void* const Allocation) noexcept
{
	::operator delete(Allocation);
}

void operator delete(void* const Allocation, std::size_t) noexcept
{
	::operator delete(Allocation);
}

void operator delete[](void* const Allocation, std::size_t) noexcept
{
	::operator delete(Allocation);
}

void* operator new(const std::size_t Size, const std::align_val_t Alignment)
{
	const std::size_t Align = static_cast<std::size_t>(Alignment);
	const std::size_t Bytes = Size == 0 ? 1 : Size;
#if defined(_WIN32)
	void* const Allocation = _aligned_malloc(Bytes, Align);
#else
	if (Bytes > std::numeric_limits<std::size_t>::max() - (Align - 1))
	{
		throw std::bad_alloc{};
	}
	void* const Allocation = std::aligned_alloc(Align, (Bytes + Align - 1) & ~(Align - 1));
#endif
	if (Allocation == nullptr)
	{
		throw std::bad_alloc{};
	}
	++Nexus::Blackboard::Tests::FBlackboardAllocationTest::AllocationCount;
	return Allocation;
}

void* operator new[](const std::size_t Size, const std::align_val_t Alignment)
{
	return ::operator new(Size, Alignment);
}

void operator delete(void* const Allocation, std::align_val_t) noexcept
{
#if defined(_WIN32)
	_aligned_free(Allocation);
#else
	std::free(Allocation);
#endif
}

void operator delete[](void* const Allocation, const std::align_val_t Alignment) noexcept
{
	::operator delete(Allocation, Alignment);
}

void operator delete(void* const Allocation, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Allocation, Alignment);
}

void operator delete[](void* const Allocation, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Allocation, Alignment);
}

int main()
{
	return Nexus::Blackboard::Tests::FBlackboardAllocationTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
