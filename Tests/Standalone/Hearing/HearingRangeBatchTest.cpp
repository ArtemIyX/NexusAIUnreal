#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingSound.h"
#include "Hearing/Hearing.h"
#include "Hearing/HearingCategoryRef.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>

namespace Nexus::Hearing::Tests
{
class FHearingRangeBatchTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EHearingStatus;
	static constexpr FHearingCategory Range{1, EHearingBand::High, 80.0};
	static constexpr std::array<FHearingCategory, 1> Categories{Range};

	[[nodiscard]] static bool CheckRanges();
	[[nodiscard]] static bool CheckRandomRanges();
};

bool FHearingRangeBatchTest::CheckRanges()
{
	constexpr std::size_t Rows = 7;
	constexpr EStatus Guard = EStatus::TimeOverflow;
	const double Inf = (std::numeric_limits<double>::infinity)();
	const double Nan = (std::numeric_limits<double>::quiet_NaN)();
	const std::array<FHearingPosition, Rows> Points{{{80.0, 0.0, 0.0}, {std::nextafter(80.0, Inf), 0.0, 0.0},
		{Nan, 0.0, 0.0}, {0.0, Inf, 0.0}, {0.0, 0.0, 80.0}, {1.0e8, 0.0, 0.0}, {-80.0, 0.0, 0.0}}};
	constexpr std::array<EStatus, Rows + 1U> Expected{EStatus::Ok, EStatus::OutOfRange, EStatus::InvalidInput,
		EStatus::InvalidInput, EStatus::Ok, EStatus::InvalidInput, EStatus::Ok, Guard};
	std::array<EStatus, Rows + 1U> Output;
	Output.fill(Guard);
	const std::array<EStatus, Rows + 1U> Before = Output;
	FHearing Hearing;
	FHearingCategoryRef Ref;
	FHearingSound Sound{0, Range.Id, {}, 90.0};
	FHearingConfig Config;
	Config.MaxPairs = Rows - 1U;
	if (Hearing.CheckRangeBatch(Ref, Sound, Points, Output) != EStatus::Uninitialized || Output != Before
		|| Hearing.Initialize(Config, Categories) != EStatus::Ok
		|| Hearing.ResolveCategory(Range.Id, Ref) != EStatus::Ok
		|| Hearing.CheckRangeBatch(Ref, Sound, Points, Output) != EStatus::PairLimit || Output != Before
		|| Hearing.CheckRangeBatch(Ref, Sound, {}, Output) != EStatus::Ok || Output != Before)
	{
		return false;
	}
	Config.MaxPairs = Rows;
	if (Hearing.Initialize(Config, Categories) != EStatus::Ok || Hearing.ResolveCategory(Range.Id, Ref) != EStatus::Ok
		|| Hearing.CheckRangeBatch(Ref, Sound, Points, std::span<EStatus>(Output).first(Rows - 1U))
			   != EStatus::OutputTooSmall
		|| Output != Before || Hearing.CheckRangeBatch(Ref, Sound, Points, Output) != EStatus::Ok || Output != Expected)
	{
		return false;
	}
	const std::span<const EStatus> Written = std::span<const EStatus>(Output).first(Rows);
	if (Hearing.CheckRangeBatch({}, Sound, Points, Output) != EStatus::Ok
		|| std::count(Written.begin(), Written.end(), EStatus::StaleCategory) != Rows || Output.back() != Guard)
	{
		return false;
	}
	Sound.SourceDbAtReference = Nan;
	return Hearing.CheckRangeBatch(Ref, Sound, Points, Output) == EStatus::Ok
		&& std::count(Written.begin(), Written.end(), EStatus::InvalidInput) == Rows && Output.back() == Guard;
}

bool FHearingRangeBatchTest::CheckRandomRanges()
{
	constexpr std::size_t Rows = 1'025;
	std::mt19937 Random(0x9DE257U);
	std::array<FHearingPosition, Rows> Positions{};
	std::array<EStatus, Rows> Output{};
	for (FHearingPosition& Position : Positions)
	{
		constexpr double Step = 0.125;
		constexpr unsigned Lattice = 2'001;
		Position = {static_cast<double>(Random() % Lattice) * Step - 125.0,
			static_cast<double>(Random() % Lattice) * Step - 125.0,
			static_cast<double>(Random() % Lattice) * Step - 125.0};
	}
	FHearing Hearing;
	FHearingCategoryRef Ref;
	constexpr FHearingSound Sound{0, Range.Id, {-7.0, 1.5, 2.0}, 90.0};
	if (Hearing.Initialize({}, Categories) != EStatus::Ok || Hearing.ResolveCategory(Range.Id, Ref) != EStatus::Ok
		|| Hearing.CheckRangeBatch(Ref, Sound, Positions, Output) != EStatus::Ok)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Rows; ++Index)
	{
		if (Output[Index] != Hearing.CheckRange(Ref, Sound, Positions[Index]))
		{
			return false;
		}
	}
	return true;
}

bool FHearingRangeBatchTest::Run()
{
	const bool bIsPass = CheckRanges() && CheckRandomRanges();
	if (!bIsPass)
	{
		std::fputs("Hearing batch range fixture failed\n", stderr);
	}
	return bIsPass;
}
} // namespace Nexus::Hearing::Tests

int main()
{
	return Nexus::Hearing::Tests::FHearingRangeBatchTest::Run() ? 0 : 1;
}
