#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::ConditionVM::Tests
{
class FConditionAllocationTest
{
public:
	[[nodiscard]] static bool Run();
	static std::size_t AllocationCount;

private:
	using EEval = EConditionEvalError;
	using FTrace = std::array<FConditionTraceEntry, 4>;
	static constexpr std::size_t Iterations = 512;
	static constexpr std::size_t CallsPerIteration = 10;
	static constexpr std::size_t BatchCallsPerIteration = 3;
	static constexpr std::size_t BatchSize = 9;
	static constexpr std::size_t AlignedCalibrationBytes = 64;
	static constexpr float Sentinel = 99.0F;

	[[nodiscard]] static bool Calibrate();
	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool Exercise();
	[[nodiscard]] bool CheckBool();
	[[nodiscard]] bool CheckFloat();
	[[nodiscard]] bool CheckBatch() const;

	Blackboard::FBlackboardLayout Layout;
	Blackboard::FBlackboardBoard Board;
	std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment> Storage{};
	FConditionProgram BoolProgram;
	FConditionProgram FloatProgram;
	FConditionProgram FailingFloatProgram;
	FTrace Entries{};
};

std::size_t FConditionAllocationTest::AllocationCount = 0;

bool FConditionAllocationTest::Calibrate()
{
	const std::size_t Before = AllocationCount;
	void* const Plain = ::operator new(sizeof(std::uint32_t));
	::operator delete(Plain);
	constexpr std::align_val_t Alignment{AlignedCalibrationBytes};
	void* const Aligned = ::operator new[](AlignedCalibrationBytes, Alignment);
	::operator delete[](Aligned, Alignment);
	return AllocationCount == Before + 2;
}

bool FConditionAllocationTest::Prepare()
{
	using namespace Blackboard;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::array<FBlackboardKeyDefinition, 2> Keys{{
		{"Distance", EBlackboardValueType::Float32, 2.0F, Producer},
		{"HasThreat", EBlackboardValueType::Bool, true, Producer},
	}};
	constexpr std::array<std::uint8_t, 4> BoolCode{0x10, 4, 0, 0x7F};
	constexpr std::array<std::uint8_t, 10> FloatCode{0x12, 0, 0, 0x03, 0, 0, 0, 0x40, 0x2B, 0x7F};
	constexpr std::array<std::uint8_t, 10> DivideByZero{0x12, 0, 0, 0x03, 0, 0, 0, 0, 0x2B, 0x7F};

	if (Layout.Prepare({EBlackboardKind::Agent, Keys}).Error != EBlackboardLayoutError::None
		|| Board.Initialize(Layout, Storage) != EBlackboardAccessError::None)
	{
		return false;
	}
	const FConditionLayoutBindings Binding{&Layout};
	const FBlackboardLayoutHash Hash = Layout.GetHash();
	constexpr FConditionAbiVersion Version = FConditionAbi::Version;
	constexpr EConditionPrepareError Ok = EConditionPrepareError::None;
	return BoolProgram.Prepare({Version, EConditionResultKind::Bool, std::as_bytes(std::span{BoolCode}), Hash}, Binding)
				   .Error
			== Ok
		&& FloatProgram
				   .Prepare(
					   {Version, EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), Hash}, Binding)
				   .Error
			   == Ok
		&& FailingFloatProgram
				   .Prepare(
					   {Version, EConditionResultKind::Float32, std::as_bytes(std::span{DivideByZero}), Hash}, Binding)
				   .Error
			   == Ok;
}

bool FConditionAllocationTest::CheckBool()
{
	const FConditionContext Context{Board.GetView(), {}};
	bool bIsResult = false;
	if (BoolProgram.Evaluate(Context, bIsResult).Error != EEval::None || !bIsResult)
	{
		return false;
	}
	bIsResult = false;
	const FConditionTraceResult Success = BoolProgram.EvaluateTraced(Context, bIsResult, Entries);
	if (Success.Diagnostic.Error != EEval::None || !bIsResult || Success.Executed != 2 || Success.Written != 2)
	{
		return false;
	}
	if (BoolProgram.Evaluate({}, bIsResult).Error != EEval::MissingAgentView || !bIsResult)
	{
		return false;
	}
	const FConditionTraceResult Missing = BoolProgram.EvaluateTraced({}, bIsResult, Entries);
	return Missing.Diagnostic.Error == EEval::MissingAgentView && bIsResult && Missing.Executed == 0
		&& Missing.Written == 0 && Entries[1].Opcode == EConditionOpcode::Return;
}

