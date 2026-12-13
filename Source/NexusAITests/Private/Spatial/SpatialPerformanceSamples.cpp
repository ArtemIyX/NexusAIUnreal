#include "SpatialPerformanceSamples.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeWorld.h"

#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"

namespace Nexus::Spatial::Tests
{
FSpatialPerformanceSamples::FSpatialPerformanceSamples(int32 MaxTickSamples)
{
	WorldTick.Reserve(MaxTickSamples);
	HostTick.Reserve(MaxTickSamples);
}

void FSpatialPerformanceSamples::Step(FSpatialNativeWorld& World)
{
	const auto IOStarted = FPlatformTime::Cycles64();
	bFailed |= !World.PumpIO();
	World.Step();
	bFailed |= !World.PumpIO();
	WorldTick.Add(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - IOStarted) * 1000.0);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const auto Started = FPlatformTime::Cycles64();
	AIRuntime::FRuntimeAdvanceResult Advanced;
	bFailed |= World.AdvanceAI(1, Advanced) != AIRuntime::ERuntimeStatus::Ready;
	const auto AICycles = FPlatformTime::Cycles64() - Started;
	AllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	Timing.AICycles += AICycles;
	HostTick.Add(FPlatformTime::ToMilliseconds64(AICycles) * 1000.0);
	++Ticks;
	AIRuntime::FSpatialServiceDiagnostics Frame;
	const auto Observed = World.GetRuntimeHost()->ReadSpatialServiceDiagnostics(Frame);
	bFailed |= Observed != AIRuntime::ERuntimeStatus::Ready || Frame.Tick != Advanced.EndTick;
	Timing.CoverBegins += Frame.CoverBeginCalls;
	Timing.CoverAdvances += Frame.CoverAdvanceCalls;
	const auto& FrameQuery = Frame.Queries;
	bFailed |= !World.PumpIO();
	if (Observed == AIRuntime::ERuntimeStatus::Ready)
	{
		Query.Admissions += FrameQuery.Admissions;
		Query.NavigationSearches += FrameQuery.NavigationSearches;
		Query.NavigationDestinations += FrameQuery.NavigationDestinations;
		Query.NavigationMembers += FrameQuery.NavigationMembers;
		Query.NavigationDeferred += FrameQuery.NavigationDeferred;
		Query.RaysDispatched += FrameQuery.RaysDispatched;
		Query.PhysicsBatches += FrameQuery.PhysicsBatches;
		Query.PhysicsMembers += FrameQuery.PhysicsMembers;
		Query.PhysicsDrained += FrameQuery.PhysicsDrained;
	}
}

void FSpatialPerformanceSamples::RecordResponse(std::uint64_t Started, int32 FirstTick)
{
	Response.Add(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Started) * 1000.0);
	const int32 Frames = Ticks - FirstTick;
	ResponseFrames += Frames;
	MaxResponseFrames = FMath::Max(MaxResponseFrames, Frames);
}

void FSpatialPerformanceSamples::RecordCoverSlices(std::uint64_t Before)
{
	const std::uint64_t Total = Timing.AICycles;
	CoverSlices.Add(FPlatformTime::ToMilliseconds64(Total - Before) * 1000.0);
}

void FSpatialPerformanceSamples::RecordOperation(std::uint64_t Started)
{
	Operations.Add(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Started) * 1000.0);
}

void FSpatialPerformanceSamples::LogSeries(const TCHAR* Phase, const TCHAR* Metric, TArray<double>& Samples)
{
	if (Samples.IsEmpty())
	{
		return;
	}
	Samples.Sort();
	const int32 Count = Samples.Num();
	const int32 Index50 = (Count * 50 + 99) / 100 - 1;
	const int32 Index95 = (Count * 95 + 99) / 100 - 1;
	const int32 Index99 = (Count * 99 + 99) / 100 - 1;
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s metric=%s samples=%d p50_us=%.3f p95_us=%.3f p99_us=%.3f"),
		Phase, Metric, Count, Samples[Index50], Samples[Index95], Samples[Index99]);
}

void FSpatialPerformanceSamples::Log(const TCHAR* Phase)
{
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s ticks=%d response_frames_total=%d response_frames_max=%d points=%llu bytes=%llu results=%llu candidates=%llu allocation_attempts_tick=%llu allocation_attempts_ingress=%llu"),
		Phase, Ticks, ResponseFrames, MaxResponseFrames, static_cast<uint64>(TilePoints), static_cast<uint64>(TileBytes),
		static_cast<uint64>(Results), static_cast<uint64>(Candidates), static_cast<uint64>(AllocationAttempts),
		static_cast<uint64>(IngressAllocationAttempts));
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s cover_begins=%llu cover_advances=%llu whole_ai_total_us=%.3f grid_scopes=Insights_build_selected"),
		Phase, static_cast<uint64>(Timing.CoverBegins), static_cast<uint64>(Timing.CoverAdvances),
		FPlatformTime::ToMilliseconds64(Timing.AICycles) * 1000.0);
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s admissions=%llu admission_backlog_ticks=%llu nav_searches=%llu nav_destinations=%llu nav_members=%llu nav_deferred=%llu rays=%llu batches=%llu physics_members=%llu physics_drained=%llu"),
		Phase, static_cast<uint64>(Query.Admissions), static_cast<uint64>(AdmissionBacklogTicks),
		static_cast<uint64>(Query.NavigationSearches), static_cast<uint64>(Query.NavigationDestinations),
		static_cast<uint64>(Query.NavigationMembers), static_cast<uint64>(Query.NavigationDeferred),
		static_cast<uint64>(Query.RaysDispatched), static_cast<uint64>(Query.PhysicsBatches),
		static_cast<uint64>(Query.PhysicsMembers), static_cast<uint64>(Query.PhysicsDrained));
	LogSeries(Phase, TEXT("native_world_io"), WorldTick);
	LogSeries(Phase, TEXT("whole_ai_step"), HostTick);
	LogSeries(Phase, TEXT("response"), Response);
	LogSeries(Phase, TEXT("cover_response_whole_ai_sum"), CoverSlices);
	LogSeries(Phase, TEXT("retire_call"), Operations);
}
}
#endif
