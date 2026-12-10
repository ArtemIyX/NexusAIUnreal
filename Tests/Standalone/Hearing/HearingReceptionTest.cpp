#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"
#include "Hearing/Data/Structs/HearingReceptionSnapshot.h"
#include "Hearing/Reception/HearingReception.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace Nexus::Hearing::Tests
{
class FHearingReceptionTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EHearingReceptionStatus;
	static constexpr FHearingTimeUs ArrivalUs = 100;
	static constexpr FHearingPropagationResult Sound{
		EHearingStatus::Ok, EHearingTerrainUse::Flat, ArrivalUs, 63.0, EHearingBand::Low};

	[[nodiscard]] static bool CheckFloors();
	[[nodiscard]] static bool CheckThresholdAndBand();
	[[nodiscard]] static bool CheckFallback();
	[[nodiscard]] static bool CheckInvalid();
	[[nodiscard]] static bool Check(const char* Name, bool bIsPass);
};

bool FHearingReceptionTest::CheckFloors()
{
	FHearingReceptionSnapshot Snapshot{ArrivalUs, 40.0, 50.0, 55.0, 65.0};
	Snapshot.ThresholdDb = 3.0;
	const FHearingReceptionResult OwnAction = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.OwnActionsDb.reset();
	const FHearingReceptionResult Recent = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.RecentSoundsDb.reset();
	const FHearingReceptionResult Ambient = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.AmbientSourcesDb.reset();
	const FHearingReceptionResult Environment = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.EnvironmentDb = -10.0;
	const FHearingReceptionResult NegativeFloor = FHearingReception::Evaluate(Sound, Snapshot);
	return OwnAction == FHearingReceptionResult{EStatus::Masked, 65.0, -2.0}
		&& Recent == FHearingReceptionResult{EStatus::Heard, 55.0, 8.0}
		&& Ambient == FHearingReceptionResult{EStatus::Heard, 50.0, 13.0}
		&& Environment == FHearingReceptionResult{EStatus::Heard, 40.0, 23.0}
		&& NegativeFloor == FHearingReceptionResult{EStatus::Heard, -10.0, 73.0};
}

bool FHearingReceptionTest::CheckThresholdAndBand()
{
	constexpr double Threshold = 3.0;
	FHearingReceptionSnapshot Snapshot;
	Snapshot.SampleTimeUs = ArrivalUs - 1U;
	Snapshot.EnvironmentDb = 60.0;
	Snapshot.ThresholdDb = Threshold;
	if (FHearingReception::Evaluate(Sound, Snapshot) != FHearingReceptionResult{EStatus::NotArrived})
	{
		return false;
	}
	Snapshot.SampleTimeUs = ArrivalUs;
	Snapshot.BandModifierDb = {0.0, 2.0, -2.0};
	FHearingPropagationResult BandSound = Sound;
	BandSound.Band = EHearingBand::Mid;
	const FHearingReceptionResult Mid = FHearingReception::Evaluate(BandSound, Snapshot);
	BandSound.Band = EHearingBand::High;
	const FHearingReceptionResult High = FHearingReception::Evaluate(BandSound, Snapshot);
	const FHearingReceptionResult Equal = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.ThresholdDb = std::nextafter(Threshold, 0.0);
	const FHearingReceptionResult Above = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.ThresholdDb = std::nextafter(Threshold, (std::numeric_limits<double>::infinity)());
	return Mid == FHearingReceptionResult{EStatus::Masked, 60.0, 1.0}
		&& High == FHearingReceptionResult{EStatus::Heard, 60.0, 5.0}
		&& Equal == FHearingReceptionResult{EStatus::Masked, 60.0, Threshold}
		&& Above == FHearingReceptionResult{EStatus::Heard, 60.0, Threshold}
		&& FHearingReception::Evaluate(Sound, Snapshot) == FHearingReceptionResult{EStatus::Masked, 60.0, Threshold};
}