bool FConditionAllocationTest::CheckFloat()
{
	const FConditionContext Context{Board.GetView(), {}};
	float Result = Sentinel;
	if (FloatProgram.Evaluate(Context, Result).Error != EEval::None || Result != 1.0F)
	{
		return false;
	}
	const FConditionTraceResult Success = FloatProgram.EvaluateTraced(Context, Result, std::span{Entries}.first(1));
	if (Success.Diagnostic.Error != EEval::None || Result != 1.0F || Success.Executed != Entries.size()
		|| Success.Written != 1 || !Success.bIsTruncated)
	{
		return false;
	}

	Result = Sentinel;
	if (FailingFloatProgram.Evaluate(Context, Result).Error != EEval::DivisionByZero || Result != Sentinel)
	{
		return false;
	}
	const FConditionTraceResult Failure = FailingFloatProgram.EvaluateTraced(Context, Result, Entries);
	return Failure.Diagnostic.Error == EEval::DivisionByZero && Result == Sentinel
		&& Failure.Executed == Entries.size() - 1 && Failure.Written == Failure.Executed
		&& Entries[Failure.Written - 1].Error == EEval::DivisionByZero;
}

bool FConditionAllocationTest::CheckBatch() const
{
	std::array<FConditionContext, BatchSize> Inputs{};
	Inputs.fill({Board.GetView(), {}});
	std::array<FConditionBatchLane<bool>, BatchSize> Booleans{};
	std::array<FConditionBatchLane<float>, BatchSize> Floats{};
	if (!BoolProgram.EvaluateBatch(Inputs, std::span{Booleans})
		|| !FloatProgram.EvaluateBatch(Inputs, std::span{Floats}))
	{
		return false;
	}
	for (std::size_t Lane = 0; Lane < BatchSize; ++Lane)
	{
		if (!Booleans[Lane].Value || Booleans[Lane].Diagnostic.Error != EEval::None || Floats[Lane].Value != 1.0F
			|| Floats[Lane].Diagnostic.Error != EEval::None)
		{
			return false;
		}
		Floats[Lane].Value = Sentinel;
	}
	if (!FailingFloatProgram.EvaluateBatch(Inputs, std::span{Floats}))
	{
		return false;
	}
	for (const FConditionBatchLane<float>& Lane : Floats)
	{
		if (Lane.Value != Sentinel || Lane.Diagnostic.Error != EEval::DivisionByZero)
		{
			return false;
		}
	}
	return true;
}

bool FConditionAllocationTest::Exercise()
{
	const std::array<std::byte, Blackboard::FBlackboardAbi::StrideAlignment> Published = Storage;
	bool bIsResult = true;
	float Result = Sentinel;
	const FConditionContext Context{Board.GetView(), {}};
	return CheckBool() && CheckFloat() && CheckBatch()
		&& FloatProgram.Evaluate(Context, bIsResult).Error == EEval::ResultKindMismatch && bIsResult
		&& BoolProgram.EvaluateTraced(Context, Result, Entries).Diagnostic.Error == EEval::ResultKindMismatch
		&& Result == Sentinel && Storage == Published;
}

bool FConditionAllocationTest::Run()
{
	FConditionAllocationTest Test;
	if (!Calibrate() || !Test.Prepare())
	{
		std::fputs("Condition VM allocation probe calibration or preparation failed\n", stderr);
		return false;
	}
	const std::size_t Before = AllocationCount;
	for (std::size_t Index = 0; Index < Iterations; ++Index)
	{
		if (!Test.Exercise())
		{
			std::fputs("Condition VM allocation probe behavior check failed\n", stderr);
			return false;
		}
	}
	const std::size_t Observed = AllocationCount - Before;
	std::printf("Condition VM allocation probe: %zu individual and %zu batch calls (%zu batch lanes), "
				"%zu post-provisioning allocations\n",
		Iterations * CallsPerIteration, Iterations * BatchCallsPerIteration,
		Iterations * BatchCallsPerIteration * BatchSize, Observed);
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
	++Nexus::ConditionVM::Tests::FConditionAllocationTest::AllocationCount;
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
	++Nexus::ConditionVM::Tests::FConditionAllocationTest::AllocationCount;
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
	return Nexus::ConditionVM::Tests::FConditionAllocationTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
