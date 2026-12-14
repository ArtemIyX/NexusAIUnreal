#pragma once

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "Spatial/SpatialQueryServiceStats.h"
#include "AIRuntime/RuntimeSpatial.h"
#include "Containers/Array.h"

namespace Nexus::Spatial::Tests
{
class FSpatialNativeWorld;

class FSpatialPerformanceSamples
{
public:
	explicit FSpatialPerformanceSamples(int32 MaxTickSamples);
	void Step(FSpatialNativeWorld& World);
	void RecordResponse(std::uint64_t Started, int32 FirstTick);
	void RecordCoverSlices(std::uint64_t Before);
	void RecordOperation(std::uint64_t Started);
	void Log(const TCHAR* Phase);

	TArray<double> WorldTick;
	TArray<double> HostTick;
	TArray<double> Response;
	TArray<double> CoverSlices;
	TArray<double> Operations;
	struct FTiming
	{
		std::uint64_t AICycles = 0;
		std::uint64_t CoverBegins = 0;
		std::uint64_t CoverAdvances = 0;
	};
	FTiming Timing;
	bool bFailed = false;
	FSpatialQueryServiceStats Query;
	std::size_t AllocationAttempts = 0;
	std::size_t IngressAllocationAttempts = 0;
	std::size_t TilePoints = 0;
	std::size_t TileBytes = 0;
	std::size_t Results = 0;
	std::size_t Candidates = 0;
	std::size_t AdmissionBacklogTicks = 0;
	int32 Ticks = 0;
	int32 ResponseFrames = 0;
	int32 MaxResponseFrames = 0;

private:
	static void LogSeries(const TCHAR* Phase, const TCHAR* Metric, TArray<double>& Samples);
};
}
#endif