bool FHearingReceptionTest::CheckFallback()
{
	FHearingReceptionSnapshot Snapshot;
	Snapshot.SampleTimeUs = ArrivalUs;
	Snapshot.RecentSoundsDb = 20.0;
	const FHearingReceptionResult Missing = FHearingReception::Evaluate(Sound, Snapshot);
	constexpr FHearingReceptionConfig Config{25.0};
	const FHearingReceptionResult Fallback = FHearingReception::Evaluate(Sound, Snapshot, Config);
	Snapshot.EnvironmentDb = 0.0;
	return Missing == FHearingReceptionResult{EStatus::MissingEnvironment}
		&& Fallback == FHearingReceptionResult{EStatus::Heard, 25.0, 38.0, true}
		&& FHearingReception::Evaluate(Sound, Snapshot, Config) == FHearingReceptionResult{EStatus::Heard, 20.0, 43.0};
}

bool FHearingReceptionTest::CheckInvalid()
{
	constexpr double Nan = (std::numeric_limits<double>::quiet_NaN)();
	constexpr double Max = (std::numeric_limits<double>::max)();
	constexpr double Inf = (std::numeric_limits<double>::infinity)();
	FHearingReceptionSnapshot Snapshot;
	Snapshot.SampleTimeUs = ArrivalUs;
	Snapshot.EnvironmentDb = 60.0;
	FHearingPropagationResult Bad = Sound;
	Bad.Status = EHearingStatus::OutOfRange;
	const FHearingReceptionResult InvalidStatus = FHearingReception::Evaluate(Bad, Snapshot);
	Bad = Sound;
	Bad.Band = static_cast<EHearingBand>(FHearingReceptionSnapshot::BandCount);
	const FHearingReceptionResult InvalidBand = FHearingReception::Evaluate(Bad, Snapshot);
	Bad = Sound;
	Bad.ReceivedDb = Inf;
	const FHearingReceptionResult InvalidLevel = FHearingReception::Evaluate(Bad, Snapshot);
	Snapshot.OwnActionsDb = Nan;
	const FHearingReceptionResult InvalidFloor = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.OwnActionsDb.reset();
	Snapshot.BandModifierDb.back() = Inf;
	const FHearingReceptionResult InvalidModifier = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.BandModifierDb.back() = 0.0;
	Snapshot.ThresholdDb = Nan;
	const FHearingReceptionResult InvalidThreshold = FHearingReception::Evaluate(Sound, Snapshot);
	Snapshot.ThresholdDb = 0.0;
	Snapshot.EnvironmentDb.reset();
	const FHearingReceptionResult InvalidFallback = FHearingReception::Evaluate(Sound, Snapshot, {Nan});
	Snapshot.EnvironmentDb = -Max;
	Bad.ReceivedDb = Max;
	const FHearingReceptionResult Overflow = FHearingReception::Evaluate(Bad, Snapshot);
	return InvalidStatus == FHearingReceptionResult{EStatus::InvalidPropagation} && InvalidBand == InvalidStatus
		&& InvalidLevel == InvalidStatus && InvalidFloor == FHearingReceptionResult{EStatus::InvalidSnapshot}
		&& InvalidModifier == InvalidFloor && InvalidThreshold == InvalidFloor && InvalidFallback == InvalidFloor
		&& Overflow == InvalidFloor;
}

bool FHearingReceptionTest::Check(const char* const Name, const bool bIsPass)
{
	if (!bIsPass)
	{
		std::fprintf(stderr, "Hearing reception failed: %s\n", Name);
	}
	return bIsPass;
}

bool FHearingReceptionTest::Run()
{
	const bool bHasFloors = Check("maximum active noise floor", CheckFloors());
	const bool bHasThreshold = Check("strict threshold, arrival, and band modifiers", CheckThresholdAndBand());
	const bool bHasFallback = Check("explicit environment fallback", CheckFallback());
	const bool bRejectsInvalid = Check("invalid and overflowing reception inputs", CheckInvalid());
	return bHasFloors && bHasThreshold && bHasFallback && bRejectsInvalid;
}
}

int main()
{
	return Nexus::Hearing::Tests::FHearingReceptionTest::Run() ? 0 : 1;
}
