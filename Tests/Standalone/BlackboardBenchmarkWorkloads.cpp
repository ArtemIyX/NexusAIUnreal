#include "BlackboardBenchmark.h"

#include "BlackboardBenchmarkBaseline.h"

#include <algorithm>
#include <span>

namespace Nexus::Blackboard::Tests
{
bool FBlackboardBenchmark::SetUpBoards(const std::size_t Count)
{
	const std::size_t Stride = Layout.GetStride();
	Slots.resize(Count);
	CheckedBytes.resize(Count * Stride);
	DirectBytes.resize(Count * Stride);
	Rounds = TargetVisits / Count;
	if (!InitializeBoards())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Slots[Index].Reader = Slots[Index].Writer.GetView();
		Slots[Index].Direct = DirectBytes.data() + Index * Stride + Offset;
	}
	return SeedBoards();
}

bool FBlackboardBenchmark::InitializeBoards()
{
	const FBlackboardSize Stride = Layout.GetStride();
	std::span<std::byte> Remaining{CheckedBytes};
	for (FBlackboardBenchmarkSlot& Slot : Slots)
	{
		if (Slot.Writer.Initialize(Layout, Remaining.first(Stride)) != EBlackboardAccessError::None)
		{
			return false;
		}
		Remaining = Remaining.subspan(Stride);
	}
	return true;
}

bool FBlackboardBenchmark::SeedBoards()
{
	if (!InitializeBoards())
	{
		return false;
	}
	std::copy(CheckedBytes.begin(), CheckedBytes.end(), DirectBytes.begin());
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		const std::int32_t Value = static_cast<std::int32_t>(Index + 1);
		FBlackboardBenchmarkSlot& Slot = Slots[Index];
		if (Slot.Writer.Write(Key, Producer, Value) != EBlackboardAccessError::None)
		{
			return false;
		}
		FBlackboardBenchmarkBaseline::Write(Slot.Direct, Value);
	}
	return CheckedBytes == DirectBytes;
}

bool FBlackboardBenchmark::MeasureInitialization()
{
	FSamples Samples{};
	FChecksum Checksum = 0;
	const std::size_t Operations = GetOperationsPerSample(false);
	for (double& Sample : Samples)
	{
		const FClock::time_point Start = FClock::now();
		for (std::size_t Round = 0; Round < Rounds; ++Round)
		{
			if (!InitializeBoards())
			{
				return false;
			}
		}
		Sample = ElapsedPerOperation(Start, Operations);
	}
	const std::span<const std::byte> Pool{CheckedBytes};
	const std::span<const std::byte> Defaults = Layout.GetDefaultBytes();
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (!std::ranges::equal(Pool.subspan(Index * Defaults.size(), Defaults.size()), Defaults))
		{
			return false;
		}
	}
	for (const std::byte Value : Pool)
	{
		Checksum += std::to_integer<FChecksum>(Value);
	}
	Report("initialize", Operations, Samples, Checksum);
	return true;
}

bool FBlackboardBenchmark::MeasureAccess(const bool bIsMixed)
{
	FSamples Checked{};
	FSamples Direct{};
	FChecksum ReferenceChecksum = 0;
	for (std::size_t Index = 0; Index < SampleCount; ++Index)
	{
		const bool bIsCheckedFirst = Index % 2 == 0;
		if (!SeedBoards() || !MeasurePair(bIsMixed, bIsCheckedFirst, Checked[Index], Direct[Index]))
		{
			return false;
		}
		if (Index != 0 && ReferenceChecksum != MatchedChecksum)
		{
			return false;
		}
		ReferenceChecksum = MatchedChecksum;
	}
	const std::size_t Operations = GetOperationsPerSample(bIsMixed);
	Report(bIsMixed ? "mixed_checked" : "read_checked", Operations, Checked, ReferenceChecksum);
	Report(bIsMixed ? "mixed_direct" : "read_direct", Operations, Direct, ReferenceChecksum);
	return true;
}

bool FBlackboardBenchmark::MeasurePair(
	const bool bIsMixed, const bool bIsCheckedFirst, double& CheckedSample, double& DirectSample)
{
	FChecksum CheckedChecksum = 0;
	FChecksum DirectChecksum = 0;
	if (!bIsCheckedFirst)
	{
		DirectChecksum = TimeDirect(bIsMixed, DirectSample);
	}
	if (!TimeChecked(bIsMixed, CheckedSample, CheckedChecksum))
	{
		return false;
	}
	if (bIsCheckedFirst)
	{
		DirectChecksum = TimeDirect(bIsMixed, DirectSample);
	}
	MatchedChecksum = CheckedChecksum;
	return CheckedChecksum == DirectChecksum && CheckedBytes == DirectBytes;
}

bool FBlackboardBenchmark::TimeChecked(const bool bIsMixed, double& Sample, FChecksum& Checksum)
{
	const FClock::time_point Start = FClock::now();
	for (std::size_t Round = 0; Round < Rounds; ++Round)
	{
		for (FBlackboardBenchmarkSlot& Slot : Slots)
		{
			std::int32_t Value = 0;
			if (Slot.Reader.Read(Key, Value) != EBlackboardAccessError::None
				|| (bIsMixed && Slot.Writer.Write(Key, Producer, Value + 1) != EBlackboardAccessError::None))
			{
				return false;
			}
			Checksum += static_cast<FChecksum>(Value);
		}
	}
	Sample = ElapsedPerOperation(Start, GetOperationsPerSample(bIsMixed));
	return true;
}

FBlackboardBenchmark::FChecksum FBlackboardBenchmark::TimeDirect(const bool bIsMixed, double& Sample) const
{
	FChecksum Checksum = 0;
	const FClock::time_point Start = FClock::now();
	for (std::size_t Round = 0; Round < Rounds; ++Round)
	{
		for (const FBlackboardBenchmarkSlot& Slot : Slots)
		{
			const std::int32_t Value = FBlackboardBenchmarkBaseline::Read(Slot.Direct);
			if (bIsMixed)
			{
				FBlackboardBenchmarkBaseline::Write(Slot.Direct, Value + 1);
			}
			Checksum += static_cast<FChecksum>(Value);
		}
	}
	Sample = ElapsedPerOperation(Start, GetOperationsPerSample(bIsMixed));
	return Checksum;
}

std::size_t FBlackboardBenchmark::GetOperationsPerSample(const bool bIsMixed) const
{
	return Rounds * Slots.size() * (bIsMixed ? 2 : 1);
}
}
