#include "Runtime/UtilityPackageSmoke.h"

#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace Nexus::AIRuntime
{
void ObserveUtilityPackageSmoke(const Utility::FUtilityAgentObservation& Observation) noexcept
{
#if !UE_BUILD_SHIPPING
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("NexusAIUtilitySmoke"));
	if (!bEnabled)
	{
		return;
	}
	static std::uint32_t ExpectedOption = [] {
		std::uint32_t Option = 99;
		FParse::Value(FCommandLine::Get(), TEXT("NexusAIUtilitySmokeOption="), Option);
		return Option;
	}();
	static Utility::FUtilityTick FirstTick = 0;
	static std::uint64_t Revision = 0;
	static std::uint64_t FirstCount = 0;
	static bool bReported = false;
	if (bReported || Observation.Choice.Identity.Option != ExpectedOption || Observation.Choice.Revision == 0
		|| Observation.EvaluationCount == 0 || Observation.LastEvaluation == 0)
	{
		return;
	}
	if (FirstCount == 0)
	{
		FirstTick = Observation.LastEvaluation;
		FirstCount = Observation.EvaluationCount;
		Revision = Observation.Choice.Revision;
		return;
	}
	if (Observation.Choice.Revision == Revision && Observation.LastEvaluation > FirstTick
		&& Observation.EvaluationCount > FirstCount)
	{
		bReported = true;
		UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_PACKAGED_SMOKE_SUCCESS option=%u revision=%llu first_tick=%llu later_tick=%llu count=%llu"),
			ExpectedOption, Revision, FirstTick, Observation.LastEvaluation, Observation.EvaluationCount);
		FPlatformMisc::RequestExit(false);
	}
#endif
}
}
