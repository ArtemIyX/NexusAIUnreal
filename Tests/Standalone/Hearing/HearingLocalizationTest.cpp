#include "Hearing/HearingLocalization.h"

#include "Hearing/Data/Structs/HearingLocalizationSample.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace Nexus::Hearing::Tests
{
class FHearingLocalizationTest final
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	[[nodiscard]] static bool CheckWedge(const FHearingLocalizationWedge& Wedge) noexcept;
};

bool FHearingLocalizationTest::Run() noexcept
{
	FHearingLocalizationSample Sample{{10.0, 1.0, -2.0}, FHearingPosition{110.0, 1.0, -2.0}, 100, 8, 0};
	const FHearingPropagationResult Propagation{EHearingStatus::Ok, EHearingTerrainUse::Flat, 200, 36.0};
	FHearingReceptionResult Reception{EHearingReceptionStatus::Heard, 20.0, 16.0};
	const std::optional<FHearingLocalizationWedge> First =
		FHearingLocalization::Estimate(Sample, Propagation, Reception, 200);
	const std::optional<FHearingLocalizationWedge> Released =
		FHearingLocalization::Estimate(Sample, Propagation, Reception, 1000);
	if (!First || !Released || !CheckWedge(*First) || Released->Direction.X != First->Direction.X
		|| Released->Direction.Y != First->Direction.Y || Released->Direction.Z != First->Direction.Z
		|| Released->MinRangeM != First->MinRangeM || Released->MaxRangeM != First->MaxRangeM)
	{
		return false;
	}

	if (FHearingLocalization::Estimate(Sample, Propagation, Reception, 199))
	{
		return false;
	}
	Reception.Status = EHearingReceptionStatus::Masked;
	if (FHearingLocalization::Estimate(Sample, Propagation, Reception, 200))
	{
		return false;
	}
	Reception.Status = EHearingReceptionStatus::Heard;
	Reception.SnrDb = (std::numeric_limits<double>::quiet_NaN)();
	if (FHearingLocalization::Estimate(Sample, Propagation, Reception, 200))
	{
		return false;
	}
	Reception.SnrDb = 16.0;
	Sample.PerceivedEndpointM.reset();
	return !FHearingLocalization::Estimate(Sample, Propagation, Reception, 200);
}

bool FHearingLocalizationTest::CheckWedge(const FHearingLocalizationWedge& Wedge) noexcept
{
	const FHearingPosition& Direction = Wedge.Direction;
	const double Length = std::hypot(Direction.X, Direction.Y, Direction.Z);
	return std::abs(Length - 1.0) < 1.0e-12 && Wedge.OriginM.X == 10.0 && Wedge.OriginM.Y == 1.0
		&& Wedge.OriginM.Z == -2.0 && Wedge.SampleUs == 100 && Wedge.ArrivalUs == 200
		&& Wedge.AngularSigmaRad > 0.0 && Wedge.MinRangeM > 0.0 && Wedge.MinRangeM < 100.0
		&& Wedge.MaxRangeM > 100.0 && Wedge.Confidence > 0.0 && Wedge.Confidence < 1.0;
}
}

int main()
{
	if (Nexus::Hearing::Tests::FHearingLocalizationTest::Run())
	{
		return 0;
	}
	std::cerr << "Hearing localization was unbounded, nondeterministic, or accepted ineligible evidence\n";
	return 1;
}
